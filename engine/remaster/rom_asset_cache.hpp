// Platform-safe first-boot ROM Asset Cache and baking pipeline.
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "remaster_types.hpp"

namespace ntr::remaster {

inline constexpr uint32_t kRomAssetCacheVersion = 1;
inline constexpr const char* kCacheManifestFilename = "cache_manifest.json";
inline constexpr const char* kLoadingScreenTitle = "Building Remastered Assets from ROM...";

struct CacheManifest {
    uint32_t cache_version = 0;
    GameId game_id = GameId::Unknown;
    uint32_t rom_crc32 = 0;
    uint64_t baked_timestamp_unix = 0;
};

struct BakeProgress {
    std::string stage_name;
    uint32_t current = 0;
    uint32_t total = 0;
    float percent = 0.0f;  // 0.0f .. 100.0f
};

using BakeProgressCallback = std::function<void(const BakeProgress&)>;

// Describes one stage executed by RomBakePipeline (e.g., textures, meshes, icons).
struct BakeStage {
    std::string name;
    // Executes stage work writing into `rom_cache_dir`. Returns false on failure.
    std::function<bool(const std::filesystem::path& rom_cache_dir,
                       const std::function<void(uint32_t current, uint32_t total)>& report)> run;
};

// Thread-safe state snapshot for the cross-platform first-boot loading screen.
struct LoadingScreenState {
    bool active = false;
    std::string title = kLoadingScreenTitle;
    BakeProgress progress{};
};

// Platform-agnostic presenter state that PC (SDL/GL) and Android (JNI/overlay) can poll to render
// "Building Remastered Assets from ROM..." during upfront ROM baking.
class LoadingScreenPresenter {
public:
    void begin(const std::string& title = kLoadingScreenTitle);
    void update(const BakeProgress& progress);
    void end();
    LoadingScreenState snapshot() const;

private:
    mutable std::mutex mutex_;
    LoadingScreenState state_{};
};

// Platform-safe cache directory resolution:
//   - Windows: %LOCALAPPDATA%/phantom-tracks/
//   - Linux:   $XDG_CACHE_HOME/phantom-tracks/ or ~/.cache/phantom-tracks/
//   - Android: directory supplied via JNI getCacheDir() using setAndroidCacheDir().
void setAndroidCacheDir(const std::filesystem::path& dir);
std::filesystem::path resolveCacheRoot();

#ifdef __ANDROID__
// Helper to populate Android cache root from a JNIEnv* and android.content.Context jobject.
bool resolveAndroidCacheDirFromJni(void* jni_env, void* android_context);
#endif

// Formats "<game_id>_<crc32_hex8>" (e.g. "ph_1a2b3c4d").
std::string formatRomCacheFolderName(GameId game_id, uint32_t rom_crc32);
std::filesystem::path romCacheDirectory(const std::filesystem::path& cache_root,
                                        GameId game_id,
                                        uint32_t rom_crc32);

bool readCacheManifest(const std::filesystem::path& manifest_path, CacheManifest& out_manifest);
bool writeCacheManifest(const std::filesystem::path& manifest_path, const CacheManifest& manifest);

// Upfront first-boot ROM Asset Cache baker.
// Only runs when at least one Enhanced feature requiring baked assets is enabled AND the cache
// is missing or has an outdated cache_version. In Classic mode it returns immediately (0.0 ms).
class RomBakePipeline {
public:
    RomBakePipeline();

    // Replaces default stages (textures, meshes, icons) with custom stages (e.g. unit tests or Phase 1+).
    void setStages(std::vector<BakeStage> stages);

    // Sets a thread-safe progress callback invoked during baking.
    void setProgressCallback(BakeProgressCallback callback);

    // Optionally attaches a LoadingScreenPresenter driven automatically during bakeIfNeeded().
    void setLoadingScreenPresenter(LoadingScreenPresenter* presenter);

    // Returns the latest thread-safe progress snapshot.
    BakeProgress latestProgress() const;

    // Returns true ONLY if an Enhanced feature requiring baked assets is enabled AND the per-ROM
    // cache is missing, incomplete, or its cache_version != required_version.
    bool needsBake(const std::filesystem::path& cache_root,
                   GameId game_id,
                   uint32_t rom_crc32,
                   const RemasterConfig& config,
                   uint32_t required_version = kRomAssetCacheVersion) const;

    // Executes the bake pipeline if and only if needsBake() returns true.
    // Returns true if the cache is ready (either already up to date, Classic mode, or baked OK).
    bool bakeIfNeeded(const std::filesystem::path& cache_root,
                      GameId game_id,
                      uint32_t rom_crc32,
                      const RemasterConfig& config,
                      uint32_t required_version = kRomAssetCacheVersion);

private:
    void emitProgress(const BakeProgress& progress);

    mutable std::mutex mutex_;
    std::vector<BakeStage> stages_;
    BakeProgressCallback callback_;
    LoadingScreenPresenter* presenter_ = nullptr;
    BakeProgress latest_progress_{};
};

}  // namespace ntr::remaster
