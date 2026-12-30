// Gather reachable instruction pairs using the same program identity as the VU runtime.
#include "vector_schedule.hpp"
#include <cstdio>
#include "vector_programs.hpp"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <initializer_list>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>

namespace fs = std::filesystem;
using namespace cttr::machine;
struct Image {
    uint64_t key = 0;
    uint32_t entry = 0;
    std::vector<uint8_t> code;
    int unit = 1;
    uint64_t order = 0;
};
using Key = std::pair<int, uint64_t>;
std::map<Key, Image> programs;

void add(Image image, bool root) {
    auto mask = image.unit ? 16383u : 4095u;
    auto code = image.code.data();
    auto pc = image.entry;
    if (image.code.size() != mask + 1 || pc > mask || pc % 8) throw std::runtime_error("invalid vector input");
    if (vu::branch_in_delay_slot(code, mask, pc)) return;
    auto pcs = cttr::vectors::reachable(image.unit, code, pc);
    auto hash = cttr::vectors::identity(image.unit, code, pc, pcs);
    if (!image.unit && root && image.key != hash) throw std::runtime_error("VU0 recording key mismatch");
    // A native loop cannot yield to the EE and resume at an interior PC.
    // Preserve the interpreter's register wait after rebuilding recordings.
    if (!image.unit)
        for (auto at : pcs)
            if (cttr::vectors::poll_mask(code, at)) return;
    image.key = hash;
    auto [it, fresh] = programs.try_emplace({image.unit, hash}, std::move(image));
    if (!fresh && root && std::tie(image.order, pc) < std::tie(it->second.order, it->second.entry))
        it->second = std::move(image);
}

uint32_t word(const Image &image, unsigned offset) {
    uint32_t v;
    std::memcpy(&v, image.code.data() + offset, 4);
    return v;
}

// The ELF overlay table describes the two VU0 uploads. VU1 instead has a
// resident prefix and interchangeable banks in .vutext. The offsets below
// describe the verified US layout. All instructions come from the input ELF.
void disc_programs(const fs::path &path) {
    Image elf;
    std::ifstream file(path, std::ios::binary);
    auto size = fs::file_size(path);
    if (size < 52 || size > 16 * 1024 * 1024) throw std::runtime_error("bad US ELF size");
    elf.code.resize(size);
    if (!file.read(reinterpret_cast<char *>(elf.code.data()), size)) throw std::runtime_error("cannot read US ELF");
    auto sh = word(elf, 32);
    if (word(elf, 24) != 0x100008 || word(elf, 46) != 0x110028 || sh + 8ull * 40 > size ||
        word(elf, sh + 4 * 40 + 20) != 24) throw std::runtime_error("unexpected US ELF layout");
    auto table = word(elf, sh + 4 * 40 + 16);
    if (table + 24ull > size) throw std::runtime_error("invalid VU overlay table");
    Image image;
    image.unit = 0;
    image.code.resize(4096);
    unsigned end = 0;
    for (unsigned i : {0, 1}) {
        auto source = word(elf, table + i * 12 + 4);
        auto dest = word(elf, table + i * 12 + 8);
        auto bytes = word(elf, sh + (6 + i) * 40 + 20);
        auto offset = source - 0x100000u + 4096;
        if (source < 0x100004 || offset + uint64_t(bytes) > size || dest != end ||
            bytes != (i ? 784u : 2048u) ||
            word(elf, offset - 4) != (0x4a000000u | (((bytes / 8) & 255) << 16) | (dest / 8)))
            throw std::runtime_error("invalid CTTR VU upload");
        std::memcpy(image.code.data() + dest, elf.code.data() + offset, bytes);
        end += bytes;
    }
    for (unsigned entry : {0x260, 0x350, 0x448, 0x510}) {
        image.entry = entry;
        add(image, false);
    }
    const auto section = sh + 2 * 40;
    const auto start = word(elf, section + 16);
    if (start != 0x405fc0 || word(elf, section + 20) != 0x87e0 || start + 0x87e0ull > size)
        throw std::runtime_error("unexpected US .vutext layout");
    const auto source = elf.code.data() + start;
    constexpr unsigned resident = 0x2660;
    image.unit = 1;
    image.code.resize(16384);
    // Include entry points called by the EE and VIF, including the shared
    // routine at 0x730 whose branch destination depends on the active bank.
    // The catalog pass below also finds indirect call continuations.
    auto bank = [&](unsigned offset, unsigned bytes, std::initializer_list<unsigned> heads) {
        // Smaller uploads retain the tail of the initial bank. A reachable
        // branch into that tail contributes to the dispatch key.
        std::memcpy(image.code.data(), source, 0x3c60);
        std::memcpy(image.code.data() + resident, source + offset, bytes);
        if (offset == 0x6930) {
            // Repeated VU1 packet bodies contain live literals. The program
            // identity ignores those lower words and generated code reads them.
            for (unsigned pc = 0x2bd0; pc + 0xb0 <= image.code.size(); pc += 0xb0)
                std::memcpy(image.code.data() + pc, source + 0x6ea0, 0xb0);
        }
        for (auto entry : heads) {
            image.entry = entry;
            add(image, true);
        }
    };
    bank(0x2660, 0x1600, {0xb0,0xd8,0x230,0x270,0x2f0,0x328,0x370,0x510,0x680,0x730,0xa90,
        0x10d8,0x10e8,0x11c0,0x1fa8,0x20c0,0x2108,0x2150,0x21f0,0x2588,0x2660,0x2970,
        0x3440,0x38c8,0x38f0,0x3a60,0x3a80,0x3b40});
    bank(0x3c60, 0xdd0, {0x27d8,0x2918,0x2c28,0x2ca8});
    bank(0x4a30, 0x15a0, {0x2660,0x2768,0x2880,0x28a0,0x28b8,0x2928,0x2ac0,0x2bc0,
        0x2e60,0x30a0,0x30b8,0x32f8,0x3420,0x34b0});
    bank(0x5fd0, 0x420, {0x2660,0x2710});
    bank(0x63f0, 0x250, {0x2660});
    bank(0x6930, 0x570, {0x198,0x1d0,0x3e8,0x5c0,0x730,0xde8,0xdf8,0x10b0,0x2660,0x26a8,
        0x26d0,0x28d0,0x28f0,0x2928,0x2948,0x2988,0x29b8,0x2a30,0x2a70,0x2a90,0x2ab8,0x2af0,0x2bd0});
}

// A VU0 routine starting with BAL can return locally when nothing else
// writes its link register. The return site is included in the program key.
// Keep other computed jumps out of the VU0 compiler.
std::vector<uint32_t> local_returns(const Image &image, const std::vector<uint32_t> &pcs) {
    if (image.unit) return {};
    auto call = word(image, image.entry);
    auto link = (call >> 16) & 15;
    if (word(image, image.entry + 4) >> 31 || call >> 25 != 33 || !link) return {};
    bool returns = false;
    for (auto pc : pcs) {
        if (pc == image.entry) continue;
        auto lo = word(image, pc), hi = word(image, pc + 4);
        if (hi >> 31) continue;
        // Clip comparisons always write VI01. The usual target field holds
        // part of the immediate mask instead.
        auto op = lo >> 25;
        auto written = (op == 0x10 || op == 0x12 || op == 0x13) ? 1u : vu::Dependencies(lo, hi).integer;
        if (written == link) return {};
        if (!vu::is_branch(lo)) continue;
        if (lo >> 25 != 36 || ((lo >> 11) & 15) != link) return {};
        returns = true;
    }
    if (!returns) return {};
    return {(image.entry + 16) & 4095u};
}

int main(int argc, char **argv) try {
    const bool disc_only = argc == 4 && std::string(argv[3]) == "--disc-only";
    const bool external = argc == 5 && std::string(argv[3]) == "--recordings";
    if (argc != 3 && !disc_only && !external) return 2;
    fs::path game = argv[1];
    disc_programs(game / "disc" / "SLUS_211.91");
    for (int unit = 0; !disc_only && unit < 2; ++unit) {
        auto folder = (external ? fs::path(argv[4]) : game) / (unit ? "vu1" : "vu0");
        if (!fs::is_directory(folder)) continue;
        for (const auto &file : fs::directory_iterator(folder)) {
            auto path = file.path();
            auto name = path.filename().string();
            if (name.size() != 25 || name[16] != '_' || path.extension() != ".bin") continue;
            Image image;
            image.unit = unit;
            image.entry = std::stoul(name.substr(17, 4), nullptr, 16);
            image.key = std::stoull(name.substr(0, 16), nullptr, 16);
            image.order = file.last_write_time().time_since_epoch().count();
            image.code.resize(unit ? 16384 : 4096);
            std::ifstream in(path, std::ios::binary);
            if (!in.read(reinterpret_cast<char *>(image.code.data()), image.code.size()) || in.peek() != EOF)
                throw std::runtime_error("bad recording " + name);
            add(std::move(image), true);
        }
    }

    // The game also enters the return sites of calls and routines addressed via VI00.
    std::vector<Image> targets;
    for (const auto &[id, image] : programs) {
        if (!image.unit) continue;
        std::set<unsigned> entries;
        for (auto pc : cttr::vectors::reachable(1, image.code.data(), image.entry)) {
            if (word(image, pc + 4) >> 31) continue;
            auto lo = word(image, pc), op = lo >> 25;
            if (op == 33 || op == 37) entries.insert((pc + 16) & 16383);
            if (op == 8 && !(lo & 0x7800)) entries.insert((lo & 2047) * 8);
        }
        for (auto pc : entries) {
            targets.push_back(image);
            targets.back().entry = pc;
        }
    }
    for (auto &image : targets) add(std::move(image), false);
    std::ofstream out(argv[2]);
    for (const auto &[id, image] : programs) {
        auto mask = image.unit ? 16383u : 4095u;
        auto code = image.code.data();
        auto pcs = cttr::vectors::reachable(image.unit, code, image.entry);
        auto returns = local_returns(image, pcs);
        int local_return = returns.empty() ? -1 : int(returns.front());
        cttr::vectors::Schedule plan(code, mask, image.entry, local_return);
        out << "P " << image.unit << ' ' << std::hex << std::setfill('0') << std::setw(16) << image.key
            << std::dec << ' ' << image.entry << ' ' << plan.valid << ' ' << local_return << '\n';
        if (!plan.valid) continue;
        for (auto &[edge, states] : plan.transitions) {
            if (plan.sites.at(edge.first).arrivals.size() == 1 && plan.sites.at(edge.second).arrivals.size() == 1) continue;
            out << "T " << edge.first << ' ' << edge.second;
            for (auto next : states) out << ' ' << next;
            out << '\n';
        }
        for (auto &[pc, site] : plan.sites) {
            auto lo = word(image, pc), hi = word(image, pc + 4);
            auto kick = !(hi >> 31) && vu::is_xgkick(lo) ? vu::kick_delay(code, mask, pc) : 0;
            auto deps = vu::Dependencies(lo, hi);
            out << pc << ' ' << lo << ' ' << hi << ' ' << vu::reads_q(hi) << ' ' << kick
                << ' ' << (deps.delayed ? deps.integer : 0);
            for (auto stall : site.stalls) out << ' ' << stall;
            out << '\n';
        }
    }
    out.close();
    return out.fail();
} catch (const std::exception &error) {
    std::fprintf(stderr, "CTTR VU catalog failed: %s\n", error.what());
    return 1;
}
