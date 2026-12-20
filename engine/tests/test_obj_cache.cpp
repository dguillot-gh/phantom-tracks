// The game build's object cache (frontend/src/obj_cache.hpp): keys follow the C and every header, a hit gives the
// same bytes TinyCC would, and one generation is kept.
#include "obj_cache.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "libtcc.h"

namespace fs = std::filesystem;
using namespace ntr::obj_cache;

static int failures = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); \
            failures++;                                                  \
        }                                                                \
    } while (0)

static void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

static std::string read(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

// Compiles one file as game_builder.cpp does (no standard library, the game's headers on the include path).
static bool tcc_compile(const fs::path& src, const fs::path& gen, const fs::path& rt, const fs::path& out) {
    TCCState* s = tcc_new();
    if (!s) return false;
    tcc_set_lib_path(s, NTR_TEST_TCC_DIR);  // (its include/tccdefs.h)
    tcc_set_options(s, "-nostdlib -w");
    tcc_set_output_type(s, TCC_OUTPUT_OBJ);
    tcc_add_include_path(s, gen.string().c_str());
    tcc_add_include_path(s, rt.string().c_str());
    const bool ok = tcc_add_file(s, src.string().c_str()) == 0 && tcc_output_file(s, out.string().c_str()) == 0;
    tcc_delete(s);
    return ok;
}

int main() {
    const fs::path root = fs::temp_directory_path() / "ntr_test_obj_cache";
    fs::remove_all(root);
    const fs::path gen = root / "gen", rt = root / "rt", obj = root / "obj", dir = root / "cache";
    write(rt / "recomp.h", "typedef unsigned u32;\n");
    write(gen / "funcs.h", "#include \"recomp.h\"\nu32 f0(u32); u32 f1(u32);\n");
    write(gen / "funcs_000.c", "#include \"funcs.h\"\nu32 f0(u32 a) { return a * 3 + 1; }\n");
    write(gen / "funcs_001.c", "#include \"funcs.h\"\nu32 f1(u32 a) { return f0(a) ^ 0x55; }\n");
    fs::create_directories(obj);

    const std::string ctx = context(gen, {rt}, "tinycc test");
    CHECK(!ctx.empty());
    CHECK(context(gen, {rt}, "tinycc test") == ctx);         // the same inputs, the same context
    CHECK(context(gen, {rt}, "tinycc other") != ctx);        // another compiler or flags: another context
    CHECK(key("", gen / "funcs_000.c").empty());             // no context, no cache
    CHECK(key(ctx, gen / "missing.c").empty());
    const std::string k0 = key(ctx, gen / "funcs_000.c"), k1 = key(ctx, gen / "funcs_001.c");
    CHECK(!k0.empty() && !k1.empty() && k0 != k1);

    // First build: nothing cached, both compiled and stored.
    {
        Cache c(dir);
        for (const char* n : {"funcs_000", "funcs_001"}) {
            const fs::path src = gen / (std::string(n) + ".c"), o = obj / (std::string(n) + ".o");
            const std::string k = key(ctx, src);
            CHECK(!c.fetch(k, o));
            CHECK(tcc_compile(src, gen, rt, o));
            c.store(k, o);
        }
        c.keep_only_used();
        CHECK(c.hits() == 0);
        CHECK(fs::is_regular_file(dir / (k0 + ".o")) && fs::is_regular_file(dir / (k1 + ".o")));
    }

    // The recompiler wrote funcs_001.c differently: funcs_000 comes from the cache, byte for byte what TinyCC gives.
    write(gen / "funcs_001.c", "#include \"funcs.h\"\nu32 f1(u32 a) { return f0(a) ^ 0xAA; }\n");
    {
        Cache c(dir);
        const std::string k1b = key(ctx, gen / "funcs_001.c");
        CHECK(k1b != k1);
        fs::remove(obj / "funcs_000.o");
        CHECK(c.fetch(k0, obj / "funcs_000.o"));
        CHECK(tcc_compile(gen / "funcs_000.c", gen, rt, root / "fresh.o"));
        CHECK(read(obj / "funcs_000.o") == read(root / "fresh.o"));  // (TinyCC's objects are reproducible)
        CHECK(!c.fetch(k1b, obj / "funcs_001.o"));
        CHECK(tcc_compile(gen / "funcs_001.c", gen, rt, obj / "funcs_001.o"));
        c.store(k1b, obj / "funcs_001.o");
        c.keep_only_used();
        CHECK(c.hits() == 1);
        CHECK(!fs::exists(dir / (k1 + ".o")));  // (the old funcs_001: not this generation's, removed)
        CHECK(fs::exists(dir / (k0 + ".o")) && fs::exists(dir / (k1b + ".o")));
    }

    // A header changed (the runtime's, or the recompiler's funcs.h): every key changes, nothing is reused.
    write(rt / "recomp.h", "typedef unsigned long u32;\n");
    {
        const std::string ctx2 = context(gen, {rt}, "tinycc test");
        CHECK(ctx2 != ctx);
        CHECK(key(ctx2, gen / "funcs_000.c") != k0);
        Cache c(dir);
        CHECK(!c.fetch(key(ctx2, gen / "funcs_000.c"), obj / "funcs_000.o"));
    }
    write(rt / "recomp.h", "typedef unsigned u32;\n");
    CHECK(context(gen, {rt}, "tinycc test") == ctx);
    write(gen / "funcs.h", "#include \"recomp.h\"\nu32 f0(u32); u32 f1(u32); u32 f2(u32);\n");
    CHECK(context(gen, {rt}, "tinycc test") != ctx);
    // (a new header beside the C counts too)
    write(gen / "funcs.h", "#include \"recomp.h\"\nu32 f0(u32); u32 f1(u32);\n");
    write(gen / "hot.h", "\n");
    CHECK(context(gen, {rt}, "tinycc test") != ctx);
    fs::remove(gen / "hot.h");

    // A build cut short leaves no half object, and an unused stray file goes at the next clean-up.
    write(dir / "stray.o.part", "x");
    {
        Cache c(dir);
        CHECK(c.fetch(k0, obj / "funcs_000.o"));
        c.keep_only_used();
        CHECK(!fs::exists(dir / "stray.o.part"));
        CHECK(fs::exists(dir / (k0 + ".o")));
    }

    fs::remove_all(root);
    if (failures == 0) std::printf("obj_cache: all passed\n");
    return failures == 0 ? 0 : 1;
}
