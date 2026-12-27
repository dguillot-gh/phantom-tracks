// Implementation of the platform-safe first-boot ROM Asset Cache and RomBakePipeline.
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#include "rom_asset_cache.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <sstream>

#ifdef __ANDROID__
#include <jni.h>
#endif

namespace ntr::remaster {

namespace {

std::mutex g_android_cache_mutex;
std::filesystem::path g_android_cache_dir;

#ifdef _WIN32
// (wide: a user name outside the ANSI code page is lost in the narrow environment)
std::filesystem::path get_env_path(const wchar_t* name) {
    wchar_t* buf = nullptr;
    size_t len = 0;
    if (_wdupenv_s(&buf, &len, name) != 0 || !buf) return {};
    std::filesystem::path out(buf);
    std::free(buf);
    return out;
}
#elif !defined(__ANDROID__)
std::filesystem::path get_env_path(const char* name) {
    const char* val = std::getenv(name);
    return (val && *val) ? std::filesystem::path(val) : std::filesystem::path{};
}
#endif

bool extract_json_uint(const std::string& json, const char* key, uint64_t& out_val) {
    const std::string needle = std::string("\"") + key + "\"";
    const size_t pos = json.find(needle);
    if (pos == std::string::npos) return false;
    size_t i = json.find(':', pos + needle.size());
    if (i == std::string::npos) return false;
    ++i;
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
    if (i >= json.size() || !std::isdigit(static_cast<unsigned char>(json[i]))) return false;
    uint64_t value = 0;
    while (i < json.size() && std::isdigit(static_cast<unsigned char>(json[i]))) {
        value = value * 10u + static_cast<uint64_t>(json[i] - '0');
        ++i;
    }
    out_val = value;
    return true;
}

bool extract_json_string(const std::string& json, const char* key, std::string& out_val) {
    const std::string needle = std::string("\"") + key + "\"";
    const size_t pos = json.find(needle);
    if (pos == std::string::npos) return false;
    size_t i = json.find(':', pos + needle.size());
    if (i == std::string::npos) return false;
    ++i;
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
    if (i >= json.size() || json[i] != '"') return false;
    ++i;
    const size_t end = json.find('"', i);
    if (end == std::string::npos) return false;
    out_val = json.substr(i, end - i);
    return true;
}

GameId parse_game_id(const std::string& s) noexcept {
    if (s == "ph" || s == "PH") return GameId::PH;
    if (s == "st" || s == "ST") return GameId::ST;
    return GameId::Unknown;
}

uint64_t current_unix_seconds() noexcept {
    const auto now = std::chrono::system_clock::now();
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count());
}

std::vector<BakeStage> make_default_stages() {
    auto noop_stage = [](const char* subdir) {
        return BakeStage{
            subdir,
            [subdir](const std::filesystem::path& rom_cache_dir,
                     const std::function<void(uint32_t, uint32_t)>& report) -> bool {
                std::error_code ec;
                std::filesystem::create_directories(rom_cache_dir / subdir, ec);
                if (ec) return false;
                report(1, 1);
                return true;
            },
        };
    };
    return {
        noop_stage("textures"),
        noop_stage("meshes"),
        noop_stage("icons"),
    };
}

}  // namespace

void LoadingScreenPresenter::begin(const std::string& title) {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.active = true;
    state_.title = title;
    state_.progress = BakeProgress{};
}

void LoadingScreenPresenter::update(const BakeProgress& progress) {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.progress = progress;
}

void LoadingScreenPresenter::end() {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.active = false;
}

LoadingScreenState LoadingScreenPresenter::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

void setAndroidCacheDir(const std::filesystem::path& dir) {
    std::lock_guard<std::mutex> lock(g_android_cache_mutex);
    g_android_cache_dir = dir;
}

#ifdef __ANDROID__
bool resolveAndroidCacheDirFromJni(void* jni_env, void* android_context) {
    if (!jni_env || !android_context) return false;
    auto* env = static_cast<JNIEnv*>(jni_env);
    auto ctx = static_cast<jobject>(android_context);
    jclass ctx_class = env->GetObjectClass(ctx);
    if (!ctx_class) return false;
    jmethodID get_cache_dir = env->GetMethodID(ctx_class, "getCacheDir", "()Ljava/io/File;");
    if (!get_cache_dir) {
        env->DeleteLocalRef(ctx_class);
        return false;
    }
    jobject file_obj = env->CallObjectMethod(ctx, get_cache_dir);
    env->DeleteLocalRef(ctx_class);
    if (!file_obj) return false;
    jclass file_class = env->GetObjectClass(file_obj);
    jmethodID get_abs_path = env->GetMethodID(file_class, "getAbsolutePath", "()Ljava/lang/String;");
    if (!get_abs_path) {
        env->DeleteLocalRef(file_class);
        env->DeleteLocalRef(file_obj);
        return false;
    }
    auto path_str = static_cast<jstring>(env->CallObjectMethod(file_obj, get_abs_path));
    env->DeleteLocalRef(file_class);
    env->DeleteLocalRef(file_obj);
    if (!path_str) return false;
    const char* utf = env->GetStringUTFChars(path_str, nullptr);
    if (utf && *utf) {
        setAndroidCacheDir(std::filesystem::path(utf) / "phantom-tracks");
    }
    if (utf) env->ReleaseStringUTFChars(path_str, utf);
    env->DeleteLocalRef(path_str);
    return true;
}
#endif

std::filesystem::path resolveCacheRoot() {
    {
        std::lock_guard<std::mutex> lock(g_android_cache_mutex);
        if (!g_android_cache_dir.empty()) {
            return g_android_cache_dir;
        }
    }
#ifdef _WIN32
    const std::filesystem::path local_app_data = get_env_path(L"LOCALAPPDATA");
    if (!local_app_data.empty()) {
        return local_app_data / "phantom-tracks";
    }
    const std::filesystem::path user_profile = get_env_path(L"USERPROFILE");
    if (!user_profile.empty()) {
        return user_profile / "AppData" / "Local" / "phantom-tracks";
    }
    return std::filesystem::path("phantom-tracks-cache");
#elif defined(__ANDROID__)
    return std::filesystem::path("phantom-tracks-cache");
#else
    const std::filesystem::path xdg_cache = get_env_path("XDG_CACHE_HOME");
    if (!xdg_cache.empty()) {
        return xdg_cache / "phantom-tracks";
    }
    const std::filesystem::path home = get_env_path("HOME");
    if (!home.empty()) {
        return home / ".cache" / "phantom-tracks";
    }
    return std::filesystem::path("phantom-tracks-cache");
#endif
}

std::string formatRomCacheFolderName(GameId game_id, uint32_t rom_crc32) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%s_%08x", game_id_code(game_id), rom_crc32);
    return std::string(buf);
}

std::filesystem::path romCacheDirectory(const std::filesystem::path& cache_root,
                                        GameId game_id,
                                        uint32_t rom_crc32) {
    return cache_root / formatRomCacheFolderName(game_id, rom_crc32);
}

bool readCacheManifest(const std::filesystem::path& manifest_path, CacheManifest& out_manifest) {
    std::ifstream in(manifest_path);
    if (!in.is_open()) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string content = ss.str();

    uint64_t version = 0;
    if (!extract_json_uint(content, "cache_version", version)) return false;

    std::string game_str;
    extract_json_string(content, "game_id", game_str);

    uint64_t crc = 0;
    extract_json_uint(content, "rom_crc32", crc);

    uint64_t ts = 0;
    extract_json_uint(content, "baked_timestamp_unix", ts);

    out_manifest.cache_version = static_cast<uint32_t>(version);
    out_manifest.game_id = parse_game_id(game_str);
    out_manifest.rom_crc32 = static_cast<uint32_t>(crc);
    out_manifest.baked_timestamp_unix = ts;
    return true;
}

bool writeCacheManifest(const std::filesystem::path& manifest_path, const CacheManifest& manifest) {
    std::error_code ec;
    std::filesystem::create_directories(manifest_path.parent_path(), ec);
    if (ec) return false;

    std::filesystem::path tmp_path = manifest_path;
    tmp_path += ".tmp";
    {
        std::ofstream out(tmp_path, std::ios::trunc);
        if (!out.is_open()) return false;
        out << "{\n"
            << "  \"cache_version\": " << manifest.cache_version << ",\n"
            << "  \"game_id\": \"" << game_id_code(manifest.game_id) << "\",\n"
            << "  \"rom_crc32\": " << manifest.rom_crc32 << ",\n"
            << "  \"baked_timestamp_unix\": " << manifest.baked_timestamp_unix << "\n"
            << "}\n";
        out.flush();
        if (!out.good()) return false;
    }

    std::filesystem::rename(tmp_path, manifest_path, ec);
    if (ec) {
        std::filesystem::remove(manifest_path, ec);
        ec.clear();
        std::filesystem::rename(tmp_path, manifest_path, ec);
        if (ec) {
            std::filesystem::remove(tmp_path, ec);
            return false;
        }
    }
    return true;
}

RomBakePipeline::RomBakePipeline() : stages_(make_default_stages()) {}

void RomBakePipeline::setStages(std::vector<BakeStage> stages) {
    std::lock_guard<std::mutex> lock(mutex_);
    stages_ = std::move(stages);
}

void RomBakePipeline::setProgressCallback(BakeProgressCallback callback) {
    std::lock_guard<std::mutex> lock(mutex_);
    callback_ = std::move(callback);
}

void RomBakePipeline::setLoadingScreenPresenter(LoadingScreenPresenter* presenter) {
    std::lock_guard<std::mutex> lock(mutex_);
    presenter_ = presenter;
}

BakeProgress RomBakePipeline::latestProgress() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return latest_progress_;
}

void RomBakePipeline::emitProgress(const BakeProgress& progress) {
    BakeProgressCallback cb;
    LoadingScreenPresenter* presenter = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        latest_progress_ = progress;
        cb = callback_;
        presenter = presenter_;
    }
    if (presenter) presenter->update(progress);
    if (cb) cb(progress);
}

bool RomBakePipeline::needsBake(const std::filesystem::path& cache_root,
                                GameId game_id,
                                uint32_t rom_crc32,
                                const RemasterConfig& config,
                                uint32_t required_version) const {
    // Classic mode fast path: 0.0 ms overhead, zero filesystem access.
    if (!config.any_requires_rom_cache()) {
        return false;
    }

    const std::filesystem::path rom_dir = romCacheDirectory(cache_root, game_id, rom_crc32);
    const std::filesystem::path manifest_path = rom_dir / kCacheManifestFilename;

    CacheManifest manifest{};
    if (!readCacheManifest(manifest_path, manifest)) {
        return true;
    }
    if (manifest.cache_version != required_version || manifest.game_id != game_id || manifest.rom_crc32 != rom_crc32) {
        return true;
    }

    std::error_code ec;
    if (!std::filesystem::is_directory(rom_dir / "textures", ec) ||
        !std::filesystem::is_directory(rom_dir / "meshes", ec) ||
        !std::filesystem::is_directory(rom_dir / "icons", ec)) {
        return true;
    }
    return false;
}

bool RomBakePipeline::bakeIfNeeded(const std::filesystem::path& cache_root,
                                   GameId game_id,
                                   uint32_t rom_crc32,
                                   const RemasterConfig& config,
                                   uint32_t required_version) {
    if (!needsBake(cache_root, game_id, rom_crc32, config, required_version)) {
        return true;
    }

    const std::filesystem::path rom_dir = romCacheDirectory(cache_root, game_id, rom_crc32);
    std::error_code ec;
    std::filesystem::create_directories(rom_dir / "textures", ec);
    if (ec) return false;
    std::filesystem::create_directories(rom_dir / "meshes", ec);
    if (ec) return false;
    std::filesystem::create_directories(rom_dir / "icons", ec);
    if (ec) return false;

    std::vector<BakeStage> stages_copy;
    LoadingScreenPresenter* presenter = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stages_copy = stages_;
        presenter = presenter_;
    }

    if (presenter) presenter->begin(kLoadingScreenTitle);

    const size_t num_stages = stages_copy.size();
    bool ok = true;
    for (size_t i = 0; i < num_stages; ++i) {
        const auto& stage = stages_copy[i];
        const float stage_base = (num_stages > 0) ? (100.0f * static_cast<float>(i) / static_cast<float>(num_stages)) : 0.0f;
        const float stage_span = (num_stages > 0) ? (100.0f / static_cast<float>(num_stages)) : 100.0f;

        auto report = [&](uint32_t current, uint32_t total) {
            const float frac = (total > 0)
                                   ? std::clamp(static_cast<float>(current) / static_cast<float>(total), 0.0f, 1.0f)
                                   : 1.0f;
            BakeProgress p;
            p.stage_name = stage.name;
            p.current = current;
            p.total = total;
            p.percent = std::clamp(stage_base + stage_span * frac, 0.0f, 100.0f);
            emitProgress(p);
        };

        try {
            ok = !stage.run || stage.run(rom_dir, report);
        } catch (const std::exception&) {  // (out of memory, a full disk: no cache, and the loading screen still ends)
            ok = false;
        }
        if (!ok) break;
    }

    if (ok) {
        CacheManifest manifest{};
        manifest.cache_version = required_version;
        manifest.game_id = game_id;
        manifest.rom_crc32 = rom_crc32;
        manifest.baked_timestamp_unix = current_unix_seconds();
        ok = writeCacheManifest(rom_dir / kCacheManifestFilename, manifest);
    }

    if (ok) {
        BakeProgress done;
        done.stage_name = "done";
        done.current = static_cast<uint32_t>(num_stages);
        done.total = static_cast<uint32_t>(num_stages);
        done.percent = 100.0f;
        emitProgress(done);
    }

    if (presenter) presenter->end();
    return ok;
}

}  // namespace ntr::remaster
