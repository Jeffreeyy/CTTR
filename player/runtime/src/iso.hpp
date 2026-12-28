#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cttr::machine::disc {
inline constexpr uint32_t kSector = 2048;

struct Entry {
    uint32_t sector, size;
    bool directory;
};

// CTTR's US ISO is a single volume. The host opens it once and passes
// the same index to the track cache, IOP file services and sector reads.
class Image {
public:
    bool open(const std::filesystem::path &path);
    bool is_open() const { return stream.is_open(); }
    std::optional<Entry> find(std::string_view path) const;
    std::vector<std::string> files() const;
    bool read(uint32_t sector, uint32_t count, void *out);
    bool boot(std::string &name, std::vector<uint8_t> &bytes, std::string &reason);

private:
    std::ifstream stream;
    uint64_t length = 0;
    std::map<std::string, Entry> index;
    bool catalog();
    size_t read_at(uint32_t sector, void *out, size_t count);
};

inline Image image;
} // namespace cttr::machine::disc
