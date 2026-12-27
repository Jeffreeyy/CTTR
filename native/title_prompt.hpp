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
inline void update(std::uint8_t* ram) {
    constexpr unsigned widget=0xebe2d0, at=0xea5294;
    auto word=[ram](unsigned addr){ std::uint32_t x; std::memcpy(&x,ram+addr,4); return x; };
    if (word(widget)!=0x574de0 || word(widget+8)!=0x0fbc32ec || word(widget+12)!=0x7149c225 ||
        word(widget+0x8c)!=at || !(word(widget+0x6c)&0x10000)) return;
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
