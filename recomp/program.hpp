#pragma once
#include "bus.hpp"
#include <array>
#include <span>

namespace cttr::recomp {
using Address = std::uint32_t;
using Bytes = std::span<std::uint8_t>;
using Image = std::span<const std::uint8_t>;
using Watch = void (*)(Address, Address, const char*);

// All segments are range checked before memory, the entry address or watchpoints change.
bool map_elf(Image, Bytes ram, Bytes scratch, Address& entry, Watch watch = nullptr);

// The compiled page borrows immutable tables from the local disc translation.
// The last branch's slot can extend original one word into the next page.
struct Page {
    Address base;
    void (*function)(machine::Cpu &, Address entry, Address depth);
    std::span<const std::uint16_t> entries;
    std::span<const Address> original;
};
void register_pages(std::span<const Page> pages);
void enter(machine::Cpu&, Address target, Address depth);

class Program {
public:
    static constexpr Address shift=14, page=1u<<shift, capacity=machine::kRamSize/page;
    bool install(std::span<const Page> units);
    void refresh(Image ram);
    void enable(bool value) { enabled=value; }
    bool active() const { return enabled || !limit; }
    bool contains(Address pc) const { return enabled && pc>=origin && pc<limit; }
    const Page* lookup(Address pc) const {
        if (!enabled || pc>=machine::kRamSize || (pc&3)) return nullptr;
        const auto& slot=pages[pc>>shift];
        return slot.live ? &slot.code : nullptr;
    }
private:
    struct Slot {
        Page code{};
        bool live=false;
    };
    std::array<Slot,capacity> pages{};
    Address origin=machine::kRamSize,limit=0;
    bool enabled=true;
};
extern Program game;
void report();
}
