#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace cttr {
class Launch {
    std::vector<std::string> arguments;
    std::vector<char*> raw;
    std::filesystem::path profile, disc;
    bool interactive = false;
    bool prepare_cache = false;
public:
    bool check_only = false;
    int prepare(int& argc, char**& argv);
    bool accept(std::string_view program, const std::vector<std::uint8_t>& elf);
    int fail(const std::string& message) const;
};
void cache_tracks(const std::filesystem::path& iso, const std::filesystem::path& folder);
}
