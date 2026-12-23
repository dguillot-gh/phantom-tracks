// The network for retro_achievements.hpp, with what each system has: WinHTTP on Windows, the `curl` program on Linux and
// macOS (as the updater does), Android's own HttpURLConnection (RetroNet.java). HTTPS only, and nothing sent is ever
// logged or put on a command line: it holds the player's password or token. Used from one thread, the worker.
#include "retro_achievements.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#elif defined(__ANDROID__)
#include <SDL3/SDL_system.h>
#include <jni.h>
#else
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace ntr {
namespace {

constexpr size_t kMaxBody = 16u << 20;
using Cancel = std::function<bool()>;

#if defined(_WIN32) || defined(__ANDROID__)
// Runs `stop` once if `cancel` turns true while this lives (these systems' requests wait inside the system).
class Watch {
public:
    Watch(const Cancel& cancel, std::function<void()> stop)
        : thread_([this, &cancel, stop = std::move(stop)] {
              while (!done_) {
                  if (cancel()) return stop();
                  std::this_thread::sleep_for(std::chrono::milliseconds(50));
              }
          }) {}
    ~Watch() {
        done_ = true;
        thread_.join();
    }

private:
    std::atomic<bool> done_{false};
    std::thread thread_;
};
#endif

#if defined(_WIN32)

std::wstring wide(const std::string& s) {
    std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
    return w;
}

struct Handle {
    std::atomic<HINTERNET> h{nullptr};
    explicit Handle(HINTERNET handle) : h(handle) {}
    ~Handle() { close(); }
    void close() {
        if (HINTERNET was = h.exchange(nullptr)) WinHttpCloseHandle(was);
    }
    operator HINTERNET() const { return h.load(); }
};

RetroResponse request(const RetroRequest& q, const Cancel& cancel) {
    RetroResponse r;
    const std::wstring url = wide(q.url);
    URL_COMPONENTS u{};
    u.dwStructSize = sizeof u;
    u.dwHostNameLength = u.dwUrlPathLength = u.dwExtraInfoLength = DWORD(-1);  // (pointers into `url`)
    if (!WinHttpCrackUrl(url.c_str(), DWORD(url.size()), 0, &u)) return r;
    const std::wstring host(u.lpszHostName, u.dwHostNameLength), path(u.lpszUrlPath, u.dwUrlPathLength + u.dwExtraInfoLength);
    Handle session(WinHttpOpen(wide(q.user_agent).c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                               WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) return r;
    WinHttpSetTimeouts(session, 10000, 10000, 15000, 20000);
    Handle connect(WinHttpConnect(session, host.c_str(), u.nPort, 0));
    if (!connect) return r;
    Handle call(WinHttpOpenRequest(connect, q.post.empty() ? L"GET" : L"POST", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                   WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
    if (!call) return r;
    const Watch watch(cancel, [&call] { call.close(); });  // (closing it ends the call that waits on it)
    const std::wstring type = q.post.empty() || q.content_type.empty() ? L"" : L"Content-Type: " + wide(q.content_type);
    bool ok = WinHttpSendRequest(call, type.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : type.c_str(), DWORD(type.size()),
                                 q.post.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(q.post.data()),
                                 DWORD(q.post.size()), DWORD(q.post.size()), 0) &&
              WinHttpReceiveResponse(call, nullptr);
    DWORD status = 0, size = sizeof status;
    ok = ok && WinHttpQueryHeaders(call, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                                   &status, &size, WINHTTP_NO_HEADER_INDEX);
    while (ok) {
        char part[16384];
        DWORD got = 0;
        ok = WinHttpReadData(call, part, sizeof part, &got) && r.body.size() + got <= kMaxBody;
        if (ok && !got) {
            r.status = long(status);
            return r;
        }
        if (ok) r.body.append(part, got);
    }
    std::fprintf(stderr, "retroachievements: no answer (error %lu)\n", GetLastError());
    r.body.clear();
    return r;
}

#elif defined(__ANDROID__)

// RetroNet.java, found through the activity: this thread's own class loader knows only the system's.
struct Java {
    JNIEnv* env;
    jclass net = nullptr;
    jmethodID request = nullptr, stop = nullptr;

    Java() : env(static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv())) {
        jobject activity = env ? static_cast<jobject>(SDL_GetAndroidActivity()) : nullptr;
        if (!activity) return;
        jclass of = env->GetObjectClass(activity), loader_class = env->FindClass("java/lang/ClassLoader");
        jobject loader = env->CallObjectMethod(activity, env->GetMethodID(of, "getClassLoader", "()Ljava/lang/ClassLoader;"));
        jstring name = env->NewStringUTF("com.ntrrecomp.engine.RetroNet");
        jobject found = failed() ? nullptr
                                 : env->CallObjectMethod(loader, env->GetMethodID(loader_class, "loadClass",
                                                                                  "(Ljava/lang/String;)Ljava/lang/Class;"), name);
        if (!failed() && found) {
            net = static_cast<jclass>(env->NewGlobalRef(found));
            request = env->GetStaticMethodID(net, "request", "([B[B[B[B)[B");
            stop = env->GetStaticMethodID(net, "stop", "()V");
            if (failed()) request = nullptr;
        }
        for (jobject o : {found, static_cast<jobject>(name), loader, static_cast<jobject>(loader_class), static_cast<jobject>(of), activity})
            if (o) env->DeleteLocalRef(o);
    }
    bool failed() const {
        if (!env->ExceptionCheck()) return false;
        env->ExceptionClear();
        return true;
    }
    // (as bytes: a Java string from C++ takes only Java's own kind of UTF-8)
    jbyteArray bytes(const std::string& s) const {
        jbyteArray a = env->NewByteArray(jsize(s.size()));
        if (a) env->SetByteArrayRegion(a, 0, jsize(s.size()), reinterpret_cast<const jbyte*>(s.data()));
        return a;
    }
};

RetroResponse request(const RetroRequest& q, const Cancel& cancel) {
    RetroResponse r;
    static const Java java;  // (the worker's: SDL keeps a thread's JNIEnv for its whole life)
    JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env || !java.request) return r;
    jbyteArray sent[4] = {java.bytes(q.url), java.bytes(q.user_agent), java.bytes(q.content_type), java.bytes(q.post)};
    jbyteArray got = nullptr;
    {
        const Watch watch(cancel, [] {
            if (JNIEnv* mine = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv())) mine->CallStaticVoidMethod(java.net, java.stop);
        });
        got = static_cast<jbyteArray>(env->CallStaticObjectMethod(java.net, java.request, sent[0], sent[1], sent[2], sent[3]));
    }
    if (env->ExceptionCheck()) env->ExceptionClear(), got = nullptr;
    // (the status in two bytes, then the body; null: it never got there)
    if (const jsize n = got ? env->GetArrayLength(got) : 0; n >= 2 && size_t(n) <= kMaxBody + 2) {
        jbyte head[2];
        env->GetByteArrayRegion(got, 0, 2, head);
        r.status = long(uint8_t(head[0])) << 8 | long(uint8_t(head[1]));
        r.body.resize(size_t(n - 2));
        env->GetByteArrayRegion(got, 2, n - 2, reinterpret_cast<jbyte*>(r.body.data()));
    }
    for (jbyteArray a : sent)
        if (a) env->DeleteLocalRef(a);
    if (got) env->DeleteLocalRef(got);
    return r;
}

#else

// curl's own program (no shell). What is sent goes through its standard input, never its arguments, which every other
// program on the computer can read.
RetroResponse request(const RetroRequest& q, const Cancel& cancel) {
    RetroResponse r;
    std::vector<std::string> args = {"curl", "-q", "-s", "--proto", "=https", "--connect-timeout", "10", "--max-time", "30",
                                     "-A", q.user_agent, "-w", "\n%{http_code}"};
    if (!q.post.empty()) {
        args.insert(args.end(), {"--data-binary", "@-"});
        if (!q.content_type.empty()) args.insert(args.end(), {"-H", "Content-Type: " + q.content_type});
    }
    args.insert(args.end(), {"--url", q.url});
    std::vector<char*> argv;
    for (std::string& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);

    int in[2], out[2];  // (sockets: writing to one whose reader has gone is an error, not a signal)
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, in) != 0) return r;
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, out) != 0) return close(in[0]), close(in[1]), r;
    for (int fd : {in[0], in[1], out[0], out[1]}) fcntl(fd, F_SETFD, FD_CLOEXEC);
    const pid_t pid = fork();
    if (pid == 0) {
        const int null = open("/dev/null", O_WRONLY);
        if (dup2(in[1], STDIN_FILENO) < 0 || dup2(out[1], STDOUT_FILENO) < 0) _exit(127);
        if (null >= 0) dup2(null, STDERR_FILENO);
        execvp("curl", argv.data());
        _exit(127);
    }
    close(in[1]), close(out[1]);
    if (pid < 0) return close(in[0]), close(out[0]), r;
#ifdef MSG_NOSIGNAL
    constexpr int kQuiet = MSG_NOSIGNAL;
#else
    constexpr int kQuiet = 0;
    const int on = 1;
    setsockopt(in[0], SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
    for (size_t at = 0; at < q.post.size();) {
        const ssize_t n = send(in[0], q.post.data() + at, q.post.size() - at, kQuiet);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        at += size_t(n);
    }
    close(in[0]);
    bool ended = false;
    while (!cancel() && r.body.size() <= kMaxBody) {
        pollfd p{out[0], POLLIN, 0};
        const int ready = poll(&p, 1, 50);
        if (ready < 0 && errno != EINTR) break;
        if (ready <= 0) continue;
        char part[16384];
        const ssize_t n = read(out[0], part, sizeof part);
        if (n < 0 && errno == EINTR) continue;
        ended = n == 0;
        if (n <= 0) break;
        r.body.append(part, size_t(n));
    }
    close(out[0]);
    if (!ended) kill(pid, SIGKILL);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    const int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    const size_t line = r.body.rfind('\n');  // (-w: the HTTP status, on a line of its own at the end)
    if (ended && code == 0 && line != std::string::npos) {
        r.status = std::strtol(r.body.c_str() + line + 1, nullptr, 10);
        r.body.resize(line);
        return r;
    }
    if (ended) std::fprintf(stderr, code == 127 ? "retroachievements: the curl program is missing\n"
                                                : "retroachievements: no answer (curl %d)\n", code);
    r.body.clear();
    return r;
}

#endif

}  // namespace

RetroHttp retro_http() {
    return [](const RetroRequest& q, const Cancel& cancel) {
        if (q.url.rfind("https://", 0) != 0 || cancel()) return RetroResponse{};  // (the token never goes in the clear)
        return request(q, cancel);
    };
}

}  // namespace ntr
