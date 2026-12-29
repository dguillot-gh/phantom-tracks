// Phantom Hourglass's action prompt and map objects (frontend/src/ph_prompt.hpp, ph_mapobj.hpp): made-up map files
// (LZ10, NARC, BPAM / MPOB) and a made-up memory. No game data.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "ph_mapobj.hpp"
#include "ph_prompt.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ph;
using Bytes = std::vector<uint8_t>;

static void put16(Bytes& b, uint32_t v) { b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8)); }
static void put32(Bytes& b, uint32_t v) { put16(b, v & 0xFFFF), put16(b, v >> 16); }
static void tag(Bytes& b, const char* m) { b.insert(b.end(), m, m + 4); }

// A BPAM file with an MPOB section (after another section) listing `objs` (type, tx, tz).
static Bytes bpam(const std::vector<mapobj::Entry>& objs) {
    Bytes f;
    tag(f, "BPAM");
    f.resize(0x20, 0);
    tag(f, "XXXX"), put32(f, 16), put32(f, 0), put32(f, 0);  // (another section first)
    tag(f, "BOPM"), put32(f, uint32_t(12 + 28 * objs.size())), put16(f, uint32_t(objs.size())), put16(f, 0);
    for (const mapobj::Entry& e : objs) {
        Bytes q(28, 0);
        q[0] = e.type, q[4] = e.tx, q[5] = e.tz;
        f.insert(f.end(), q.begin(), q.end());
    }
    return f;
}

// A NARC holding `members`.
static Bytes narc(const std::vector<Bytes>& members) {
    Bytes data, fat;
    for (const Bytes& m : members) {
        put32(fat, uint32_t(data.size())), data.insert(data.end(), m.begin(), m.end()), put32(fat, uint32_t(data.size()));
        while (data.size() % 4) data.push_back(0);
    }
    Bytes n;
    tag(n, "NARC"), put16(n, 0xFFFE), put16(n, 0x0100), put32(n, 0), put16(n, 0x10), put16(n, 3);
    tag(n, "BTAF"), put32(n, uint32_t(12 + fat.size())), put16(n, uint32_t(members.size())), put16(n, 0);
    n.insert(n.end(), fat.begin(), fat.end());
    tag(n, "BTNF"), put32(n, 16), put32(n, 4), put16(n, 0), put16(n, 1);
    tag(n, "GMIF"), put32(n, uint32_t(8 + data.size()));
    n.insert(n.end(), data.begin(), data.end());
    return n;
}

// LZ10 with literals only.
static Bytes lz10_literal(const Bytes& in) {
    Bytes o{0x10, uint8_t(in.size()), uint8_t(in.size() >> 8), uint8_t(in.size() >> 16)};
    for (size_t i = 0; i < in.size(); i += 8) {
        o.push_back(0);
        for (size_t k = i; k < in.size() && k < i + 8; k++) o.push_back(in[k]);
    }
    return o;
}

static void test_lz10() {
    // "ABC" then a copy of 6 from 3 back: ABCABCABC
    const Bytes in{0x10, 9, 0, 0, 0x10, 'A', 'B', 'C', 0x30, 0x02};
    const Bytes out = mapobj::lz10_decode(in);
    CHECK(std::string(out.begin(), out.end()) == "ABCABCABC");
    CHECK(mapobj::lz10_decode(Bytes{0x11, 1, 0, 0, 0, 'x'}).empty());   // (not LZ10)
    CHECK(mapobj::lz10_decode(Bytes{0x10, 9, 0, 0, 0x80, 0x30}).empty());  // (broken: a copy before any data)
    const Bytes text{'h', 'e', 'l', 'l', 'o', ' ', 'm', 'a', 'p', 's'};
    CHECK(mapobj::lz10_decode(lz10_literal(text)) == text);
}

static void test_map_files() {
    const Bytes file = narc({Bytes{1, 2, 3}, bpam({{148, 3, 4}, {10, 5, 6}})});
    std::vector<mapobj::Entry> e;
    CHECK(mapobj::narc_count(file) == 2);
    CHECK(mapobj::narc_member(file, 0).size() == 3 && mapobj::narc_member(file, 2).empty());
    CHECK(mapobj::parse_map_file(file, e) && e.size() == 2);  // (stored as is)
    CHECK(e.size() == 2 && e[0].type == 148 && e[0].tx == 3 && e[0].tz == 4 && e[1].type == 10 && e[1].tz == 6);
    CHECK(mapobj::parse_map_file(lz10_literal(file), e) && e.size() == 2);  // (compressed)
    CHECK(!mapobj::parse_map_file(narc({Bytes(64, 0)}), e) && e.empty());

    std::string course;
    int index = -1;
    CHECK(mapobj::map_file_path("Map/isle_main/map03.bin", course, index) && course == "isle_main" && index == 3);
    CHECK(!mapobj::map_file_path("Map/isle_main/zab.bin", course, index));
    CHECK(!mapobj::map_file_path("Map/isle_main/sub/map00.bin", course, index));
    CHECK(!mapobj::map_file_path("Npc/map00.bin", course, index));

    const std::vector<std::string> paths{"Map/isle_main/map00.bin", "Map/isle_main/map01.bin", "Other/x.bin",
                                         "Map/sea/map00.bin"};
    const std::vector<Bytes> files{file, lz10_literal(narc({bpam({{31, 1, 1}})})), Bytes{1}, Bytes{0}};
    const mapobj::Library lib = mapobj::build_library(paths, [&files](size_t i) { return std::span<const uint8_t>(files[i]); });
    CHECK(lib.size() == 1 && lib.count("isle_main") && lib.at("isle_main").size() == 2);
    CHECK(lib.at("isle_main")[1].index == 1 && lib.at("isle_main")[1].entries[0].type == 31);
}

// A made-up memory, word by word.
struct Mem {
    std::map<uint32_t, uint32_t> w;
    void set32(uint32_t a, uint32_t v) { w[a] = v; }
    void set8(uint32_t a, uint32_t v) {
        uint32_t& x = w[a & ~3u];
        x = (x & ~(0xFFu << (8 * (a & 3)))) | (v & 0xFF) << (8 * (a & 3));
    }
    void setf(uint32_t a, float v) { set32(a, uint32_t(int32_t(std::lround(v * 4096.0f)))); }
    mapobj::Peek peek() const {
        return [this](uint32_t a) { auto it = w.find(a & ~3u); return it == w.end() ? 0u : it->second; };
    }
};

// A camera at (0, 0, 20) looking down -z, 45 degrees to each side (tan 1), 4:3.
constexpr uint32_t kCam = 0x02100000;
static void camera(Mem& m) {
    m.set32(kCam + 4, 8192), m.set32(kCam + 8, 0x1555);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) m.set32(kCam + 0x1C + 12 * i + 4 * j, i == j ? 4096 : 0);
    m.setf(kCam + 0x260, 0), m.setf(kCam + 0x264, 0), m.setf(kCam + 0x268, 20);
}

// Link at the origin, facing +z, moving (state 0).
static void link(Mem& m) {
    m.set32(prompt::kLinkState, 0x02300000), m.set32(prompt::kLinkStates, 0x02300100);
    m.set32(0x02300100, 0x02300000);
    m.set32(prompt::kPlayerAngle, 0);
}

static void test_project() {
    Mem m;
    camera(m);
    float x = 0, y = 0;
    CHECK(prompt::project(m.peek(), kCam, 0, 0, 10, x, y) && std::fabs(x - 128) < 0.01f && std::fabs(y - 97.52f) < 0.05f);
    CHECK(prompt::project(m.peek(), kCam, 5, 0, 10, x, y) && std::fabs(x - 176) < 0.01f);  // (right of the middle)
    CHECK(prompt::project(m.peek(), kCam, 0, 5, 10, x, y) && y < 97.0f);                  // (higher up)
    CHECK(!prompt::project(m.peek(), kCam, 0, 0, 30, x, y));                              // (behind it)
    CHECK(!prompt::project(m.peek(), 0, 0, 0, 10, x, y));
    m.set32(kCam + 8, 0x1C71);  // a wide aspect (16:9): the same middle and scale, the picture just wider
    CHECK(prompt::project(m.peek(), kCam, 5, 0, 10, x, y) && std::fabs(x - 176) < 0.01f);
}

static void test_actor() {
    Mem m;
    camera(m), link(m);
    const uint32_t am = 0x02200000, tab = 0x02200100, a = 0x02201000;
    m.set32(prompt::kActorManager, am), m.set32(am, 1), m.set32(am + 0x10, tab), m.set32(tab, a);
    m.set32(a + 4, 0x4E504341u);  // 'NPCA'
    m.setf(a + 0x48, 0), m.setf(a + 0x4C, 0), m.setf(a + 0x50, 1.5f);
    m.set32(a + 0x88, 1), m.set8(a + 0x118, 1), m.set8(a + 0x11A, 1), m.set32(a + 0x12C, 5);
    const mapobj::Typer types;
    prompt::Chooser ch;
    prompt::Shown s = ch.frame(m.peek(), types, 0, 0, kCam, true);
    CHECK(!s.on);  // (held two frames before it shows)
    ch.frame(m.peek(), types, 0, 0, kCam, true);
    s = ch.frame(m.peek(), types, 0, 0, kCam, true);
    CHECK(s.on && s.verb == prompt::Verb::Speak && s.map_type == -1);
    CHECK(std::string(prompt::verb_name(s.verb)) == "Speak");
    // steering away (the stick pushed back): nothing in front
    s = ch.frame(m.peek(), types, 0, -1, kCam, true);
    CHECK(!s.on);
    // an enemy: the target, but no prompt
    m.set32(a + 0x12C, 2);
    for (const bool acts : {true, false}) {
        for (int i = 0; i < 4; i++) s = ch.frame(m.peek(), types, 0, 0, kCam, acts);
        CHECK(!s.on);
    }
    // a bomb he has set: a touch lifts it, A is not for it
    m.set32(a + 4, 0x424F4D42u), m.set32(a + 0x12C, 4);
    for (const bool acts : {true, false}) {
        for (int i = 0; i < 4; i++) s = ch.frame(m.peek(), types, 0, 0, kCam, acts);
        CHECK(s.on == !acts);
    }
    m.set32(a + 4, 0x4E504341u);
    // out of reach
    m.set32(a + 0x12C, 5), m.setf(a + 0x50, 4.0f);
    for (int i = 0; i < 4; i++) s = ch.frame(m.peek(), types, 0, 0, kCam, true);
    CHECK(!s.on);
    // Link carries something (the actor at table index 0, id 7): "Throw" above him
    const uint32_t pl = 0x02400000 - 0x100;
    m.set32(prompt::kPlayerLink, pl), m.set32(pl + 0x3C, 7), m.set32(pl + 0x40, 0), m.set32(a + 8, 7);
    s = ch.frame(m.peek(), types, 0, 0, kCam, true);
    CHECK(s.on && s.verb == prompt::Verb::Throw);
    // with an item out (state 1): nothing
    m.set32(prompt::kPlayerLink, 0);
    m.set32(prompt::kLinkState, 0x02300004), m.set32(0x02300104, 0x02300004);
    s = ch.frame(m.peek(), types, 0, 0, kCam, true);
    CHECK(!s.on);
}

static void test_map_object() {
    Mem m;
    camera(m), link(m);
    // the course: isle_main, grid (0, 0) -> map 1
    const uint32_t mm = 0x02220000, c = 0x02221000;
    m.set32(mapobj::kMapManager, mm), m.set32(mm, c);
    const char name[] = "isle_main";
    for (uint32_t i = 0; i < sizeof name; i++) m.set8(c + 0xC + i, uint32_t(name[i]));
    m.set8(c + 0x1C, 0), m.set8(c + 0x1D, 0), m.set8(c + 0x20, 1);
    // two objects on tile (3, 4) and one on (5, 6), as map 1 lists them; map 0 has another layout
    const uint32_t mgr = 0x02210000, arr = 0x02210100, o1 = 0x02211000, o2 = 0x02212000, o3 = 0x02213000;
    m.set32(mapobj::kObjManager, mgr), m.set32(mgr + 0xC, arr), m.set32(mgr + 0x10, 3);
    m.set32(arr, o1), m.set32(arr + 4, o2), m.set32(arr + 8, o3);
    for (uint32_t o : {o1, o2, o3}) m.set32(o, 0x02050000 + (o >> 12 & 0xF) * 0x10);  // (their classes)
    m.set8(o1 + 0x14, 3), m.set8(o1 + 0x15, 4), m.set8(o2 + 0x14, 3), m.set8(o2 + 0x15, 4);
    m.set8(o3 + 0x14, 5), m.set8(o3 + 0x15, 6);
    mapobj::Library lib;
    lib["isle_main"].push_back({0, {{2, 3, 4}, {2, 3, 4}, {2, 5, 6}}});
    lib["isle_main"].push_back({1, {{prompt::kNumberSign, 3, 4}, {3, 3, 4}, {10, 5, 6}}});
    mapobj::Typer types(&lib);
    types.frame(m.peek());
    CHECK(types.course() == "isle_main");
    CHECK(types.type(o1, m.peek()) == prompt::kNumberSign && types.type(o2, m.peek()) == 3);
    CHECK(types.type(o3, m.peek()) == 10);
    CHECK(types.type(0x02219000, m.peek()) == -1);
    // the number sign in front of Link: "Read"
    m.setf(o1 + 0x18, 0.2f), m.setf(o1 + 0x1C, 0), m.setf(o1 + 0x20, 1.2f);
    m.setf(o2 + 0x18, 0), m.setf(o2 + 0x1C, 0), m.setf(o2 + 0x20, -3);  // (behind)
    m.setf(o3 + 0x18, 9), m.setf(o3 + 0x1C, 0), m.setf(o3 + 0x20, 9);   // (far)
    prompt::Chooser ch;
    prompt::Shown s;
    for (int i = 0; i < 3; i++) s = ch.frame(m.peek(), types, 0, 0, kCam, true);
    CHECK(s.on && s.verb == prompt::Verb::Read && s.map_type == prompt::kNumberSign);
    // a chest near: "Open" (the chest is nearer and straight ahead)
    m.setf(o3 + 0x18, 0), m.setf(o3 + 0x1C, 0), m.setf(o3 + 0x20, 0.6f);
    for (int i = 0; i < 3; i++) s = ch.frame(m.peek(), types, 0, 0, kCam, true);
    CHECK(s.on && s.verb == prompt::Verb::Open && s.map_type == 10);
    // an object freed (another class there now): not known
    m.set32(o3, 0x02059999);
    CHECK(types.type(o3, m.peek()) == -1);
    // the verbs of the map file's types
    CHECK(prompt::map_verb(31, 0) == prompt::Verb::Read && prompt::map_verb(14, 0) == prompt::Verb::Lift);
    CHECK(prompt::map_verb(1, 0) == prompt::Verb::None);  // (grass is cut)
    CHECK(prompt::map_verb(6, 1) == prompt::Verb::Blow && prompt::map_verb(6, 0) == prompt::Verb::None);
    CHECK(prompt::map_verb(18, 0) == prompt::Verb::Blow && prompt::map_verb(18, 2) == prompt::Verb::None);
}

// What Link carries is the actor his record points at, looked up as ActorManager::GetActor does (index +0x40, id
// +0x3C, alive +0x118). A bomb that goes off in his hands leaves the record set: no "Throw" once the actor is gone.
static void test_carry() {
    Mem m;
    camera(m), link(m);
    const uint32_t am = 0x02200000, tab = 0x02200100, pot = 0x02201000, pl = 0x02400000 - 0x100;
    m.set32(prompt::kActorManager, am), m.set32(am, 2), m.set32(am + 0x10, tab), m.set32(tab + 4, pot);
    m.set32(pot + 4, 0x504F5420u), m.set32(pot + 8, 42), m.set8(pot + 0x118, 1);  // (alive; no hit cylinder)
    m.set32(prompt::kPlayerLink, pl), m.set32(pl + 0x3C, 42), m.set32(pl + 0x40, 1);
    const mapobj::Typer types;
    const auto throw_shown = [&] {
        prompt::Chooser ch;
        const prompt::Shown s = ch.frame(m.peek(), types, 0, 0, kCam, true);
        return s.on && s.verb == prompt::Verb::Throw;
    };
    CHECK(throw_shown());
    // A Force Gem by a free pedestal (its class says 21): "Place", above the pedestal. Set, or far off: "Throw".
    const uint32_t mgr = 0x02210000, arr = 0x02210100, ped = 0x02211000, cls = 0x02061000, fn = 0x02062000;
    const float px = float(int32_t(m.peek()(prompt::kPlayerPos))) / 4096, py = float(int32_t(m.peek()(prompt::kPlayerPos + 4))) / 4096,
                pz = float(int32_t(m.peek()(prompt::kPlayerPos + 8))) / 4096;
    m.set32(pot + 4, 0x464F5243u), m.set32(mapobj::kObjManager, mgr), m.set32(mgr + 0xC, arr), m.set32(mgr + 0x10, 1), m.set32(arr, ped);
    m.set32(ped, cls), m.set32(cls + 0x1C, fn), m.set32(fn, 0xE3A00015u), m.set32(fn + 4, 0xE12FFF1Eu), m.set32(ped + 0x64, 0xFFFFFFFFu);
    const auto pedestal = [&](float x) {
        m.set32(ped + 0x18, uint32_t(int32_t((px + x) * 4096))), m.set32(ped + 0x1C, uint32_t(int32_t(py * 4096))), m.set32(ped + 0x20, uint32_t(int32_t(pz * 4096)));
    };
    pedestal(1);
    prompt::Chooser places;
    const prompt::Shown shown = places.frame(m.peek(), types, 0, 0, kCam, true);
    float sx = 0, sy = 0;
    CHECK(prompt::project(m.peek(), kCam, px + 1, py + 1.1f, pz, sx, sy) && shown.on && shown.verb == prompt::Verb::Place);
    CHECK(std::fabs(shown.x - sx) < 0.1f && std::fabs(shown.y - sy) < 0.1f && std::string(prompt::verb_name(shown.verb)) == "Place");
    CHECK(!throw_shown());
    m.set32(ped + 8, 4);
    CHECK(throw_shown());
    m.set32(ped + 8, 0), pedestal(5);
    CHECK(throw_shown());
    m.set8(pot + 0x118, 0);  // the bomb went off in his hands: the record still names it
    CHECK(!throw_shown());
    m.set8(pot + 0x118, 1), m.set32(pot + 8, 43);  // that slot reused by another actor
    CHECK(!throw_shown());
    m.set32(pot + 8, 42), m.set32(tab + 4, 0);  // the slot empty
    CHECK(!throw_shown());
    m.set32(tab + 4, pot), m.set32(pl + 0x40, uint32_t(-1));  // no index
    CHECK(!throw_shown());
    m.set32(pl + 0x40, 1), m.set32(pl + 0x3C, 0xFFFFFFFFu);  // nothing held
    CHECK(!throw_shown());
    m.set32(pl + 0x3C, 42), m.set32(prompt::kActorManager, 0);  // no actor table to look in: the record decides
    CHECK(throw_shown());
}

// A desk book's prompt goes on the nearest desk's top (where the DS's tap reads it), not over the stool where its
// object stands; with no desk near, it stays where the book's object is.
static void test_desk_book() {
    const auto place = [](bool with_desk, float& x, float& y) {
        Mem m;
        camera(m), link(m);
        const uint32_t mm = 0x02220000, c = 0x02221000;
        m.set32(mapobj::kMapManager, mm), m.set32(mm, c);
        const char name[] = "isle_main";
        for (uint32_t i = 0; i < sizeof name; i++) m.set8(c + 0xC + i, uint32_t(name[i]));
        m.set8(c + 0x20, 1);
        const uint32_t mgr = 0x02210000, arr = 0x02210100, book = 0x02211000, desk = 0x02212000;
        m.set32(mapobj::kObjManager, mgr), m.set32(mgr + 0xC, arr), m.set32(mgr + 0x10, with_desk ? 2 : 1);
        m.set32(arr, book), m.set32(arr + 4, desk);
        m.set32(book, 0x02050010), m.set8(book + 0x14, 3), m.set8(book + 0x15, 4);
        m.set32(desk, 0x02050020), m.set8(desk + 0x14, 5), m.set8(desk + 0x15, 6);
        m.setf(book + 0x18, 0), m.setf(book + 0x1C, 0.4f), m.setf(book + 0x20, 1.0f);
        m.setf(desk + 0x18, 0.8f), m.setf(desk + 0x1C, 0.2f), m.setf(desk + 0x20, 1.4f);
        mapobj::Library lib;
        lib["isle_main"].push_back({1, {{115, 3, 4}, {uint8_t(prompt::kDesk), 5, 6}}});
        mapobj::Typer types(&lib);
        types.frame(m.peek());
        prompt::Chooser ch;
        prompt::Shown s;
        for (int i = 0; i < 3; i++) s = ch.frame(m.peek(), types, 0, 0, kCam, true);
        x = s.x, y = s.y;
        return s.on && s.verb == prompt::Verb::Read && s.map_type == 115;
    };
    Mem cam;
    camera(cam);
    float x = 0, y = 0, ex = 0, ey = 0;
    CHECK(place(true, x, y));
    CHECK(prompt::project(cam.peek(), kCam, 0.8f, 0.2f + 0.3f + 0.7f, 1.4f, ex, ey));  // (the desk's top)
    CHECK(std::fabs(x - ex) < 0.01f && std::fabs(y - ey) < 0.01f);
    CHECK(place(false, x, y));
    CHECK(prompt::project(cam.peek(), kCam, 0, 0.4f + 1.3f, 1.0f, ex, ey));  // (no desk: over the book's object)
    CHECK(std::fabs(x - ex) < 0.01f && std::fabs(y - ey) < 0.01f);
}

// The v0.9.7 prompt gaps: a grown bomb flower, the closed boss chest, a desk book, and no Grab for a block
// Link is standing on. One made-up object at a time, in front of Link at height `y`.
static void test_prompt_gaps() {
    const auto shown_map = [](int type, uint32_t state, float y, float z = 1.0f, float x = 0) {
        Mem m;
        camera(m), link(m);
        const uint32_t mm = 0x02220000, c = 0x02221000;
        m.set32(mapobj::kMapManager, mm), m.set32(mm, c);
        const char name[] = "isle_main";
        for (uint32_t i = 0; i < sizeof name; i++) m.set8(c + 0xC + i, uint32_t(name[i]));
        m.set8(c + 0x20, 1);
        const uint32_t mgr = 0x02210000, arr = 0x02210100, o = 0x02211000;
        m.set32(mapobj::kObjManager, mgr), m.set32(mgr + 0xC, arr), m.set32(mgr + 0x10, 1), m.set32(arr, o);
        m.set32(o, 0x02050010), m.set32(o + 8, state), m.set8(o + 0x14, 3), m.set8(o + 0x15, 4);
        m.setf(o + 0x18, x), m.setf(o + 0x1C, y), m.setf(o + 0x20, z);
        mapobj::Library lib;
        lib["isle_main"].push_back({1, {{uint8_t(type), 3, 4}}});
        mapobj::Typer types(&lib);
        types.frame(m.peek());
        prompt::Chooser ch;
        prompt::Shown s;
        for (int i = 0; i < 3; i++) s = ch.frame(m.peek(), types, 0, 0, kCam, true);
        return s;
    };
    // a bomb flower: Lift only with its bomb grown, never bare
    CHECK(shown_map(36, 2, 0).verb == prompt::Verb::Lift && shown_map(36, 2, 0).on);
    CHECK(!shown_map(36, 0, 0).on && !shown_map(36, 1, 0).on);
    // the big chest a boss leaves: Open only while closed, not opened or still on its way in
    CHECK(shown_map(91, 3, 0).verb == prompt::Verb::Open && shown_map(91, 3, 0).map_type == 91);
    CHECK(!shown_map(91, 8, 0).on && !shown_map(91, 0, 0).on);
    // a dungeon's big chest (the Temple of Courage's Bow): the same; two units wide, so its middle is further off
    CHECK(shown_map(90, 3, 0).verb == prompt::Verb::Open && shown_map(90, 3, 0).map_type == 90);
    CHECK(!shown_map(90, 8, 0).on && !shown_map(90, 0, 0).on);
    CHECK(shown_map(90, 3, 0, 2.8f).on && shown_map(91, 3, 0, 2.8f).on && shown_map(90, 3, 0, 3.9f).on && !shown_map(90, 3, 0, 4.1f).on);
    // a small one: from a step away too, ahead and on his level
    CHECK(shown_map(10, 3, 0, 1.9f).on && shown_map(10, 3, 0, 2.9f).on && !shown_map(10, 3, 0, 3.1f).on);
    CHECK(!shown_map(10, 3, 1.0f, 2.8f).on && !shown_map(10, 3, 0, 1.4f, 2.4f).on);
    // right at it: beside him counts too (its size keeps him a unit from its middle); behind him, or a step off, not
    CHECK(shown_map(10, 3, 0, 0, 1.0f).on && shown_map(10, 3, 0, 0, -1.2f).on);
    CHECK(!shown_map(10, 3, 0, -0.5f, 0.9f).on && !shown_map(10, 3, 0, -1.0f).on && !shown_map(10, 3, 0, 0, 1.6f).on);
    CHECK(!shown_map(10, 8, 0, 2.6f).on && !shown_map(10, 8, 0, 0, 1.0f).on);
    CHECK(!shown_map(31, 0, 0, 0, 1.0f).on && !shown_map(31, 0, 0, 2.9f).on);  // (a sign: as before)
    // a pull handle: Grab, tapped up on the wall where it is; not from another floor
    CHECK(shown_map(71, 0, 0).verb == prompt::Verb::Grab && shown_map(71, 0, 0).on);
    CHECK(!shown_map(71, 0, 1.0f).on && !shown_map(71, 0, -1.0f).on);
    // a book on a desk, above the floor: Read there, nothing well above or below Link
    CHECK(shown_map(115, 0, 1.0f).verb == prompt::Verb::Read && shown_map(115, 0, 1.0f).on);
    CHECK(!shown_map(115, 0, 1.5f).on && !shown_map(115, 0, -0.4f).on);
    // a sign beside Link still reads; one a ledge below or above him does not
    CHECK(shown_map(31, 0, 0.5f).on && shown_map(31, 0, 0).verb == prompt::Verb::Read);
    CHECK(!shown_map(31, 0, -1.2f).on && !shown_map(31, 0, 1.2f).on);
    CHECK(prompt::map_verb(36, 2) == prompt::Verb::Lift && prompt::map_verb(36, 0) == prompt::Verb::None);
    CHECK(prompt::map_verb(91, 3) == prompt::Verb::Open && prompt::map_verb(91, 8) == prompt::Verb::None);
    CHECK(prompt::map_verb(115, 0) == prompt::Verb::Read);
    // a treasure chest: Open while closed, nothing once opened (state 8: Molida's hideaway chest kept its "Open")
    CHECK(shown_map(10, 3, 0).verb == prompt::Verb::Open && shown_map(10, 3, 0).on);
    CHECK(!shown_map(10, 8, 0).on);
    CHECK(prompt::map_verb(10, 3) == prompt::Verb::Open && prompt::map_verb(10, 8) == prompt::Verb::None);

    // a block (a Grab actor): Grab from beside it, nothing with Link a unit up on top of it
    const auto shown_block = [](float y) {
        Mem m;
        camera(m), link(m);
        const uint32_t am = 0x02200000, tab = 0x02200100, a = 0x02201000;
        m.set32(prompt::kActorManager, am), m.set32(am, 1), m.set32(am + 0x10, tab), m.set32(tab, a);
        m.set32(a + 4, 0x424C4F4Bu);
        m.setf(a + 0x48, 0), m.setf(a + 0x4C, y), m.setf(a + 0x50, 1.0f);
        m.set32(a + 0x88, 1), m.set8(a + 0x118, 1), m.set8(a + 0x11A, 1), m.set32(a + 0x12C, 3);
        const mapobj::Typer types;
        prompt::Chooser ch;
        prompt::Shown s;
        for (int i = 0; i < 3; i++) s = ch.frame(m.peek(), types, 0, 0, kCam, true);
        return s;
    };
    CHECK(shown_block(0).on && shown_block(0).verb == prompt::Verb::Grab);
    CHECK(!shown_block(-1.0f).on);  // (Link on top of it)
    CHECK(!shown_block(1.0f).on);   // (or a block a floor above him)
}

// What A does (ph_prompt::choose): the sign in front, the nearer chest over it,
// a pot; facing away, nothing.
static void test_choose() {
    Mem m;
    camera(m), link(m);
    const uint32_t mm = 0x02220000, c = 0x02221000;
    m.set32(mapobj::kMapManager, mm), m.set32(mm, c);
    const char name[] = "isle_main";
    for (uint32_t i = 0; i < sizeof name; i++) m.set8(c + 0xC + i, uint32_t(name[i]));
    m.set8(c + 0x1C, 0), m.set8(c + 0x1D, 0), m.set8(c + 0x20, 1);
    const uint32_t mgr = 0x02210000, arr = 0x02210100, o1 = 0x02211000, o2 = 0x02212000, o3 = 0x02213000;
    m.set32(mapobj::kObjManager, mgr), m.set32(mgr + 0xC, arr), m.set32(mgr + 0x10, 3);
    m.set32(arr, o1), m.set32(arr + 4, o2), m.set32(arr + 8, o3);
    for (uint32_t o : {o1, o2, o3}) m.set32(o, 0x02050000 + (o >> 12 & 0xF) * 0x10);  // (their classes)
    m.set8(o1 + 0x14, 3), m.set8(o1 + 0x15, 4), m.set8(o2 + 0x14, 3), m.set8(o2 + 0x15, 4);
    m.set8(o3 + 0x14, 5), m.set8(o3 + 0x15, 6);
    mapobj::Library lib;
    lib["isle_main"].push_back({0, {{2, 3, 4}, {2, 3, 4}, {2, 5, 6}}});
    lib["isle_main"].push_back({1, {{prompt::kNumberSign, 3, 4}, {3, 3, 4}, {10, 5, 6}}});
    mapobj::Typer types(&lib);
    types.frame(m.peek());
    m.setf(o1 + 0x18, 0.2f), m.setf(o1 + 0x1C, 0), m.setf(o1 + 0x20, 1.2f);  // the number sign, in front
    m.setf(o2 + 0x18, 0), m.setf(o2 + 0x1C, 0), m.setf(o2 + 0x20, -3);       // a pot, behind
    m.setf(o3 + 0x18, 9), m.setf(o3 + 0x1C, 0), m.setf(o3 + 0x20, 9);        // a chest, far off
    prompt::ActTarget t = prompt::choose(m.peek(), types, 0, 0, 0, 0).target;
    CHECK(t.on && t.ref == o1 && t.verb == prompt::Verb::Read && t.map_type == prompt::kNumberSign);
    m.setf(o3 + 0x18, 0), m.setf(o3 + 0x20, 0.6f);  // (the chest, nearer and straight ahead: it wins)
    t = prompt::choose(m.peek(), types, 0, 0, 0, 0).target;
    CHECK(t.on && t.ref == o3 && t.verb == prompt::Verb::Open);
    m.setf(o3 + 0x18, 9), m.setf(o3 + 0x20, 9);
    CHECK(!prompt::choose(m.peek(), types, 0, 0, 0, 3.14159f).target.on);  // (facing away)
    m.setf(o1 + 0x18, 9), m.setf(o1 + 0x20, 9), m.setf(o2 + 0x20, 1.0f);  // (the pot, in front)
    t = prompt::choose(m.peek(), types, 0, 0, 0, 0).target;
    CHECK(t.on && t.ref == o2 && t.verb == prompt::Verb::Lift);
    // Among actors too (`who`, of this category and hit size, `a` degrees to the other side of the pot's), the prompt with
    // it: the label is there when A has a target, and nothing when it has an enemy.
    const uint32_t ams = 0x02200000, tabs = 0x02200100, who = 0x02214000, set_down = 0x02215000;
    m.set32(prompt::kActorManager, ams), m.set32(ams, 1), m.set32(ams + 0x10, tabs), m.set32(tabs, who), m.set32(tabs + 4, set_down);
    const auto at = [&](uint32_t where, float d, float a, float y = 0) {
        m.setf(where, d * std::sin(a * 0.0174533f)), m.setf(where + 4, y), m.setf(where + 8, d * std::cos(a * 0.0174533f));
    };
    const auto actor = [&](uint32_t a, uint32_t category, float size) {
        m.set32(a + 4, 0x4E504320u), m.set32(a + 0x12C, category), m.setf(a + 0x88, size), m.set8(a + 0x118, 1), m.set8(a + 0x11A, 1);
    };
    const auto goes_to = [&](bool acts = true) {
        const prompt::Choice ch_ = prompt::choose(m.peek(), types, 0, 0, 0, 0);
        prompt::Chooser ch;
        prompt::Shown sh;
        for (int i = 0; i < 3; i++) sh = ch.frame(m.peek(), types, 0, 0, kCam, acts);
        CHECK(!acts || (sh.on == ch_.target.on && sh.verb == ch_.target.verb));
        CHECK(!ch_.target.on || ch_.enemy == 0);
        const uint32_t shown = prompt::held_target();
        ch.reset();
        return !acts ? (sh.on ? shown : 0u) : ch_.target.on ? ch_.target.ref : ch_.enemy;
    };
    actor(who, 5, 0.4f), at(o2 + 0x18, 1.0f, 0);
    at(who + 0x48, 2.0f, 0);
    CHECK(goes_to() == o2);
    at(who + 0x48, 0.8f, 0);
    CHECK(goes_to() == who);
    at(who + 0x48, 0.8f, 0, 3.0f);
    CHECK(goes_to() == o2);
    at(o2 + 0x18, 1.9f, 50), at(who + 0x48, 1.5f, -65);  // (a person well aside, whom the prompt names)
    CHECK(goes_to() == who);
    m.set32(who + 0x12C, 0), at(who + 0x48, 0.8f, 0);  // (a rupee, a switch: no one to talk to or strike)
    CHECK(goes_to() == o2);

    // An enemy he faces keeps A from the pot at his side: Spirit Tracks's four measured places, and the rule's ends (there
    // too). `pot`: a map object, or one set down (an actor).
    for (const uint32_t pot : {o2, set_down}) {
        m.set32(ams, pot == o2 ? 1 : 2), at(o2 + 0x18, 9, 0), actor(set_down, 4, 0.3f);
        const auto fought = [&](float ed, float ea, float pd, float pa, float ey = 0, float size = 0.4f) {
            actor(who, 2, size), at(who + 0x48, ed, -ea, ey), at(pot == o2 ? o2 + 0x18 : set_down + 0x48, pd, pa);
            const uint32_t to = goes_to();
            CHECK(to == who || to == pot);
            return to == who;
        };
        CHECK(fought(1.7f, 0, 1.5f, 67) && fought(2.3f, 13, 0.9f, 57) && fought(2.3f, 5, 1.2f, 67));
        CHECK(goes_to(false) == pot);  // (a touch still lifts it: the label, without Button actions)
        CHECK(fought(1.4f, 0, 0.85f, 82) && fought(1.0f, 0, 1.7f, 0));
        CHECK(!fought(2.3f, 0, 1.0f, 15) && fought(2.3f, 0, 0.9f, 23.5f) && !fought(2.3f, 0, 0.9f, 21.5f));
        CHECK(fought(3.85f, 0, 1.0f, 60) && !fought(3.95f, 0, 1.0f, 60) && fought(3.95f, 0, 1.0f, 60, 0, 0.6f));
        CHECK(!fought(2.3f, 5, 1.2f, 67, 0, -0.1f));  // (nothing there to strike)
        CHECK(!fought(2.3f, 5, 1.2f, 67, 2.5f) && !fought(1.0f, 65, 1.9f, 75));  // (another floor; not faced)
        for (const float a : {41.0f, 44.0f, 59.0f, 67.0f}) {
            CHECK(fought(2.3f, 0, 1.2f, a));
            m.set8(who + 0x118, 0);
            CHECK(goes_to() == pot);  // (it is gone)
            m.set8(who + 0x118, 1), m.set8(who + 0x11A, 0);
            CHECK(goes_to() == pot);  // (or not shown)
        }
        m.set8(who + 0x11A, 1);
    }
    // (each target against the enemy by itself: the pot at his side does not cost him the one in front)
    actor(who, 2, 0.4f), at(who + 0x48, 3.0f, 0), at(o2 + 0x18, 1.25f, 10), at(set_down + 0x48, 0.65f, 60);
    CHECK(goes_to() == o2);
    // The target the prompt holds, for both, between two as good as each other.
    m.set32(ams, 2), m.set32(tabs, 0), at(o2 + 0x18, 1.2f, 10), at(set_down + 0x48, 1.1f, 10);
    CHECK(goes_to() == set_down);
    CHECK(prompt::choose(m.peek(), types, 0, 0, 0, 0, o2).target.ref == o2);
    m.set32(prompt::kActorManager, 0), at(o2 + 0x18, 1.0f, 0);
    // Nothing on another floor.
    m.setf(o2 + 0x1C, 2.5f);
    CHECK(!prompt::choose(m.peek(), types, 0, 0, 0, 0).target.on);
    m.setf(o2 + 0x1C, 0);
    // Something over his head, the pot still in front: nothing, so A throws straight ahead (PR #135's rule).
    const uint32_t am = 0x02200000, tab = 0x02200100, held = 0x02201000, pl = 0x02400000 - 0x100;
    m.set32(prompt::kActorManager, am), m.set32(am, 2), m.set32(am + 0x10, tab), m.set32(tab + 4, held);
    m.set32(held + 8, 42), m.set8(held + 0x118, 1);
    m.set32(prompt::kPlayerLink, pl), m.set32(pl + 0x3C, 42), m.set32(pl + 0x40, 1);
    CHECK(!prompt::choose(m.peek(), types, 0, 0, 0, 0).target.on);
    m.set8(held + 0x118, 0);  // (it is gone: the pot in front again)
    CHECK(prompt::choose(m.peek(), types, 0, 0, 0, 0).target.ref == o2);
    m.set32(0x0230010C, 0x0230000C), m.set32(prompt::kLinkState, 0x0230000C);  // (following: still)
    CHECK(prompt::choose(m.peek(), types, 0, 0, 0, 0).target.ref == o2);
    // An item out (another of Link's states): nothing, as the prompt.
    m.set32(prompt::kLinkState, 0x02300004), m.set32(0x02300104, 0x02300004);
    CHECK(!prompt::choose(m.peek(), types, 0, 0, 0, 0).target.on);
}

int main() {
    test_lz10();
    test_choose();
    test_map_files();
    test_project();
    test_actor();
    test_map_object();
    test_prompt_gaps();
    test_carry();
    test_desk_book();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    else std::printf("prompt: all tests passed\n");
    return failures ? 1 : 0;
}
