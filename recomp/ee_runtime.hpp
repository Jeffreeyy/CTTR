#pragma once

#include <cstdint>

namespace ps2 {
struct Cpu;

// Dispatch services shared with the host and the offline comparison runner.
void read_dispatch_switches();
bool interp_forced(uint32_t pc);
bool code_translated(uint32_t pc);
uint32_t modules_epoch();
bool same_image(uint32_t from, uint32_t to);
void call_quiet(Cpu &cpu, uint32_t target, uint32_t depth);
}  // namespace ps2

namespace cttr::ee {
// An aligned start leaves the caller's visible PC alone. A tagged start
// (cycles << 2 | 1) continues at cpu.pc with a partially charged block.
void run(ps2::Cpu &cpu, uint32_t start, uint32_t depth);
void run_delay_slot(ps2::Cpu &cpu, uint32_t destination);
uint64_t cycles();
void report();
}  // namespace cttr::ee
