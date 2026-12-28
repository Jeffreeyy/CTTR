#pragma once

#include "registers.hpp"

#include <cstdint>
#include <string>

namespace cttr::machine::state {
class Stream;
}

namespace cttr::machine::vu {

void state(cttr::machine::state::Stream &s);

void reset();
void run(int unit, std::uint32_t address);
std::uint32_t tpc(int unit);
void set_tops(std::uint32_t top, std::uint32_t itop);
void code_changed(int unit);
bool vu0_polling();
void vu0_vi_written(unsigned reg);
void cancel_vu0_poll();
Vu0Regs &regs(int unit);
std::uint64_t interpreted_calls();
// XGKICK packets that did not end within VU1's data memory (see gif::end_runaway_kick), and the end-of-run line of which program sent them.
std::uint64_t runaway_kicks();
void runaway_summary();
// The GIF tags a kick at `address` walks through, one line each (what the report of the first such packet shows).
std::string describe_packet(std::uint32_t address);

}
