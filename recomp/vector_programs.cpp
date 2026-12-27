#include "vector_programs.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace cttr::vectors {
namespace {
uint32_t word(const uint8_t *p) {
    uint32_t v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

bool literal(int unit, const uint8_t *code, uint32_t pc) {
    return unit && (code[pc + 7] & 0x80);
}
}  // namespace

unsigned poll_mask(const uint8_t *code, uint32_t pc) {
    // Both VU0 wait patterns use a VI comparison, plain upper NOPs and
    // empty delay slots. Never suspend a loop with observable side effects.
    auto read = [&](unsigned offset) { return word(code + ((pc + offset) & 4095)); };
    auto idle = [&](unsigned offset) {
        return read(offset) == 0x8000033c && read(offset + 4) == 0x2ff;
    };
    const unsigned branch = read(0), op = branch >> 25;
    if ((op != 0x28 && op != 0x29) || read(4) != 0x2ff || !idle(8)) return 0;
    const unsigned s = branch >> 11 & 15, t = branch >> 16 & 15;
    if (s == t) return 0;
    // Either branch to self, or branch out and otherwise jump back.
    if ((branch & 2047) != 2047 && (read(16) != 0x400007fd || read(20) != 0x2ff || !idle(24))) return 0;
    return ((1u << s) | (1u << t)) & ~1u;
}

std::vector<uint32_t> reachable(int unit, const uint8_t *code, uint32_t entry) {
    // A delay slot belongs to the identity even when execution ends there.
    // If a different path enters it normally, also visit its successors.
    const unsigned mask = unit ? 0x3ff8 : 0xff8;
    std::array<uint64_t, 32> included{}, visited{};
    auto mark = [](auto &bits, unsigned pc) {
        auto &part = bits[pc >> 9];
        auto bit = uint64_t{1} << ((pc >> 3) & 63);
        bool fresh = !(part & bit);
        part |= bit;
        return fresh;
    };

    std::vector<uint32_t> pending{entry & mask};
    while (!pending.empty()) {
        auto pc = pending.back();
        pending.pop_back();
        while (mark(visited, pc)) {
            mark(included, pc);
            auto lower = word(code + pc);
            auto upper = word(code + pc + 4);
            unsigned op = upper >> 31 ? 0 : lower >> 25;
            const auto next = (pc + 8) & mask;
            const bool direct = op == 32 || op == 33;
            const bool jump = op == 36 || op == 37;
            if (direct || op == 40 || op == 41 || (op >= 44 && op <= 47)) {
                // Eleven signed instruction bits span the entire micro memory.
                pending.push_back((next + 8 * (lower & 2047)) & mask);
            }
            if (op == 33 || op == 37) pending.push_back((pc + 16) & mask);
            if ((upper & 0x40000000) || direct || jump) {
                mark(included, next);
                break;
            }
            pc = next;
        }
    }

    std::vector<uint32_t> result;
    for (unsigned i = 0; i <= (mask >> 9); ++i) {
        for (auto bits = included[i]; bits; bits &= bits - 1)
            result.push_back(i * 512 + 8 * std::countr_zero(bits));
    }
    return result;
}

uint64_t identity(int unit, const uint8_t *code, uint32_t entry, std::span<const uint32_t> pcs) {
    // Preserve the recording format. VU0 hashes absolute offsets and literals.
    // VU1 hashes distances from entry, in execution memory order across wrap.
    uint64_t key = 0xcbf29ce484222325ull ^ (unit ? 0x4d4f564544ull : entry);
    auto append = [&](uint32_t v) {
        for (unsigned i = 0; i < 32; i += 8)
            key = (key ^ uint8_t(v >> i)) * 0x100000001b3ull;
    };
    auto group = [&](std::span<const uint32_t> addresses) {
        for (uint32_t pc : addresses) {
            append(unit ? (pc - entry) & 16383u : pc);
            append(literal(unit, code, pc) ? 0 : word(code + pc));
            append(word(code + pc + 4));
        }
    };
    auto first = unit ? std::lower_bound(pcs.begin(), pcs.end(), entry) - pcs.begin() : 0;
    group(pcs.subspan(first));
    group(pcs.first(first));
    return key;
}

Programs::Image::Image(int unit, const uint8_t *code, uint32_t entry) {
    const auto pcs = reachable(unit, code, entry);
    key = identity(unit, code, entry, pcs);
    // Compare contiguous runs on the next upload. A VU1 I-bit pair's upper
    // word stays in the match, but its streamed literal is read at run time.
    bytes.reserve(pcs.size() * 8);
    for (uint32_t pc : pcs) {
        auto start = pc + (literal(unit, code, pc) ? 4 : 0);
        auto size = pc + 8 - start;
        if (ranges.empty() || unsigned(ranges.back().start + ranges.back().size) != start)
            ranges.push_back({uint16_t(start), 0});
        ranges.back().size += size;
        bytes.insert(bytes.end(), code + start, code + pc + 8);
    }
}

bool Programs::Image::matches(const uint8_t *code) const {
    auto saved = bytes.data();
    for (auto range : ranges) {
        if (std::memcmp(saved, code + range.start, range.size)) return false;
        saved += range.size;
    }
    return true;
}

void Programs::install(std::span<const Program> table) {
    functions.clear();
    for (const auto &p : table)
        if (p.unit == unit && p.run) functions[p.key] = p.run;
    changed();
}

void Programs::reject(uint64_t key) {
    functions.erase(key);
    changed();
}

Binding Programs::resolve(Slot &slot, const uint8_t *code, uint32_t pc) {
    auto bind = [&](uint64_t key) {
        auto it = functions.find(key);
        slot.binding = {key, it == functions.end() ? nullptr : it->second};
        slot.version = version;
        return slot.binding;
    };
    // Remember code, never the function pointer, across uploads and table
    // changes. This also keeps rejected VU0 functions out of the rotation.
    for (const auto &image : slot.recent)
        if (image.matches(code)) return bind(image.key);
    const unsigned capacity = unit ? 8 : 4;
    if (slot.recent.size() < capacity)
        return bind(slot.recent.emplace_back(unit, code, pc).key);
    auto &image = slot.recent[slot.replace++ % capacity];
    image = Image(unit, code, pc);
    return bind(image.key);
}
}  // namespace cttr::vectors
