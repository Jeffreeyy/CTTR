// Runtime execution of vector uploads that did not have a native entry at
// build time. An instruction pair reads both halves before the upper write.
// A branch changes the successor of its delay slot, including at a bank wrap.
#include "vector.hpp"
#include "vector_runtime.hpp"

#include "hw.hpp"
#include "ps2/system.hpp"
#include "ps2/vu_cut.hpp"
#include "vif.hpp"
#include "vu_micro.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace cttr::vectors {
namespace {
constexpr unsigned immediate = 0x80000000u, end_bit = 0x40000000u;
constexpr unsigned mask0 = sizeof(g_vu0_code) - 1, mask1 = sizeof(g_vu1_code) - 1;
constexpr unsigned nop = 0x2ff;

unsigned function(unsigned word) {
    unsigned code = word & 63;
    return code < 60 ? code : 64 + ((word >> 6) & 31) * 4 + (code & 3);
}

struct Fields {
    unsigned d, s, t, lanes;
    explicit Fields(unsigned word)
        : d(word >> 6 & 31), s(word >> 11 & 31), t(word >> 16 & 31), lanes(word >> 21 & 15) {}
};

enum class Math : uint8_t { None, Add, Sub, Mul, Madd, Msub, Max, Min, Abs, Itof, Ftoi, Clip };
enum class Input : uint8_t { Vector, Broadcast, Q, I, Cross };

struct Upper {
    Math op = Math::None;
    Input input = Input::Vector;
    unsigned src, other, dest, mask, param;

    explicit Upper(unsigned word) {
        Fields f(word);
        src = f.s;
        other = f.t;
        mask = f.lanes;
        param = word & 3;
        const unsigned fn = function(word);
        const bool acc = fn >= 64;
        dest = acc ? 32 : f.d;
        if (fn >= 0x50 && fn <= 0x57) {
            constexpr unsigned fractions[] = {0, 4, 12, 15};
            param = fractions[param];
            op = fn < 0x54 ? Math::Itof : Math::Ftoi;
            dest = f.t;
        } else if (fn == 0x5d || fn == 0x5f) {
            dest = f.t;
            op = fn == 0x5d ? Math::Abs : Math::Clip;
        } else if (fn < 0x30 || (fn >= 0x40 && fn < 0x6f && fn != 0x6b)) {
            const unsigned arith = fn & 63;
            if (arith < 0x1c) {
                constexpr Math ops[]{Math::Add, Math::Sub, Math::Madd, Math::Msub, Math::Max, Math::Min, Math::Mul};
                op = ops[arith / 4];
                input = Input::Broadcast;
            } else if (arith < 0x28) {
                constexpr Math ops[]{Math::Mul, Math::Max, Math::Mul, Math::Min,
                                     Math::Add, Math::Madd, Math::Add, Math::Madd,
                                     Math::Sub, Math::Msub, Math::Sub, Math::Msub};
                op = ops[arith - 0x1c];
                input = arith == 0x1c || (arith >= 0x20 && !(arith & 2)) ? Input::Q : Input::I;
            } else if (arith == 0x2e) {
                mask = 14;
                op = acc ? Math::Mul : Math::Msub;
                input = Input::Cross;
            } else {
                constexpr Math ops[]{Math::Add, Math::Madd, Math::Mul, Math::Max,
                                     Math::Sub, Math::Msub, Math::None, Math::Min};
                op = ops[arith - 0x28];
            }
        }
    }

    template<bool Precise>
    uint32_t lane(uint32_t x, uint32_t y, uint32_t acc) const {
        auto product = [](uint32_t a, uint32_t b) {
            if constexpr (Precise) return fp::mul(a, b);
            else return fout(vucut::mul_cut(fin(a), fin(b)));
        };
        auto plus = [](uint32_t a, uint32_t b) {
            if constexpr (Precise) return fp::add(a, b);
            else return fout(vucut::add_cut(fin(a), fin(b)));
        };
        auto minus = [](uint32_t a, uint32_t b) {
            if constexpr (Precise) return fp::sub(a, b);
            else return fout(vucut::sub_cut(fin(a), fin(b)));
        };
        switch (op) {
        case Math::Add:  return plus(x, y);
        case Math::Sub:  return minus(x, y);
        case Math::Mul:  return product(x, y);
        case Math::Madd: return plus(acc, product(x, y));
        case Math::Msub: return minus(acc, product(x, y));
        case Math::Max:  return fp::max(x, y);
        case Math::Min:  return fp::min(x, y);
        case Math::Abs:  return x & fp::kAbs;
        case Math::Itof: return fp::from_fixed(int32_t(x), param);
        case Math::Ftoi: return fp::to_fixed(x, param);
        default:         return 0;
        }
    }

    template<bool Precise>
    Reg128 evaluate(const Vu0Regs &r) const {
        Reg128 value{};
        const auto &a = r.vf[src], &b = r.vf[other];
        if (op == Math::Clip) {
            value.w[0] = clip_value(r, a, b.w[3]);
        } else if (op != Math::None) {
            for (unsigned i = 0; i < 4; ++i) {
                if (!(mask & (8u >> i))) continue;
                unsigned x = a.w[i], y = b.w[i];
                switch (input) {
                case Input::Broadcast: y = b.w[param]; break;
                case Input::Q: y = r.q; break;
                case Input::I: y = r.i; break;
                case Input::Cross: x = a.w[(i + 1) % 3]; y = b.w[(i + 2) % 3]; break;
                case Input::Vector: break;
                }
                value.w[i] = lane<Precise>(x, y, r.acc.w[i]);
            }
        }
        return value;
    }

    void commit(Vu0Regs &r, FlagPipe &pipe, const Reg128 &value, bool need_flags) const {
        if (op == Math::None) return;
        if (op == Math::Clip) {
            r.clip = value.w[0];
            pipe.set_clip(r.clip, pipe.t);
            return;
        }
        if (dest) {
            auto &out = dest == 32 ? r.acc : r.vf[dest];
            for (unsigned i = 0; i < 4; ++i)
                if (mask & (8u >> i)) out.w[i] = value.w[i];
        }
        if (need_flags && op >= Math::Add && op <= Math::Msub) {
            flags(r, value, mask);
            pipe.set_mac(r.mac, r.status);
        }
    }
};

struct Words {
    uint32_t lo, hi;
    bool operator==(const Words &) const = default;
};

Words fetch(const uint8_t *code, uint32_t pc) {
    Words words;
    std::memcpy(&words, code + pc, sizeof words);
    return words;
}

struct Pair {
    Words words;
    Upper upper;
    vu::VfUse use;
    unsigned delayed;
    // Q visibility depends on the path from the current program entry.
    uint32_t q_entry = ~0u;
    uint64_t q_version = 0;
    vu::QRead q = vu::kQDynamic;

    explicit Pair(Words w = {0, nop}) : words(w), upper(w.hi), use(vu::vf_use(w.lo, w.hi)),
        delayed(vu::branch_delay_exempt(w.lo) ? 0u : vu::vi_written_reg(w.lo, w.hi)) {}
};

struct Bank {
    int unit;
    const uint8_t *code;
    uint8_t *data;
    unsigned mask;
    std::vector<Pair> decoded;
    bool flags_read = false;
    uint64_t version = 0;
    unsigned reach_entry = ~0u, lost_runs = 0, unknown = 0;
    std::vector<uint32_t> pcs;

    Bank(int unit, const uint8_t *code, uint8_t *data, unsigned mask)
        : unit(unit), code(code), data(data), mask(mask), decoded((mask + 1) / 8) {}

    void uploaded() {
        ++version;
        flags_read = false;
        reach_entry = ~0u;
        for (unsigned pc = 0; pc <= mask && !flags_read; pc += 8) {
            auto words = fetch(code, pc);
            if (words.hi & immediate) continue;
            const auto op = words.lo >> 25;
            if (op >= 0x14 && op <= 0x1b && op != 0x19) flags_read = true;
        }
    }

    Pair &decode(unsigned pc) {
        auto &pair = decoded[pc / 8];
        // Re-read even literal words excluded from the compiled program key.
        const auto words = fetch(code, pc);
        if (pair.words != words) pair = Pair(words);
        return pair;
    }

    vu::QRead quotient(Pair &pair, unsigned entry, unsigned pc) {
        if (pair.q_version != version || pair.q_entry != entry) {
            if (reach_entry != entry) {
                pcs = reachable(unit, code, entry);
                reach_entry = entry;
            }
            pair.q = vu::q_read_kind(code, mask, pcs, entry, pc);
            pair.q_entry = entry;
            pair.q_version = version;
        }
        return pair.q;
    }
};

// The fallback runs in the caller's floating-point environment. It can send
// packets directly, including a prefix read before later stores have retired.
struct Transfer {
    unsigned wait = 0, address = 0, prefix = 0;
    void finish(int unit) {
        if (wait) vu::kick(unit, address);
        wait = 0;
    }
    void step(int unit) {
        if (!wait) return;
        if (wait == 1) return finish(unit);
        --wait;
        if (prefix) {
            vu::kick(unit | (prefix << vu::kKickHeadShift), address);
            prefix = 0;
        }
    }
    void start(int unit, unsigned at, unsigned latency) {
        finish(unit);
        address = at;
        wait = latency;
        prefix = vu::kick_head(latency);
    }
};

struct Execution {
    Bank &bank;
    Vu0Regs &r;
    unsigned entry;
    FlagPipe pipe;
    uint32_t vectors[32][4]{}, integers[16]{};
    Transfer transfer;
    BranchReads reads;
    unsigned poll_branch = ~0u, poll_step = 0;

    Execution(Bank &bank, unsigned entry) : bank(bank), r(vu::regs(bank.unit)), entry(entry) {
        pipe.start(r);
    }

    void issue(Pair &pair, unsigned pc) {
        const auto &use = pair.use;
        pipe.t = vu::issue_cycle(use, pipe.t + 1, vectors, integers, pipe.q_ready, pipe.p_ready);
        vu::retire(use, pipe.t, vectors, integers);
        if (use.p_set) pipe.p_ready = pipe.t + use.p_set;
        if (pipe.q_pending && vu::reads_q(pair.words.hi)) {
            auto kind = bank.quotient(pair, entry, pc);
            if (kind == vu::kQNew) pipe.flush_q(r);
            if (kind == vu::kQDynamic) pipe.sync_q(r);
        }
    }

    void integer(unsigned index, unsigned value) {
        if (index) r.vi[index] = uint16_t(value);
    }

    // SQ addresses through the second field. Integer stores, loads and
    // vector loads address through the first. Only the data address wraps.
    void memory(unsigned op, const Fields &f, int offset) {
        const unsigned s = f.s & 15, t = f.t & 15;
        const unsigned base = op == 1 ? t : s;
        const unsigned at = (r.vi[base] + offset) & (bank.mask >> 4);
        auto *p = bank.data + 16 * at;
        for (unsigned i = 0; i < 4; ++i) {
            if (!(f.lanes & (8 >> i))) continue;
            auto *part = p + i * 4;
            if (op == 0) {
                if (f.t) std::memcpy(&r.vf[f.t].w[i], part, 4);
            } else if (op == 1) {
                std::memcpy(part, &r.vf[f.s].w[i], 4);
            } else if (op == 4) {
                integer(t, load_half(part));
                return;
            } else {
                const uint32_t value = r.vi[t];
                std::memcpy(part, &value, 4);
            }
        }
    }

    void unknown(unsigned word, unsigned pc) {
        if (bank.unknown++ < 16)
            std::fprintf(stderr, "[cttr-vu] unknown VU%d lower %08X at %04X\n", bank.unit, word, pc);
    }

    void log_registers(const char *tag) const {
        auto digest = [](const void *bytes, size_t count) {
            uint32_t hash = 2166136261u;
            auto *p = static_cast<const uint8_t *>(bytes);
            while (count--) hash = (hash ^ *p++) * 16777619u;
            return hash;
        };
        std::fprintf(stderr, "[%s] frame %llu addr %04X code %08X data %08X vf %08X vi", tag,
                     static_cast<unsigned long long>(frame_count()), entry, digest(bank.code, 4096),
                     digest(bank.data, 4096), digest(r.vf, sizeof r.vf));
        for (auto v : r.vi) std::fprintf(stderr, " %04X", unsigned(v));
        std::fprintf(stderr, " q %08X i %08X r %08X mac %04X st %03X clip %06X acc %08X\n",
                     r.q, r.i, r.r, r.mac, r.status, r.clip, digest(&r.acc, sizeof r.acc));
    }

    void special(uint32_t word, const Fields &f, unsigned pc) {
        const unsigned op = function(word);
        const unsigned s = f.s & 15, t = f.t & 15, d = f.d & 15;
        const unsigned a = r.vi[s], b = r.vi[t];
        const unsigned component = f.lanes & 3;
        const uint32_t x = r.vf[f.s].w[component], y = r.vf[f.t].w[f.lanes >> 2];
        auto fill = [&](uint32_t value) {
            if (f.t)
                for (unsigned i = 0; i < 4; ++i)
                    if (f.lanes & (8u >> i)) r.vf[f.t].w[i] = value;
        };
        switch (op) {
        case 0x30: integer(d, a + b); break;
        case 0x31: integer(d, a - b); break;
        case 0x32: integer(t, a + ((f.d ^ 16) - 16)); break;
        case 0x34: integer(d, a & b); break;
        case 0x35: integer(d, a | b); break;
        case 0x70: vu::move(r, f.lanes, f.t, f.s); break;
        case 0x71: vu::mr32(r, f.lanes, f.t, f.s); break;
        case 0x74: case 0x75: case 0x76: case 0x77: {
            const unsigned base = op & 1 ? t : s;
            if (op & 2) integer(base, r.vi[base] - 1);
            memory(op & 1, f, 0);
            if (!(op & 2)) integer(base, r.vi[base] + 1);
            break;
        }
        case 0x78: case 0x79: case 0x7a: {
            auto old = pipe.begin_q(r);
            if (op == 0x78) vu::div(r, x, y);
            if (op == 0x79) vu::sqrt(r, y);
            if (op == 0x7a) vu::rsqrt(r, x, y);
            pipe.end_q(r, old, op == 0x7a ? 13 : 7);
            break;
        }
        case 0x7b: pipe.flush_q(r); break;
        case 0x7c: integer(t, x); break;
        case 0x7d: fill(uint32_t(int16_t(a))); break;
        case 0x7e: case 0x7f: memory(4 + (op & 1), f, 0); break;
        case 0x80: r.r = vu::rand_next(r.r); fill(r.r | fp::kOne); break;
        case 0x81: fill((r.r & 0x7fffff) | fp::kOne); break;
        case 0x82: r.r = x & 0x7fffff; break;
        case 0x83: r.r = (r.r ^ x) & 0x7fffff; break;
        case 0xa4: fill(r.p); break;
        case 0xa8: integer(t, bank.unit ? vu::top() : 0); break;
        case 0xa9: integer(t, vu::itop(bank.unit)); break;
        case 0xbb: break; // WAITP has already stalled issue().
        default:
            if ((op >= 0xb0 && op <= 0xb6) || (op >= 0xb8 && op <= 0xbe))
                efu(r, op - 64, f.s, component);
            else unknown(word, pc);
        }
    }

    void lower(unsigned word, unsigned pc) {
        Fields f(word);
        const unsigned op = word >> 25, s = f.s & 15, t = f.t & 15;
        const unsigned a = r.vi[s], imm = (word & 2047) | (word >> 10 & 0x7800);
        const unsigned clip = word & 0xffffff, status = imm & 4095;
        switch (op) {
        case 0: case 1: case 4: case 5: memory(op, f, int(word & 2047) - int((word & 1024) << 1)); break;
        case 8: integer(t, a + imm); break;
        case 9: integer(t, a - imm); break;
        case 0x10: integer(1, (pipe.clip() & 0xffffff) == clip); break;
        case 0x11: r.clip = clip; pipe.set_clip(clip, pipe.t - 4); break;
        case 0x12: integer(1, (pipe.clip() & clip) != 0); break;
        case 0x13: integer(1, ((pipe.clip() | clip) & 0xffffff) == 0xffffff); break;
        case 0x14: integer(t, (pipe.status() & 4095) == status); break;
        case 0x15: break; // FSSET follows the upper flag write.
        case 0x16: integer(t, pipe.status() & status); break;
        case 0x17: integer(t, (pipe.status() & 4095) | status); break;
        case 0x18: integer(t, (pipe.mac() & 65535) == a); break;
        case 0x1a: integer(t, pipe.mac() & a); break;
        case 0x1b: integer(t, pipe.mac() | a); break;
        case 0x1c: integer(t, pipe.clip() & 4095); break;
        case 0x40: special(word, f, pc); break;
        default: unknown(word, pc);
        }
    }

    bool branch(unsigned word, unsigned pc, unsigned &target) {
        const unsigned op = word >> 25, s = word >> 11 & 15, t = word >> 16 & 15;
        const uint16_t left = reads.get(r, s);
        bool taken;
        switch (op) {
        case 0x20: case 0x21: taken = true; break;
        case 0x24: case 0x25:
            target = (8 * r.vi[s]) & bank.mask;
            if (op == 0x25) integer(t, pc / 8 + 2);
            if (bank.unit || op == 0x25) observe(bank.unit, target);
            return true;
        case 0x28: taken = left == reads.get(r, t); break;
        case 0x29: taken = left != reads.get(r, t); break;
        case 0x2c: taken = int16_t(left) < 0; break;
        case 0x2d: taken = int16_t(left) > 0; break;
        case 0x2e: taken = int16_t(left) <= 0; break;
        case 0x2f: taken = int16_t(left) >= 0; break;
        default: return false;
        }
        if (op == 0x21) integer(t, pc / 8 + 2);
        if (taken) target = (pc + 8 + 8 * (word & 2047)) & bank.mask;
        return taken;
    }

    // A branch may still see a delayed integer write on its first trip
    // around a loop. A repeated, side-effect-free loop can wait for the EE.
    bool polling(unsigned pc, unsigned target, unsigned step) {
        const auto distance = (pc - target) & bank.mask;
        if (distance != 0 && distance != 16) return false;
        const bool repeat = pc == poll_branch && step - poll_step == distance / 8 + 2;
        poll_step = step;
        poll_branch = pc;
        if (!repeat) return false;
        const auto mask = poll_mask(bank.code, target);
        if (!mask) return false;
        pipe.flush_q(r);
        r.tpc = target;
        vu::vu0_yield(mask);
        return true;
    }

    template<bool Precise>
    void run() {
        const int unit = bank.unit;
        const unsigned mask = bank.mask;
        static const bool trace_zero = std::getenv("PS2_VU0_LOG") != nullptr;
        if (!unit && trace_zero) log_registers("vu0call");
        if (!vif::lost_stream(unit)) bank.lost_runs = 0;
        const unsigned budget = bank.lost_runs < 4 ? 1'000'000 : 32'768;
        unsigned pc = entry, next = (pc + 8) & mask;
        bool ending = false;
        for (unsigned step = 0; step < budget; ++step) {
            if (!(step & 255) && vu::stopped()) return;
            auto &pair = bank.decode(pc);
            const auto [lo, hi] = pair.words;
            issue(pair, pc);
            const auto result = pair.upper.evaluate<Precise>(r);
            const auto prev = r.vi[pair.delayed];
            unsigned successor = (next + 8) & mask;
            const bool literal = hi & immediate;
            const bool kick = !literal && vu::is_xgkick(lo);
            if (literal) {
                r.i = lo;
            } else if (kick) {
                const auto delay = next == ((pc + 8) & mask) ? vu::kick_delay(bank.code, mask, pc) : 1;
                transfer.start(unit, r.vi[lo >> 11 & 15], delay);
            } else if (vu::is_branch(lo)) {
                if (branch(lo, pc, successor) && !unit && !ending && next == ((pc + 8) & mask)
                    && polling(pc, successor, step)) return;
            } else {
                lower(lo, pc);
            }
            if (!kick) transfer.step(unit);
            if (pair.delayed) reads.write(pair.delayed, prev);
            else reads.reg = 0;
            pair.upper.commit(r, pipe, result, Precise || bank.flags_read);
            if (!literal && (lo >> 25) == 0x15) {
                r.status = (r.status & 63) | (lo & 0x7c0) | (lo >> 10 & 0x800);
                pipe.force_mac(r.mac, r.status);
            }
            r.vf[0] = {};
            r.vf[0].w[3] = fp::kOne;
            r.vi[0] = 0;
            if (ending) {
                transfer.finish(unit);
                if (!unit && trace_zero) log_registers("vu0ret");
                pipe.flush_q(r);
                r.tpc = next;
                return;
            }
            ending = hi & end_bit;
            pc = next;
            next = successor;
        }
        if (vif::lost_stream(unit) && ++bank.lost_runs > 4) return;
        std::fprintf(stderr, "[vu%d] program at 0x%04X did not end (pc %04X)\n", unit, entry, pc);
        if (std::getenv("PS2_VU_TRACE_STUCK")) {
            for (auto v : r.vi) std::fprintf(stderr, " %04X", unsigned(v));
            std::fputc('\n', stderr);
            for (int delta = -24; delta <= 32; delta += 8) {
                auto at = (pc + delta) & mask;
                auto words = fetch(bank.code, at);
                std::fprintf(stderr, "[vu%d] %04X %08X %08X\n", unit, at, words.hi, words.lo);
            }
        }
    }
};
}  // namespace

bool execute_pairs(int unit, uint32_t pc, bool precise, bool changed) {
    // All cached decode state belongs to one unit. The VU1 worker can
    // interpret an upload without touching the EE thread's VU0 state.
    static Bank zero(0, g_vu0_code, g_vu0_mem, mask0);
    static Bank one(1, g_vu1_code, g_vu1_mem, mask1);
    auto &bank = unit ? one : zero;
    if (changed) bank.uploaded();
    Execution call(bank, pc & bank.mask & ~7u);
    if (precise) call.run<true>();
    else call.run<false>();
    return bank.flags_read;
}
}  // namespace cttr::vectors
