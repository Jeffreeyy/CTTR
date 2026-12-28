#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

namespace cttr::machine::vu {
void kick(int unit, uint32_t address);
uint32_t top();
uint32_t itop(int unit);
uint32_t entry();
bool stopped();
void vu0_yield(uint32_t mask);

inline unsigned opcode(unsigned word) {
    return (word & 63) < 60 ? word & 63 : 64 + ((word >> 6 & 31) << 2) + (word & 3);
}
inline bool is_branch(unsigned word) {
    switch (word >> 25) {
    case 32: case 33: case 36: case 37: case 40: case 41:
    case 44: case 45: case 46: case 47: return true;
    default: return false;
    }
}
inline bool is_xgkick(unsigned word) { return (word & 0xfe0007ff) == 0x800006fc; }
inline bool reads_q(unsigned upper) {
    auto op = opcode(upper) & 63;
    return op == 28 || (op >= 32 && op <= 37 && !(op & 2));
}

struct InstructionPair {
    uint32_t low, high;
    bool literal() const { return high >> 31; }
    bool ends() const { return high & 0x40000000; }
    bool branch() const { return !literal() && is_branch(low); }
};
inline InstructionPair fetch(const uint8_t *code, unsigned mask, unsigned pc) {
    InstructionPair pair;
    std::memcpy(&pair, code + (pc & mask & ~7u), 8);
    return pair;
}
inline bool branch_in_delay_slot(const uint8_t *code, unsigned mask, unsigned pc) {
    return fetch(code, mask, pc).branch() && fetch(code, mask, pc + 8).branch();
}

// A GIF transfer consumes a quadword every two issue cycles. Keep the
// prefix that has already left the bank when subsequent stores fill its tail.
inline constexpr unsigned kKickWindow = 8, kKickHeadShift = 8;
inline unsigned kick_head(unsigned delay) { return delay < 2 ? 0 : (delay + 1) / 2; }
inline unsigned kick_delay(const uint8_t *code, unsigned mask, unsigned pc) {
    unsigned delay = 1;
    if (fetch(code, mask, pc).ends()) return delay;
    bool last = false;
    for (unsigned n = 1; n <= kKickWindow; ++n) {
        pc = (pc + 8) & mask;
        auto pair = fetch(code, mask, pc);
        if (!pair.literal()) {
            if (is_xgkick(pair.low) || branch_in_delay_slot(code, mask, pc)) break;
            auto op = pair.low >> 25, sub = opcode(pair.low);
            if (op == 1 || op == 5 || (op == 64 && (sub == 0x75 || sub == 0x77 || sub == 0x7f)))
                delay = n;
        }
        if (last) break;
        last = pair.ends() || pair.branch();
    }
    return delay;
}

// The same register scoreboard drives offline scheduling and interpreted
// uploads. Each entry counts additional cycles before a read can issue.
// Locations 0..127 represent individual VF lanes, then 16 VI, Q and P.
struct Dependencies {
    static constexpr unsigned Q = 144, P = 145;
    std::array<uint8_t, 16> inputs{};
    std::array<uint8_t, 8> outputs{};
    unsigned reads = 0, writes = 0;
    uint8_t long_unit = 0, latency = 0;
    unsigned integer = 0;
    bool delayed = false;

    void source(unsigned r, unsigned mask) {
        if (r) for (unsigned i = 0; i < 4; ++i)
            if (mask & (8 >> i)) inputs[reads++] = uint8_t(r*4+i);
    }
    void target(unsigned r, unsigned mask) {
        if (r) for (unsigned i = 0; i < 4; ++i)
            if (mask & (8 >> i)) outputs[writes++] = uint8_t(r*4+i);
    }
    void vi(unsigned r) {
        if (r & 15) inputs[reads++] = uint8_t(128 + (r & 15));
    }
    void wait(unsigned index, unsigned cycles) {
        inputs[reads++] = long_unit = uint8_t(index);
        latency = uint8_t(cycles);
    }

    Dependencies(unsigned low, unsigned high) {
        unsigned op = opcode(high), kind = op & 63;
        unsigned s = high >> 11 & 31, t = high >> 16 & 31, m = high >> 21 & 15;
        if ((op >= 0x50 && op <= 0x57) || op == 0x5d) {
            source(s, m);
            target(t, m);
        } else if (op == 0x5f) {
            source(s, 14);
            source(t, 1);
        } else if (op < 0x6f) {
            if (kind == 46) m = 14;
            source(s, m);
            if (kind < 28) source(t, 8 >> (kind & 3));
            if (kind >= 40) source(t, m);
            if (op < 60) target(high >> 6 & 31, m);
        }
        if (high >> 31) return;

        s = low >> 11 & 31;
        t = low >> 16 & 31;
        m = low >> 21 & 15;
        unsigned is = s & 15, it = t & 15;
        switch (low >> 25) {
        case 0: vi(is); target(t, m); return;
        case 1: vi(it); source(s, m); return;
        case 4: vi(is); integer = m ? it : 0; if (it) outputs[writes++] = 128+it; return;
        case 5: vi(is); vi(it); return;
        case 8: case 9: vi(is); integer = it; delayed = true; return;
        case 16: case 18: case 19: integer = 1; return;
        // A flag setter keeps a preceding VI01 write in the branch
        // history for another pair, even though VI01 itself is unchanged.
        case 17: case 21: case 25: integer = 1; delayed = true; return;
        case 20: case 22: case 23: case 28: case 33: integer = it; return;
        case 24: case 26: case 27: case 37: vi(is); integer = it; return;
        case 40: case 41: vi(it); [[fallthrough]];
        case 36: case 44: case 45: case 46: case 47: vi(is); return;
        case 64: break;
        default: return;
        }
        const unsigned sub = opcode(low);
        const unsigned first = 8 >> (m & 3), second = 8 >> (m >> 2);
        switch (sub) {
        case 0x30: case 0x31: case 0x34: case 0x35:
            vi(is); vi(it); integer = low >> 6 & 15; delayed = true; break;
        case 0x32: vi(is); integer = it; delayed = true; break;
        case 0x70: source(s, m); target(t, m); break;
        case 0x71: source(s, (m >> 1) | ((m & 1) << 3)); target(t, m); break;
        case 0x74: case 0x76: vi(is); target(t, m); integer = is; delayed = true; break;
        case 0x75: case 0x77: vi(it); source(s, m); integer = it; delayed = true; break;
        case 0x78: case 0x79: case 0x7a:
            if (sub != 0x79) source(s, first);
            source(t, second); wait(Q, sub == 0x7a ? 13 : 7); break;
        case 0x7b: wait(Q, 0); break;
        case 0x7c: source(s, first); integer = it; delayed = true; break;
        case 0x7d: vi(is); target(t, m); break;
        case 0x7e: vi(is); integer = m ? it : 0; if (it) outputs[writes++] = 128+it; break;
        case 0x7f: vi(is); vi(it); break;
        case 0x80: case 0x81: case 0xa4: target(t, m); break;
        case 0x82: case 0x83: source(s, first); break;
        case 0xa8: case 0xa9: integer = it; break;
        case 0xac: vi(is); break;
        default:
            if (sub >= 0xb0) {
                constexpr uint8_t cycles[] = {10,17,17,23,53,53,11,0,11,17,11,0,28,53,43,0};
                source(s, 15);
                if (cycles[sub-0xb0] || sub == 0xbb) wait(P, cycles[sub-0xb0]);
            }
        }
    }
};

struct Scoreboard {
    std::array<uint8_t, Dependencies::P + 1> remaining{};
    bool operator==(const Scoreboard &) const = default;
    unsigned issue(const Dependencies &deps) {
        unsigned stall = 0;
        for (unsigned i = 0; i < deps.reads; ++i)
            stall = std::max<unsigned>(stall, remaining[deps.inputs[i]]);
        for (auto &ticks : remaining) ticks = ticks > stall ? ticks - stall - 1 : 0;
        for (unsigned i = 0; i < deps.writes; ++i) remaining[deps.outputs[i]] = 3;
        if (deps.latency) remaining[deps.long_unit] = deps.latency - 1;
        return stall;
    }
};
} // namespace cttr::machine::vu
