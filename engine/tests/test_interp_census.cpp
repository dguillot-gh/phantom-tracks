#undef NDEBUG  // (a Release test must still run the assertions)
#include <cassert>
#include <limits>
#include <sstream>
#include <string>

#include "interp_census.hpp"

int main() {
    ntr::InterpCensus census;
    census.record_execute(ntr::InterpCpu::Arm7, 0x03801000u, 120);
    census.record_execute(ntr::InterpCpu::Arm7, 0x03801000u, 80);
    census.record_execute(ntr::InterpCpu::Arm7, 0x03802000u, 50);
    census.record_execute(ntr::InterpCpu::Arm9, 0x02001234u, 30);

    assert(census.distinct(ntr::InterpCpu::Arm7) == 2);
    assert(census.calls(ntr::InterpCpu::Arm7) == 3);
    assert(census.instructions(ntr::InterpCpu::Arm7) == 250);
    assert(census.distinct(ntr::InterpCpu::Arm9) == 1);
    assert(census.calls(ntr::InterpCpu::Arm9) == 1);
    assert(census.instructions(ntr::InterpCpu::Arm9) == 30);

    std::ostringstream out;
    std::string err;
    assert(census.write_summary(out, err));
    assert(err.empty());
    const std::string text = out.str();
    assert(text.find("NTR_INTERP_CENSUS v1\n") == 0);
    assert(text.find("cpu=ARM9 execute_calls=1 total_instructions=30") != std::string::npos);
    assert(text.find("cpu=ARM7 execute_calls=3 total_instructions=250") != std::string::npos);
    assert(text.find("entry cpu=ARM7 pc=03801000 calls=2 instructions=200") != std::string::npos);
    assert(text.find("entry cpu=ARM7 pc=03802000 calls=1 instructions=50") != std::string::npos);
    assert(text.find("03801000") < text.find("03802000"));

    // Verify overflow protection reports an error instead of wrapping silently.
    ntr::InterpCensus ov;
    ov.record_execute(ntr::InterpCpu::Arm7, 0x03800000u, std::numeric_limits<uint64_t>::max());
    ov.record_execute(ntr::InterpCpu::Arm7, 0x03800000u, 1);
    std::ostringstream ov_out;
    assert(!ov.write_summary(ov_out, err));
    assert(!err.empty());
    return 0;
}
