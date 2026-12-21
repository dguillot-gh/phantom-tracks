#include "game_builder.hpp"
#ifndef NTR_SUITE_BUILD
#include "game.hpp"
#include "game_info.hpp"
#endif

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

#include "game_compile.hpp"
#include "ntr/game_registry.hpp"
#include "ntr/rom.hpp"
#include "recomp/recomp.hpp"

namespace fs = std::filesystem;

namespace ntr {
namespace {

std::string u8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

}  // namespace

std::string build_game_impl(const std::string& game_id, const std::string& rom_path, const std::string& assets,
                            const std::string& out_module, const std::string& work, std::atomic<int>& progress,
                            const std::string& keep_c, bool compile) {
    progress = 0;
    std::error_code ec;
    const fs::path gen = fs::u8path(work) / "gen", obj = fs::u8path(work) / "obj";
    fs::remove_all(fs::u8path(work), ec);
    fs::create_directories(gen, ec);
    fs::create_directories(obj, ec);

    // ---- 1. recompile (ntr-recomp's steps) ----
    try {
        ntr::Rom rom = ntr::Rom::open(rom_path);
        const ntr::KnownRom* known = nullptr;
        std::string config;
        if (!game_id.empty()) {
            const ntr::GameDescriptor* desc = ntr::game::find_game(game_id);
            if (!desc) return "Unknown game: " + game_id + ".";
            known = ntr::game::find_known_rom_in(desc->known_roms, rom.bytes());
            if (!known || !known->supported) return std::string("This ROM is not a supported ") + desc->title + " dump.";
            const std::string cfg_code = desc->recompiler_config(*known);
            config = assets + "/config/" + game_id + "/" + cfg_code;
            if (!fs::is_directory(fs::u8path(config), ec)) config = assets + "/config/" + cfg_code;
        } else {
#ifndef NTR_SUITE_BUILD
            known = ntr::find_known_rom(rom.bytes());  // (a patched dump without its SHA-1 listed: by CRC-32 and size)
            if (!known || !known->supported) return "This ROM is not a supported " NTR_GAME_TITLE " dump.";
            config = assets + "/config/" + ntr::game::recompiler_config(*known);
#else
            return "No game id specified.";
#endif
        }
        if (!fs::is_directory(fs::u8path(config), ec)) return "No recompiler config for " + std::string(known->game_code) + ".";
        progress = 2;
        const bool arm7 = fs::exists(fs::u8path(config) / "arm7.txt", ec);
        recomp::Program program = recomp::load_program(rom, arm7);
        program.rom_sha1 = ntr::to_hex(rom.sha1());
        // One recompiler config per release (config/<azee|azep>, config/<bkie|bkip|bkip1>): the game picks it.
        recomp::load_regions(program, config);
        program.config = recomp::load_config(program, config);
        progress = 6;
        recomp::Analysis analysis = recomp::analyze(program);
        progress = 12;
        // The hot functions (config/hot.txt, C names, one per line: from a profile of the game) in files of their own,
        // for the optimised rebuild of just them (GameOptimizer.java / pc_optimizer.cpp).
        recomp::EmitOptions options;
        if (std::ifstream hot(fs::u8path(config) / "hot.txt"); hot)
            for (std::string line; std::getline(hot, line);) {
                while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
                if (!line.empty() && line[0] != '#') options.hot.insert(line);
            }
        recomp::emit_c(program, analysis, u8(gen), options);
    } catch (const std::exception& e) {
        return std::string("Recompiling failed: ") + e.what();
    }
    progress = 20;
    if (!compile) {  // (clang compiles it: hand the C over)
        const fs::path keep = fs::u8path(keep_c);
        fs::remove_all(keep, ec);
        fs::create_directories(keep.parent_path(), ec);
        fs::rename(gen, keep, ec);
        if (ec) return "Cannot keep the C for the compiler: " + ec.message();
        fs::remove_all(fs::u8path(work), ec);
        progress = 100;
        return "";
    }

    // ---- 2. compile each C file to an object (through the object cache), then link the module ----
    const std::string err = compile_game_module(u8(gen), assets + "/tcc", assets + "/rt", out_module, tcc_identity(), progress);
    if (!err.empty()) return err;
    if (!keep_c.empty()) {  // (the C for the optimised rebuild, and TinyCC's objects beside it: <keep_c>/../tcc-obj)
        const fs::path keep = fs::u8path(keep_c);
        fs::remove_all(keep, ec);
        fs::remove_all(keep.parent_path() / "tcc-obj", ec);
        fs::create_directories(keep.parent_path(), ec);
        fs::rename(gen, keep, ec);
        fs::rename(obj, keep.parent_path() / "tcc-obj", ec);
    }
    fs::remove_all(fs::u8path(work), ec);
    progress = 100;
    return "";
}

std::string build_game(const std::string& rom_path, const std::string& assets, const std::string& out_module,
                       const std::string& work, std::atomic<int>& progress, const std::string& keep_c, bool compile) {
    return build_game_impl("", rom_path, assets, out_module, work, progress, keep_c, compile);
}

std::string build_game_for(const std::string& game_id, const std::string& rom_path, const std::string& assets,
                           const std::string& out_module, const std::string& work, std::atomic<int>& progress,
                           const std::string& keep_c, bool compile) {
    return build_game_impl(game_id, rom_path, assets, out_module, work, progress, keep_c, compile);
}

}  // namespace ntr
