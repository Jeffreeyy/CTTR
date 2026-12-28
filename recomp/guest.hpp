#pragma once
#include "program.hpp"
#include "cop2.hpp"

// The EE interpreter and disc translation use exactly the same operations.
// Ordinary C++ calls cross into CTTR's scheduler and hardware services.
namespace cttr::machine {
#ifdef __OPTIMIZE__
inline constexpr unsigned kMaxDepth = 192;
#else
inline constexpr unsigned kMaxDepth = 16;
#endif
void dispatch(Cpu &, uint32_t entry, uint32_t depth);
void call(Cpu &, uint32_t target, uint32_t depth);
bool preempt(Cpu &);
uint64_t frame_count();
void bad_entry(Cpu &, uint32_t page);
void stop(Cpu &, uint32_t pc, const char *why);
void syscall(Cpu &, uint32_t pc);
void trap(Cpu &, uint32_t pc);
void breakpoint(Cpu &, uint32_t pc);

uint32_t mfc0(Cpu &, uint32_t reg, uint32_t select);
void mtc0(Cpu &, uint32_t reg, uint32_t value);
uint32_t mfperf(Cpu &, uint32_t counter);
void mtperf(Cpu &, uint32_t counter, uint32_t value);
uint32_t eret(Cpu &);
bool cpcond0(Cpu &);
void set_interrupts(Cpu &, bool enabled);
uint32_t cfc1(Cpu &, uint32_t reg);
void ctc1(Cpu &, uint32_t reg, uint32_t value);
uint32_t cfc2(Cpu &, uint32_t reg);
void ctc2(Cpu &, uint32_t reg, uint32_t value);
void vcallms(Cpu &, uint32_t pc);
bool vu0_busy(Cpu &);
void vu0_wait(Cpu &);
extern uint8_t g_vu0_mem[4096];

inline uint32_t vu0_addr(unsigned index) { return (index % 256) * 16; }
inline void lqc2_vu(Cpu &cpu, unsigned mask, unsigned reg, unsigned index) {
    auto value = load<Reg128>(g_vu0_mem + vu0_addr(index));
    vu::apply(cpu.vu0, mask, reg, [&](unsigned i) { return value.w[i]; });
}
inline void sqc2_vu(Cpu &cpu, unsigned mask, unsigned reg, unsigned index) {
    auto *dst = g_vu0_mem + vu0_addr(index);
    for (unsigned i = 0; i < 4; ++i)
        if (vu::lane(mask, i)) store(dst + i*4, cpu.vu0.vf[reg].w[i]);
}
} // namespace cttr::machine
