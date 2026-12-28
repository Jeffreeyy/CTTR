#include "hw.hpp"
#include "iop/sif.hpp"
#include "ipu/ipu.hpp"
#include "kernel.hpp"
#include "vu_micro.hpp"
#include "bus.hpp"
#include "platform/system.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace cttr::machine {

// A watchpoint for porting work: PS2_WATCH=base,len makes every write into
// that range of main memory print itself, guest store or bulk copy, with the
// frame and the cpu state at the time.
bool g_watch_on = false;
std::uint32_t g_watch_base = 0, g_watch_end = 0;

void init_watch() {
    if (const char *spec = std::getenv("PS2_WATCH")) {
        std::uint32_t base = 0, len = 0;
        if (std::sscanf(spec, "%x,%x", &base, &len) == 2 && len) {
            // a scratchpad range (0x70000000..0x70003FFF) stays as it is: its stores carry that address
            g_watch_base = (base >> 14) == (kScratchpadBase >> 14) ? base : base & (kRamSize - 1);
            g_watch_end = g_watch_base + len;
            g_watch_on = true;
            std::fprintf(stderr, "[watch] writes to 0x%08X..0x%08X will print\n", g_watch_base, g_watch_end);
        }
    }
}

namespace {

constexpr const char *kRegisterNames[32] = {"zero", "at", "v0", "v1", "a0", "a1", "a2", "a3", "t0", "t1", "t2", "t3", "t4", "t5", "t6", "t7",
                                            "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "t8", "t9", "k0", "k1", "gp", "sp", "fp", "ra"};

// The return addresses found on the stack, innermost first (a word that points just behind a jal/jalr counts): the guest's call
// chain. The scan is a guess: a left-over value on the stack can look like a return address.
std::string return_addresses(std::uint32_t bytes) {
    std::string out;
    const std::uint32_t sp = g_cpu.r[29].w[0];
    for (std::uint32_t off = 0; off < bytes && (sp & (kRamSize - 1)) + off + 4 <= kRamSize; off += 4) {
        std::uint32_t v, before;
        std::memcpy(&v, g_ram + ((sp + off) & (kRamSize - 1)), 4);
        if (v < 0x100000u || v >= 0x800000u || (v & 3u)) continue;
        std::memcpy(&before, g_ram + (v - 8), 4);
        const bool jal = (before >> 26) == 3u, jalr = (before >> 26) == 0u && (before & 0x3Fu) == 9u;
        if (!jal && !jalr) continue;
        char b[48];
        std::snprintf(b, sizeof b, " [sp+%X]=%08X%s", off, v, jal ? "" : "(jalr)");
        out += b;
    }
    return out;
}

// PS2_WATCH_REGS=2: what drives a loop that writes into the watched range again and again (a drawing list that outgrows its buffer).
// The first write prints all registers, the call chain, the threads and the interrupts. Every later write of the same value from the
// same place (pc, ra, sp) is the next turn of that loop: registers, main memory outside the range and the scratchpad are compared
// with the turn before, and what changed is printed. What moves in every turn is the loop's counter or pointer; when nothing but the
// place written to moves, the loop's end does not depend on memory (it waits for a register, or its test can never become true).
// The single writes are not printed. Emulation thread only.
constexpr int kLoopTurns = 8;
constexpr std::size_t kLoopWords = 24;

struct LoopView {
    int turns = -1;  // -1: no write yet
    std::uint32_t pc = 0, ra = 0, sp = 0, value = 0, at = 0;
    std::uint32_t regs[32] = {};
    std::vector<std::uint8_t> memory;   // main memory, then the scratchpad, as they were at the last turn
    std::vector<std::uint32_t> always;  // addresses that changed in every turn so far
    std::uint32_t always_regs = ~0u;
};

std::string loop_place(std::uint32_t address, std::uint32_t sp) {
    char b[48];
    if (address >= sp && address - sp < 0x1000u) std::snprintf(b, sizeof b, "%08X [sp+%X]", address, address - sp);
    else std::snprintf(b, sizeof b, "%08X", address);
    return b;
}

void loop_hit(std::uint32_t a, std::uint32_t v) {
    static LoopView l;
    if (l.turns >= kLoopTurns) return;
    const std::uint32_t pc = g_cpu.pc, ra = g_cpu.r[31].w[0], sp = g_cpu.r[29].w[0];
    const auto remember = [&] {
        l.at = a;
        for (int i = 0; i < 32; ++i) l.regs[i] = g_cpu.r[i].w[0];
        std::memcpy(l.memory.data(), g_ram, kRamSize);
        std::memcpy(l.memory.data() + kRamSize, g_spr, kScratchpadSize);
    };
    if (l.turns < 0) {
        l.turns = 0;
        l.pc = pc, l.ra = ra, l.sp = sp, l.value = v;
        std::fprintf(stderr, "[loop] first write, frame %llu: %08X = %08X, pc 0x%08X ra 0x%08X\n[loop]  ", static_cast<unsigned long long>(frame_count()), a, v, pc, ra);
        for (int i = 1; i < 32; ++i) std::fprintf(stderr, " %s=%08X%s", kRegisterNames[i], g_cpu.r[i].w[0], i % 8 == 7 && i != 31 ? "\n[loop]  " : "");
        std::fprintf(stderr, "\n[loop] return addresses on the stack, innermost first:%s\n", return_addresses(0x2000).c_str());
        std::fprintf(stderr, "[loop] threads:\n%s%s[loop] interrupts:\n%s", kernel::thread_report().c_str(), sif::open_calls_text().c_str(),
                     kernel::interrupt_report("    ").c_str());
        l.memory.resize(kRamSize + kScratchpadSize);
        remember();
        return;
    }
    if (pc != l.pc || ra != l.ra || sp != l.sp || v != l.value) return;
    ++l.turns;
    std::fprintf(stderr, "[loop] turn %d, frame %llu: the same write at %08X (%+d bytes)\n", l.turns, static_cast<unsigned long long>(frame_count()), a,
                 static_cast<std::int32_t>(a - l.at));
    std::string text;
    std::uint32_t moved = 0;
    char b[80];
    for (int i = 1; i < 32; ++i) {
        if (l.regs[i] == g_cpu.r[i].w[0]) continue;
        moved |= 1u << i;
        std::snprintf(b, sizeof b, " %s %08X->%08X", kRegisterNames[i], l.regs[i], g_cpu.r[i].w[0]);
        text += b;
    }
    l.always_regs &= moved;
    std::fprintf(stderr, "[loop]   registers:%s\n", text.empty() ? " none changed" : text.c_str());
    std::vector<std::uint32_t> changed;
    text.clear();
    const auto compare = [&](const std::uint8_t *now, const std::uint8_t *before, std::uint32_t bytes, std::uint32_t base) {
        constexpr std::uint32_t kPage = 4096;
        for (std::uint32_t page = 0; page < bytes; page += kPage) {
            if (!std::memcmp(now + page, before + page, kPage)) continue;
            for (std::uint32_t k = page; k < page + kPage; k += 4) {
                const std::uint32_t address = base + k;
                if (address >= g_watch_base && address < g_watch_end) continue;
                std::uint32_t is, was;
                std::memcpy(&is, now + k, 4);
                std::memcpy(&was, before + k, 4);
                if (is == was) continue;
                changed.push_back(address);
                if (changed.size() > kLoopWords) continue;
                std::snprintf(b, sizeof b, " %s %08X->%08X", loop_place(address, sp).c_str(), was, is);
                text += b;
            }
        }
    };
    compare(g_ram, l.memory.data(), kRamSize, 0);
    compare(g_spr, l.memory.data() + kRamSize, kScratchpadSize, kScratchpadBase);
    std::fprintf(stderr, "[loop]   memory outside the range, %zu words changed%s:%s\n", changed.size(), changed.size() > kLoopWords ? ", the first ones" : "",
                 text.empty() ? " none" : text.c_str());
    if (l.turns == 1) l.always = std::move(changed);
    else std::erase_if(l.always, [&](std::uint32_t x) { return !std::binary_search(changed.begin(), changed.end(), x); });
    if (l.turns < kLoopTurns) {
        remember();
        return;
    }
    text.clear();
    for (int i = 1; i < 32; ++i)
        if (l.always_regs >> i & 1u) text += std::string(" ") + kRegisterNames[i];
    for (std::size_t i = 0; i < l.always.size() && i < kLoopWords; ++i) text += " " + loop_place(l.always[i], sp);
    std::fprintf(stderr, "[loop] changed in each of the %d turns:%s\n", kLoopTurns, text.empty() ? " nothing" : text.c_str());
    l.memory = {};
}

}  // namespace

void watch_write(uint32_t a, uint32_t v) {
    if (a < g_watch_base || a >= g_watch_end) return;
    constexpr const char *via = "store";
    static const char *const setting = std::getenv("PS2_WATCH_REGS");
    static const bool loop = setting && !std::strcmp(setting, "2");
    if (loop) return loop_hit(a, v);
    const std::uint8_t *at = (a < kRamSize) ? g_ram + a : ((a >> 14) == (kScratchpadBase >> 14) ? g_spr + (a & (kScratchpadSize - 1)) : nullptr);
    std::uint32_t was = 0;
    if (at) std::memcpy(&was, at, std::min(4u, a < kRamSize ? kRamSize-a : kScratchpadBase+kScratchpadSize-a));
    std::fprintf(stderr, "[watch] frame %llu: write %08X = %08X (was %08X) via %s, pc 0x%08X ra 0x%08X\n",
                 static_cast<unsigned long long>(frame_count()), a, v, was, via, g_cpu.pc, g_cpu.r[31].w[0]);
    static const bool regs = setting != nullptr;  // PS2_WATCH_REGS=1: also a0-a3, s0-s7 and sp at each write
    if (regs) {
        std::fprintf(stderr, "[watch]   a0-a3");
        for (int i = 4; i < 8; ++i) std::fprintf(stderr, " %08X", g_cpu.r[i].w[0]);
        std::fprintf(stderr, " s0-s7");
        for (int i = 16; i < 24; ++i) std::fprintf(stderr, " %08X", g_cpu.r[i].w[0]);
        std::fprintf(stderr, " sp %08X\n", g_cpu.r[29].w[0]);
    }
}

void watch_span(std::uint32_t a, std::uint32_t n, const char *via) {
    if (!g_watch_on) return;
    const std::uint32_t s = a & (kRamSize - 1), e = s + std::min(n, kRamSize - s);
    if (e <= g_watch_base || s >= g_watch_end) return;
    for (std::uint32_t k = s & ~3u; k < e; k += 4) {
        if (k < g_watch_base || k + 4 > g_watch_end) continue;
        std::uint32_t v;
        std::memcpy(&v, g_ram + k, 4);
        std::fprintf(stderr, "[watch] frame %llu: span from %08X: word %08X = %08X via %s, pc 0x%08X\n",
                     static_cast<unsigned long long>(frame_count()), a, k, v, via, g_cpu.pc);
    }
}

} // namespace cttr::machine
