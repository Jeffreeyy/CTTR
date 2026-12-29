#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>

namespace cttr::title {
// The USA title text has room for twenty characters and a UTF-16 terminator.
// The window publishes the binding. Only the guest thread may edit guest RAM.
using Text=std::array<char16_t,21>;
inline std::mutex guard;
inline Text requested{};
inline Text fallback{};
inline constexpr char16_t original[]=u"Press  START  button";
static_assert(sizeof(original)==sizeof(Text));

inline void publish(const std::string& key,bool sprite=false) {
    Text text{};
    if (key.empty() || key=="-" || key=="Start" || key.size()>14 ||
        !std::all_of(key.begin(),key.end(),[](unsigned char c){ return c>=32 && c<=126; })) {
        std::memcpy(text.data(),original,sizeof(original));
    } else {
        auto line="Press "+key;
        constexpr std::string_view suffix=" to start";
        if (line.size()+suffix.size()<text.size()) line+=suffix;
        std::copy(line.begin(),line.end(),text.begin());
    }
    std::lock_guard lock(guard);
    fallback=text;
    if (sprite) {
        constexpr char16_t line[]=u"PRESS  \xb8  TO START";
        static_assert(sizeof(line)<=sizeof(Text));
        text={};
        std::memcpy(text.data(),line,sizeof(line));
    }
    requested=text;
}
inline Text prompt(bool hasButtons=true) {
    std::lock_guard lock(guard);
    return hasButtons?requested:fallback;
}
inline constexpr unsigned widget=0xebe2d0, at=0xea5294;
inline unsigned widgetWord(const std::uint8_t* ram,unsigned offset) {
    std::uint32_t x;
    std::memcpy(&x,ram+widget+offset,4);
    return x;
}
inline bool loaded(const std::uint8_t* ram) {
    return widgetWord(ram,0)==0x574de0 && widgetWord(ram,8)==0x0fbc32ec &&
           widgetWord(ram,12)==0x7149c225 && widgetWord(ram,0x8c)==at;
}

// Older quick saves can contain the previous port's zero-padded "Press Esc"
// in this exact slot. Let those saves follow the active device too.
inline bool matches(const std::uint8_t* ram,std::u16string_view text) {
    if (!loaded(ram)) return false;
    if (text==original) return true;
    if (text.size()<=6 || text.size()>=Text{}.size() || !text.starts_with(u"Press ")) return false;
    if (!std::all_of(text.begin(),text.end(),[](char16_t c){ return c>=32 && c<=126; })) return false;
    return std::all_of(ram+at+text.size()*2,ram+at+sizeof(Text),[](unsigned char c){ return c==0; });
}
}
