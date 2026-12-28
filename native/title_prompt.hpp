#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>

namespace cttr::title {
// The USA title text has room for twenty characters and a UTF-16 terminator.
// The window publishes the binding. Only the guest thread may edit guest RAM.
using Text=std::array<char16_t,21>;
inline std::mutex guard;
inline Text requested{};
inline void publish(const std::string& key) {
    Text text{};
    const std::string line=key.empty() || key.size()>14 ? "Press  START  button" : "Press "+key;
    for (unsigned i=0;i<line.size();++i) {
        if (line[i]<32 || line[i]>126) return;
        text[i]=line[i];
    }
    std::lock_guard lock(guard);
    requested=text;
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
inline void update(std::uint8_t* ram) {
    if (!loaded(ram) || !(widgetWord(ram,0x6c)&0x10000)) return;
    static Text last{};
    static constexpr char16_t original[]=u"Press  START  button";
    static_assert(sizeof(original)==sizeof(Text));
    if (std::memcmp(ram+at,original,sizeof(Text)) && (!last[0] || std::memcmp(ram+at,last.data(),sizeof(Text)))) return;
    std::lock_guard lock(guard);
    if (!requested[0] || !std::memcmp(ram+at,requested.data(),sizeof(Text))) return;
    last=requested;
    std::memcpy(ram+at,last.data(),sizeof(Text));
}
}
