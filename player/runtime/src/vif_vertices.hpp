#pragma once
#include <cstdint>
#include <cstring>

namespace cttr::machine::vif {
// CTTR interleaves texture coordinates, colours and positions in VU RAM.
// With WL=1 the mask always uses its low byte and the address advances by
// CL each time. Handle whole vectors instead of decoding four lane masks.
inline bool unpack_vertices(std::uint8_t *mem, unsigned wrap, unsigned addr, unsigned stride,
                            const std::uint32_t *data, unsigned count, unsigned op,
                            unsigned mask, std::uint32_t column) {
    auto store = [&](const std::uint32_t (&v)[4]) {
        std::memcpy(mem + (addr & (wrap - 1)) * 16, v, sizeof v);
        addr += stride;
    };
    if (op == 0x74 && (mask & 255) == 0xa0) { // V2-32, ZW from COL0
        for (unsigned i = 0; i < count; ++i) {
            std::uint32_t v[4] = {0, 0, column, column};
            std::memcpy(v, data + 2*i, 8);
            store(v);
        }
    } else if (op == 0x78 && (mask & 255) == 0x80) { // V3-32, W from COL0
        for (unsigned i = 0; i < count; ++i) {
            std::uint32_t v[4] = {0, 0, 0, column};
            std::memcpy(v, data + 3*i, 12);
            store(v);
        }
    } else if (op == 0x6f) { // V4-5, unmasked 5:5:5:1
        for (unsigned i = 0; i < count; ++i) {
            std::uint16_t packed;
            std::memcpy(&packed, reinterpret_cast<const std::uint8_t *>(data) + 2*i, 2);
            const unsigned c = packed;
            store({(c << 3) & 248, (c >> 2) & 248, (c >> 7) & 248, (c >> 8) & 128});
        }
    } else return false;
    return true;
}
}
