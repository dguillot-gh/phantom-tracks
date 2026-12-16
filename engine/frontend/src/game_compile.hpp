// The TinyCC half of the game build: the recompiler's C (gen/) to the game module, through the object cache
// (obj_cache.hpp). Split from game_builder.cpp so test_obj_cache can run it on its own C, with no ROM.
#pragma once

#include <atomic>
#include <string>

namespace ntr {

// TinyCC's identity for the cache: the build system's hash of its sources (engine/tools/tinycc_id.cmake) and the
// target. "" when built without the hash: then nothing is cached.
std::string tcc_identity();

struct CompileReport {
    size_t objects = 0;       // C files compiled or reused
    int from_cache = 0;       // of which reused
    bool retried = false;     // the link failed with cached objects, so everything was compiled again
    double seconds = 0;       // compile and link, wall clock
    std::string line;         // for the build log: how many were reused, why, how long (also objcache/tcc/last-build.txt)
};

// Compiles every .c in `gen` (its .h files beside them) with TinyCC from `tcc_dir`, the runtime headers in `rt`, and
// links `out_module`. `compiler` is tcc_identity() ("" = no cache). The cache sits at <out_module's folder>/objcache/tcc.
// Returns "" on success, else a message for the player. `progress` goes 20-95.
std::string compile_game_module(const std::string& gen, const std::string& tcc_dir, const std::string& rt,
                                const std::string& out_module, const std::string& compiler, std::atomic<int>& progress,
                                CompileReport* report = nullptr);

}  // namespace ntr
