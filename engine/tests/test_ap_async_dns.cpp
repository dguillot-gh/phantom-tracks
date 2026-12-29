// Unit test for Item 3:
// Verifies that a slow DNS lookup (simulated 500 ms block) does NOT freeze
// close() on the caller's thread, and that the detached lookup thread owns
// everything it touches and exits cleanly after the transport is destroyed.

#ifdef NDEBUG
#undef NDEBUG
#endif

#include "ap_ws_transport_safe.hpp"

#include <atomic>
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>

using namespace ntr::ap;

int main() {
    auto dns_finished = std::make_shared<std::atomic<bool>>(false);

    {
        ApWsTransport transport;
        ApWsConfig cfg;
        cfg.host = "slow.example.invalid";
        cfg.port = "38281";
        cfg.use_tls = true;
        cfg.dns_resolver = [dns_finished](const std::string&,
                                          const std::string&,
                                          std::vector<ResolvedEndpoint>&) -> int {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            dns_finished->store(true, std::memory_order_release);
            return -1;
        };

        assert(transport.connect(cfg, {}));
        std::this_thread::sleep_for(std::chrono::milliseconds(20));

        const auto t0 = std::chrono::steady_clock::now();
        transport.close();
        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count();

        // close() MUST return almost immediately (< 100 ms), NOT wait 500 ms.
        assert(elapsed_ms < 100);
        assert(!dns_finished->load(std::memory_order_acquire));
    }
    // `transport` is now destroyed while the detached DNS thread is still sleeping.
    // Wait for the detached thread to finish so ASan/LSan/TSan verify zero UAF/leaks.
    while (!dns_finished->load(std::memory_order_acquire)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    std::cout << "PASS: test_ap_async_dns\n";
    return 0;
}
