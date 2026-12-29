#include "ap_async_dns.hpp"

#include <cstring>
#include <thread>
#include <utility>

namespace ntr::ap {

int default_system_dns_resolve(const std::string& host,
                               const std::string& port,
                               std::vector<ResolvedEndpoint>& out) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    addrinfo* res = nullptr;
    const int rc = ::getaddrinfo(host.c_str(), port.c_str(), &hints, &res);
    if (rc != 0) {
        return rc;
    }

    for (addrinfo* cur = res; cur != nullptr; cur = cur->ai_next) {
        if (cur->ai_addr == nullptr ||
            cur->ai_addrlen > sizeof(sockaddr_storage)) {
            continue;
        }
        ResolvedEndpoint ep{};
        std::memcpy(&ep.addr, cur->ai_addr, static_cast<size_t>(cur->ai_addrlen));
        ep.addr_len = static_cast<socklen_t>(cur->ai_addrlen);
        ep.family = cur->ai_family;
        ep.socktype = cur->ai_socktype;
        ep.protocol = cur->ai_protocol;
        out.push_back(ep);
    }

    ::freeaddrinfo(res);
    return 0;
}

std::shared_ptr<DnsLookupState> start_async_dns_lookup(
    std::string host,
    std::string port,
    DnsResolverFn resolver) {
    auto state = std::make_shared<DnsLookupState>();
    state->host = std::move(host);
    state->port = std::move(port);

    DnsResolverFn fn = resolver ? std::move(resolver)
                                : DnsResolverFn(default_system_dns_resolve);

    // Detached thread owns `state` and `fn` by value. It has zero references to
    // the transport or game objects, so leaving the game returns immediately.
    std::thread([state, fn = std::move(fn)]() {
        std::vector<ResolvedEndpoint> resolved;
        const int err = fn(state->host, state->port, resolved);
        {
            std::lock_guard<std::mutex> lk(state->mtx);
            state->gai_error = err;
            if (!state->cancelled && err == 0) {
                state->endpoints = std::move(resolved);
            }
            state->done = true;
        }
        state->cv.notify_all();
    }).detach();

    return state;
}

DnsLookupResult wait_for_dns_lookup(
    const std::shared_ptr<DnsLookupState>& state,
    const std::atomic<bool>& stop_requested) {
    DnsLookupResult result{};
    if (!state) {
        result.cancelled = true;
        return result;
    }

    std::unique_lock<std::mutex> lk(state->mtx);
    state->cv.wait(lk, [&]() {
        return state->done || state->cancelled ||
               stop_requested.load(std::memory_order_acquire);
    });

    if (state->cancelled || stop_requested.load(std::memory_order_acquire)) {
        result.cancelled = true;
        return result;
    }

    result.gai_error = state->gai_error;
    result.endpoints = state->endpoints;
    return result;
}

}  // namespace ntr::ap
