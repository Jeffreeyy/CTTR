#include "ee_decode.hpp"

#include <array>
#include <cstddef>

namespace cttr::ee {
namespace {
enum class Group {
    Main, Special, Regimm, Multimedia, Packed0, Packed1, Packed2, Packed3,
    Cop0, Cop1, Cop2, Branch0, Branch1, Branch2, System, Float, Fixed,
    Vector, Extended, Count
};

struct Code {
    Op op;
    Kind kind;
};

constexpr auto tables = [] {
    std::array<std::array<Code, 128>, size_t(Group::Count)> groups{};
    auto put = [&](Group group, unsigned index, Code code) {
        auto &slot = groups[size_t(group)][index];
        if (slot.op != Op::Invalid) throw "duplicate EE selector";
        slot = code;
    };
#define EE_OP(group, selector, name, kind) put(Group::group, selector, {Op::name, Kind::kind});
#include "ee_opcodes.inc"
#undef EE_OP
    return groups;
}();

constexpr Code select(Group group, unsigned index) {
    return tables[size_t(group)][index];
}

Code identify(uint32_t word) {
    const unsigned major = word >> 26, fn = word & 63;
    const unsigned format = word >> 21 & 31, target = word >> 16 & 31, sub = word >> 6 & 31;
    if (major == 0) return select(Group::Special, fn);
    if (major == 1) return select(Group::Regimm, target);
    if (major == 28) {
        switch (fn) {
        case 8:  return select(Group::Packed0, sub);
        case 40: return select(Group::Packed1, sub);
        case 9:  return select(Group::Packed2, sub);
        case 41: return select(Group::Packed3, sub);
        case 48: if (sub > 4) return {}; break;
        case 49: if (sub) return {}; break;
        }
        return select(Group::Multimedia, fn);
    }
    if (major < 16 || major > 18) return select(Group::Main, major);

    constexpr Group moves[]{Group::Cop0, Group::Cop1, Group::Cop2};
    constexpr Group branches[]{Group::Branch0, Group::Branch1, Group::Branch2};
    if (format == 8) return select(branches[major - 16], target);
    if (format < 16) return select(moves[major - 16], format);
    if (major == 16) return format == 16 ? select(Group::System, fn) : Code{};
    if (major == 17) {
        if (format == 16) return select(Group::Float, fn);
        if (format == 20) return select(Group::Fixed, fn);
        return {};
    }

    // COP2 uses the low two bits for a broadcast component or as part
    // of an extended function. Preserve the actual lane in the raw word.
    if (fn < 60) return select(Group::Vector, fn < 28 ? fn & ~3u : fn);
    const unsigned extended = 4 * sub + (fn & 3);
    return select(Group::Extended, sub < 4 || sub == 6 ? 4 * sub : extended);
}
}  // namespace

Instruction decode(uint32_t word) {
    const auto code = identify(word);
    return {word, code.op, code.kind};
}

const char *name(Op op) {
    constexpr const char *names[]{"Invalid",
#define EE_OP(group, selector, name, kind) #name,
#include "ee_opcodes.inc"
#undef EE_OP
    };
    static_assert(std::size(names) == size_t(Op::Count));
    return names[size_t(op)];
}
}  // namespace cttr::ee
