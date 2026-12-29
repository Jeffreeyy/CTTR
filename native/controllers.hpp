#pragma once
#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace cttr {
struct Controller {
    int dead[2]{}, sensitivity[2]{100,100}, invert[2]{};
    int rumble = 100, trigger = -1;
    std::uint16_t binding[16]{};

    Controller() {
        for (int i=0; i<16; ++i) binding[i] = 1u << i;
    }
    std::uint16_t map(std::uint16_t mask) const {
        return mask ? binding[std::countr_zero(mask)] : 0;
    }
    int source(int target) const {
        for (int i=0;i<16;++i) if (binding[i]==(1u<<target)) return i;
        return -1;
    }
    void assign(int target,int physical) {
        const int old=source(target);
        if (old>=0) std::swap(binding[old],binding[physical]);
        else binding[physical]=1u<<target;
    }
    void adjust(int stick, int& x, int& y) const {
        if (invert[stick]) y = std::clamp(-y,-32768,32767);
        if (!dead[stick] && sensitivity[stick]==100) return;
        const double radius = std::hypot(double(x),double(y));
        const double inner = dead[stick]*32767.0/100;
        if (radius <= inner) { x = y = 0; return; }
        // Shape the radius before the existing round-to-square conversion.
        // Retain full travel and direction even with low sensitivity.
        const double r = std::min(1.0,(radius-inner)/(32767.0-inner));
        const double gain = std::pow(r,100.0/sensitivity[stick])*32768.0/radius;
        x = std::clamp(int(std::lround(x*gain)),-32768,32767);
        y = std::clamp(int(std::lround(y*gain)),-32768,32767);
    }
    bool set(std::string_view key, std::string_view value) {
        static constexpr std::string_view source[] = {
            "back","leftstick","rightstick","start","dpup","dpright","dpdown","dpleft",
            "lefttrigger","righttrigger","leftshoulder","rightshoulder","y","b","a","x"};
        static constexpr std::string_view target[] = {
            "select","l3","r3","start","up","right","down","left",
            "l2","r2","l1","r1","triangle","circle","cross","square"};
        for (int i=0;i<16;++i) {
            if (source[i]!=key) continue;
            if (value=="none") { binding[i]=0; return true; }
            for (int j=0;j<16;++j)
                if (target[j]==value) { binding[i]=1u<<j; return true; }
            return false;
        }
        int v = 0;
        auto parsed = std::from_chars(value.data(),value.data()+value.size(),v);
        if (parsed.ec!=std::errc{} || parsed.ptr!=value.data()+value.size() || v<0) return false;
        if (key=="left_deadzone" && v<=80) dead[0]=v;
        else if (key=="right_deadzone" && v<=80) dead[1]=v;
        else if (key=="left_sensitivity" && v>=25 && v<=200) sensitivity[0]=v;
        else if (key=="right_sensitivity" && v>=25 && v<=200) sensitivity[1]=v;
        else if (key=="invert_left_y" && v<=1) invert[0]=v;
        else if (key=="invert_right_y" && v<=1) invert[1]=v;
        else if (key=="vibration" && v<=100) rumble=v;
        else if (key=="trigger_deadzone" && v<=90) trigger=v*32767/100;
        else return false;
        return true;
    }
};

inline Controller controllers[4];

inline std::string_view trim(std::string_view s) {
    auto first=s.find_first_not_of(" \t\r\n");
    if (first==s.npos) return {};
    return s.substr(first,s.find_last_not_of(" \t\r\n")-first+1);
}

// Parse into temporary profiles, so a broken file never applies half a layout.
inline bool load_controllers(std::FILE* file, int& line) {
    Controller pending[4];
    int player=-1;
    char buffer[512];
    while (std::fgets(buffer,sizeof(buffer),file)) {
        ++line;
        std::string_view row(buffer);
        if (row.size()==sizeof(buffer)-1 && row.back()!='\n') return false;
        if (line==1 && row.starts_with("\xef\xbb\xbf")) row.remove_prefix(3);
        row=trim(row.substr(0,row.find('#')));
        if (row.empty()) continue;
        if (row.size()==3 && row[0]=='[' && row[2]==']' && row[1]>='1' && row[1]<='4') {
            player=row[1]-'1';
            continue;
        }
        auto split=row.find('=');
        if (player<0 || split==row.npos) return false;
        const auto value=trim(row.substr(split+1));
        if (value.empty() || !pending[player].set(trim(row.substr(0,split)),value)) return false;
    }
    if (std::ferror(file)) return false;
    std::copy_n(pending,4,controllers);
    return true;
}
}
