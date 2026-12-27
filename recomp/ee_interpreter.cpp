// Runtime execution of new or modified Emotion Engine code. Native CTTR
// pages and this loop share the budget, dispatch tags and return convention.
#include "ee_decode.hpp"
#include "ee_runtime.hpp"
#include "guest.hpp"
#include "ps2/system.hpp"
#ifdef CTTR_INTERPRETED_DISC
#include "disc_labels.hpp"
#endif

#include <algorithm>
#include <array>
#include <bitset>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>

namespace cttr::ee {
namespace {
using namespace ps2;
using enum Op;

struct Statistics {
    unsigned long long cycles = 0, entries = 0;
    bool verbose = std::getenv("PS2_INTERP_VERBOSE") != nullptr;
};
Statistics stats;

void charge(Cpu &c, uint32_t count) {
    c.budget = int32_t(uint32_t(c.budget) - count);
    stats.cycles += count;
}

Instruction fetch(uint32_t pc) {
    // Always fetch the live word. A write to the same PC and a cache
    // collision both force a new decode. Branch targets remain PC-relative.
    const auto word = recomp::read_guest<uint32_t>(pc);
    static std::array<Instruction, 4096> cache{};
    auto &item = cache[(word ^ (word >> 12) ^ (word >> 24)) & 4095];
    if (item.word != word || item.op == Invalid) item = decode(word);
    return item;
}

// A hardware access in the middle of a translated block sees the cycles
// charged at the last label. Use the actual entry IDs on a forced native
// page. For replacement code discover local targets by reading RAM only.
constexpr uint32_t page_size = recomp::Program::page;
struct Boundaries {
    std::bitset<page_size / 4> bits;
    uint64_t frame = ~0ull;
    uint32_t epoch = ~0u;

    void refresh(uint32_t base) {
        const auto now = frame_count();
        const auto published = modules_epoch();
        if (now == frame && published == epoch) return;
        frame = now;
        epoch = published;
        bits.reset();
        bits.set(0);
        constexpr uint32_t margin = 0x8000;
        const auto start = base > margin ? base - margin : 0;
        const auto end = std::min(kRamSize, base + page_size + margin);
        for (auto pc = start; pc < end; pc += 4) {
            const auto word = load<uint32_t>(g_ram + pc);
            const auto major = word >> 26;
            if (!major || (major > 7 && major < 16) || major > 23) continue;
            const auto op = decode(word);
            if (!op.delayed() || op.indirect()) continue;
            const auto offset = op.target(pc) - base;
            if (offset < page_size) bits.set(offset / 4);
        }
    }
};

struct Region {
    uint32_t base = ~0u;
    uint32_t epoch = ~0u;
    const recomp::Page *compiled = nullptr;
    const Boundaries *local = nullptr;

    bool starts(uint32_t pc) {
#ifdef CTTR_INTERPRETED_DISC
        if (cttr::disc::in_text(pc)) return cttr::disc::entry(pc);
#endif
        const auto published = modules_epoch();
        if ((pc & ~(page_size - 1)) != base || epoch != published) {
            base = pc & ~(page_size - 1);
            epoch = published;
            compiled = recomp::game.lookup(base);
            local = nullptr;
            if (!compiled && base < kRamSize) {
                static std::unordered_map<uint32_t, Boundaries> pages;
                auto &page = pages[base];
                page.refresh(base);
                local = &page;
            }
        }
        const unsigned index = (pc - base) / 4;
        if (compiled) return compiled->entries[index] != 0;
        return local ? local->bits[index] : index == 0;
    }
};

bool taken(Cpu &c, Instruction i) {
    const auto a = i.rs() ? c.r[i.rs()].d[0] : 0;
    const auto b = i.rt() ? c.r[i.rt()].d[0] : 0;
    switch (i.op) {
    case Beq: case Beql: return a == b;
    case Bne: case Bnel: return a != b;
    case Blez: case Blezl: return int64_t(a) <= 0;
    case Bgtz: case Bgtzl: return int64_t(a) > 0;
    case Bltz: case Bltzl: case Bltzal: case Bltzall: return int64_t(a) < 0;
    case Bgez: case Bgezl: case Bgezal: case Bgezall: return int64_t(a) >= 0;
    case Bc0f: case Bc0t: case Bc0fl: case Bc0tl: return cpcond0(c) == bool(i.rt() & 1);
    case Bc1f: case Bc1t: case Bc1fl: case Bc1tl: return bool(c.fcr31 & kFpuCondition) == bool(i.rt() & 1);
    case Bc2f: case Bc2t: case Bc2fl: case Bc2tl: return vu0_busy(c) == bool(i.rt() & 1);
    default: return true;
    }
}

enum class Route { Fallthrough, Direct, Indirect, Call, CallRegister, Return };
struct Transfer {
    Route route;
    uint32_t address, link;
};

Transfer resolve(Cpu &c, Instruction i, uint32_t pc) {
    // Capture condition and register destination before writing the link.
    const bool go = taken(c, i);
    const uint32_t dst = i.indirect() ? (i.rs() ? c.r[i.rs()].w[0] : 0) : i.target(pc);
    const uint32_t resume = pc + 8;
    if (i.links()) {
        const unsigned link = i.op == Jalr ? i.rd() : 31;
        if (link) set32(c.r[link], resume);
    }
    if (!go) return {Route::Fallthrough, resume, 0};
    if (i.links()) return {i.indirect() ? Route::CallRegister : Route::Call, dst, resume};
    if (i.indirect()) return {i.rs() == 31 ? Route::Return : Route::Indirect, dst, 0};
    return {Route::Direct, dst, 0};
}

bool run_slot(Cpu &c, Instruction i, uint32_t pc, uint32_t destination) {
    if (i.op == Syscall) {
        c.pc = destination;
        syscall(c, pc);
        return c.pc == destination;
    }
    if (i.delayed() || i.op == Invalid || i.op == Eret) {
        stop(c, pc, "unsupported delay slot");
        return false;
    }
    return execute(c, i, pc);
}

bool delay(Cpu &c, Instruction branch, uint32_t pc, Transfer &pending) {
    if (pending.route == Route::Fallthrough && branch.kind == Kind::Likely) return true;
    uint32_t slot = pc + 4;
    for (unsigned level = 0; level < 8; ++level) {
        auto i = fetch(slot);
        if (!i.delayed()) return run_slot(c, i, slot, pending.address);
        auto nested = resolve(c, i, slot);
        if (nested.route == Route::Fallthrough) {
            if (i.kind == Kind::Likely) pending.address += 4;
            return true;
        }
        // A second branch takes its slot from the first destination. The
        // scalar FPU's ordinary BC1F/T use the next sequential word instead.
        slot = i.op == Bc1f || i.op == Bc1t ? slot + 4 : pending.address;
        pending = nested;
    }
    stop(c, slot, "EE delay slot nesting limit");
    return false;
}
}  // namespace

void report() {
    if (stats.entries && std::getenv("PS2_INTERP_STATS"))
        std::fprintf(stderr, "[interp] %llu instructions interpreted in %llu entries\n",
                     stats.cycles, stats.entries);
}

void run(Cpu &c, uint32_t start, uint32_t depth) {
    // On a deferred entry the low bit distinguishes a pending cycle count
    // from a quiet call whose destination is independent of c.pc.
    uint32_t pc = start & 1 ? c.pc : start;
    uint32_t pending = start & 1 ? start >> 2 : 0;
    ++stats.entries;
    if (stats.verbose && stats.entries <= 200)
        std::fprintf(stderr, "[interp] interpreting at 0x%08X (ra 0x%08X, frame %llu)\n",
                     pc, c.r[31].w[0], static_cast<unsigned long long>(frame_count()));
    Region region;
    for (;;) {
        const bool boundary = region.starts(pc);
        if (boundary && pending) {
            charge(c, pending);
            pending = 0;
        }
        const auto i = fetch(pc);
        const auto from = pc;
        if (i.delayed()) {
            charge(c, pending + 2);
            pending = 0;
            auto next = resolve(c, i, pc);
            if (!delay(c, i, pc, next)) return;
            pc = next.address;
            switch (next.route) {
            case Route::Return:
                c.pc = pc;
                return;
            case Route::Indirect:
                c.pc = pc;
                [[clang::musttail]] return dispatch(c, 0, depth);
            case Route::Call: case Route::CallRegister:
                if (next.route == Route::Call && same_image(from, pc)) call_quiet(c, pc, depth + 1);
                else call(c, pc, depth + 1);
                if (c.pc != next.link) return;
                pc = next.link;
                region = {};
                break;
            case Route::Direct:
                if (pc <= from && c.budget < 0) {
                    if (preempt(c)) {
                        c.pc = pc | kUnwind;
                        return;
                    }
                    region = {};
                }
                break;
            case Route::Fallthrough: break;
            }
        } else if (i.kind == Kind::Exception || i.kind == Kind::Invalid) {
            charge(c, pending);
            if (i.op == Invalid) return stop(c, pc, "Invalid");
            if (i.op == Eret) {
                c.pc = eret(c);
                [[clang::musttail]] return dispatch(c, 0, depth);
            }
            c.pc = pc + 4;
            syscall(c, pc);
            if (c.pc != pc + 4) return;
            pc += 4;
            pending = 1;
            region = {};
        } else {
            if ((i.op == Mfc0 || i.op == Mtc0) && i.rd() == 25) {
                charge(c, pending);
                pending = 0;
            }
            if (!execute(c, i, pc)) return;
            ++pending;
            pc += 4;
            // A missing entry can be followed by a compiled label on the
            // same page, including at the end of a forced address range.
            if ((pc & (page_size - 1)) && !region.compiled) continue;
        }

        // Even a direct branch can leave an inactive page. Test the live
        // translation after the slot, when callbacks may have republished it.
        if (code_translated(pc)) {
            charge(c, pending);
            if (same_image(from, pc)) [[clang::musttail]] return call_quiet(c, pc, depth);
            c.pc = pc;
            [[clang::musttail]] return dispatch(c, 0, depth);
        }
    }
}

uint64_t cycles() { return stats.cycles; }

void run_delay_slot(Cpu &c, uint32_t to) {
    if (run_slot(c, fetch(c.pc), c.pc, to)) c.pc = to;
}
}  // namespace cttr::ee
