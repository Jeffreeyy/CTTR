#pragma once
#include <array>
#include <cstdint>

namespace cttr {
// Original EE words for page validation come from the disc at launch.
inline std::array<std::uint32_t, 0x404fc0 / 4> disc_words{};
}
