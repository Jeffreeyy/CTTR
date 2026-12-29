#pragma once
#include <cstdint>
#include <span>
#include <string>

namespace cttr::machine::os { class FileLock; }
namespace cttr::machine::state { class Stream; }

namespace cttr::machine::saves {
inline constexpr std::uint32_t service = 0x80000400;
bool open(os::FileLock& owner, const std::string& profile, const std::string& directory, std::string& error);
void request(std::uint32_t method, std::span<const std::uint8_t> args, std::span<std::uint8_t> result);
bool writing();
void transfer_state(state::Stream& stream);
}
