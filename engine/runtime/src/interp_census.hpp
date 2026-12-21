#pragma once

#include <cstdint>
#include <iosfwd>
#include <map>
#include <string>
#include <utility>

namespace ntr {

enum class InterpCpu : uint8_t { Arm9, Arm7 };

class InterpCensus {
public:
    void record_execute(InterpCpu cpu, uint32_t entry_pc, uint64_t instructions);
    bool write_summary(std::ostream& out, std::string& error) const;
    uint64_t distinct(InterpCpu cpu) const;
    uint64_t calls(InterpCpu cpu) const;
    uint64_t instructions(InterpCpu cpu) const;

private:
    struct Counts {
        uint64_t calls = 0;
        uint64_t instructions = 0;
    };

    using Key = std::pair<InterpCpu, uint32_t>;
    std::map<Key, Counts> entries_;
    bool overflow_ = false;
};

}  // namespace ntr
