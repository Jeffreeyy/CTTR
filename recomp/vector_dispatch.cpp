#include "machine.hpp"
#include "vector_runtime.hpp"


#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <unordered_set>
#include <utility>

namespace cttr::vectors {
namespace {
namespace fs = std::filesystem;
RecordingSink sink;
namespace vu = cttr::machine::vu;
using cttr::machine::Vu0Regs;
using Count = unsigned long long;

bool enabled(const char *name) { return std::getenv(name) != nullptr; }

// The file name is part of the interface to the next offline build.
// Index the folder lazily, only when we encounter an unknown routine.
struct Recordings {
    fs::path directory;
    bool indexed = false;
    std::unordered_set<uint64_t> seen;

    void write(int unit, uint32_t pc, uint64_t key, const uint8_t *code) {
        const bool callback = unit && sink;
        if (!callback && directory.empty()) return;
        std::error_code error;
        if (!callback && !indexed) {
            fs::create_directories(directory, error);
            if (error) {
                std::fprintf(stderr, "[cttr-vu] cannot create VU%d recording directory\n", unit);
                directory.clear();
                return;
            }
            // Relocated VU1 programs have one key no matter where first seen.
            // VU0 keys already include their entry.
            for (fs::directory_iterator it(directory, error), end; !error && it != end; it.increment(error)) {
                const auto utf8 = it->path().filename().u8string();
                const std::string name(utf8.begin(), utf8.end());
                if (name.size() != 25 || name[16] != '_' || !name.ends_with(".bin")) continue;
                uint64_t id;
                auto parsed = std::from_chars(name.data(), name.data() + 16, id, 16);
                if (parsed.ec == std::errc{} && parsed.ptr == name.data() + 16) seen.insert(id);
            }
            indexed = true;
        }
        if (!seen.insert(key).second) return;
        char name[32];
        std::snprintf(name, sizeof name, "%016llX_%04X.bin", Count(key), pc);
        if (callback) {
            sink(name, code, 16384);
            return;
        }
        const auto path = directory / name;
        if (fs::exists(path, error) || error) return;
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char *>(code), unit ? 16384 : 4096);
        file.close();
        if (!file) std::fprintf(stderr, "[cttr-vu] failed to write %s\n", name);
    }
};

struct Unit {
    Programs programs;
    Recordings recordings;
    bool forced = false, verify = false, stats = false;
    bool interpreter_stale = true;
    Count native = 0, fallback = 0, checked = 0, mismatches = 0;
    explicit Unit(int unit) : programs(unit) {}
};
Unit vu0(0), vu1(1);
Binding active;
std::atomic<uint64_t> interpreted{0};
bool trace, exact, trace_runs;
Count jumps, checked_jumps, sample_at = 64;

// PS2_VU_TIME counts native VU1 execution alone. The EE may ask for the
// final report while the VU worker is finishing a program.
struct Timings {
    struct Row { Count calls = 0, ticks = 0; };
    using Clock = std::chrono::steady_clock;
    std::mutex lock;
    std::unordered_map<uint64_t, Row> rows;
    size_t limit = 0;
    Count first = 0;
    Clock::time_point start;

    static Count now() {
#if defined(__x86_64__) || defined(__i386__)
        return __builtin_ia32_rdtsc();
#else
        return Clock::now().time_since_epoch().count();
#endif
    }

    void add(uint64_t key, Count begin) {
        const auto elapsed = now() - begin;
        std::lock_guard guard(lock);
        if (rows.empty()) {
            first = begin;
            start = Clock::now();
        }
        auto &row = rows[key];
        ++row.calls;
        row.ticks += elapsed;
    }

    void report() {
        std::lock_guard guard(lock);
        if (rows.empty()) return;
        const double ns = std::chrono::duration<double, std::nano>(Clock::now() - start).count();
        const double rate = ns > 0 ? (now() - first) / ns : 0;
        std::vector<std::pair<uint64_t, Row>> ranked(rows.begin(), rows.end());
        std::sort(ranked.begin(), ranked.end(), [](const auto &a, const auto &b) {
            return a.second.ticks > b.second.ticks;
        });
        Row all;
        for (auto &item : ranked) {
            all.calls += item.second.calls;
            all.ticks += item.second.ticks;
        }
        std::fprintf(stderr, "[vu-time] %zu programs, %llu calls, %llu ticks in compiled programs (%.3f ticks per nanosecond of run time)\n",
                     rows.size(), all.calls, all.ticks, rate);
        for (size_t i = 0; i < std::min(limit, ranked.size()); ++i) {
            auto [key, row] = ranked[i];
            std::fprintf(stderr, "[vu-time] %016llX calls %llu ticks %llu (%llu per call)\n",
                         Count(key), row.calls, row.ticks, row.ticks / row.calls);
        }
    }
} timings;

// Report from the EE thread even when the detached VU1 worker is draining.
// Only publish at the end of an entire chain, and only for diagnostic runs.
struct Published {
    std::atomic<Count> native{}, fallback{}, transfers{}, checked{}, mismatches{}, exits{};
    void update() {
        native.store(vu1.native, std::memory_order_relaxed);
        fallback.store(vu1.fallback, std::memory_order_relaxed);
        transfers.store(jumps, std::memory_order_relaxed);
        checked.store(vu1.checked, std::memory_order_relaxed);
        mismatches.store(vu1.mismatches, std::memory_order_relaxed);
        exits.store(checked_jumps, std::memory_order_relaxed);
    }
} totals;

bool same(const Vu0Regs &a, const Vu0Regs &b, bool flags) {
    return !std::memcmp(a.vf, b.vf, sizeof a.vf) && !std::memcmp(a.vi, b.vi, sizeof a.vi)
        && !std::memcmp(&a.acc, &b.acc, sizeof a.acc)
        && a.q == b.q && a.p == b.p && a.i == b.i && a.r == b.r && a.clip == b.clip
        && a.cmsar0 == b.cmsar0 && a.tpc == b.tpc
        && (!flags || (a.mac == b.mac && a.status == b.status));
}

template<size_t Size> struct Snapshot {
    Vu0Regs regs;
    std::array<uint8_t, Size> data;
    Snapshot(const Vu0Regs &r, const uint8_t *mem) : regs(r) {
        std::memcpy(data.data(), mem, Size);
    }
    void restore(Vu0Regs &r, uint8_t *mem) const {
        r = regs;
        std::memcpy(mem, data.data(), Size);
    }
};

void check_zero(Binding binding, Vu0Regs &regs, uint32_t pc) {
    auto mem = cttr::machine::g_vu0_mem;
    Snapshot<4096> before(regs, mem);
    regs.tpc = pc;
    binding.run(regs, mem, cttr::machine::g_vu0_code, pc);
    Snapshot<4096> result(regs, mem);
    before.restore(regs, mem);
    interpret(0, pc, true);
    ++vu0.checked;
    if (!same(regs, result.regs, true) || std::memcmp(result.data.data(), mem, 4096)) {
        ++vu0.mismatches;
        vu0.programs.reject(binding.key);
        std::fprintf(stderr, "[vu0-check] key %016llX entry %04X mismatch, disabling native routine\n",
                     Count(binding.key), pc);
    }
    // Leave the independently executed reference result installed.
}

void execute_zero(uint32_t pc) {
    if (vu::vu0_polling()) return;
    auto binding = vu0.programs.find(cttr::machine::g_vu0_code, pc);
    if (!binding.run) vu0.recordings.write(0, pc, binding.key, cttr::machine::g_vu0_code);
    if (!binding.run || vu0.forced) {
        ++vu0.fallback;
        interpret(0, pc, true);
        return;
    }
    ++vu0.native;
    auto &regs = vu::regs(0);
    if (vu0.verify) return check_zero(binding, regs, pc);
    regs.tpc = pc;
    binding.run(regs, cttr::machine::g_vu0_mem, cttr::machine::g_vu0_code, pc);
}

void execute_one(uint32_t pc, bool allow_check);

void check_one(Binding binding, Vu0Regs &regs, uint32_t pc) {
    // Include every remaining native jump in this sample. The reference
    // interpreter then starts at the same PC and walks the whole chain with
    // GIF output suppressed so every packet is sent exactly once.
    auto mem = cttr::machine::g_vu1_mem;
    Snapshot<16384> before(regs, mem);
    std::vector<uint32_t> sent, expected;
    vu::comparison(&sent, false);
    auto next = binding.run(regs, mem, cttr::machine::g_vu1_code, pc);
    if (next != Done) {
        ++checked_jumps;
        ++jumps;
        execute_one(next, false);
    }
    Snapshot<16384> result(regs, mem);
    before.restore(regs, mem);
    vu::comparison(&expected, true);
    const bool flags = interpret(1, pc, false);
    vu::comparison(nullptr, false);
    ++vu1.checked;
    // The fast interpreter skips MAC and status when the uploaded code
    // never reads them. All other architectural registers are compared.
    const bool registers = same(regs, result.regs, flags);
    const bool memory = !std::memcmp(result.data.data(), mem, 16384);
    if (!registers || !memory || sent != expected) {
        if (++vu1.mismatches <= 20)
            std::fprintf(stderr, "[vu-check] key %016llX entry %04X mismatch regs %d memory %d packets %d\n",
                         Count(binding.key), pc, !registers, !memory, sent != expected);
    }
    result.restore(regs, mem);
}

void execute_one(uint32_t pc, bool allow_check) {
    auto &regs = vu::regs(1);
    unsigned transfers = 0;
    for (;;) {
        vu::g_trace_vu1_pc = pc;
        if (trace_runs) std::fprintf(stderr, "[vu1-run] pc %X\n", pc);
        active = (exact || vu1.forced) ? Binding{} : vu1.programs.find(cttr::machine::g_vu1_code, pc);
        if (!active.run) {
            ++vu1.fallback;
            interpreted.fetch_add(1, std::memory_order_relaxed);
            if (!exact && !vu1.forced) vu1.recordings.write(1, pc, active.key, cttr::machine::g_vu1_code);
            interpret(1, pc, exact);
            return;
        }
        ++vu1.native;
        if (vu1.verify && allow_check && vu1.native >= sample_at) {
            sample_at = vu1.native + 64;
            return check_one(active, regs, pc);
        }
        const auto start = timings.limit ? Timings::now() : 0;
        auto next = active.run(regs, cttr::machine::g_vu1_mem, cttr::machine::g_vu1_code, pc);
        if (timings.limit) timings.add(active.key, start);
        if (next == Done) return;
        ++jumps;
        // Indirect loops cross function boundaries. Bound them independently
        // of the backwards branches inside a generated routine.
        if (++transfers >= 1000000) {
            std::fprintf(stderr, "[cttr-vu] VU1 transfer limit at %04X\n", pc);
            return;
        }
        if (!(transfers & 255) && cttr::machine::halted()) return;
        pc = next & 0x3ff8;
    }
}
}  // namespace

void record_to(std::filesystem::path zero, std::filesystem::path one, RecordingSink callback) {
    vu0.recordings = {std::move(zero)};
    vu1.recordings = {std::move(one)};
    sink = std::move(callback);
}

void install(std::span<const Program> table) {
    vu0.programs.install(table);
    vu1.programs.install(table);
    vu0.verify = enabled("PS2_VU0_VERIFY");
    vu1.verify = enabled("PS2_VU_CHECK");
    vu0.stats = enabled("PS2_VU0_STATS");
    vu1.stats = enabled("PS2_VU_COUNT");
    vu0.forced = enabled("PS2_VU0_INTERPRET");
    vu1.forced = enabled("PS2_VU_INTERPRET");
    exact = enabled("PS2_VU_EXACT");
    const auto *timing = std::getenv("PS2_VU_TIME");
    timings.limit = timing ? std::max(12L, std::atol(timing)) : 0;
    trace_runs = enabled("PS2_TRACE_VU1RUN");
    trace = enabled("CTTR_RECOMP_TRACE");
    std::fprintf(stderr, "[vu] compiled in: %zu VU1 programs, %zu VU0 programs\n",
                 vu1.programs.size(), vu0.programs.size());
    if (vu0.forced || vu1.forced || exact)
        std::fprintf(stderr, "[cttr-vu] forced interpreter VU0=%d VU1=%d exact=%d\n",
                     vu0.forced, vu1.forced, exact);
}

void report() {
    if (timings.limit) timings.report();
    if (trace)
        std::fprintf(stderr, "[cttr-vu] vu0_native=%llu vu0_fallback=%llu vu1_native=%llu vu1_fallback=%llu jumps=%llu\n",
                     vu0.native, vu0.fallback, totals.native.load(), totals.fallback.load(), totals.transfers.load());
    if (vu0.verify || vu0.stats)
        std::fprintf(stderr, "[vu0] compiled %llu interpreted %llu checked %llu mismatches %llu\n",
                     vu0.native, vu0.fallback, vu0.checked, vu0.mismatches);
    if (vu1.stats)
        std::fprintf(stderr, "[vu1] compiled %llu interpreted %llu\n", totals.native.load(), totals.fallback.load());
    if (vu1.verify)
        std::fprintf(stderr, "[vu-check-summary] sampled %llu calls, %llu mismatches (%llu indirect exits)\n",
                     totals.checked.load(), totals.mismatches.load(), totals.exits.load());
}

void invalidate(int unit) {
    auto &state = unit ? vu1 : vu0;
    state.programs.changed();
    state.interpreter_stale = true;
}

bool interpret(int unit, uint32_t pc, bool precise) {
    // Code uploads and state loads only mark this unit dirty. Let the
    // interpreter rebuild its analysis on the first miss or verification.
    auto &state = unit ? vu1 : vu0;
    return execute_pairs(unit, pc, precise, std::exchange(state.interpreter_stale, false));
}
Binding current() { return active; }

bool observe(int unit, uint32_t address) {
    auto &state = unit ? vu1 : vu0;
    const auto *code = unit ? cttr::machine::g_vu1_code : cttr::machine::g_vu0_code;
    auto pc = address & (unit ? 0x3ff8u : 0xff8u);
    auto binding = state.programs.find(code, pc);
    if (!binding.run) state.recordings.write(unit, pc, binding.key, code);
    return binding.run != nullptr;
}
}  // namespace cttr::vectors

namespace cttr::machine::vu {
// Entry points used by VIF and the EE's VCALLMS instruction.
void run(int unit, uint32_t address) {
    using namespace cttr::vectors;
    if (!unit) return execute_zero(address & 0xff8);
    execute_one(address & 0x3ff8, true);
    if (trace || vu1.stats || vu1.verify) totals.update();
}

uint64_t interpreted_calls() {
    return cttr::vectors::interpreted.load(std::memory_order_relaxed);
}
}  // namespace cttr::machine::vu
