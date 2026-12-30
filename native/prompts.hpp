#pragma once
#include "pause_page.hpp"
#include "multiplayer_board.hpp"
#include "race_setup.hpp"
#include "slot_ui.hpp"
#include "title_prompt.hpp"
#include "control_guide.hpp"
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
inline std::atomic<bool> interactive{},backHint{},atTitle{};
inline std::atomic<bool> results{},lobby{};
inline unsigned resultTicks=0,lobbyTicks=0;
inline unsigned pauseTicks=0,backTicks=0,titleTicks=0;
inline void tick() {
    board::tick();
    pause::tick();
    pause::latch();
    if(backTicks && !--backTicks) backHint=false;
    if(titleTicks && !--titleTicks) atTitle=false;
    if(resultTicks && !--resultTicks) results=false;
    if(lobbyTicks && !--lobbyTicks) lobby=false;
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
    board::Rows rows;
    unsigned addr=0,bytes=0,originalFont=0;
    std::array<char16_t,256> saved{},rendered{};
    void end(unsigned char* ram) {
        rows={};
        edit.end(ram);
        if (originalFont) {
            std::memcpy(ram+title::widget+0x84,&originalFont,4);
            originalFont=0;
        }
        if(bytes && !std::memcmp(ram+addr,rendered.data(),bytes))
            std::memcpy(ram+addr,saved.data(),bytes);
        bytes=0;
    }
    void begin(unsigned char* ram,unsigned widget) {
        if (rows.repeat(ram,widget,edit)) return;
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
        if (n && n<saved.size()) {
            if (online::game) {
                if (auto label=online::setup.observe(widget,word(widget+8),{saved.data(),n})) {
                    const size_t count=std::char_traits<char16_t>::length(label);
                    if (count<=n) {
                        bytes=unsigned((count+1)*sizeof(char16_t));
                        std::copy_n(label,count+1,rendered.data());
                        std::memcpy(ram+addr,rendered.data(),bytes);
                    } else edit.prompt(ram,widget,label);
                    return;
                }
            }
            const auto replacement=saves::label({saved.data(),n},word(widget+8));
            if (!replacement.empty()) {
                const auto count=std::min(n,replacement.size());
                bytes=unsigned((count+1)*sizeof(char16_t));
                std::copy_n(replacement.data(),count,rendered.data());
                rendered[count]=0;
                std::memcpy(ram+addr,rendered.data(),bytes);
                return;
            }
        }
        static const bool trace=std::getenv("CTTR_PROMPT_TRACE")!=nullptr;
        if(trace && n && n<saved.size()) {
            static unsigned count=0;
            if(count++<40) std::fprintf(stderr,"[widget] %x %x len=%u glyph=%u\n",widget,addr,unsigned(n),unsigned(found));
        }
        if (interactive && widget>=0xeb5560 && widget<=0xeb67b0 && word(widget+0x6c)>>8==0x102) {
            const unsigned id=word(widget+8);
            for (const auto& page:glyph::guideRows) for (int i=0;i<8;i++) {
                const auto& row=page[i];
                if (widget!=row.widget || id!=row.id) continue;
                edit.replaceText(ram,widget,row.label.data(),row.label.size()+1);
                auto put=[&](int off,auto v){static_assert(sizeof(v)==4);std::memcpy(ram+widget+off,&v,4);};
                // Face both columns inward, leaving room for the keycaps
                // and their separators on the transparent center panel.
                put(0x58,0x000c00b4u);
                put(0x5c,i<4?.339f-180.f/640:.681f);
                put(0x60,.450f-.060f*(i%4));
                put(0x6c,i<4?0x10201u:0x10200u);
                return;
            }
            for (const auto& row:glyph::mergedRows) if (widget==row.widget && id==row.id) {
                edit.replaceText(ram,widget,u"",1);
                return;
            }
        }
        if(n==5 && !std::memcmp(saved.data(),u"PAUSE",10)) {
            pauseTicks=5;
            paused=true;
        }
        if (n && n<=14) {
            const int row=pause::observe({saved.data(),n},word(widget+0x50));
            if (interactive && edit.begin(ram,widget,row,pause::visible)) {
                if (row==0 && !pause::visible.details.empty()) {
                    rows.index=0;
                    rows.paused=true;
                }
                return;
            }
            if (interactive && board::enabled && !pause::visible.active() &&
                rows.root(ram,widget,row,{saved.data(),n},word(widget+0x50),edit)) return;
        }
        // The scene still owns the prompt's visibility, shadow and animation.
        if (interactive && n<saved.size()) {
            const std::u16string_view text(saved.data(),n);
            if ((board::visible.characterSelect || board::visible.modeSelect) && text==u"Multiplayer" &&
                word(widget+8)==0x32ecc114 && word(widget+12)==0x86272f7f) {
                // Borrow the native title for this draw. The tilted
                // heading still needs its active transform, including on exit.
                const unsigned donor=board::visible.modeSelect?0xecc380:0xebd610;
                const unsigned label=word(donor+0x8c);
                const std::u16string_view title=board::visible.modeSelect?u"Multiplayer Setup":u"Character Select";
                const auto size=(title.size()+1)*sizeof(char16_t);
                if (word(donor)==0x574de0 && word(donor+8)==0xdebb0f26 &&
                    label>=0x700000 && label<=0x2000000-size &&
                    !std::memcmp(ram+label,title.data(),size)) edit.redirect(ram,widget,label);
                return;
            }
            if (board::enabled && (word(widget+0x6c)&255)==4) {
                const auto row=board::observe(word(widget+8),word(widget+12),text,word(widget+0x50));
                if (rows.begin(ram,widget,row,edit)) return;
            }
            // Results are one panel, including the prizes and Play Again
            // button. They do not use the race HUD's left/right anchors.
            if ((text==u"PRIZES" && word(widget+8)==0xb8bedcbe) ||
                (text==u"\xbc Play Again" && (word(widget+8)==0x6f54889a || word(widget+8)==0xae5888ba))) {
                resultTicks=5;
                results=true;
            }
            // The two lobby columns normally share one font character.
            // Give the second port its own two slots for joining and names.
            if ((text==u"PRESS \xb9 TO JOIN" || text==u"\xb9 USE NAME" ||
                 text==u"\xb9 READY" || text==u"\xbc NEW NAME") &&
                ((widget==0xeb1b20 && word(widget+8)==0xbabfdd3d) ||
                 (widget==0xeb2540 && word(widget+8)==0xbabfdd3c) ||
                 (widget==0xeb1bd0 && word(widget+8)==0x719d06fd) ||
                 (widget==0xeb25f0 && word(widget+8)==0x719d06fc))) {
                lobbyTicks=5;
                lobby=true;
                if (widget==0xeb2540 || widget==0xeb25f0) {
                    if (text==u"PRESS \xb9 TO JOIN") edit.prompt(ram,widget,u"PRESS  \xb7  TO JOIN");
                    else if (text==u"\xb9 USE NAME") edit.prompt(ram,widget,u"\xb7  USE NAME");
                    else if (text==u"\xb9 READY") edit.prompt(ram,widget,u"\xb7  READY");
                    else edit.prompt(ram,widget,u"\xbd  NEW NAME");
                    return;
                }
            }
            if (text==u"BACK \xb3" || text==u"\xb3 BACK " || text==u"\xb3 BACK") {
                backTicks=5;
                backHint=true;
            }
            if (widget==title::widget && title::matches(ram,text)) {
                titleTicks=5;
                atTitle=true;
                // The title's small font has fractions in the button
                // slots. Borrow the loaded front-end SELECT font only
                // during this validated draw and preserve its animation.
                constexpr unsigned donor=0xebb1f0;
                const unsigned font=word(donor+0x84);
                const bool valid=word(donor)==0x574de0 && word(donor+8)==0x88f191f8 &&
                    word(donor+12)==0x92064731 && font>=0x700000 && font<=0x1ffff00 &&
                    word(font)==0x57e648 && word(font+8)==0x94371965 && word(font+12)==0xc5d52508;
                const auto prompt=title::prompt(valid);
                if (!prompt[0]) return;
                if (prompt[7]==0xb8 && word(widget+0x84)) {
                    originalFont=word(widget+0x84);
                    std::memcpy(ram+widget+0x84,&font,4);
                }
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
            } else if (!enabled && n>1 && n<31) {
                // Only the button font uses these character codes for
                // input. Keep the original localization and line breaks.
                const unsigned font=word(widget+0x84);
                if (font>=0x700000 && font<=0x1ffff00 && word(font)==0x57e648 &&
                    word(font+8)==0x94371965 && word(font+12)==0xc5d52508) {
                    auto button=[](char16_t ch){return ch==0xb2 || ch==0xb3 || (ch>=0xb7 && ch<=0xbe);};
                    auto letter=[](char16_t ch){return (ch>='A' && ch<='Z') || (ch>='a' && ch<='z') ||
                        (ch>='0' && ch<='9');};
                    std::u16string spaced;
                    for (size_t i=0;i<n;++i) {
                        if (i && ((button(saved[i-1]) && letter(saved[i])) ||
                                  (letter(saved[i-1]) && button(saved[i])))) spaced+=u"  ";
                        if (i && i+1<n && saved[i]==' ' && (button(saved[i-1]) || button(saved[i+1])) &&
                            saved[i-1]!=' ' && saved[i+1]!=' ') spaced+=' ';
                        spaced+=saved[i];
                    }
                    if (spaced.size()!=n) edit.prompt(ram,widget,spaced);
                }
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
