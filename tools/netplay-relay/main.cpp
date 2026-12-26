#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

#include "relay_server.hpp"

namespace {
volatile std::sig_atomic_t g_running = 1;

void on_signal(int) { g_running = 0; }

uint64_t now_ms() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}
}  // namespace

int main(int argc, char** argv) {
    uint16_t port = 24800;
    std::string bind_ip = "0.0.0.0";

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if ((arg == "--port" || arg == "-p") && i + 1 < argc) {
            port = static_cast<uint16_t>(std::atoi(argv[++i]));
        } else if (arg == "--bind" && i + 1 < argc) {
            bind_ip = argv[++i];
        } else if (arg == "--help" || arg == "-h") {
            std::printf("Usage: netplay-relay [--bind <ip>] [--port <port>]\n");
            return 0;
        }
    }

    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);

    ntr::netplay::RelayServer server;
    std::string err;
    if (!server.start(bind_ip, port, err)) {
        std::fprintf(stderr, "Failed to start relay server: %s\n", err.c_str());
        return 1;
    }

    std::printf("Phantom Tracks Netplay Relay listening on %s:%u\n", bind_ip.c_str(), server.port());
    uint64_t last_prune = now_ms();
    while (g_running) {
        const uint64_t t = now_ms();
        server.poll(t);
        if (t - last_prune >= 30000) {
            server.prune_expired(t);
            last_prune = t;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    server.stop();
    return 0;
}
