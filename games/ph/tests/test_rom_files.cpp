#include "ntr/rom_files.hpp"

#include <chrono>
#include <cstdio>

namespace fs = std::filesystem;
using namespace ntr::rom_files;

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "Failed: %s\n", #expr); return 1; } } while (0)

struct Scratch {
    fs::path root;
    ~Scratch() { std::error_code ec; fs::remove_all(root, ec); }
};

int main() {
    const auto known = ntr::known_roms();
    std::vector<ntr::KnownRom> table(known.begin(), known.end());
    const auto find = [&](std::string_view code) {
        return std::find_if(table.begin(), table.end(), [&](auto& r) { return code == r.game_code; });
    };
    auto us = find("AZEE"), eu = find("AZEP"), kr = find("AZEK");
    CHECK(us != table.end() && eu != table.end() && kr != table.end());
    CHECK(kr->supported);
    const auto root = fs::temp_directory_path() /
                      ("ph-rom-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    CHECK(fs::create_directory(root));
    Scratch cleanup{root};
    const auto base = root / "app", data = root / "user", dir = data / "rom";
    fs::create_directories(base / "rom");
    fs::create_directories(dir / "previous");
    const auto usa = dir / "azee.nds", eur = dir / "azep.nds", korea = base / "rom" / "azek.nds";
    const auto scan = [&] { return discover(table, {base, data}, true); };
    const auto skip = [](const fs::path&) { return true; };
    const std::vector<uint8_t> bytes(32, 1);
    CHECK(scan().empty());
    std::ofstream(korea) << "012345678901AZEK";
    CHECK(discover(table, {base}) == korea);
    CHECK(install(data, table, *kr, bytes, skip));
    CHECK(discover(table, {data}) == dir / "azek.nds");
    CHECK(install(data, table, *us, bytes, skip));
    CHECK(!fs::exists(dir / "azek.nds") && discover(table, {data}) == usa);
    CHECK(install(data, table, *kr, bytes, skip));
    CHECK(!fs::exists(usa));
    std::ofstream(eur) << "012345678901AZEP";
    CHECK(discover(table, {data}) == eur);
    fs::remove(eur);
    fs::remove(dir / "azek.nds");

    // Keep exercising the generic rejection path with a local disabled entry.
    kr->supported = false;
    CHECK(scan() == korea && discover(table, {base}).empty());
    std::ofstream(eur) << "012345678901AZEP";
    CHECK(scan() == eur);
    std::ofstream(usa) << "012345678901AZEE";
    CHECK(scan() == usa);
    std::ofstream(base / "rom" / "azep.nds") << "012345678901AZEP";
    CHECK(scan() == base / "rom" / "azep.nds");
    fs::remove(base / "rom" / "azep.nds");
    fs::copy_file(korea, dir / "azek.nds");
    fs::copy_file(korea, dir / "previous" / "backup.nds");
    std::ofstream(dir / "other.nds") << "keep";
    CHECK(!install(data, table, *kr, bytes, skip));
    CHECK(!install(data, table, *eu, bytes, [](const fs::path&) { return false; }));
    CHECK(fs::file_size(usa) == 16 && fs::file_size(eur) == 16);
    int archives = 0;
    CHECK(install(data, table, *eu, bytes, [&](const fs::path&) { ++archives; return true; }));
    CHECK(archives == 2 && !fs::exists(usa) && scan() == eur && fs::file_size(eur) == bytes.size());
    CHECK(install(data, table, *us, bytes, skip));
    CHECK(scan() == usa && !fs::exists(eur));
    CHECK(fs::file_size(dir / "other.nds") == 4 && fs::file_size(dir / "previous" / "backup.nds") == 16);
    CHECK(fs::file_size(dir / "azek.nds") == 16 && fs::file_size(korea) == 16);
    fs::copy_file(korea, usa, fs::copy_options::overwrite_existing);
    CHECK(!install(data, table, *us, bytes, skip));
    CHECK(install(data, table, *eu, bytes, skip));
    CHECK(scan() == eur && unsupported_header(usa, table));
    CHECK(!fs::exists(dir / ".install"));
    kr->supported = true;
    const auto contents = [](const fs::path& p) {
        std::vector<uint8_t> b;
        return read_bytes(p, b) ? b : std::vector<uint8_t>{0xEE};
    };
    const auto put = [](const fs::path& p, const std::vector<uint8_t>& b) {
        std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
    };
    const std::vector<uint8_t> old_rom(48, 2), new_rom(32, 3), part(10, 2);
    const auto fresh = [&](const char* name) {
        const auto d = root / name;
        fs::create_directories(d / "rom");
        put(d / "rom" / "azee.nds", old_rom);
        return d;
    };
    const auto archiving = [&](const fs::path& d) {
        return [&, d](const fs::path& old) { return keep_previous(d, old, ntr::to_hex(ntr::sha1(new_rom))); };
    };
    const auto old_name = ntr::to_hex(ntr::sha1(old_rom));

    // What an interrupted install left behind neither blocks the next one nor is touched.
    {
        const auto d = fresh("stale");
        fs::create_directory(d / "rom" / ".install");
        put(d / "rom" / ".install" / "azep.nds", part);
        CHECK(install(d, table, *eu, new_rom, archiving(d)));
        CHECK(contents(d / "rom" / "azep.nds") == new_rom && contents(d / "rom" / ".install" / "azep.nds") == part);
        CHECK(!fs::exists(d / "rom" / ".install-1"));
    }
    // A second install while one runs is refused and changes nothing; afterwards it may run.
    {
        const auto d = fresh("busy");
        bool second = true;
        CHECK(install(d, table, *eu, new_rom, [&](const fs::path& old) {
            second = install(d, table, *kr, new_rom, skip);
            return fs::exists(old) && !fs::exists(d / "rom" / "azek.nds");
        }));
        CHECK(!second && contents(d / "rom" / "azep.nds") == new_rom);
        CHECK(install(d, table, *kr, new_rom, skip));
    }
    // An empty kept ROM is archived as it is, also when it has the new ROM's name.
    for (const auto* rom : {&*us, &*eu}) {
        const auto d = fresh(rom == &*us ? "empty-same" : "empty-other");
        put(d / "rom" / "azee.nds", {});
        CHECK(install(d, table, *rom, new_rom, archiving(d)));
        CHECK(contents(d / "rom" / filename(*rom)) == new_rom);
        CHECK(fs::file_size(d / "rom" / "previous" / (ntr::to_hex(ntr::sha1(std::vector<uint8_t>{})) + ".nds")) == 0);
    }
    // A cut-short backup stays; a full copy goes beside it, is reused, and is the one found.
    {
        const auto d = fresh("cut");
        const auto previous = d / "rom" / "previous";
        fs::create_directories(previous);
        put(previous / (old_name + ".nds"), part);
        CHECK(install(d, table, *eu, new_rom, archiving(d)));
        CHECK(contents(previous / (old_name + ".nds")) == part && contents(previous / (old_name + ".1.nds")) == old_rom);
        put(d / "rom" / "azee.nds", old_rom);
        CHECK(install(d, table, *us, new_rom, archiving(d)));
        CHECK(!fs::exists(previous / (old_name + ".2.nds")));
        CHECK(find_previous(d, [](const fs::path&) { return true; }) == previous / (old_name + ".1.nds"));
        CHECK(find_previous(d, [](const fs::path&) { return false; }).empty());
    }
    // No backup possible: the old ROM stays.
    {
        const auto d = fresh("no-backup");
        put(d / "rom" / "previous", part);  // (a file where the folder should be)
        CHECK(!install(d, table, *eu, new_rom, archiving(d)));
        CHECK(contents(d / "rom" / "azee.nds") == old_rom && !fs::exists(d / "rom" / "azep.nds"));
        CHECK(contents(d / "rom" / "previous") == part && !fs::exists(d / "rom" / ".install"));
    }
#ifdef _WIN32
    // An old ROM in use cannot be retired: nothing changes, including the one already moved aside.
    {
        const auto d = fresh("in-use");
        put(d / "rom" / "azep.nds", part);
        {
            std::ifstream held(d / "rom" / "azep.nds", std::ios::binary);
            CHECK(!install(d, table, *kr, new_rom, skip));
        }
        CHECK(contents(d / "rom" / "azee.nds") == old_rom && contents(d / "rom" / "azep.nds") == part);
        CHECK(!fs::exists(d / "rom" / "azek.nds") && !fs::exists(d / "rom" / ".install"));
        CHECK(install(d, table, *kr, new_rom, skip));
    }
#endif
    return 0;
}
