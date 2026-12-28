#pragma once
#include "registers.hpp"
#include <string>

// Host operations used by the execution core. Device implementations
// and the synthetic test machines implement these ordinary C++ calls.
namespace cttr::machine {
inline constexpr uint32_t kHandlerReturn = 0x1000;
inline constexpr uint32_t kIdle = 0x1010;

uint64_t frame_count();
void halt(const std::string &reason);
bool halted();

extern uint8_t g_vu0_code[4096], g_vu0_mem[4096];
extern uint8_t g_vu1_code[16384], g_vu1_mem[16384];
namespace vu {
Vu0Regs &regs(int unit);
bool vu0_polling();
void code_changed(int unit);
std::string describe_packet(uint32_t address);
}
namespace vif {
bool lost_stream(int unit);
void describe_vu1();
}
namespace gif {
void transfer(int path, const uint8_t *bytes, uint32_t count);
void end_runaway_kick(uint32_t address);
}
} // namespace cttr::machine
