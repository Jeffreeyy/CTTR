#include "iso.hpp"
#include "load_stats.hpp"
#include "platform/hitch.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <set>

namespace cttr::machine::disc {
namespace {
std::string key(std::string_view raw) {
    std::string path;
    raw = raw.substr(0, raw.find(';'));
    if (const auto colon = raw.find(':'); colon != raw.npos) raw.remove_prefix(colon + 1);
    for (char c : raw) {
        if (c == '\\' || c == '/') {
            if (!path.empty() && path.back() != '/') path += '/';
        } else path += (c >= 'a' && c <= 'z') ? char(c - 'a' + 'A') : c;
    }
    return path;
}

Entry extent(const uint8_t *record) {
    Entry result{};
    std::memcpy(&result.sector, record + 2, 4);
    std::memcpy(&result.size, record + 10, 4);
    result.directory = record[25] & 2;
    return result;
}
} // namespace

size_t Image::read_at(uint32_t sector, void *out, size_t count) {
    const auto offset = uint64_t(sector) * kSector;
    if (offset >= length || !count) return 0;
    stream.clear();
    if (!stream.seekg(offset)) return 0;
    stream.read(static_cast<char *>(out), std::min(count, size_t(length - offset)));
    return size_t(stream.gcount());
}

bool Image::catalog() {
    std::array<uint8_t, kSector> block;
    if (read_at(16, block.data(), block.size()) != block.size() ||
        std::memcmp(block.data(), "\1CD001", 6) || block[156] < 34) return false;

    // Traverse directories a sector at a time. Bound both the work and
    // stored names even when a damaged image links directories in a cycle.
    std::vector<std::pair<std::string, Entry>> pending{{"", extent(block.data() + 156)}};
    std::set<uint32_t> seen;
    size_t blocks = 0;
    while (!pending.empty()) {
        auto [prefix, dir] = std::move(pending.back());
        pending.pop_back();
        if (!seen.insert(dir.sector).second) continue;
        if (dir.size < 34 || uint64_t(dir.sector) * kSector + dir.size > length) return false;
        size_t remaining = dir.size;
        for (auto sector = dir.sector; remaining; ++sector) {
            const size_t n = std::min(block.size(), remaining);
            if (++blocks > 16384 || read_at(sector, block.data(), n) != n) return false;
            remaining -= n;
            for (size_t pos = 0; pos < n && block[pos];) {
                const auto *record = block.data() + pos;
                if (record[0] < 34 || record[0] > n - pos || !record[32] || 33 + record[32] > record[0])
                    return false;
                pos += record[0];
                if (record[32] == 1 && record[33] <= 1) continue;  // . and ..
                auto name = key({reinterpret_cast<const char *>(record + 33), record[32]});
                auto entry = extent(record);
                if (name.empty() || name.find('/') != name.npos || prefix.size() + name.size() > 512 ||
                    index.size() >= 65536 || uint64_t(entry.sector) * kSector + entry.size > length) return false;
                auto [it, added] = index.emplace(prefix + name, entry);
                if (added && entry.directory) pending.emplace_back(it->first + "/", entry);
            }
        }
    }
    return true;
}

bool Image::open(const std::filesystem::path &path) {
    *this = Image{};
    stream.open(path, std::ios::binary | std::ios::ate);
    if (!stream || stream.tellg() < 0) return false;
    length = uint64_t(stream.tellg());
    if (catalog()) return true;
    *this = Image{};
    return false;
}

std::optional<Entry> Image::find(std::string_view path) const {
    auto it = index.find(key(path));
    if (it == index.end()) return std::nullopt;
    return it->second;
}

std::vector<std::string> Image::files() const {
    std::vector<std::string> result;
    for (const auto &[name, entry] : index)
        if (!entry.directory) result.push_back(name);
    return result;
}

bool Image::read(uint32_t sector, uint32_t count, void *out) {
    if (!count) return true;
    const cost::Timer timer(cost::kDisc);
    const auto start = hitch::on() ? hitch::Clock::now() : hitch::Clock::time_point{};
    const size_t bytes = size_t(count) * kSector;
    const auto got = read_at(sector, out, bytes);
    if (got < bytes) std::memset(static_cast<uint8_t *>(out) + got, 0, bytes - got);
    if (cost::on()) cost::g_disc_bytes += got;
    if (hitch::on() && hitch::ms_since(start) > hitch::threshold_ms() / 3)
        std::fprintf(stderr, "[hitch] ISO read at sector %u took %.1f ms\n", sector, hitch::ms_since(start));
    return got > 0;
}

bool Image::boot(std::string &name, std::vector<uint8_t> &bytes, std::string &reason) {
    name.clear();
    bytes.clear();
    reason.clear();
    const auto config = find("SYSTEM.CNF");
    auto fail = [&](const char *why) { reason = why; return false; };
    if (!config || config->directory || config->size > 65536) return fail("Missing or invalid SYSTEM.CNF.");
    std::string text(config->size, '\0');
    if (read_at(config->sector, text.data(), text.size()) != text.size()) return fail("Incomplete SYSTEM.CNF.");
    std::string_view lines(text);
    if (lines.starts_with("\xef\xbb\xbf")) lines.remove_prefix(3);
    while (!lines.empty()) {
        const auto end = lines.find_first_of("\r\n\0", 0, 3);
        auto line = lines.substr(0, end);
        if (end == lines.npos || !lines[end]) lines = {};
        else lines.remove_prefix(end + 1);
        auto eq = line.find('=');
        if (eq == line.npos) continue;
        auto label = line.substr(0, eq);
        auto trim = [](std::string_view part) {
            while (!part.empty() && (part.front() == ' ' || part.front() == '\t')) part.remove_prefix(1);
            while (!part.empty() && (part.back() == ' ' || part.back() == '\t')) part.remove_suffix(1);
            return part;
        };
        if (trim(label) != "BOOT2") continue;
        auto path = trim(line.substr(eq + 1));
        if (key(path) != "SLUS_211.91" || (path.find(':') != path.npos && !path.starts_with("cdrom0:")))
            return fail("Expected the original US disc (SLUS-21191).");
        auto program = find(path);
        if (!program || program->directory || program->size < 52 || program->size > 4928124)
            return fail("Missing or invalid SLUS_211.91 on the original US disc.");
        std::vector<uint8_t> data(program->size);
        if (read_at(program->sector, data.data(), data.size()) != data.size()) return fail("Incomplete SLUS_211.91.");
        // Launch::accept validates the exact size and CRC before any execution.
        name = "cdrom0:\\SLUS_211.91;1";
        bytes.swap(data);
        return true;
    }
    return fail("SYSTEM.CNF has no BOOT2 entry.");
}
} // namespace cttr::machine::disc
