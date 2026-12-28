// Read-only ISO checks. No executable loader or player linked.
#include "iso.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstring>
#include <iostream>

using namespace cttr::machine::disc;
namespace fs = std::filesystem;

int main(int argc, char **argv) {
    Image iso;
    std::string name, reason;
    std::vector<uint8_t> data;
    if (argc == 3) {
        // Optionally compare the runtime reader with the offline translator.
        assert(iso.open(argv[1]));
        assert(iso.boot(name, data, reason));
        std::ifstream input(argv[2], std::ios::binary);
        std::vector<uint8_t> expected(std::istreambuf_iterator<char>{input}, {});
        assert(data.size() == 4928124 && data == expected);
        std::cout << iso.files().size() << " files indexed, boot file matches all " << data.size() << " bytes\n";
        return 0;
    }
    const auto temp = fs::temp_directory_path() /
        ("cttr-iso-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(temp));
    const auto path = temp / u8"test \u6e2c.iso";
    std::vector<uint8_t> bytes(22*kSector);
    auto record = [&](size_t offset, std::string_view text, uint32_t sector, uint32_t size, bool dir = false) {
        auto p = bytes.data() + offset;
        p[0] = 33 + text.size();
        std::memcpy(p+2, &sector, 4);
        std::memcpy(p+10, &size, 4);
        p[25] = dir ? 2 : 0;
        p[32] = text.size();
        std::memcpy(p+33, text.data(), text.size());
        return offset + p[0];
    };
    const auto save = [&]() {
        iso = Image{};
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<char *>(bytes.data()), bytes.size());
        assert(out);
    };

    std::string config = "VMODE = NTSC\r\nBOOT2 = cdrom0:\\SLUS_211.91;1\r\n";
    std::memcpy(bytes.data()+16*kSector, "\1CD001", 6);
    record(16*kSector + 156, ".", 17, kSector, true);
    auto pos = record(17*kSector, "SYSTEM.CNF;1", 18, config.size());
    pos = record(pos, "SLUS_211.91;1", 19, 52);
    record(pos, "FILES", 20, kSector, true);
    std::memcpy(bytes.data()+18*kSector, config.data(), config.size());
    bytes[19*kSector] = 0x7f;
    pos = record(20*kSector, "LOOP", 17, kSector, true);
    record(pos, "FILE.BIN;1", 21, 100);
    bytes[21*kSector] = 123;
    save();
    assert(iso.open(path) && iso.files().size() == 3);
    assert(iso.boot(name, data, reason) && name == "cdrom0:\\SLUS_211.91;1" && data.size() == 52);
    assert(data.front() == 0x7f && reason.empty());
    auto item = iso.find("cdrom0:\\files\\file.bin;1");
    assert(item && item->size == 100 && item->sector == 21);
    std::array<uint8_t, kSector*2> sectors;
    sectors.fill(99);
    assert(iso.read(21, 2, sectors.data()) && sectors[0] == 123 && sectors.back() == 0);
    assert(!iso.read(22, 1, sectors.data()) && sectors[0] == 0);
    bytes[17*kSector + 32] = 255;
    save();
    assert(!iso.open(path) && !iso.is_open() && iso.files().empty());
    assert(!iso.boot(name, data, reason) && name.empty() && data.empty() && !reason.empty());
    fs::remove(path);
    fs::remove(temp);
}
