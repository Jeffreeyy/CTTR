// Exercise the player vector runtime with native probes, interpreter stubs
// and a recording GIF sink. No game code or saves needed for these checks.
#include "vector_runtime.hpp"
#include "gs/gif.hpp"
#include "gs/queue.hpp"
#include "hw.hpp"
#include "platform/state.hpp"
#include "platform/system.hpp"
#include "vector_timing.hpp"
#include "vif.hpp"
#include "vif_vertices.hpp"
#include "vu_micro.hpp"
#include <cassert>
#include <cstdio>
#include <random>
#include <bit>

namespace cttr::machine {
Options g_options;
Cpu g_cpu;
bool halted() { return false; }
namespace vif {
uint32_t itop(int unit) { assert(unit == 0); return 77; }
void describe_vu1() {}
}
namespace gif {
std::vector<uint8_t> sent;
unsigned transfers, aborted;
void transfer(int path, const uint8_t *bytes, uint32_t count) {
    assert(path == 1);
    ++transfers;
    sent.assign(bytes, bytes + 16 * count);
}
void end_runaway_kick(uint32_t address) { aborted = address; }
}
namespace vu {
unsigned misses[2], refreshes[2], resumed;
}
}

bool cttr::vectors::execute_pairs(int unit, uint32_t pc, bool precise, bool changed) {
    using namespace cttr::machine::vu;
    assert(precise == (unit == 0));
    ++misses[unit];
    if (changed) ++refreshes[unit];
    resumed = pc;
    return false;
}

using namespace cttr::vectors;
using namespace cttr::machine;

static void put(uint8_t *code, uint32_t pc, uint32_t lo, uint32_t hi) {
    std::memcpy(code + pc, &lo, 4);
    std::memcpy(code + pc + 4, &hi, 4);
}

static uint64_t compare_key(int unit, const uint8_t *code, uint32_t entry) {
    auto pcs = reachable(unit, code, entry);
    return identity(unit, code, entry, pcs);
}

static void control_flow() {
    // Include backward branches, wraparound, delay slots that are also
    // branch targets, and literal words that look like branch opcodes.
    // Frozen digest from the original recording format. Keep old training
    // captures usable after the standalone catalog and interpreter change.
    uint64_t digest = 0;
    std::mt19937 random(171);
    constexpr uint32_t ops[]{0, 8, 32, 33, 36, 37, 40, 41, 44, 45, 46, 47, 64};
    for (int unit : {0, 1}) {
        const auto size = unit ? 16384u : 4096u;
        std::vector<uint8_t> code(size);
        digest = std::rotl(digest, 7) ^ compare_key(unit, code.data(), size - 8);
        for (int trial = 0; trial < 64; ++trial) {
            for (unsigned pc = 0; pc < size; pc += 8) {
                const auto op = ops[random() % std::size(ops)];
                const auto low = (op << 25) | (random() & 2047);
                put(code.data(), pc, low, random());
            }
            for (int i = 0; i < 16; ++i)
                digest = std::rotl(digest, 7) ^ compare_key(unit, code.data(), random() & (size - 8));
        }
    }
    assert(digest == 0xf292973483202ddbull);
}

static uint32_t forward(Vu0Regs &, uint8_t *, const uint8_t *code, uint32_t pc) {
    assert(current().run == forward);
    assert(pc == vu::g_trace_vu1_pc);
    uint32_t literal;
    std::memcpy(&literal, code + pc, 4);
    return literal;
}

static uint32_t finish(Vu0Regs &r, uint8_t *mem, const uint8_t *, uint32_t pc) {
    ++mem[0];
    r.tpc = pc + 16;
    return Done;
}

static void vertex_streams() {
    std::mt19937 random(122);
    constexpr unsigned column = 0x3f800000;
    for (unsigned wrap : {256u, 1024u})
        for (unsigned op : {0x74u, 0x78u, 0x6fu})
            for (unsigned stride : {1u, 3u, 5u})
                for (unsigned count : {1u, 17u, 256u}) {
                    std::vector<uint32_t> input(3*count);
                    for (auto& v : input) v = random();
                    std::vector<uint32_t> actual(4*wrap,0xdeadbeef), expected=actual;
                    const unsigned mask=op==0x74 ? 0xffffffa0u : 0xffffff80u;
                    assert(vif::unpack_vertices(reinterpret_cast<uint8_t*>(actual.data()),wrap,wrap-2,
                                               stride,input.data(),count,op,mask,column));
                    for (unsigned n=0; n<count; ++n) {
                        auto out=expected.data()+4*((wrap-2+n*stride)%wrap);
                        if (op==0x6f) {
                            unsigned c=input[n/2]>>(16*(n%2));
                            for (int j=0;j<3;++j) out[j]=((c>>(5*j))&31)<<3;
                            out[3]=((c>>15)&1)<<7;
                        } else {
                            const unsigned lanes=op==0x74 ? 2 : 3;
                            for (unsigned j=0;j<4;++j)
                                out[j]=j<lanes ? input[lanes*n+j] : column;
                        }
                    }
                    assert(actual==expected);
                }
    // Different masks, element widths and masked colours take the general path.
    for (unsigned op : {0x74u,0x78u,0x79u,0x7fu})
        assert(!vif::unpack_vertices(nullptr,256,0,3,nullptr,1,op,0x40,column));
}

static void packets() {
    auto tag = [](unsigned at, unsigned format, unsigned n, unsigned loops, bool end) {
        uint64_t bits = loops | (uint64_t(end) << 15) | (uint64_t(format) << 58) | (uint64_t(n) << 60);
        std::memcpy(g_vu1_mem + at * 16, &bits, 8);
    };
    // PACKED with NREG=0, odd REGLIST, IMAGE and an empty final tag.
    tag(0, 0, 0, 1, false);
    tag(17, 1, 3, 1, false);
    tag(20, 2, 0, 3, false);
    tag(24, 0, 0, 0, true);
    vu::kick(1, 0);
    assert(gif::sent == std::vector<uint8_t>(g_vu1_mem, g_vu1_mem + 25 * 16));

    // Freeze the first two quadwords across a wrap. Later writes change
    // both the header and the body, but only the tail should reach GIF.
    tag(1023, 3, 0, 2, true);
    uint8_t expected[48];
    std::memcpy(expected, g_vu1_mem + 16368, 16);
    std::memcpy(expected + 16, g_vu1_mem, 16);
    vu::kick(1 | (2 << vu::kKickHeadShift), 2047);
    tag(1023, 0, 0, 0, true);
    std::memset(g_vu1_mem, 0xab, 32);
    std::memcpy(expected + 32, g_vu1_mem + 16, 16);
    std::vector<uint32_t> live, dry;
    vu::comparison(&live, false);
    vu::kick(1, 2047);
    assert(gif::sent.size() == sizeof expected && !std::memcmp(expected, gif::sent.data(), sizeof expected));
    assert(g_vu1_mem[0] == 0xab && g_vu1_mem[16368] == 0 && gif::transfers == 2);
    assert(live.size() == 14 && live[0] == 2047 && live[1] == 3);
    assert(!std::memcmp(expected, live.data() + 2, sizeof expected));
    vu::comparison(&dry, true);
    vu::kick(1, 2047);
    vu::comparison(nullptr, false);
    assert(dry.size() == 6 && dry[1] == 1 && gif::transfers == 2);

    // A bad tag cannot make GIF consume a partial body or make a second
    // revolution. Only the complete tag before the oversized one survives.
    std::fputs("[vector-test] sending one deliberately oversized XGKICK\n", stderr);
    tag(12, 0, 1, 1, false);
    tag(14, 2, 0, 1022, true);
    vu::kick(1, 12);
    assert(gif::transfers == 3 && gif::sent.size() == 32);
    assert(vu::runaway_kicks() == 1 && gif::aborted == 12);

    // Exactly one revolution including the tag is valid.
    tag(14, 2, 0, 1023, true);
    vu::kick(1, 14);
    assert(gif::sent.size() == 16384 && vu::runaway_kicks() == 1);
    assert(!std::memcmp(gif::sent.data(), g_vu1_mem + 224, 16384 - 224));
    assert(!std::memcmp(gif::sent.data() + 16384 - 224, g_vu1_mem, 224));
}

static void saves() {
    assert(&vu::regs(0) == &g_cpu.vu0);
    interpret(0, 0, true);
    interpret(1, 0, false);
    const unsigned before0 = vu::refreshes[0], before1 = vu::refreshes[1];
    auto &bank = vu::regs(1);
    bank.vi[5] = 123;
    bank.tpc = 0x170;
    vu::set_tops(5, 6);
    vu::vu0_yield(1u << 3);
    state::Writer current, old;
    current.set_version(13);
    old.set_version(10);
    vu::state(current);
    vu::state(old);
    assert(current.out.size() == 41588 && old.out.size() == 41584);
    assert(!std::memcmp(current.out.data(), "vu\0\0\0\0\0", 8));
    assert(current.out[8] == 8 && !std::memcmp(current.out.data() + 12, old.out.data() + 8, 41576));

    vu::cancel_vu0_poll();
    bank.vi[5] = 7;
    g_cpu.vu0.tpc = 0x210;
    vu::set_tops(0, 0);
    g_vu0_mem[0] = g_vu1_mem[0] = 0;
    g_vu0_code[32] = g_vu1_code[48] = 0;
    std::memset(g_vu1_mem + 16368, 0, 16);
    vu::kick(1 | (1 << vu::kKickHeadShift), 1023);
    state::Reader truncated(current.out.data(), current.out.size() - 1);
    truncated.set_version(13);
    try { vu::state(truncated); assert(false); } catch (const std::runtime_error &) {}
    assert(!vu::vu0_polling() && bank.vi[5] == 7 && !g_vu0_code[32]);
    interpret(0, 0, true);
    assert(vu::refreshes[0] == before0);
    state::Reader restored(current.out.data(), current.out.size());
    restored.set_version(13);
    vu::state(restored);
    // Discard the pre-load kick so the old header cannot hide the EOP.
    vu::kick(1, 1023);
    assert(gif::sent.size() == 16 && vu::runaway_kicks() == 1);
    assert(g_cpu.vu0.tpc == 0x210 && bank.vi[5] == 123 && vu::tpc(1) == 0x170);
    assert(vu::top() == 5 && vu::itop(1) == 6 && vu::itop(0) == 77);
    assert(g_vu0_mem[0] == 2 && g_vu1_mem[0] == 0xab);
    assert(g_vu0_code[32] == 80 && g_vu1_code[48] == 96);
    assert(vu::refreshes[0] == before0 && vu::refreshes[1] == before1);
    const unsigned calls = vu::misses[0];
    vu::vu0_vi_written(4);
    assert(vu::vu0_polling() && vu::misses[0] == calls);
    vu::vu0_vi_written(3);
    assert(!vu::vu0_polling() && vu::misses[0] == calls + 1 && vu::resumed == 0x210);
    assert(vu::refreshes[0] == before0 + 1 && vu::refreshes[1] == before1);
    vu::vu0_yield(1u << 2);
    state::Reader legacy(old.out.data(), old.out.size());
    legacy.set_version(10);
    vu::state(legacy);
    assert(!vu::vu0_polling());
    // Both loads precede the next VU1 miss. Its analysis should refresh once.
    interpret(1, 0, false);
    interpret(1, 0, false);
    assert(vu::refreshes[1] == before1 + 1);
}

static void queued_reset() {
    namespace q = gs::queue;
    q::vu().start(4096);
    q::role() = q::Role::Emulation;
    q::vu().post(q::kVif1, 0, 0, nullptr, 0);
    vu::reset();
    assert(vu::regs(1).vi[5] == 123 && vu::top() == 5);
    q::role() = q::Role::Vu;
    q::Header header;
    const uint8_t *data;
    assert(q::vu().peek(header, data) && header.type == q::kVif1);
    q::vu().pop(header);
    assert(q::vu().peek(header, data) && header.type == q::kVuReset);
    vu::reset();
    q::vu().pop(header);
    assert(vu::regs(1).vi[5] == 0 && vu::regs(1).vf[0].w[3] == 0x3f800000);
    assert(vu::top() == 0 && vu::itop(1) == 0 && vu::tpc(0) == 0x210);
    assert(g_vu1_mem[0] == 0xab && g_vu1_code[48] == 96);
}

int main() {
    control_flow();
    constexpr unsigned end = 0x400002ff, immediate = end | 0x80000000;
    auto *one = g_vu1_code;
    put(one, 16376, 80, immediate);
    put(one, 80, 5, end);
    put(one, 96, 5, end);
    put(g_vu0_code, 32, 80, immediate);
    auto start = compare_key(1, one, 16376);
    auto stop = compare_key(1, one, 80);
    auto zero = compare_key(0, g_vu0_code, 32);
    Program table[]{{start, forward, 1}, {stop, finish, 1}, {zero, finish, 0}};
    install(table);
    vu::run(1, 16376);
    assert(g_vu1_mem[0] == 1 && vu::regs(1).tpc == 96);

    // Re-upload with new data at the same address. Change the other half
    // of the pair next, then restore the original image as a state load does.
    put(one, 16376, 96, immediate);
    invalidate(1);
    vu::run(1, 16376);
    assert(g_vu1_mem[0] == 2 && vu::regs(1).tpc == 112);
    put(one, 16376, 96, immediate ^ 1);
    invalidate(1);
    vu::run(1, 16376);
    assert(vu::misses[1] == 1 && g_vu1_mem[0] == 2);
    put(one, 16376, 80, immediate);
    put(one, 48, 96, immediate);
    invalidate(1);
    assert(compare_key(1, one, 48) == start);
    vu::run(1, 16376);
    vu::run(1, 48);
    assert(g_vu1_mem[0] == 4 && vu::regs(1).tpc == 112);

    // A changed delay slot invalidates the run. Record an unknown jump
    // destination just once even when the game moves it to another address.
    unsigned reported = 0;
    record_to({}, {}, [&](const std::string &, const uint8_t *bytes, size_t size) {
        assert(bytes == one && size == 16384);
        ++reported;
    });
    put(one, 104, 7, 0x2ff);
    invalidate(1);
    vu::run(1, 48);
    put(one, 120, 5, end);
    put(one, 128, 7, 0x2ff);
    invalidate(1);
    vu::run(1, 120);
    assert(reported == 1 && vu::interpreted_calls() == 3);
    put(one, 104, 0, 0);
    invalidate(1);
    vu::run(1, 48);
    assert(g_vu1_mem[0] == 5);

    vu::run(0, 32);
    assert(g_vu0_mem[0] == 1);
    put(g_vu0_code, 32, 96, immediate);
    invalidate(0);
    vu::run(0, 32);
    assert(vu::misses[0] == 1);
    put(g_vu0_code, 32, 80, immediate);
    invalidate(0);
    vu::run(0, 32);
    assert(g_vu0_mem[0] == 2);

    // Both positive and negative entries must be refreshed when the table
    // changes. Old snapshots must never re-enable a rejected routine.
    Programs cache(0);
    assert(!cache.find(g_vu0_code, 32).run);
    cache.install(table);
    assert(cache.find(g_vu0_code, 32).run == finish);
    cache.reject(zero);
    assert(!cache.find(g_vu0_code, 32).run);
    for (unsigned i = 0; i < 12; ++i) {
        put(g_vu0_code, 32, i, immediate);
        cache.changed();
        assert(cache.find(g_vu0_code, 32).key == compare_key(0, g_vu0_code, 32));
    }
    put(g_vu0_code, 32, 80, immediate);
    cache.changed();
    assert(!cache.find(g_vu0_code, 32).run);
    cache.install(table);
    assert(cache.find(g_vu0_code, 32).run == finish);
    vertex_streams();
    packets();
    saves();
    queued_reset();
    std::puts("CTTR vector dispatch, packets, save compatibility, VU0 polling and ordered reset passed");
}
