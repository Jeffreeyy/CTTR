#include "bus.hpp"
#include "hw.hpp"
#include "platform/system.hpp"
#include "vu_micro.hpp"
#include <algorithm>
#include <atomic>
#include <cstdio>

namespace cttr::machine {
alignas(64) uint8_t g_ram[kRamSize]{};
alignas(64) uint8_t g_spr[kScratchpadSize]{};
void watch_write(uint32_t address, uint32_t value);

uint32_t physical(uint32_t address) {
    switch (address >> 28) {
    case 2: case 3: return address & 0x0fffffff;
    case 8: case 9: case 10: case 11: return address & 0x1fffffff;
    default: return address;
    }
}

namespace {
std::atomic<uint64_t> invalid{0};
void unmapped(uint32_t address, bool writing) {
    const auto count = invalid.fetch_add(1, std::memory_order_relaxed) + 1;
    if (count <= 20 || (count & (count - 1)) == 0)
        std::fprintf(stderr, "[bus] unmapped %s at %08x, pc %08x (%llu)\n",
                     writing ? "write" : "read", address, g_cpu.pc, (unsigned long long)count);
}

// A transfer that straddles the last byte must never index past its
// backing array. Physical RAM repeats, as do the local vector banks.
struct Region {
    uint8_t *base;
    uint32_t size;
    template<class T, bool Write>
    void transfer(uint32_t address, T &value) const {
        auto *bytes = reinterpret_cast<uint8_t *>(&value);
        const auto offset = address & (size - 1);
        auto n = std::min<size_t>(size - offset, sizeof value);
        if constexpr (Write) {
            std::memcpy(base + offset, bytes, n);
            if (n < sizeof value) std::memcpy(base, bytes + n, sizeof value - n);
        } else {
            std::memcpy(bytes, base + offset, n);
            if (n < sizeof value) std::memcpy(bytes + n, base, sizeof value - n);
        }
    }
};

Region bank(uint32_t p) {
    if (p < 0x10000000) return {g_ram, kRamSize};
    if (p - kScratchpadBase < kScratchpadSize) return {g_spr, kScratchpadSize};
    if (p - 0x11000000 < sizeof g_vu0_code) return {g_vu0_code, sizeof g_vu0_code};
    if (p - 0x11004000 < sizeof g_vu0_mem) return {g_vu0_mem, sizeof g_vu0_mem};
    if (p - 0x11008000 < sizeof g_vu1_code) return {g_vu1_code, sizeof g_vu1_code};
    if (p - 0x1100c000 < sizeof g_vu1_mem) return {g_vu1_mem, sizeof g_vu1_mem};
    return {};
}

template<class T> void device_read(uint32_t p, T &value) {
    if constexpr (sizeof(T) == 16) hw::read128(p, value);
    else if constexpr (sizeof(T) == 8) value = hw::read64(p);
    else {
        const auto aligned = p & ~3u;
        uint32_t word = hw::read32(aligned);
        value = T(word >> (8 * (p & 3)));
    }
}

template<class T> void device_write(uint32_t p, T value) {
    if constexpr (sizeof(T) == 16) hw::write128(p, value);
    else if constexpr (sizeof(T) == 8) hw::write64(p, value);
    else if constexpr (sizeof(T) == 4) hw::write32(p, value);
    else if (p >= 0x10008000 && p < 0x1000e000) {
        // Only DMA channel registers support byte-lane read/modify/write.
        // IRQ registers clear bits on writes and must never be merged.
        auto shift = 8 * (p & 3);
        auto mask = uint32_t(T(-1)) << shift;
        auto at = p & ~3u;
        hw::write32(at, (hw::read32(at) & ~mask) | (uint32_t(value) << shift));
    } else hw::write32(p, value);
}

template<bool Write, class T> void access(uint32_t virtual_address, T &value) {
    const auto p = physical(virtual_address);
    // A poll of INTC_STAT must not count as intervening bus traffic.
    if constexpr (!Write && sizeof(T) == 4) {
        if (p == 0x1000f000) {
            value = hw::read_intc_stat();
            return;
        }
    }
    if (virtual_address >= kRamSize && virtual_address - kScratchpadBase >= kScratchpadSize)
        ++hw::g_slow_seq;
    if (auto region = bank(p); region.base) {
        if (p - 0x11008000 < 0x8000) drain_vu_thread();
        if constexpr (!Write && sizeof(T) <= 8)
            if (virtual_address >> 29 == 1) sync_iop_for_read();
        if constexpr (Write) {
            if (g_watch_on && (region.base == g_ram || region.base == g_spr)) {
                uint32_t low = 0;
                std::memcpy(&low, &value, std::min(sizeof low, sizeof value));
                watch_write(region.base == g_ram ? p % kRamSize : p, low);
            }
        }
        region.transfer<T, Write>(p, value);
        if constexpr (Write) {
            if (region.base == g_vu0_code) vu::code_changed(0);
            if (region.base == g_vu1_code) vu::code_changed(1);
        }
    } else if (p >= 0x10000000 && p < 0x13000000) {
        if constexpr (Write) device_write(p, value);
        else device_read(p, value);
    } else if (Write || p < 0x1fc00000 || p >= 0x20000000) {
        unmapped(virtual_address, Write);
    }
}
} // namespace

void unmapped_report() {
    if (auto count = invalid.load()) std::fprintf(stderr, "[bus] %llu unmapped transfers\n", (unsigned long long)count);
}

template<class T> T bus_read(uint32_t address) {
    T value{};
    access<false>(address, value);
    return value;
}
template<class T> void bus_write(uint32_t address, T value) { access<true>(address, value); }

template uint8_t bus_read(uint32_t);
template uint16_t bus_read(uint32_t);
template uint32_t bus_read(uint32_t);
template uint64_t bus_read(uint32_t);
template Reg128 bus_read(uint32_t);
template void bus_write(uint32_t, uint8_t);
template void bus_write(uint32_t, uint16_t);
template void bus_write(uint32_t, uint32_t);
template void bus_write(uint32_t, uint64_t);
template void bus_write(uint32_t, Reg128);
} // namespace cttr::machine
