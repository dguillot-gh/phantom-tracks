// The recompiler's hooks (engine/recompiler): hooks.txt read, and what an "after" hook makes of a function (its body
// runs first, then the hook with the entry's r0-r3) and of the module's interface to the host.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "recomp/recomp.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

namespace fs = std::filesystem;

static std::string slurp(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static void put32(std::vector<uint8_t>& d, uint32_t v) {
    for (int i = 0; i < 4; i++) d.push_back(uint8_t(v >> (8 * i)));
}

int main() {
    // main: 0x02000000 mov r0, #1; bx lr   0x02000008 bx lr
    recomp::Program prog;
    recomp::Module m;
    m.id = recomp::kModMain, m.name = "main", m.base = 0x02000000;
    put32(m.data, 0xE3A00001), put32(m.data, 0xE12FFF1E), put32(m.data, 0xE12FFF1E);
    prog.modules.push_back(m);
    prog.game_code = "TEST", prog.rom_sha1 = "0";

    const fs::path dir = fs::temp_directory_path() / "ntr_test_recomp_hooks";
    fs::remove_all(dir);
    fs::create_directories(dir / "cfg");
    {
        std::ofstream f(dir / "cfg" / "functions.txt");
        f << "[main]\n02000000 8 a\n02000008 4 a\n";
        std::ofstream h(dir / "cfg" / "hooks.txt");
        h << "main 02000000 after  my_after   # a comment\nmain 02000008 before my_before\n";
    }
    prog.config = recomp::load_config(prog, dir / "cfg");
    CHECK(prog.config.hooks.size() == 2);
    if (prog.config.hooks.size() == 2) {
        CHECK(prog.config.hooks[0].after && !prog.config.hooks[0].before && !prog.config.hooks[0].instead);
        CHECK(prog.config.hooks[0].replacement == "my_after");
        CHECK(prog.config.hooks[1].before && !prog.config.hooks[1].after);
    }
    {  // a kind it does not know is refused
        std::ofstream h(dir / "cfg" / "hooks.txt");
        h << "main 02000000 afterwards my_after\n";
        h.close();
        bool threw = false;
        try {
            recomp::load_config(prog, dir / "cfg");
        } catch (const std::exception&) {
            threw = true;
        }
        CHECK(threw);
    }

    const recomp::Analysis an = recomp::analyze(prog);
    const recomp::Function* f = an.find(recomp::kModMain, 0x02000000);
    CHECK(f && f->hook_after == "my_after" && f->hook_before.empty());
    recomp::EmitOptions opt;
    opt.shards = 1;
    recomp::emit_c(prog, an, dir / "out", opt);
    const std::string funcs = slurp(dir / "out" / "funcs_000.c");
    const std::string header = slurp(dir / "out" / "funcs.h");
    const std::string table = slurp(dir / "out" / "func_table.c");
    // the function: its body as a function of its own, called first; then the hook with the arguments
    const size_t wrapper = funcs.find("void fn_main_02000000(NtrCpu* c) {");
    const size_t args = funcs.find("const uint32_t args[4] = {R(0), R(1), R(2), R(3)};");
    const size_t body_call = funcs.find("fn_main_02000000_body(c);");
    const size_t hook_call = funcs.find("my_after(c, args);");
    const size_t body = funcs.find("static void fn_main_02000000_body(NtrCpu* c) {\n    uint32_t entry_lr");
    CHECK(funcs.find("static void fn_main_02000000_body(NtrCpu* c);") != std::string::npos);
    CHECK(wrapper != std::string::npos && args != std::string::npos && body_call != std::string::npos);
    CHECK(hook_call != std::string::npos && body != std::string::npos);
    CHECK(wrapper < args && args < body_call && body_call < hook_call && hook_call < body);
    // (the other function, no after hook: as before)
    CHECK(funcs.find("void fn_main_02000008(NtrCpu* c) {\n    uint32_t entry_lr") != std::string::npos);
    CHECK(funcs.find("fn_main_02000008_body") == std::string::npos);
    // the host's side: the pointer's type, and found by name
    CHECK(header.find("extern void (*ntr_hook_my_after)(NtrCpu* c, const uint32_t* args);") != std::string::npos);
    CHECK(table.find("void (*ntr_hook_my_after)(NtrCpu* c, const uint32_t* args);") != std::string::npos);
    CHECK(table.find("(ntr_hook_my_after = (void (*)(NtrCpu*, const uint32_t*))api->find_hook(\"my_after\"))") !=
          std::string::npos);
    // No ARM7 functions: arm7_functions pointer is NULL (0) and count is 0.
    CHECK(table.find("ntr_recomp_arm7_functions") == std::string::npos);
    CHECK(table.find(", 0, 0, \"\", \"\"};") != std::string::npos);
    fs::remove_all(dir);

    // Verify ARMv4T mode: PC loads must not interwork, and ARM7 entries emit into ntr_recomp_arm7_functions.
    {
        recomp::Program p7;
        recomp::Module m7;
        m7.id = recomp::kModArm7, m7.name = "arm7", m7.base = 0x03800000, m7.v4 = true;
        put32(m7.data, 0xE8BD8010);  // ldmia sp!, {r4, pc}
        put32(m7.data, 0xE12FFF1E);  // bx lr
        put32(m7.data, 0xE94D6000);  // stmdb sp, {sp, lr}^
        put32(m7.data, 0xE12FFF1E);  // bx lr
        p7.modules.push_back(m7);
        p7.game_code = "TEST", p7.rom_sha1 = "0";
        recomp::FunctionSeed s;
        s.module = recomp::kModArm7, s.addr = 0x03800000, s.size = 4, s.thumb = false;
        p7.config.functions.push_back(s);
        recomp::FunctionSeed s2;
        s2.module = recomp::kModArm7, s2.addr = 0x03800004, s2.size = 4, s2.thumb = false;
        p7.config.functions.push_back(s2);
        recomp::FunctionSeed s3;
        s3.module = recomp::kModArm7, s3.addr = 0x03800008, s3.size = 8, s3.thumb = false;
        p7.config.functions.push_back(s3);
        const recomp::Analysis a7 = recomp::analyze(p7);
        recomp::EmitOptions o7;
        o7.shards = 1;
        recomp::emit_c(p7, a7, dir / "out7", o7);
        const std::string f7 = slurp(dir / "out7" / "funcs_000.c");
        const std::string t7 = slurp(dir / "out7" / "func_table.c");
        CHECK(f7.find("t &= ~3u;") != std::string::npos);  // ldmia {..., pc} must NOT interwork in ARMv4T
        CHECK(f7.find("ntr_wr32(c, ea, ntr_get_user_reg(c, 13))") != std::string::npos);  // ^ stores the user mode's SP
        CHECK(t7.find("const NtrFuncEntry ntr_recomp_arm7_functions[]") != std::string::npos);
        CHECK(t7.find("const size_t ntr_recomp_function_count = 0;") != std::string::npos);
        CHECK(t7.find("const size_t ntr_recomp_arm7_function_count = 3;") != std::string::npos);
        fs::remove_all(dir);
    }

    // The ARM7's data is for one ARM7 program: with another ROM's (or none), its functions and hooks are left out, and the
    // module says why. The game itself is built all the same.
    {
        fs::create_directories(dir / "cfg7");
        std::ofstream(dir / "cfg7" / "functions.txt") << "[main]\n02000000 8 a\n";
        std::ofstream(dir / "cfg7" / "hooks.txt") << "arm7 03800000 replace ntr_arm7_irq_handler\nmain 02000000 before my_before\n";
        CHECK(recomp::arm7_data_sha1(dir / "cfg7").empty());
        std::ofstream(dir / "cfg7" / "arm7.txt") << "# a comment\n!sha1 a7a7\n[arm7]\n03800000 0 a\n03800008 0 a\n";
        CHECK(recomp::arm7_data_sha1(dir / "cfg7") == "a7a7");
        CHECK(recomp::arm7_mismatch("a7a7", "a7a7").empty());
        CHECK(!recomp::arm7_mismatch("a7a7", "b8b8").empty() && !recomp::arm7_mismatch("", "b8b8").empty());

        recomp::EmitOptions o;
        o.shards = 1;
        recomp::Program p = prog;
        p.arm7_note = recomp::arm7_mismatch("a7a7", "b8b8");
        p.config = recomp::load_config(p, dir / "cfg7");
        CHECK(p.config.functions.size() == 1 && p.config.hooks.size() == 1);
        recomp::emit_c(p, recomp::analyze(p), dir / "out8", o);
        const std::string t8 = slurp(dir / "out8" / "func_table.c");
        CHECK(t8.find("ntr_recomp_arm7_functions") == std::string::npos);
        CHECK(t8.find("another ARM7 program") != std::string::npos);

        recomp::Module m7;
        m7.id = recomp::kModArm7, m7.name = "arm7", m7.base = 0x03800000, m7.v4 = true;
        for (uint32_t w : {0xE3A00000u, 0xE12FFF1Eu, 0xE3A00001u, 0xE12FFF1Eu}) put32(m7.data, w);
        p.modules.push_back(m7);
        p.arm7_note.clear(), p.arm7_sha1 = "a7a7";
        p.config = recomp::load_config(p, dir / "cfg7");
        CHECK(p.config.functions.size() == 3 && p.config.hooks.size() == 2);
        recomp::emit_c(p, recomp::analyze(p), dir / "out9", o);
        const std::string f9 = slurp(dir / "out9" / "funcs_000.c"), t9 = slurp(dir / "out9" / "func_table.c");
        CHECK(f9.find("POLL_AT(0x03800008u);") != std::string::npos);    // an interrupt there leaves its PC
        CHECK(f9.find("c->r[15] = 0x03800000u;") != std::string::npos);  // a hook knows its own address
        CHECK(t9.find("\"a7a7\", \"\"};") != std::string::npos);
        // A hook the ARM7 needs with no place in the code: no ARM7 table either.
        recomp::Hook h;
        h.module = recomp::kModArm7, h.addr = 0x03800004, h.at = h.expect = true, h.replacement = "ntr_arm7_nested_switch";
        p.config.hooks.push_back(h);
        CHECK(!recomp::analyze(p).arm7_note.empty());
        fs::remove_all(dir);
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    else std::printf("recomp_hooks: all tests passed\n");
    return failures ? 1 : 0;
}
