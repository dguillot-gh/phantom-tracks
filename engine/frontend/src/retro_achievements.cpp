// RetroAchievements (retro_achievements.hpp).
//
// The offline half (the answers kept, the unlocks kept until the site has them) comes from Alek's Minish Cap port.
#include "retro_achievements.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <fstream>
#include <iterator>
#include <mutex>
#include <sstream>
#include <thread>

#include "rc_api_runtime.h"
#include "rc_client.h"
#include "rc_consoles.h"
#include "rc_error.h"
#include "rc_hash.h"

namespace fs = std::filesystem;

namespace ntr {
namespace {

constexpr uint64_t kToastMs = 5000;
constexpr int kFlushSeconds = 120;  // unlocks waiting are tried again this often
constexpr uint32_t kSiteNotices = 101000000;  // ids from here up are the site's messages, not the game's achievements

uint64_t ticks_ms() {
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count());
}

// A field of a request ("r=login2&u=..."), as it was sent; "" without it.
std::string field(const RetroRequest& q, const std::string& name) {
    std::string all = q.post;
    if (const size_t at = q.url.find('?'); at != std::string::npos) all += "&" + q.url.substr(at + 1);
    std::istringstream in(all);
    for (std::string part; std::getline(in, part, '&');)
        if (part.size() > name.size() && part[name.size()] == '=' && part.compare(0, name.size(), name) == 0)
            return part.substr(name.size() + 1);
    return {};
}

std::string file_safe(std::string s) {
    for (char& c : s)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') c = '_';
    return s;
}

std::string read_text(const fs::path& p) {
    std::error_code ec;
    // (".bak": the write was cut short between moving the old file aside and putting the new one there)
    std::ifstream f(fs::exists(p, ec) ? p : fs::path(p.string() + ".bak"), std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

bool good(long status) { return status >= 200 && status < 300; }
// The site did not get it, or could not deal with it now: the same request may work later.
bool try_later(long status) { return status < 0 || status == 429 || status >= 500; }

// What an unlock needs to be sent later. The request itself can't be kept: how long ago it was earned is part of its
// signature. Kept too once the site has it, until the site's own list of this player's unlocks is read again, so the
// copy of that list used with no network is never behind.
struct Earned {
    uint32_t id = 0;
    int64_t when = 0;
    bool sent = false;
    std::string hash, user;
};

}  // namespace

std::string retro_rom_hash(const std::vector<uint8_t>& rom) {
    char hash[33] = "";
    rc_hash_iterator_t it;
    rc_hash_initialize_iterator(&it, nullptr, rom.data(), rom.size());
    const bool ok = rc_hash_generate(hash, RC_CONSOLE_NINTENDO_DS, &it) != 0;
    rc_hash_destroy_iterator(&it);
    return ok ? hash : "";
}

struct RetroAchievements::Impl {
    RetroOptions o;
    std::string user_agent;

    // ---- the worker: the network and the files, one job after another ----
    std::thread worker;
    std::mutex job_mutex;
    std::condition_variable job_cv;
    std::deque<std::function<void()>> jobs;
    std::atomic<bool> closing{false};
    std::string flush_user, flush_token;  // (the worker's)

    void job(std::function<void()> f) {
        if (!worker.joinable()) return f();  // (closing: the worker has ended)
        {
            std::lock_guard<std::mutex> lock(job_mutex);
            jobs.push_back(std::move(f));
        }
        job_cv.notify_one();
    }
    void work() {
        std::unique_lock<std::mutex> lock(job_mutex);
        for (;;) {
            const bool any = job_cv.wait_for(lock, std::chrono::seconds(kFlushSeconds),
                                             [this] { return !jobs.empty() || closing.load(); });
            if (!any) {
                lock.unlock();
                flush();
                lock.lock();
                continue;
            }
            if (jobs.empty()) return;  // (closing, and every job done: what could not be sent is on the card)
            std::function<void()> f = std::move(jobs.front());
            jobs.pop_front();
            lock.unlock();
            f();
            lock.lock();
        }
    }

    RetroResponse http(const RetroRequest& q) {
        if (closing || !o.http) return {};
        const bool login = field(q, "r") == "login2";
        return o.http(q, [this, login] { return closing.load() || (login && drop_login.load()); });
    }
    bool write(const fs::path& p, const std::string& text) {
        return o.write && o.write(p, std::vector<uint8_t>(text.begin(), text.end()));
    }
    int64_t now() const { return o.now ? o.now() : int64_t(std::time(nullptr)); }

    // ---- the answers kept (the worker's) ----
    // Which answers can stand in for the site, and the file each is in. Signing in with a password always needs the site.
    fs::path answer_file(const RetroRequest& q) const {
        const std::string r = field(q, "r");
        if (r == "login2" && !field(q, "t").empty()) return o.dir / ("login-" + file_safe(field(q, "u")) + ".json");
        if (r == "achievementsets") return o.dir / ("set-" + file_safe(field(q, "m")) + ".json");
        if (r == "startsession") return o.dir / ("unlocks-" + file_safe(field(q, "u")) + "-" + file_safe(field(q, "m")) + ".json");
        return {};
    }

    RetroResponse exchange(const RetroRequest& q) {
        const std::string r = field(q, "r");
        if (r == "awardachievement") {
            const uint32_t id = uint32_t(std::strtoul(field(q, "a").c_str(), nullptr, 10));
            // (never a hardcore one: those must not be sent late. The client is softcore, so there are none)
            const bool keep = id && id < kSiteNotices && field(q, "h") != "1";
            // Kept before it is sent: with no connection the answer can take half a minute, and the player may close the
            // game from the HOME menu meanwhile.
            if (keep) record(id, field(q, "m"), field(q, "u"), false);
            RetroResponse a = http(q);
            if (keep && good(a.status)) record(id, field(q, "m"), field(q, "u"), true);
            return a;
        }
        RetroResponse a = http(q);
        const fs::path file = answer_file(q);
        if (file.empty()) return a;
        if (good(a.status) && a.body.find("\"Success\":true") != std::string::npos) {
            write(file, a.body);
            if (r == "startsession") site_list_read(field(q, "u"), field(q, "m"));
        } else if (try_later(a.status)) {
            if (std::string kept = read_text(file); !kept.empty()) a.status = 200, a.body = std::move(kept);
        }
        return a;
    }

    // ---- the achievements earned (earned.txt: "id when sent hash user" a line) ----
    mutable std::mutex earned_mutex;
    std::vector<Earned> earned;

    fs::path earned_file() const { return o.dir / "earned.txt"; }
    void load_earned() {
        std::istringstream in(read_text(earned_file()));
        for (std::string line; std::getline(in, line);) {
            std::istringstream f(line);
            Earned e;
            std::string end;
            // (the "." at the end: a line cut short is left out)
            if (f >> e.id >> e.when >> e.sent >> e.hash >> e.user >> end && end == "." && e.id) earned.push_back(e);
        }
    }
    // Changes the list, and writes it if `change` says it did. (Only the worker writes; the card is slow, so not with the
    // mutex held: the game's thread reads the list.)
    void change_earned(const std::function<bool(std::vector<Earned>&)>& change) {
        std::ostringstream f;
        std::unique_lock<std::mutex> lock(earned_mutex);
        if (!change(earned)) return;
        for (const Earned& e : earned)
            f << e.id << ' ' << e.when << ' ' << e.sent << ' ' << e.hash << ' ' << e.user << " .\n";
        lock.unlock();
        if (!write(earned_file(), f.str())) std::fprintf(stderr, "retroachievements: cannot write earned.txt\n");
    }
    void record(uint32_t id, const std::string& hash, const std::string& user, bool sent) {
        if (hash.empty() || user.empty()) return;
        change_earned([&](std::vector<Earned>& all) {
            for (Earned& e : all)
                if (e.id == id && e.user == user) {  // (tried again: when it was earned stays)
                    const bool news = sent && !e.sent;
                    e.sent |= sent;
                    return news;
                }
            all.push_back({id, now(), sent, hash, user});
            return true;
        });
    }
    void site_list_read(const std::string& user, const std::string& hash) {
        change_earned([&](std::vector<Earned>& all) {
            return std::erase_if(all, [&](const Earned& e) { return e.sent && e.user == user && e.hash == hash; }) != 0;
        });
    }
    int waiting(const std::string& user) const {
        std::lock_guard<std::mutex> lock(earned_mutex);
        return int(std::count_if(earned.begin(), earned.end(), [&](const Earned& e) { return !e.sent && e.user == user; }));
    }
    // When this player earned `id` here (0: not in the file).
    int64_t earned_at(uint32_t id, const std::string& user) const {
        std::lock_guard<std::mutex> lock(earned_mutex);
        for (const Earned& e : earned)
            if (e.id == id && e.user == user) return e.when;
        return 0;
    }

    // Sends what is waiting, for the player signed in only.
    void flush() {
        if (flush_user.empty() || flush_token.empty()) return;
        std::vector<Earned> todo;
        {
            std::lock_guard<std::mutex> lock(earned_mutex);
            for (const Earned& e : earned)
                if (!e.sent && e.user == flush_user) todo.push_back(e);
        }
        for (const Earned& e : todo) {
            rc_api_award_achievement_request_t p{};
            p.username = flush_user.c_str();
            p.api_token = flush_token.c_str();
            p.achievement_id = e.id;
            p.game_hash = e.hash.c_str();
            p.seconds_since_unlock = uint32_t(std::max<int64_t>(0, now() - e.when));
            rc_api_request_t r{};
            RetroResponse a;
            if (rc_api_init_award_achievement_request(&r, &p) == RC_OK) a = http(request(r));
            rc_api_destroy_request(&r);
            if (good(a.status)) {
                record(e.id, e.hash, e.user, true);
            } else if (a.status == 404 || a.status == 422) {  // (no such achievement any more: it can never be sent)
                change_earned([&](std::vector<Earned>& all) {
                    return std::erase_if(all, [&](const Earned& x) { return x.id == e.id && x.user == e.user; }) != 0;
                });
            } else {
                return;  // (still no connection: the rest later)
            }
        }
    }

    RetroRequest request(const rc_api_request_t& r) const {
        return {r.url ? r.url : "", r.post_data ? r.post_data : "", r.content_type ? r.content_type : "", user_agent};
    }

    // ---- rc_client (the game's thread) ----
    rc_client_t* client = nullptr;
    // A sign-in is being answered. Signing out, or in as someone else, waits for that (rc_client takes a late answer for
    // the new one, or ends it), and `drop_login` cuts it short.
    bool login_out = false;
    std::atomic<bool> drop_login{false};
    Peek peek = nullptr;
    const void* rt = nullptr;
    bool has_token = false;
    uint64_t retry_at = 0;  // (ticks_ms; 0: nothing to try again)
    std::string token_user, token;
    std::vector<uint32_t> before;  // earned and kept here when the set was loaded

    struct Answer {
        rc_client_server_callback_t callback;
        void* data;
        RetroResponse response;
    };
    std::mutex answer_mutex;
    std::vector<Answer> answers;

    static void give(const Answer& a) {
        rc_api_server_response_t r{};
        r.body = a.response.body.c_str();
        r.body_length = a.response.body.size();
        r.http_status_code = a.response.status < 0 ? RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR : int(a.response.status);
        a.callback(&r, a.data);
    }
    void take_answers() {
        std::vector<Answer> now;
        {
            std::lock_guard<std::mutex> lock(answer_mutex);
            now.swap(answers);
        }
        for (const Answer& a : now) give(a);
    }

    static Impl& of(rc_client_t* c) { return *static_cast<Impl*>(rc_client_get_userdata(c)); }

    static void RC_CCONV server_call(const rc_api_request_t* r, rc_client_server_callback_t callback, void* data, rc_client_t* c) {
        Impl& m = of(c);
        if (!m.worker.joinable()) return give({callback, data, m.exchange(m.request(*r))});  // (closing: it fails, and is kept)
        m.job([&m, q = m.request(*r), callback, data] {
            Answer a{callback, data, m.exchange(q)};
            std::lock_guard<std::mutex> lock(m.answer_mutex);
            m.answers.push_back(std::move(a));
        });
    }

    static uint32_t RC_CCONV read_memory(uint32_t address, uint8_t* to, uint32_t n, rc_client_t* c) {
        const Impl& m = of(c);
        if (!m.peek || !n || !retro_ds_address(address) || !retro_ds_address(address + n - 1)) return 0;
        for (uint32_t i = 0; i < n;) {
            const uint32_t a = retro_ds_address(address + i), v = m.peek(m.rt, a & ~3u);
            for (uint32_t b = a & 3u; b < 4 && i < n; b++, i++) to[i] = uint8_t(v >> (b * 8));
        }
        return n;
    }

    // ---- what the other threads see ----
    mutable std::mutex mutex;
    RetroView view;
    AchievementsSnapshot shown;
    std::deque<RetroToast> toasts;
    uint64_t toast_since = 0;
    bool ask_in = false, ask_out = false, ask_restart = false;
    std::string ask_user, ask_password;
    mutable std::atomic<bool> looked{false};  // the list was looked at: its progress is worth reading again
    bool changed = false;                     // (the game's thread) the list is to be made again
    uint64_t made_at = 0;

    void state(int s) {
        std::lock_guard<std::mutex> lock(mutex);
        view.state = s;
        view.user = token_user;
    }
    void say(const std::string& t) {
        if (o.say && !closing) o.say(t);
    }
    void add_toast(RetroToast t) {
        std::lock_guard<std::mutex> lock(mutex);
        toasts.push_back(std::move(t));
    }

    static void RC_CCONV on_event(const rc_client_event_t* e, rc_client_t* c) {
        Impl& m = of(c);
        switch (e->type) {
            case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED: {
                const rc_client_achievement_t& a = *e->achievement;
                m.changed = true;
                // (earned in another session with no connection: the site's list did not have it, the player saw it then)
                if (std::find(m.before.begin(), m.before.end(), a.id) != m.before.end()) break;
                m.add_toast({a.title ? a.title : "", a.description ? a.description : "", int(a.points)});
                break;
            }
            case RC_CLIENT_EVENT_GAME_COMPLETED:
                m.add_toast({"Every achievement earned", "RetroAchievements", 0});
                break;
            case RC_CLIENT_EVENT_DISCONNECTED: m.say("RetroAchievements: no connection. What you earn is kept"); break;
            case RC_CLIENT_EVENT_RECONNECTED: m.say("RetroAchievements: connected again"); break;
            case RC_CLIENT_EVENT_SERVER_ERROR:
                std::fprintf(stderr, "retroachievements: the site answered %s: %s\n", e->server_error->api,
                             e->server_error->error_message ? e->server_error->error_message : "?");
                break;
            default: break;
        }
    }

    void failed_for_now() {
        state(RetroView::Offline);
        retry_at = ticks_ms() + uint64_t(o.retry_ms);
    }

    void login(const std::string* password) {
        state(RetroView::SigningIn);
        retry_at = 0;
        login_out = true;
        if (password) rc_client_begin_login_with_password(client, token_user.c_str(), password->c_str(), &on_login, nullptr);
        else rc_client_begin_login_with_token(client, token_user.c_str(), token.c_str(), &on_login, nullptr);
    }
    static void RC_CCONV on_login(int result, const char*, rc_client_t* c, void*) {
        Impl& m = of(c);
        m.login_out = false;
        if (m.closing || m.drop_login || result == RC_ABORTED) return;
        if (result != RC_OK) {
            std::fprintf(stderr, "retroachievements: not signed in: %s\n", rc_error_str(result));
            const bool refused = result == RC_INVALID_CREDENTIALS || result == RC_EXPIRED_TOKEN || result == RC_ACCESS_DENIED;
            if (refused) {
                m.forget();
                m.state(RetroView::Refused);
                return m.say("RetroAchievements refused the sign-in");
            }
            if (m.has_token) return m.failed_for_now();  // (tried again by itself)
            m.state(RetroView::SignedOut);  // (a password is not kept, so it can't be)
            return m.say("Could not reach RetroAchievements: try again later");
        }
        const rc_client_user_t* u = rc_client_get_user_info(c);
        const bool first = !m.has_token;
        m.token_user = u->username, m.token = u->token, m.has_token = true;
        m.job([&m, user = m.token_user, token = m.token] {
            m.write(m.o.dir / "account.txt", user + "\n" + token + "\n");
            m.flush_user = user, m.flush_token = token;
            m.flush();  // (before the site's list is asked for, so that has them)
        });
        if (first) m.say("RetroAchievements: signed in as " + std::string(u->display_name ? u->display_name : u->username));
        m.load();
    }

    void load() {
        state(RetroView::SigningIn);
        retry_at = 0;
        if (o.rom_hash.empty()) return state(RetroView::UnknownRom);
        rc_client_begin_load_game(client, o.rom_hash.c_str(), &on_load, nullptr);
    }
    static void RC_CCONV on_load(int result, const char*, rc_client_t* c, void*) {
        Impl& m = of(c);
        if (m.closing || result == RC_ABORTED) return;
        if (result == RC_OK) {
            m.before.clear();
            {
                std::lock_guard<std::mutex> lock(m.earned_mutex);
                for (const Earned& e : m.earned)
                    if (e.user == m.token_user) m.before.push_back(e.id);
            }
            m.make_list();
            m.state(RetroView::Ready);
            const AchievementsSnapshot s = m.copy_list();
            m.say("RetroAchievements: " + std::to_string(s.unlocked_count) + " of " + std::to_string(s.total_count) + " earned");
        } else if (result == RC_NO_GAME_LOADED || result == RC_NOT_FOUND) {
            m.state(RetroView::UnknownRom);
            m.say("RetroAchievements has no set for this ROM");
        } else {
            std::fprintf(stderr, "retroachievements: the set did not load: %s\n", rc_error_str(result));
            m.failed_for_now();
        }
    }

    // The account's own files go; what is waiting to be sent stays, under the player's name.
    void forget() {
        const std::string user = token_user;
        has_token = false, token.clear(), retry_at = 0;
        job([this, user] {
            flush_user.clear(), flush_token.clear();
            std::error_code ec;
            for (const fs::path& p : {o.dir / "account.txt", o.dir / ("login-" + file_safe(user) + ".json")})
                fs::remove(p, ec), fs::remove(p.string() + ".bak", ec);
        });
    }
    void log_out() {
        rc_client_logout(client);  // (the game's set goes with it)
        std::lock_guard<std::mutex> lock(mutex);
        shown = {};
        toasts.clear();
    }

    AchievementsSnapshot copy_list() const {
        std::lock_guard<std::mutex> lock(mutex);
        return shown;
    }
    void make_list() {
        made_at = ticks_ms();
        changed = false;
        AchievementsSnapshot s;
        rc_client_achievement_list_t* list = rc_client_create_achievement_list(
            client, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
        if (!list) return;
        for (uint32_t b = 0; b < list->num_buckets; b++)
            for (uint32_t i = 0; i < list->buckets[b].num_achievements; i++) {
                const rc_client_achievement_t& a = *list->buckets[b].achievements[i];
                if (a.id >= kSiteNotices) continue;
                AchievementView v;
                v.id = std::to_string(a.id);
                v.title = a.title ? a.title : "";
                v.description = a.description ? a.description : "";
                v.points = int(a.points);
                v.unlocked = a.unlocked != 0;
                if (v.unlocked) v.unlocked_at = int64_t(a.unlock_time);
                else if (const int64_t at = earned_at(a.id, token_user)) v.unlocked = true, v.unlocked_at = at;
                int cur = 0, max = 0;
                if (!v.unlocked && std::sscanf(a.measured_progress, "%d/%d", &cur, &max) == 2) v.progress_cur = cur, v.progress_max = max;
                else if (!v.unlocked && a.measured_progress[0]) v.progress_cur = int(a.measured_percent), v.progress_max = 100;
                s.total_count++, s.total_points += v.points;
                if (v.unlocked) s.unlocked_count++, s.unlocked_points += v.points;
                s.items.push_back(std::move(v));
            }
        rc_client_destroy_achievement_list(list);
        // (the site's order, whatever is earned: the list does not move under the player)
        std::sort(s.items.begin(), s.items.end(), [](const AchievementView& a, const AchievementView& b) {
            return std::strtoul(a.id.c_str(), nullptr, 10) < std::strtoul(b.id.c_str(), nullptr, 10);
        });
        for (size_t i = 0; i < s.items.size(); i++) s.items[i].number = int(i) + 1;
        std::lock_guard<std::mutex> lock(mutex);
        shown = std::move(s);
    }

    void asked() {
        bool in, out, again;
        std::string user, password;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (login_out && (ask_in || ask_out)) {  // (when the answer under way is in)
                drop_login = true;
                view.state = ask_in ? RetroView::SigningIn : RetroView::SignedOut;
                return;
            }
            drop_login = false;
            in = ask_in, out = ask_out, again = ask_restart;
            ask_in = ask_out = ask_restart = false;
            user.swap(ask_user), password.swap(ask_password);
        }
        if (out || in) {
            log_out();
            forget();
            token_user = user;
            state(RetroView::SignedOut);
        }
        if (in) login(&password);
        std::fill(password.begin(), password.end(), '\0');
        if (again) rc_client_reset(client);
    }
};

RetroAchievements::RetroAchievements() = default;
RetroAchievements::~RetroAchievements() { stop(); }

void RetroAchievements::start(RetroOptions options) {
    if (impl_ || !options.http) return;  // (no network here)
    impl_ = std::make_unique<Impl>();
    Impl& m = *impl_;
    m.o = std::move(options);
    m.client = rc_client_create(&Impl::read_memory, &Impl::server_call);
    if (!m.client) return impl_.reset();
    rc_client_set_userdata(m.client, &m);
    rc_client_set_event_handler(m.client, &Impl::on_event);
    rc_client_set_hardcore_enabled(m.client, 0);
    char clause[64] = "";
    rc_client_get_user_agent_clause(m.client, clause, sizeof clause);
    m.user_agent = "PhantomTracks/" + (m.o.version.empty() ? "0" : m.o.version) + " " + clause;
    m.load_earned();
    std::istringstream account(read_text(m.o.dir / "account.txt"));
    std::getline(account, m.token_user), std::getline(account, m.token);
    m.has_token = !m.token_user.empty() && !m.token.empty();
    m.worker = std::thread([&m] { m.work(); });
    if (m.has_token) m.login(nullptr);
    else m.state(RetroView::SignedOut);
}

void RetroAchievements::stop() {
    if (!impl_) return;
    Impl& m = *impl_;
    {
        std::lock_guard<std::mutex> lock(m.job_mutex);
        m.closing = true;
    }
    m.job_cv.notify_one();
    m.worker.join();
    m.take_answers();  // (each request's memory goes with its answer)
    rc_client_destroy(m.client);
    impl_.reset();
}

void RetroAchievements::sign_in(const std::string& user, const std::string& password) {
    if (!impl_ || user.empty() || password.empty()) return;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->ask_in = true, impl_->ask_out = false;
    impl_->ask_user = user, impl_->ask_password = password;
}

void RetroAchievements::sign_out() {
    if (!impl_) return;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->ask_out = true, impl_->ask_in = false;
}

void RetroAchievements::restarted() {
    if (!impl_) return;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->ask_restart = true;
}

void RetroAchievements::frame(Peek peek, const void* rt, bool counts) {
    if (!impl_) return;
    Impl& m = *impl_;
    m.peek = peek, m.rt = rt;
    m.asked();
    m.take_answers();
    if (m.retry_at && ticks_ms() >= m.retry_at) {
        if (rc_client_get_user_info(m.client)) m.load();
        else m.login(nullptr);
    }
    if (counts) rc_client_do_frame(m.client);
    else rc_client_idle(m.client);
    if (rc_client_is_game_loaded(m.client) && (m.changed || (m.looked && ticks_ms() - m.made_at > 1000))) {
        m.looked = false;
        m.make_list();
    }
    m.peek = nullptr, m.rt = nullptr;
}

RetroView RetroAchievements::status() const {
    if (!impl_) return {};
    RetroView v;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        v = impl_->view;
    }
    if (!v.user.empty()) v.waiting = impl_->waiting(v.user);
    return v;
}

bool RetroAchievements::active() const {
    if (!impl_) return false;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->view.state == RetroView::Ready;
}

AchievementsSnapshot RetroAchievements::snapshot() const {
    if (!impl_) return {};
    impl_->looked = true;
    return impl_->copy_list();
}

bool RetroAchievements::toast(uint64_t now_ms, RetroToast& out) {
    if (!impl_) return false;
    Impl& m = *impl_;
    std::lock_guard<std::mutex> lock(m.mutex);
    if (m.toasts.empty()) return false;
    if (!m.toast_since) m.toast_since = std::max<uint64_t>(now_ms, 1);
    if (now_ms - m.toast_since >= kToastMs) {
        m.toasts.pop_front();
        m.toast_since = 0;
        if (m.toasts.empty()) return false;
        m.toast_since = std::max<uint64_t>(now_ms, 1);
    }
    out = m.toasts.front();
    out.shown = float(now_ms - m.toast_since) / float(kToastMs);
    return true;
}

}  // namespace ntr
