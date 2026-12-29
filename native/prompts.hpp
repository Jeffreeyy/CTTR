#pragma once
#include "pause_page.hpp"
#include "title_prompt.hpp"
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

namespace cttr::prompts {
// Four face glyphs in the US PlayStation text table. Other platforms have
// different codes. Never infer a control from an unrecognized glyph.
using Labels=std::array<std::string,4>;
inline std::mutex guard;
inline Labels labels;
inline std::atomic<bool> enabled{},paused{};
inline std::atomic<bool> interactive{},backHint{};
inline unsigned pauseTicks=0,backTicks=0;
inline void tick() {
    pause::tick();
    pause::latch();
    if(backTicks && !--backTicks) backHint=false;
    if(pauseTicks && !--pauseTicks) paused=false;
}
inline void publish(Labels value) {
    std::lock_guard lock(guard);
    labels=std::move(value);
    enabled=!labels[0].empty() || !labels[1].empty() || !labels[2].empty() || !labels[3].empty();
}
inline std::string compact(std::string key) {
    if(key=="Left Mouse") return "LMB";
    if(key=="Right Mouse") return "RMB";
    if(key=="Middle Mouse") return "MMB";
    if(key=="Left Ctrl" || key=="Left Control") return "Ctrl";
    if(key=="Left Shift") return "Shift";
    if(key=="Backspace") return "Bksp";
    if(key=="Return") return "Enter";
    if(key.size()>8 || key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ")!=key.npos) return {};
    return key;
}
inline std::u16string format(const std::u16string& src,const Labels& keys) {
    using namespace std::literals;
    auto text=src;
    bool changed=false;
    for(size_t i=0;i<text.size();++i) {
        const unsigned n=unsigned(text[i])-0xb9u;
        if(n>=keys.size()) continue;
        auto key=compact(keys[n]);
        if(key.empty()) return {};
        text.replace(i,1,std::u16string(key.begin(),key.end()));
        i+=key.size()-1;
        changed=true;
    }
    if(!changed) return {};
    if(src.size()==1) return text;
    auto shorten=[&](auto from,auto to) {
        size_t pos=0;
        while(text.size()>src.size() && (pos=text.find(from,pos))!=text.npos)
            text.replace(pos,from.size(),to);
    };
    shorten(u"Press "sv,u"");
    shorten(u"press "sv,u"");
    shorten(u" to "sv,u" ");
    shorten(u"SELECT"sv,u"OK");
    shorten(u"Select"sv,u"OK");
    shorten(u"Continue"sv,u"Go");
    shorten(u"CONTINUE"sv,u"GO");
    shorten(u"Space"sv,u"Spc");
    return text;
}

// One synchronous text draw, including its shadow. Restore the exact string
// before returning to the UI. No allocation or persistent pointer in EE RAM.
struct Draw {
    pause::WidgetEdit edit;
    unsigned addr=0,bytes=0;
    std::array<char16_t,256> saved{},rendered{};
    void end(unsigned char* ram) {
        edit.end(ram);
        if(bytes && !std::memcmp(ram+addr,rendered.data(),bytes))
            std::memcpy(ram+addr,saved.data(),bytes);
        bytes=0;
    }
    void begin(unsigned char* ram,unsigned widget) {
        end(ram);
        if(widget<0x700000 || widget>0x1ffff00 || (widget&3)) return;
        auto word=[&](unsigned at){unsigned v;std::memcpy(&v,ram+at,4);return v;};
        if(word(widget)!=0x574de0) return;
        addr=word(widget+0x8c);
        if(addr<0x700000 || addr>0x2000000-sizeof(saved) || (addr&1)) return;
        size_t n=0;
        bool found=false;
        for(;n<saved.size();++n) {
            std::memcpy(&saved[n],ram+addr+2*n,2);
            if(!saved[n]) break;
            if(saved[n]>=0xb9 && saved[n]<=0xbc) found=true;
        }
        static const bool trace=std::getenv("CTTR_PROMPT_TRACE")!=nullptr;
        if(trace && n && n<saved.size()) {
            static unsigned count=0;
            if(count++<40) std::fprintf(stderr,"[widget] %x %x len=%u glyph=%u\n",widget,addr,unsigned(n),unsigned(found));
        }
        if(n==5 && !std::memcmp(saved.data(),u"PAUSE",10)) {
            pauseTicks=5;
            paused=true;
        }
        if (n && n<=14) {
            const int row=pause::observe({saved.data(),n},word(widget+0x50));
            if (interactive && edit.begin(ram,widget,row,pause::visible)) return;
        }
        // Change just the text for this draw. The scene still owns the
        // title prompt's visibility, font, shadow and animation.
        if (interactive && n<saved.size()) {
            const std::u16string_view text(saved.data(),n);
            if (text==u"BACK \xb3" || text==u"\xb3 BACK " || text==u"\xb3 BACK") {
                backTicks=5;
                backHint=true;
            }
            if (widget==title::widget && title::matches(ram,text)) {
                const auto prompt=title::prompt();
                if (!prompt[0]) return;
                bytes=sizeof(prompt);
                std::memcpy(saved.data(),ram+addr,bytes);
                std::memcpy(rendered.data(),prompt.data(),bytes);
            } else if (text==u"PREFERENCES" &&
                       ((word(widget+8)==0xf493de3au && word(widget+12)==0xec5fd445u) ||
                        (pause::enabled(pause::page.load(),pause::settingsRow) &&
                         (word(widget+0x50)==0xffffcc00u || word(widget+0x50)==0xffaa70aau)))) {
                // The US pause row's widget ID is stable even during the
                // opening fade, before a whole page is ready for input.
                bytes=sizeof(u"SETTINGS");
                std::memcpy(rendered.data(),u"SETTINGS",bytes);
            }
            if (bytes) {
                std::memcpy(ram+addr,rendered.data(),bytes);
                return;
            }
        }
        if(!found || n==saved.size() || !enabled) return;
        std::lock_guard lock(guard);
        auto result=format({saved.data(),n},labels);
        if(result.empty()) return;
        if(result.size()>n) {
            // Single-glyph strings have no space for "Space" or "LMB".
            // Keep the label in this widget for the duration of its draw.
            edit.prompt(ram,widget,result);
            return;
        }
        bytes=unsigned((result.size()+1)*2);
        std::memcpy(rendered.data(),result.c_str(),bytes);
        std::memcpy(ram+addr,rendered.data(),bytes);
        if(trace) std::fprintf(stderr,"[prompt] %x %s\n",widget,std::string(result.begin(),result.end()).c_str());
    }
};
inline Draw draw;
}
