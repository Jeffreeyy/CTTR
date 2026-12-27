#pragma once
#include <bitset>
#include <cstdint>
#include <span>

namespace cttr::disc {
constexpr std::uint32_t base = 0x100000, text_size = 0x404fc0;
inline std::bitset<text_size / 4> labels;
inline bool in_text(std::uint32_t pc) { return pc - base < text_size && !(pc & 3); }
inline bool entry(std::uint32_t pc) { return in_text(pc) && labels[(pc - base) / 4]; }
void index(std::span<const std::uint8_t> elf);
}
