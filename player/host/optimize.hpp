#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace cttr {
// A negative result leaves the interpreter in charge of this launch.
int accelerate(const std::filesystem::path& base, const std::filesystem::path& disc,
               const std::filesystem::path& profile, const std::vector<std::string>& arguments,
               bool prepare_only, bool interactive);
}
