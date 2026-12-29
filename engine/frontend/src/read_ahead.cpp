#include "read_ahead.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#ifndef __APPLE__
#include <link.h>
#endif
#endif

namespace ntr {
namespace {

struct Range {
    const uint8_t* at;
    size_t size;
};

// The parts of the module holding `inside` that are only read or run (never its variables).
std::vector<Range> read_only_parts(const void* inside) {
    std::vector<Range> parts;
#ifdef _WIN32
    MEMORY_BASIC_INFORMATION m{};
    if (!VirtualQuery(inside, &m, sizeof m)) return parts;
    void* const module = m.AllocationBase;
    const uint8_t* p = static_cast<const uint8_t*>(module);
    while (VirtualQuery(p, &m, sizeof m) && m.AllocationBase == module) {
        const DWORD kind = m.Protect & 0xFF;
        if (m.State == MEM_COMMIT && !(m.Protect & PAGE_GUARD) && (kind == PAGE_READONLY || kind == PAGE_EXECUTE_READ))
            parts.push_back({static_cast<const uint8_t*>(m.BaseAddress), m.RegionSize});
        p = static_cast<const uint8_t*>(m.BaseAddress) + m.RegionSize;
    }
#elif !defined(__APPLE__)
    struct Search {
        uintptr_t inside;
        std::vector<Range>* parts;
    } search{reinterpret_cast<uintptr_t>(inside), &parts};
    dl_iterate_phdr(
        [](dl_phdr_info* info, size_t, void* data) {
            auto& s = *static_cast<Search*>(data);
            bool here = false;
            for (int i = 0; i < info->dlpi_phnum; i++) {
                const auto& h = info->dlpi_phdr[i];
                const uintptr_t at = info->dlpi_addr + h.p_vaddr;
                here |= h.p_type == PT_LOAD && s.inside >= at && s.inside < at + h.p_memsz;
            }
            if (!here) return 0;
            for (int i = 0; i < info->dlpi_phnum; i++) {
                const auto& h = info->dlpi_phdr[i];
                if (h.p_type == PT_LOAD && (h.p_flags & PF_R) && !(h.p_flags & PF_W))
                    s.parts->push_back({reinterpret_cast<const uint8_t*>(info->dlpi_addr + h.p_vaddr), size_t(h.p_filesz)});
            }
            return 1;
        },
        &search);
#else
    (void)inside;
#endif
    return parts;
}

}  // namespace

size_t read_module_now(const void* inside) {
    size_t bytes = 0;
    for (const Range& r : read_only_parts(inside)) {
        for (size_t i = 0; i < r.size; i += 4096) (void)*static_cast<const volatile uint8_t*>(r.at + i);
        bytes += r.size;
    }
    return bytes;
}

void read_module_ahead(const void* inside) {
    std::thread([inside] {
        const auto start = std::chrono::steady_clock::now();
        const size_t bytes = read_module_now(inside);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        std::fprintf(stderr, "module: %.1f MB read ahead in %.0f ms\n", double(bytes) / 1048576.0, ms);
    }).detach();
}

}  // namespace ntr
