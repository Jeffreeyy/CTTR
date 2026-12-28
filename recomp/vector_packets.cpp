#include "machine.hpp"
#include "vector_runtime.hpp"

#include "vector_timing.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <utility>

namespace cttr::vectors {
namespace {
constexpr unsigned width = 16;  // GIF lengths are in quadwords.
constexpr unsigned capacity = sizeof(cttr::machine::g_vu1_mem) / width;

struct Tag {
    uint64_t bits;
    explicit Tag(const uint8_t *p) { std::memcpy(&bits, p, sizeof bits); }
    bool last() const { return (bits & 0x8000) != 0; }
    unsigned loops() const { return bits & 0x7fff; }
    unsigned format() const { return (bits >> 58) & 3; }
    unsigned registers() const { return ((unsigned(bits >> 60) - 1) & 15) + 1; }
    unsigned length() const {
        switch (format()) {
        case 0: return loops() * registers();              // PACKED
        case 1: return (loops() * registers() + 1) / 2;    // REGLIST
        default: return loops();                          // IMAGE
        }
    }
};

// XGKICK can start before the last stores to its packet. Keep the portion
// already consumed by GIF separate from subsequent writes to guest memory.
struct Port {
    const uint8_t *memory;
    unsigned mask;
    unsigned saved = 0, start = 0;
    uint8_t head[width * ((cttr::machine::vu::kKickWindow + 1) / 2)]{};
    alignas(64) uint8_t joined[width * capacity]{};

    const uint8_t *word(unsigned at) const { return memory + width * (at & mask); }

    void capture(unsigned first, unsigned count) {
        start = first;
        saved = std::min(count, unsigned(sizeof head / width));
        for (unsigned i = 0; i < saved; ++i) std::memcpy(head + i * width, word(first + i), width);
    }

    // Most packets are contiguous. Only copy on wrap or if a previously
    // consumed word changed. The bus finishes reading the span before return.
    const uint8_t *packet(unsigned first, unsigned count, unsigned prefix) {
        const auto *direct = word(first);
        prefix = std::min(prefix, count);
        if (first + count <= mask + 1 && (!prefix || !std::memcmp(head, direct, prefix * width)))
            return direct;
        const auto part = std::min(count, mask + 1 - first);
        std::memcpy(joined, direct, part * width);
        std::memcpy(joined + part * width, memory, (count - part) * width);
        std::memcpy(joined, head, prefix * width);
        return joined;
    }
};
Port ports[]{{cttr::machine::g_vu0_mem, sizeof(cttr::machine::g_vu0_mem) / width - 1},
             {cttr::machine::g_vu1_mem, capacity - 1}};

struct Comparison {
    std::vector<uint32_t> *data = nullptr;
    bool dry = false;

    void record(uint32_t address, const uint8_t *bytes, unsigned count, bool complete) const {
        // Preserve boundaries as well as payloads so equal bytes split over
        // different kicks cannot accidentally compare equal.
        auto index = data->size();
        data->resize(index + 2 + count * 4);
        (*data)[index] = address;
        (*data)[index + 1] = count | (complete ? 0u : 0x80000000u);
        std::memcpy(data->data() + index + 2, bytes, count * width);
    }
};
thread_local Comparison check;

struct Fault {
    uint64_t key;
    unsigned entry, address;
    bool native;
    unsigned long long occurrences;
};
std::mutex fault_lock;
std::array<Fault, 24> faults{};
std::atomic<uint64_t> failures{0};

void malformed(unsigned first) {
    auto program = current();
    auto pc = cttr::machine::vu::entry();
    std::lock_guard lock(fault_lock);
    auto n = ++failures;
    for (auto &row : faults) {
        if (!row.occurrences) row = {program.key, pc, first, program.run != nullptr, 0};
        if (row.key == program.key && row.entry == pc && row.address == first) {
            ++row.occurrences;
            break;
        }
    }
    if (n <= 4) {
        std::fprintf(stderr, "[cttr-vu] unterminated XGKICK at %03X, PC %04X, key %016llX, TOP %u ITOP %u\n",
                     first, pc, static_cast<unsigned long long>(program.key), cttr::machine::vu::top(), cttr::machine::vu::itop(1));
        if (n == 1) {
            std::fputs(cttr::machine::vu::describe_packet(first).c_str(), stderr);
            cttr::machine::vif::describe_vu1();
        }
    }
}

void transmit(int unit, uint32_t address, unsigned capture) {
    auto &port = ports[unit];
    const unsigned first = address & port.mask;
    if (capture) return port.capture(first, capture);
    const auto saved = std::exchange(port.saved, 0u);
    const auto prefix = port.start == first ? saved : 0u;
    unsigned count = 0;
    bool complete = false;
    // At most one revolution through VU data memory. Drop any tag whose
    // body cannot fit, keeping all preceding whole tags for the GIF.
    while (count <= port.mask) {
        Tag tag(count < prefix ? port.head + count * width : port.word(first + count));
        unsigned body = tag.length();
        if (body > port.mask - count) break;
        count += 1 + body;
        if (tag.last()) {
            complete = true;
            break;
        }
    }

    const auto *data = port.packet(first, count, prefix);
    if (check.data) {
        check.record(address, data, count, complete);
        if (check.dry) return;
    }
    if (count) cttr::machine::gif::transfer(1, data, count);
    if (!complete) [[unlikely]] {
        malformed(first);
        cttr::machine::gif::end_runaway_kick(first);
    }
}
}  // namespace

void discard_packet_head(int unit) { ports[unit].saved = 0; }
}  // namespace cttr::vectors

namespace cttr::machine::vu {
void kick(int request, uint32_t address) {
    cttr::vectors::transmit(request & 1, address, unsigned(request) >> kKickHeadShift);
}

void comparison(std::vector<uint32_t> *packets, bool dry) {
    cttr::vectors::check = {packets, dry};
}

uint64_t runaway_kicks() { return cttr::vectors::failures.load(); }

void runaway_summary() {
    using namespace cttr::vectors;
    if (!runaway_kicks()) return;
    std::lock_guard lock(fault_lock);
    auto rows = faults;
    std::sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) { return a.occurrences > b.occurrences; });
    std::fprintf(stderr, "[cttr-vu] %llu unterminated XGKICK packets\n", static_cast<unsigned long long>(runaway_kicks()));
    for (unsigned i = 0; i < 6 && rows[i].occurrences; ++i) {
        auto &row = rows[i];
        std::fprintf(stderr, "[cttr-vu] %llu packets at %03X from %04X %016llX (%s)\n",
                     row.occurrences, row.address, row.entry, static_cast<unsigned long long>(row.key),
                     row.native ? "native" : "interpreted");
    }
}

std::string describe_packet(uint32_t address) {
    using namespace cttr::vectors;
    const auto &port = ports[1];
    std::string result;
    unsigned offset = 0;
    for (unsigned i = 0; i < 10 && offset <= port.mask; ++i) {
        const auto at = (address + offset) & port.mask;
        Tag tag(port.word(at));
        char line[160];
        std::snprintf(line, sizeof line, "[cttr-vu] GIF tag %03X %016llX loops=%u registers=%u format=%u length=%u end=%u\n",
                      at, static_cast<unsigned long long>(tag.bits), tag.loops(), tag.registers(),
                      tag.format(), tag.length(), unsigned(tag.last()));
        result += line;
        if (tag.last()) break;
        offset += 1 + tag.length();
    }
    return result;
}
}  // namespace cttr::machine::vu
