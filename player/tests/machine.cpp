// Synthetic transfers and instruction pairs. No player, disc or window.
#include "guest.hpp"
#include "ee_runtime.hpp"
#include "vector_runtime.hpp"
#include "machine.hpp"
#include "vector.hpp"
#include "vector_schedule.hpp"
#include "hw.hpp"
#include <cassert>

namespace cttr::machine {
// The whole execution target links to this test machine. Unexpected
// requests for the host, graphics or coprocessor device fail the test.
// No multiplayer session is bound to the synthetic CPU.
unsigned gridStep=0;
unsigned gridTransition(unsigned,unsigned) { assert(false); return 0; }
unsigned gridWrecked(unsigned) { assert(false); return 0; }
unsigned gridPaused(unsigned) { assert(false); return 0; }
unsigned gridGate(unsigned) { assert(false); return 0; }
unsigned gridCpuClash(unsigned,unsigned) { assert(false); return 0; }
unsigned gridTarget(unsigned) { assert(false); return 0; }
void gridClaim(unsigned,unsigned) { assert(false); }
void gridTick(unsigned,unsigned) { assert(false); }
bool gridInput(unsigned,unsigned,unsigned&) { assert(false); return false; }
unsigned gridController(unsigned,unsigned c,unsigned) { assert(false); return c; }
unsigned gridAutopilot(unsigned c) { assert(false); return c; }
bool gridLocal(unsigned) { assert(false); return false; }
uint64_t frame_count() { return 0; }
bool halted() { return false; }
void halt(const std::string &) { assert(false); }
void syscall(Cpu &, uint32_t) { assert(false); }
bool preempt(Cpu &) { return true; }
uint32_t mfc0(Cpu &, uint32_t, uint32_t) { assert(false); return 0; }
uint32_t mfperf(Cpu &, uint32_t) { assert(false); return 0; }
uint32_t cfc1(Cpu &, uint32_t) { assert(false); return 0; }
uint32_t cfc2(Cpu &, uint32_t) { assert(false); return 0; }
void ctc1(Cpu &, uint32_t, uint32_t) { assert(false); }
void ctc2(Cpu &, uint32_t, uint32_t) { assert(false); }
void mtc0(Cpu &, uint32_t, uint32_t) { assert(false); }
void mtperf(Cpu &, uint32_t, uint32_t) { assert(false); }
bool cpcond0(Cpu &) { assert(false); return false; }
uint32_t eret(Cpu &) { assert(false); return 0; }
void set_interrupts(Cpu &, bool) { assert(false); }
void vcallms(Cpu &, uint32_t) { assert(false); }
void vu0_wait(Cpu &) { assert(false); }
bool vu0_busy(Cpu &) { return false; }
void gif::transfer(int, const uint8_t *, uint32_t) { assert(false); }
void gif::end_runaway_kick(uint32_t) { assert(false); }
bool vif::lost_stream(int) { return false; }
void vif::describe_vu1() { assert(false); }
namespace vu {
uint32_t g_trace_vu1_pc;
Vu0Regs &regs(int unit) { static Vu0Regs file[2]{}; return file[unit]; }
bool vu0_polling() { return false; }
void vu0_yield(uint32_t) { assert(false); }
uint32_t top() { return 0; }
uint32_t itop(int) { return 0; }
uint32_t entry() { return 0; }
bool stopped() { return false; }
}
Cpu g_cpu{};
uint8_t g_vu0_code[4096], g_vu0_mem[4096], g_vu1_code[16384], g_vu1_mem[16384];
bool g_watch_on = false;
unsigned syncs, fences, changes[2], watched;
void sync_iop_for_read() { ++syncs; }
void drain_vu_thread() { ++fences; }
void vu::code_changed(int unit) { ++changes[unit]; }
void watch_write(uint32_t address, uint32_t) { watched = address; }
namespace hw {
uint64_t g_slow_seq;
uint32_t word, last, reads;
uint32_t read_intc_stat() { return 17; }
uint32_t read32(uint32_t address) { last = address; ++reads; return word; }
void write32(uint32_t address, uint32_t data) { last = address; word = data; }
uint64_t read64(uint32_t) { assert(false); return 0; }
void write64(uint32_t, uint64_t) { assert(false); }
void read128(uint32_t, Reg128 &) { assert(false); }
void write128(uint32_t, const Reg128 &) { assert(false); }
}
}

using namespace cttr::machine;

static void transfers() {
    st32(0x80123450, 0xabcdef98);
    assert(ld32(0x123450) == 0xabcdef98 && ld32(0xa0123450) == 0xabcdef98);
    assert(syncs == 0 && ld16(0x30123451) == 0xcdef && syncs == 1);
    st64(kRamSize-3, 0xfedcba9876543210ull);
    assert(ld64(kRamSize-3) == 0xfedcba9876543210ull && ld32(0) == 0xdcba9876);
    st32(kScratchpadBase+kScratchpadSize-1, 0xabcdef98);
    assert(ld16(kScratchpadBase) == 0xcdef && ld32(kScratchpadBase+kScratchpadSize-1) == 0xabcdef98);
    g_watch_on = true;
    st8(0x80000007, 0xff);
    g_watch_on = false;
    assert(watched == 7 && ld8(7) == 0xff);

    Reg128 data{{23, 45}}, back{};
    st128(0x11000ff8, data);
    assert(changes[0] == 1 && !fences && ld64(0x11000000) == 45);
    st128(0x1100bff8, data);
    ld128(0x1100bff8, back);
    assert(changes[1] == 1 && fences == 2 && back.d[0] == 23 && back.d[1] == 45);
    st8(0x1100c000, 6);
    assert(fences == 3 && changes[1] == 1 && g_vu1_mem[0] == 6);

    hw::word = 0x11223344;
    st8(0x10008001, 0x55);
    assert(hw::last == 0x10008000 && hw::word == 0x11225544);
    st16(0x1000d002, 0x7788);
    assert(hw::last == 0x1000d000 && hw::word == 0x77885544 && hw::reads == 2);
    st8(0x1000f000, 0x20);
    assert(hw::word == 0x20 && hw::reads == 2);
    const auto seq = hw::g_slow_seq;
    assert(ld32(0xb000f000) == 17 && hw::g_slow_seq == seq);
}

static void unaligned() {
    Reg128 src{{0xfedcba98abcdeff0ull, 0}};
    for (unsigned offset = 0; offset < 8; ++offset) {
        const auto address = 128 + offset;
        std::memset(g_ram + 120, 0x66, 32);
        sdl(src, address + 7);
        sdr(src, address);
        Reg128 dst{{0, 5}};
        ldl(dst, address + 7);
        ldr(dst, address);
        assert(ld64(address) == src.d[0] && dst.d[0] == src.d[0] && dst.d[1] == 5);
        assert(ld8(address-1) == 0x66 && ld8(address+8) == 0x66);
        std::memset(g_ram + 120, 0x66, 32);
        swl(src, address + 3);
        swr(src, address);
        dst.d[0] = 0;
        lwl(dst, address + 3);
        lwr(dst, address);
        assert(ld32(address) == src.w[0] && dst.sd[0] == src.sw[0] && dst.d[1] == 5);
        assert(ld8(address-1) == 0x66 && ld8(address+4) == 0x66);
    }
    st32(128, 0x76543210);
    lwr(src, 129);
    assert(src.d[0] == 0xfedcba98ab765432ull);
}

// The interpreter uses integer truncation while translated VU1 programs
// use host vector operations. Compare the two over arbitrary bit patterns.
static void rounding() {
    using namespace cttr::vectors;
    uint32_t state = 0x91519e3;
    auto sample = [&]() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    };
    RoundingScope truncate;
    for (unsigned n = 0; n < 10000; ++n) {
        v4u a = vopaque(v4u{sample(), sample(), sample(), sample()});
        v4u b{sample(), sample(), sample(), sample()};
        auto sum = vadd(a, b), delta = vsub(a, b), product = vmul(a, b);
        for (unsigned i = 0; i < 4; ++i) {
            assert(sum[i] == truncated_sum(a[i], b[i]));
            assert(delta[i] == truncated_sum(a[i], b[i] ^ fp::kSign));
            assert(product[i] == truncated_product(a[i], b[i]));
        }
    }
}

static void pipeline() {
    using namespace cttr::vectors;
    Vu0Regs r{};
    r.vf[1].f4 = f32x4{1,2,3,4};
    r.vf[2].f4 = f32x4{4,5,6,7};
    vu::cross(r, 1, 1, 2);
    const auto &v = r.vf[1].f;
    assert(v[0] == -12 && v[1] == -12 && v[2] == -5 && v[3] == 4);
    assert(r.mac == 0xe0 && (r.status & 0x82) == 0x82);
    vu::mr32(r, 15, 1, 1);
    assert(v[0] == -12 && v[1] == -5 && v[2] == 4 && v[3] == -12);
    r.vf[2].f4 = f32x4{3,4,0,9};
    efu(r, 0x72, 2, 0);
    assert(r.p == std::bit_cast<uint32_t>(5.0f));
    const auto mode = RoundingScope::current();
    {
        RoundingScope trunc;
        assert(RoundingScope::current() == RoundingScope::truncate(mode));
    }
    assert(RoundingScope::current() == mode);

    FlagPipe pipe;
    pipe.start(r);
    pipe.set_mac(8, 1);
    pipe.t += 3;
    assert(pipe.mac() == 0xe0);
    ++pipe.t;
    assert(pipe.mac() == 8 && pipe.status() == 1);
    const auto prev = pipe.begin_q(r);
    r.q = 63;
    pipe.end_q(r, prev, 7);
    pipe.t += 6;
    pipe.sync_q(r);
    assert(r.q == prev);
    ++pipe.t;
    pipe.sync_q(r);
    assert(r.q == 63);

    BranchReads history;
    history.write(1, 17);
    r.vi[1] = 19;
    const vu::Dependencies setter(0x11u << 25, 0x2ff);
    assert(setter.delayed && setter.integer == 1);
    history.write(setter.integer, r.vi[1]);
    assert(history.get(r, 1) == 17);

    // LQ.x to VF2, followed by a read of VF2.x and a final delay slot.
    constexpr unsigned nop = 0x8000033c;
    const uint32_t code[] = {8u << 21 | 2u << 16, 0x2ff,
                             nop, 0x40000000 | 8u << 21 | 2u << 11 | 0x28,
                             nop, 0x2ff, 0, 0};
    Schedule plan(reinterpret_cast<const uint8_t *>(code), sizeof(code)-1, 0, -1);
    assert(plan.valid && plan.sites.size() == 3 && plan.sites.at(8).stalls.at(0) == 3);
    vu::Scoreboard live;
    for (unsigned pc : {0, 8, 16})
        assert(live.issue({code[pc/4], code[pc/4 + 1]}) == plan.sites.at(pc).stalls.at(0));
}

static void execution() {
    // Match a synthetic page, modify its first instruction and execute the
    // replacement from RAM. Restoring the original must re-enable the page.
    constexpr uint32_t base = 0x8000;
    constexpr uint32_t words[] = {
        0x24020005, // addiu v0, zero, 5
        0x10420002, // beq v0, v0, +2
        0x24420001, // delay slot increments v0
        0x24020000, // skipped
        0x03e00008, // jr ra
        0xac020180, // store v0 to RAM in the return delay slot
    };
    uint16_t entries[cttr::recomp::Program::page/4]{1};
    const cttr::recomp::Page page{base, [](Cpu &c, unsigned id, unsigned depth) {
        assert(id == 1 && depth == 0);
        set32(c.r[2], 6);
        st32(0x180, 6);
        c.pc = c.r[31].w[0];
    }, entries, words};
    cttr::recomp::register_pages({&page, 1});
    std::memcpy(g_ram + base, words, sizeof words);
    for (unsigned value : {5u, 17u, 5u}) {
        st32(base, 0x24020000 + value);
        refresh_code();
        assert(code_translated(base) == (value == 5));
        Cpu c{};
        c.r[31].w[0] = kHandlerReturn;
        c.budget = 500;
        const auto before = cttr::ee::cycles();
        call(c, base, 0);
        assert(c.pc == kHandlerReturn && c.r[2].w[0] == value + 1 && ld32(0x180) == value + 1);
        assert((cttr::ee::cycles() > before) == (value != 5));
    }
    cttr::recomp::register_pages({});

    // Run a pair and its end slot through both VU interpreter modes.
    constexpr uint32_t pairs[] = {0x10010005, 0x400002ff, 0x10020807, 0x2ff};
    for (int unit : {0, 1}) {
        std::memcpy(unit ? g_vu1_code : g_vu0_code, pairs, sizeof pairs);
        cttr::vectors::execute_pairs(unit, 0, unit == 0, true);
        auto &r = vu::regs(unit);
        assert(r.vi[1] == 5 && r.vi[2] == 12 && r.tpc == 16);
    }
}

int main() {
    transfers();
    unaligned();
    rounding();
    pipeline();
    execution();
}
