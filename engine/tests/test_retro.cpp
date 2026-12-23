// RetroAchievements around rcheevos (frontend/src/retro_achievements.cpp), against a server made up here: signing in, the
// DS's memory, earning, starting and earning with no connection, and what is kept between starts.
#include "retro_achievements.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <thread>

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace {

int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x)))

// The DS's memory, as Runtime::peek32 gives it.
struct Ds {
    std::map<uint32_t, uint32_t> words;
    uint32_t peek32(uint32_t a) const {
        const auto it = words.find(a & ~3u);
        return it == words.end() ? 0 : it->second;
    }
    void byte(uint32_t a, uint8_t v) {
        uint32_t& w = words[a & ~3u];
        w = (w & ~(0xFFu << (a & 3) * 8)) | uint32_t(v) << (a & 3) * 8;
    }
};

struct Server {
    std::mutex mutex;
    bool up = true, knows_rom = true;
    std::atomic<bool> held{false};   // answers nothing until it is let go...
    std::atomic<bool> gave_up{false};  // ...or 5 s have gone by: whoever waited could not let it go
    std::map<std::string, std::vector<uint32_t>> unlocked;  // by player
    std::vector<ntr::RetroRequest> seen;

    static std::string field(const std::string& post, const std::string& k) {
        const std::string all = "&" + post, key = "&" + k + "=";
        const size_t at = all.find(key);
        if (at == std::string::npos) return {};
        const size_t from = at + key.size();
        return all.substr(from, all.find('&', from) - from);
    }
    int count(const std::string& r) {
        std::lock_guard<std::mutex> lock(mutex);
        int n = 0;
        for (const auto& q : seen) n += field(q.post, "r") == r;
        return n;
    }
    ntr::RetroRequest last(const std::string& r) {
        std::lock_guard<std::mutex> lock(mutex);
        for (auto i = seen.rbegin(); i != seen.rend(); ++i)
            if (field(i->post, "r") == r) return *i;
        return {};
    }
    ntr::RetroResponse answer(const ntr::RetroRequest& q) {
        for (int i = 0; held; i++) {
            if (i == 5000) gave_up = true, held = false;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        std::lock_guard<std::mutex> lock(mutex);
        if (!up) return {};
        seen.push_back(q);
        const std::string r = field(q.post, "r"), u = field(q.post, "u");
        if (r == "login2") {
            if (field(q.post, "p") != "s3cretpass" && field(q.post, "t") != "TOKEN" + u)
                return {401, R"({"Success":false,"Error":"Invalid user/password combination.","Status":401,"Code":"invalid_credentials"})"};
            return {200, R"({"Success":true,"User":")" + u + R"(","Token":"TOKEN)" + u + R"(","Score":0,"SoftcoreScore":0,"Messages":0})"};
        }
        if (r == "achievementsets") {
            if (!knows_rom) return {404, R"({"Success":false,"Error":"Unknown game","Status":404,"Code":"not_found"})"};
            return {200, R"({"Success":true,"GameId":14323,"Title":"A Game","ConsoleId":18,"ImageIconUrl":"http://x/1.png",)"
                         R"("RichPresenceGameId":14323,"RichPresencePatch":"","Sets":[{"AchievementSetId":1,"GameId":14323,"Title":null,)"
                         R"("Type":"core","ImageIconUrl":"http://x/1.png","Achievements":[)"
                         R"({"ID":5501,"Title":"Main RAM","Description":"D1","Flags":3,"Points":5,"MemAddr":"0xH3FFFFF=3","Author":"a","BadgeName":"1","Created":1,"Modified":1},)"
                         R"({"ID":5502,"Title":"Data TCM","Description":"D2","Flags":3,"Points":10,"MemAddr":"0xX1003FFC=305419896","Author":"a","BadgeName":"2","Created":1,"Modified":1},)"
                         R"({"ID":5503,"Title":"Counted","Description":"D3","Flags":3,"Points":1,"MemAddr":"M:0xH000010>=12","Author":"a","BadgeName":"3","Created":1,"Modified":1})"
                         R"(],"Leaderboards":[]}]})"};
        }
        if (r == "startsession") {
            std::string list;
            for (const uint32_t id : unlocked[u]) list += (list.empty() ? "" : ",") + (R"({"ID":)" + std::to_string(id)) + R"(,"When":1700000000})";
            return {200, R"({"Success":true,"HardcoreUnlocks":[],"Unlocks":[)" + list + R"(],"ServerNow":1700000100})"};
        }
        if (r == "awardachievement") {
            const uint32_t id = uint32_t(std::stoul(field(q.post, "a")));
            unlocked[u].push_back(id);
            return {200, R"({"Success":true,"Score":0,"SoftcoreScore":5,"AchievementID":)" + std::to_string(id) + R"(,"AchievementsRemaining":2})"};
        }
        return {200, R"({"Success":true})"};
    }
};

// (its own at each run: both games' tests may run at once)
const fs::path kDir = fs::temp_directory_path() /
                      ("ntr-test-retro-" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count()));
int64_t g_now = 1700000000;

struct Player {
    Server& server;
    Ds ds;
    ntr::RetroAchievements ra;
    std::vector<std::string> said;
    explicit Player(Server& s) : server(s) {
        ntr::RetroOptions o;
        o.dir = kDir;
        o.rom_hash = "0123456789abcdef0123456789abcdef";
        o.version = "1.2.3";
        o.http = [&s](const ntr::RetroRequest& q, const std::function<bool()>& cancel) { return cancel() ? ntr::RetroResponse{} : s.answer(q); };
        o.write = [](const fs::path& p, const std::vector<uint8_t>& b) {
            fs::create_directories(p.parent_path());
            std::ofstream(p, std::ios::binary | std::ios::trunc).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
            return true;
        };
        o.say = [this](const std::string& t) { said.push_back(t); };
        o.now = [] { return g_now; };
        o.retry_ms = 50;
        ra.start(std::move(o));
    }
    void frame(bool counts = true) {
        ra.tick(ds, counts);
    }
    template <class F>
    bool until(F done, bool counts = true) {
        for (int i = 0; i < 3000; i++) {
            frame(counts);
            if (done()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    }
    bool reaches(int state) {
        return until([&] { return ra.status().state == state; });
    }
    void settle(int ms = 60) {
        for (const auto end = Clock::now() + std::chrono::milliseconds(ms); Clock::now() < end;)
            frame(), std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const ntr::AchievementView get(const char* id) {
        for (const auto& v : ra.snapshot().items)
            if (v.id == id) return v;
        return {};
    }
};

std::string all_files() {
    std::string t;
    if (fs::exists(kDir))
        for (const auto& f : fs::directory_iterator(kDir)) {
            std::ifstream in(f.path(), std::ios::binary);
            t += f.path().filename().string() + "\n" + std::string{std::istreambuf_iterator<char>(in), {}};
        }
    return t;
}

void fresh() {
    std::error_code ec;
    fs::remove_all(kDir, ec);
}

void test_map() {
    CHECK(ntr::retro_ds_address(0) == 0x02000000u);
    CHECK(ntr::retro_ds_address(0x3FFFFF) == 0x023FFFFFu);
    CHECK(ntr::retro_ds_address(0x400000) == 0);
    CHECK(ntr::retro_ds_address(0xFFFFFF) == 0);
    CHECK(ntr::retro_ds_address(0x1000000) == 0x027E0000u);
    CHECK(ntr::retro_ds_address(0x1003FFF) == 0x027E3FFFu);
    CHECK(ntr::retro_ds_address(0x1004000) == 0);
}

void test_hash() {
    std::vector<uint8_t> rom(0x10000);
    const auto put = [&](size_t at, uint32_t v) { for (int i = 0; i < 4; i++) rom[at + size_t(i)] = uint8_t(v >> (i * 8)); };
    put(0x20, 0x4000), put(0x2C, 0x100), put(0x30, 0x5000), put(0x3C, 0x100), put(0x68, 0x6000);
    const std::string a = ntr::retro_rom_hash(rom);
    rom[0x9000] ^= 1;  // (data: not in the hash)
    CHECK(a.size() == 32 && ntr::retro_rom_hash(rom) == a);
    rom[0x4000] ^= 1;  // (the ARM9's program: a patched ROM is another one)
    CHECK(ntr::retro_rom_hash(rom) != a);
    CHECK(ntr::retro_rom_hash({}).empty());
}

void test_earn() {
    fresh();
    Server s;
    Player p(s);
    CHECK(p.reaches(ntr::RetroView::SignedOut) && !p.ra.active() && s.count("login2") == 0);
    s.held = true;  // (the site says nothing yet: the game runs on)
    p.ra.sign_in("Alek", "s3cretpass");
    for (int i = 0; i < 100; i++) p.frame();
    CHECK(p.ra.status().state == ntr::RetroView::SigningIn);
    s.held = false;
    CHECK(p.reaches(ntr::RetroView::Ready) && p.ra.active());
    CHECK(p.ra.status().user == "Alek");
    CHECK(p.ra.snapshot().total_count == 3 && p.ra.snapshot().total_points == 16 && p.ra.snapshot().unlocked_count == 0);
    CHECK(s.last("login2").user_agent.rfind("PhantomTracks/1.2.3 rcheevos/", 0) == 0);
    CHECK(Server::field(s.last("startsession").post, "h") == "0");  // (softcore)
    p.ds.byte(0x02000010, 7);
    CHECK(p.until([&] { return p.get("5503").progress_cur == 7; }) && p.get("5503").progress_max == 12);

    p.settle();
    p.ds.byte(0x023FFFFF, 3);  // on the dev save: nothing
    for (int i = 0; i < 20; i++) p.frame(false);
    p.ds.byte(0x023FFFFF, 0);
    p.settle(120);
    CHECK(s.count("awardachievement") == 0);
    ntr::RetroToast t;
    CHECK(!p.ra.toast(1000, t));

    s.held = true;
    p.ds.byte(0x023FFFFF, 3);  // the last byte of main RAM
    CHECK(p.until([&] { return all_files().find("5501 1700") != std::string::npos; }));
    CHECK(s.count("awardachievement") == 0);  // (on the card before the server has it)
    s.held = false;
    CHECK(p.until([&] { return s.count("awardachievement") == 1; }));
    CHECK(Server::field(s.last("awardachievement").post, "a") == "5501" && Server::field(s.last("awardachievement").post, "h") == "0");
    CHECK(p.until([&] { return p.ra.toast(1000, t); }) && t.title == "Main RAM" && t.points == 5);
    CHECK(p.ra.toast(5999, t) && t.shown > 0.9f && !p.ra.toast(6001, t));
    p.ds.words[0x027E3FFC] = 305419896;  // the last word of the data TCM
    CHECK(p.until([&] { return s.count("awardachievement") == 2; }));
    CHECK(p.until([&] { return p.get("5502").unlocked && p.ra.snapshot().unlocked_points == 15; }));
    CHECK(p.until([&] { return p.ra.status().waiting == 0; }));
    CHECK(!s.gave_up);  // (no frame waited for the network)
    p.ra.stop();
    const std::string kept = all_files();
    CHECK(kept.find("TOKENAlek") != std::string::npos && kept.find("s3cretpass") == std::string::npos);
}

// (after test_earn: Alek is signed in, with 5501 and 5502)
void test_offline() {
    Server s;
    s.unlocked["Alek"] = {5501, 5502};
    { Player p(s); CHECK(p.reaches(ntr::RetroView::Ready) && p.ra.snapshot().unlocked_count == 2); }
    s.up = false;
    {
        Player p(s);
        CHECK(p.reaches(ntr::RetroView::Ready) && p.ra.snapshot().unlocked_count == 2);  // from what was kept
        p.settle();
        p.ds.byte(0x02000010, 12);
        CHECK(p.until([&] { return p.ra.status().waiting == 1; }));
        ntr::RetroToast t;
        CHECK(p.ra.toast(1000, t) && t.title == "Counted");
    }
    g_now += 5000;
    {
        Player p(s);  // still no connection: it is known to be earned, and not shown again
        CHECK(p.reaches(ntr::RetroView::Ready) && p.ra.snapshot().unlocked_count == 3 && p.ra.status().waiting == 1);
        p.settle();
        p.ds.byte(0x02000010, 12);
        p.settle();
        ntr::RetroToast t;
        CHECK(!p.ra.toast(1000, t) && p.ra.status().waiting == 1);
    }
    g_now += 1000;
    s.up = true;
    {
        Player p(s);
        CHECK(p.reaches(ntr::RetroView::Ready) && p.ra.status().waiting == 0);
        CHECK(s.count("awardachievement") == 1 && s.unlocked["Alek"].size() == 3);
        CHECK(Server::field(s.last("awardachievement").post, "o") == "6000");  // when it was earned, not when it was sent
        CHECK(p.ra.snapshot().unlocked_count == 3);
    }
    std::ifstream f(kDir / "earned.txt");
    CHECK((std::string{std::istreambuf_iterator<char>(f), {}}.empty()));  // (the site's list has it)
}

void test_accounts() {
    Server s;
    s.up = false;
    {
        Player p(s);
        CHECK(p.reaches(ntr::RetroView::Ready));
        p.settle();
        p.ds.byte(0x023FFFFF, 3);
        p.settle();
    }
    std::ofstream(kDir / "earned.txt", std::ios::app) << "5501 1700000000 0 0123456789abcdef0123456789abcdef Alek .\n55";  // (cut short)
    s.up = true;
    Player p(s);
    p.ra.sign_out();
    CHECK(p.reaches(ntr::RetroView::SignedOut) && !p.ra.active() && p.ra.snapshot().total_count == 0);
    CHECK(p.until([&] { return !fs::exists(kDir / "account.txt"); }));
    const int before = s.count("awardachievement");
    p.ra.sign_in("Other", "s3cretpass");  // another account does not get Alek's
    CHECK(p.reaches(ntr::RetroView::Ready) && p.ra.status().user == "Other" && p.ra.status().waiting == 0);
    p.settle();
    CHECK(s.unlocked["Other"].empty() && s.count("awardachievement") == before);
    p.ra.sign_in("Other", "wrong");
    CHECK(p.reaches(ntr::RetroView::Refused) && !p.ra.status().signed_in());
    CHECK(p.until([&] { return !fs::exists(kDir / "account.txt"); }));
    s.up = false;
    p.ra.sign_in("Other", "wrong");  // no connection: a kept answer never stands in for the password
    p.settle(20);
    CHECK(p.reaches(ntr::RetroView::SignedOut) && !p.said.empty() && p.said.back().rfind("Could not reach", 0) == 0);
}

void test_no_set_and_retry() {
    fresh();
    Server s;
    s.knows_rom = false;
    {
        Player p(s);
        p.ra.sign_in("Alek", "s3cretpass");
        CHECK(p.reaches(ntr::RetroView::UnknownRom) && p.ra.status().signed_in() && !p.ra.active());
    }
    s.knows_rom = true, s.up = false;
    fs::remove(kDir / "login-Alek.json");
    Player p(s);
    CHECK(p.reaches(ntr::RetroView::Offline));
    s.up = true;
    CHECK(p.reaches(ntr::RetroView::Ready));  // by itself
}

// Another account while the first is still being asked about: the late answer is not taken for it, and does not end it.
void test_switch_account() {
    fresh();
    Server s;
    {
        Player p(s);
        p.ra.sign_in("Alek", "s3cretpass");
        CHECK(p.reaches(ntr::RetroView::Ready));
    }
    s.held = true;
    Player p(s);
    p.frame();
    p.ra.sign_out();
    p.frame();
    CHECK(p.ra.status().state == ntr::RetroView::SignedOut);
    p.ra.sign_in("Other", "s3cretpass");
    p.frame();
    CHECK(p.ra.status().state == ntr::RetroView::SigningIn);
    s.held = false;
    CHECK(p.reaches(ntr::RetroView::Ready) && p.ra.status().user == "Other" && !s.gave_up);
}

// Closing just as one is earned, with no connection: it is kept.
void test_close() {
    fresh();
    Server s;
    Player p(s);
    p.ra.sign_in("Alek", "s3cretpass");
    CHECK(p.reaches(ntr::RetroView::Ready));
    p.settle();
    { std::lock_guard<std::mutex> lock(s.mutex); s.up = false; }
    p.ds.byte(0x023FFFFF, 3);
    p.frame(), p.frame();
    p.ra.stop();
    CHECK(all_files().find("5501 1700") != std::string::npos);
}

}  // namespace

int main() {
    test_map();
    test_hash();
    test_earn();
    test_offline();
    test_accounts();
    test_no_set_and_retry();
    test_switch_account();
    test_close();
    fresh();
    if (failures) std::printf("%d failed\n", failures);
    else std::printf("retro: ok\n");
    std::fflush(stdout);
    return failures != 0;
}
