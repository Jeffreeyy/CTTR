#include "vector_runtime.hpp"

#include "gs/queue.hpp"
#include "hw.hpp"
#include "ps2/fpu.hpp"
#include "ps2/os.hpp"
#include "ps2/state.hpp"
#include "ps2/system.hpp"
#include "vif.hpp"
#include "vu_micro.hpp"

#include <cstdio>
#include <cstring>

namespace ps2 {
// Preserve the symbols used by VIF, DMA and the memory bus. These arrays
// are the only copies of the live microcode and vector data.
alignas(64) uint8_t g_vu0_code[4096]{}, g_vu0_mem[4096]{};
alignas(64) uint8_t g_vu1_code[16384]{}, g_vu1_mem[16384]{};

void vcallms(Cpu &, uint32_t pc) { vu::run(0, pc); }

namespace vu {
uint32_t g_trace_vu1_pc = 0;

namespace {
alignas(64) Vu0Regs bank{};
uint32_t buffer_top = 0, input_top = 0;
alignas(64) uint32_t waiting = 0;

// The EE section contains VU0's registers. The VU section has a fixed
// binary layout, including the tail padding of the VU1 register bank.
static_assert(sizeof(Vu0Regs) == 608 && offsetof(Vu0Regs, tpc) == 592);
static_assert(offsetof(Vu0Regs, vi) == 528 && offsetof(Vu0Regs, q) == 560);
}  // namespace

Vu0Regs &regs(int unit) { return unit ? bank : g_cpu.vu0; }
uint32_t tpc(int unit) { return regs(unit).tpc; }
uint32_t top() { return buffer_top; }
uint32_t itop() { return input_top; }
uint32_t itop(int unit) { return unit ? input_top : vif::itop(0); }
uint32_t entry() { return g_trace_vu1_pc & 0x3ff8; }
const uint8_t *micro_code() { return g_vu1_code; }
bool stopped() { return halted(); }

void set_tops(uint32_t output, uint32_t input) {
    buffer_top = output;
    input_top = input;
}

void code_changed(int unit) {
    cttr::vectors::invalidate(unit & 1);
}

void reset() {
    namespace queue = gs::queue;
    // Reset at the VIF1 stream position, after work already queued by the EE.
    // The hardware reset path handles VU0 separately on the EE thread.
    if (queue::vu_active() && queue::role() != queue::Role::Vu) {
        queue::vu().post(queue::kVuReset, 0, 0, nullptr, 0);
        return;
    }
    std::memset(&bank, 0, sizeof bank);
    bank.vf[0].w[3] = fp::kOne;
    set_tops(0, 0);
    g_trace_vu1_pc = 0;
    cttr::vectors::discard_packet_head(1);
}

bool vu0_polling() { return waiting != 0; }
void cancel_vu0_poll() { waiting = 0; }
void vu0_yield(uint32_t mask) { waiting = mask; }

void vu0_vi_written(unsigned reg) {
    if (reg >= 16 || !(waiting & (1u << reg))) return;
    // The interpreter pauses at a polling loop with TPC at its first pair.
    // Resume from that PC even after a load, without a saved host pointer.
    waiting = 0;
    cttr::vectors::interpret(0, g_cpu.vu0.tpc, true);
}

void state(state::Stream &stream) {
    // machine_state has fenced VIF1 before entering this section. Only
    // version 11 and newer carry a VU0 register-wait mask.
    stream.tag("vu");
    uint32_t mask = stream.version() >= 11 ? waiting : 0;
    if (stream.version() >= 11) stream.pod(mask);

    struct Field { void *address; size_t size; };
    const Field fields[] = {
        {&bank, sizeof bank}, {&buffer_top, sizeof buffer_top}, {&input_top, sizeof input_top},
        {g_vu0_code, sizeof g_vu0_code}, {g_vu0_mem, sizeof g_vu0_mem},
        {g_vu1_code, sizeof g_vu1_code}, {g_vu1_mem, sizeof g_vu1_mem}
    };
    if (stream.saving()) {
        for (auto field : fields) stream.bytes(field.address, field.size);
        return;
    }

    // Validate the entire VU payload before replacing live code and registers.
    // A truncated section must not leave the entry cache matching old bytes.
    size_t size = 0;
    for (auto field : fields) size += field.size;
    std::vector<uint8_t> payload(size);
    stream.bytes(payload.data(), size);
    auto src = payload.data();
    for (auto field : fields) {
        std::memcpy(field.address, src, field.size);
        src += field.size;
    }
    waiting = mask;
    g_trace_vu1_pc = 0;
    for (int unit : {0, 1}) {
        cttr::vectors::discard_packet_head(unit);
        code_changed(unit);
    }
}

void trace_dump(const char *path) {
    auto *file = os::open(path, "w");
    if (!file) return;
    auto dump = [&](bool registers, const uint8_t *data, unsigned count) {
        for (unsigned i = 0; i < count; ++i) {
            uint32_t words[4];
            float values[4];
            std::memcpy(words, data + i * 16, 16);
            std::memcpy(values, words, 16);
            if (registers)
                std::fprintf(file, "vf%02u %g %g %g %g | %08X %08X %08X %08X\n", i,
                             values[0], values[1], values[2], values[3], words[0], words[1], words[2], words[3]);
            else
                std::fprintf(file, "m%03X %08X %08X %08X %08X | %g %g %g %g\n", i,
                             words[0], words[1], words[2], words[3], values[0], values[1], values[2], values[3]);
        }
    };
    dump(true, reinterpret_cast<const uint8_t *>(bank.vf), 32);
    dump(false, g_vu1_mem, 1024);
    for (unsigned pc = 0; pc < sizeof g_vu1_code; pc += 8) {
        uint32_t pair[2];
        std::memcpy(pair, g_vu1_code + pc, 8);
        std::fprintf(file, "c%04X %08X %08X\n", pc, pair[0], pair[1]);
    }
    std::fclose(file);
}
}  // namespace vu
}  // namespace ps2
