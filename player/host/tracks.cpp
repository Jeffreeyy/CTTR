// Read the US disc's Pure3D track meshes for Enhanced shadows. This implements
// the same CTS1 tile format as build_casters.py without a Python runtime.
#include "start.hpp"
#include "iso.hpp"
#include "platform/os.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>

namespace cttr {
namespace {
using Bytes = std::string_view;
using Point = std::array<float, 3>;
using Face = std::array<Point, 3>;
static_assert(sizeof(Face) == 36);

void require(bool ok) {
    if (!ok) throw std::runtime_error("invalid CTTR track data");
}

template<class T = std::uint32_t>
T get(Bytes bytes, size_t offset) {
    require(offset <= bytes.size() && sizeof(T) <= bytes.size() - offset);
    T n;
    std::memcpy(&n, bytes.data() + offset, sizeof n);
    return n;
}

template<class Visitor>
void chunks(Bytes data, Visitor visit) {
    while (!data.empty()) {
        const auto tag = get(data, 0), inner = get(data, 4), total = get(data, 8);
        require(12 <= inner && inner <= total && total <= data.size());
        visit(tag, data.substr(0, inner), data.substr(inner, total - inner));
        data.remove_prefix(total);
    }
}

std::string lowercase(Bytes text) {
    std::string result(text);
    for (auto& c : result) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return result;
}

struct Mesh {
    std::map<std::pair<int,int>, size_t> index;
    std::vector<std::vector<Face>> tiles;
    unsigned faces = 0;

    void add(const Face& face) {
        if (face[0] == face[1] || face[1] == face[2] || face[2] == face[0]) return;
        for (auto& p : face) for (float v : p) require(std::abs(v) < 16000);
        auto cell = [&](int k) {
            return int(std::floor((double(face[0][k]) + face[1][k] + face[2][k]) / 96.0));
        };
        auto [it, fresh] = index.try_emplace(std::make_pair(cell(0), cell(2)), tiles.size());
        if (fresh) tiles.emplace_back();
        require(++faces <= 250000 && tiles.size() <= 10000);
        tiles[it->second].push_back(face);
    }

    void strips(Bytes data) {
        size_t at = 24;
        while ((at = data.find(Bytes("\0\x80\x03\x6c", 4), at)) != Bytes::npos) {
            if (data.size() - at < 68) break;
            auto n = get(data, at + 4);
            size_t uv = at + 68;
            at += 4;
            if (n < 3 || n > 256 || static_cast<unsigned char>(data[uv-2]) != (n & 255) ||
                data[uv-1] != 0x74) continue;
            const char pattern[] = {char(0x80), char(n), 0x78};
            size_t pos = data.find(Bytes(pattern, 3), uv + 8*n);
            require(pos != Bytes::npos && pos <= uv + 24*n + 80 && pos + 3 + 12*n <= data.size());
            pos += 3;
            for (unsigned i = 2; i < n; ++i)
                if (!(data[uv + i*8] & 1)) add(get<Face>(data, pos + 12*(i-2)));
            at = pos + 12*n;
        }
    }

    void decode(Bytes data) {
        require(data.size() >= 12);
        chunks(data.substr(12), [&](unsigned tag, Bytes header, Bytes children) {
            if (tag != 0x10000) return;
            const auto length = get<unsigned char>(header, 12);
            require(13u + length <= header.size());
            const auto label = lowercase(header.substr(13, length));
            for (auto word : {"water","caustic","flame","skybox","lightbeam","glow",
                              "billboard","splash","fog","shadow","chev_outline","drip"})
                if (label.find(word) != std::string::npos) return;
            chunks(children, [&](unsigned group, Bytes, Bytes contents) {
                if (group != 0x10020) return;
                chunks(contents, [&](unsigned kind, Bytes item, Bytes) {
                    if (kind == 0x10012) strips(item);
                    if (kind == 0x10005) {
                        require(item.size() >= 16 && (item.size()-16)%12 == 0);
                        for (size_t j=16; j+36<=item.size(); j+=12) add(get<Face>(item,j));
                    }
                });
            });
        });
        require(!tiles.empty());
    }

    void write(std::filesystem::path file) const {
        auto temp = file;
        temp += ".tmp";
        std::ofstream out(temp, std::ios::binary);
        out.exceptions(std::ios::failbit | std::ios::badbit);
        auto put = [&](auto value) { out.write(reinterpret_cast<const char*>(&value), sizeof value); };
        out.write("CTS1", 4);
        put(std::uint32_t(tiles.size()));
        for (const auto& tile : tiles) {
            auto lo = tile[0][0], hi = lo;
            for (auto& face : tile) for (auto& p : face) for (int k = 0; k < 3; ++k) {
                lo[k] = std::min(lo[k], p[k]);
                hi[k] = std::max(hi[k], p[k]);
            }
            put(lo); put(hi); put(std::uint32_t(tile.size()));
            out.write(reinterpret_cast<const char*>(tile.data()), tile.size() * sizeof(Face));
        }
        out.close();
        if (!cttr::machine::os::move_replacing(cttr::machine::os::utf8(temp), cttr::machine::os::utf8(file)))
            throw std::runtime_error("cannot install track cache file");
    }
};

std::string level_name(Bytes archive) {
    const auto header = lowercase(archive.substr(0, 65536));
    constexpr Bytes prefix = "art\\levels\\";
    auto end = header.find("\\track_english.p3d");
    auto start = header.rfind(prefix, end);
    require(start != Bytes::npos);
    start += prefix.size();
    require(end != Bytes::npos && end > start && end - start < 64);
    auto name = header.substr(start, end - start);
    require(name.find_first_not_of("abcdefghijklmnopqrstuvwxyz_0123456789") == std::string::npos);
    return name;
}

Bytes track(Bytes archive) {
    const auto count = get(archive, 56);
    require(count <= (archive.size() - 60) / 12);
    Bytes best;
    for (size_t i = 60; i < 60 + 12*count; i += 12) {
        auto offset = get(archive, i+4), size = get(archive, i+8);
        if (size < 16 || size < best.size() || offset > archive.size() || size > archive.size()-offset) continue;
        auto candidate = archive.substr(offset, size);
        if (candidate.starts_with("P3D\xff") && get(candidate, 12) == 0x7030) best = candidate;
    }
    require(!best.empty());
    return best;
}
}

void cache_tracks(const std::filesystem::path& iso, const std::filesystem::path& folder) {
    namespace fs = std::filesystem;
    fs::create_directories(folder);
    const auto version = "CTS1-" + std::to_string(fs::file_size(iso)) + "-" +
                         std::to_string(static_cast<long long>(fs::last_write_time(iso).time_since_epoch().count()));
    std::string stored;
    std::ifstream(folder / "version") >> stored;
    if (stored == version) {
        unsigned files = 0;
        for (const auto& f : fs::directory_iterator(folder))
            if (f.path().extension() == ".bin" && f.is_regular_file() && f.file_size() > 8) ++files;
        if (files == 26) return;
    }
    std::set<std::string> seen;
    std::ifstream disc(iso, std::ios::binary);
    disc.exceptions(std::ios::failbit | std::ios::badbit);
    for (const auto& name : cttr::machine::disc::image.files()) {
        if (!name.ends_with(".RCF")) continue;
        const auto world = name.substr(0, name.find('/'));
        if (world != "ADVENT" && world != "DINO" && world != "EGYPT" &&
            world != "FAIRY" && world != "SOLAR" && world != "ONFOOT") continue;
        auto entry = cttr::machine::disc::image.find(name);
        require(entry && entry->size >= 60 && entry->size <= 100000000 && seen.size() < 26);
        std::string archive(entry->size, '\0');
        disc.seekg(std::uint64_t(entry->sector) * 2048);
        disc.read(archive.data(), archive.size());
        require(archive.starts_with("ATG CORE CEMENT LIBRARY"));
        const auto level = level_name(archive);
        require(seen.insert(level).second);
        Mesh mesh;
        mesh.decode(track(archive));
        mesh.write(folder / (level + ".bin"));
    }
    require(seen.size() == 26);
    std::ofstream(folder / "version") << version;
    std::fprintf(stderr, "[cttr] cached %zu track meshes from disc\n", seen.size());
}
}
