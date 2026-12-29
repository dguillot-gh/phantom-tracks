#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#else
#  include <netdb.h>
#  include <sys/socket.h>
#  include <sys/types.h>
#endif

namespace ntr::ap {

struct ResolvedEndpoint {
    sockaddr_storage addr{};
    socklen_t addr_len = 0;
    int family = AF_UNSPEC;
    int socktype = SOCK_STREAM;
    int protocol = IPPROTO_TCP;
};

struct DnsLookupResult {
    int gai_error = 0;
    bool cancelled = false;
    std::vector<ResolvedEndpoint> endpoints;
};

// Injectable resolver signature so unit tests can simulate slow DNS lookups
// without touching the network. Returns 0 on success or a getaddrinfo error code.
using DnsResolverFn = std::function<int(const std::string& host,
                                        const std::string& port,
                                        std::vector<ResolvedEndpoint>& out)>;

// Shared state owned exclusively via std::shared_ptr by both the caller and
// the detached lookup thread. The detached thread NEVER touches any transport
// object (`this`), so close() can return immediately while getaddrinfo() finishes
// in the background and frees `DnsLookupState` when it exits.
struct DnsLookupState {
    std::mutex mtx;
    std::condition_variable cv;
    bool done = false;
    bool cancelled = false;
    int gai_error = 0;
    std::vector<ResolvedEndpoint> endpoints;
    std::string host;
    std::string port;

    void cancel() {
        {
            std::lock_guard<std::mutex> lk(mtx);
            cancelled = true;
        }
        cv.notify_all();
    }
};

// Default resolver wrapping OS ::getaddrinfo().
int default_system_dns_resolve(const std::string& host,
                               const std::string& port,
                               std::vector<ResolvedEndpoint>& out);

// Starts an asynchronous DNS lookup on a detached thread that owns its own
// DnsLookupState. Returns the shared handle so the worker can wait on it and
// close() can cancel the wait immediately.
std::shared_ptr<DnsLookupState> start_async_dns_lookup(
    std::string host,
    std::string port,
    DnsResolverFn resolver = nullptr);

// Blocks the calling worker thread until either:
//  - the lookup finishes,
//  - state->cancel() is called, or
//  - stop_requested becomes true.
// Never waits for getaddrinfo() after cancellation.
DnsLookupResult wait_for_dns_lookup(
    const std::shared_ptr<DnsLookupState>& state,
    const std::atomic<bool>& stop_requested);

}  // namespace ntr::ap
