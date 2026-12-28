#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace cttr::machine { struct Vu0Regs; }

namespace cttr::vectors {

// All addresses are byte offsets. A native routine returns the next entry
// for a register jump, or Done after publishing TPC and ending the run.
inline constexpr uint32_t Done = ~0u;
using Routine = uint32_t (*)(cttr::machine::Vu0Regs &, uint8_t *, const uint8_t *, uint32_t);

struct Program {
    uint64_t key;
    Routine run;
    int unit;
};

std::vector<uint32_t> reachable(int unit, const uint8_t *code, uint32_t entry);
unsigned poll_mask(const uint8_t *code, uint32_t pc);
uint64_t identity(int unit, const uint8_t *code, uint32_t entry, std::span<const uint32_t> pcs);

struct Binding {
    uint64_t key = 0;
    Routine run = nullptr;
};

// One instance per unit. The VU1 worker and EE thread never share a cache.
class Programs {
    struct Range { uint16_t start, size; };
    struct Image {
        uint64_t key;
        std::vector<Range> ranges;
        std::vector<uint8_t> bytes;
        bool matches(const uint8_t *code) const;
        Image(int unit, const uint8_t *code, uint32_t entry);
    };
    struct Slot {
        uint64_t version = 0;
        Binding binding;
        std::vector<Image> recent;
        unsigned replace = 0;
    };

    const int unit;
    uint64_t version = 1;
    std::vector<Slot> slots;
    std::unordered_map<uint64_t, Routine> functions;
    Binding resolve(Slot &slot, const uint8_t *code, uint32_t pc);

public:
    explicit Programs(int unit) : unit(unit), slots(unit ? 2048 : 512) {}
    void install(std::span<const Program> table);
    void reject(uint64_t key);
    void changed() { ++version; }
    std::size_t size() const { return functions.size(); }
    Binding find(const uint8_t *code, uint32_t address) {
        const auto pc = address & (unit ? 0x3ff8u : 0xff8u);
        auto &slot = slots[pc / 8];
        if (slot.version == version) return slot.binding;
        return resolve(slot, code, pc);
    }
};

void install(std::span<const Program> table);
}  // namespace cttr::vectors
