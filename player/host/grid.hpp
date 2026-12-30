#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace cttr::online {
inline constexpr unsigned capacity=8;
enum class Mode : unsigned { race, grandPrix, battle, stunt };
inline constexpr const char* modeNames[]={"Race","Grand Prix","Battle Arena","Stunt Arena"};
inline constexpr bool validMode(Mode mode) { return unsigned(mode)<std::size(modeNames); }
inline constexpr const char* modeName(Mode mode) { return modeNames[unsigned(mode)]; }
inline constexpr std::string_view drivers[]={"Crash","Cortex","Pasadena","Crunch","Coco","Nina","N. Gin","Von Clutch"};
inline constexpr const char* characters[]={"crash","neocortex","pasadena","crunch","coco","nina","ngin","vonclutch"};
inline constexpr unsigned maxName=8;
inline bool validName(std::string_view n) {
    return n.size() && n.size()<=maxName && n.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")==n.npos;
}
struct Member {
    std::string name;
    unsigned driver=0, car=0;
    bool ready=false;
    std::string country;
    bool operator==(const Member&) const = default;
    explicit operator bool() const { return !name.empty(); }
};
struct Pick {
    char name[maxName+1]{};
    unsigned driver=0,car=0;
};
using Pads=std::array<std::uint64_t,capacity>;
}
