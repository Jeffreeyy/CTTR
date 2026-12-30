#pragma once
#include "pause_page.hpp"
#include "registers.hpp"

namespace cttr::board {
// SLUS-21191 front end. Match both resource IDs and the active English
// labels. The same text table also contains unused network setup pages.
enum class Selection { away, split, network };
inline std::atomic<bool> enabled{};
inline std::atomic<Selection> selection{Selection::away};
inline unsigned seen=0,age=0;
inline Selection highlighted=Selection::away;
inline pause::Sheet requested,visible;
inline std::mutex guard;

// A shortcut opens the lobby from either row. The original game handles
// normal confirmation of Split Screen.
enum class Input { confirm, shortcut };
inline bool handles(Input button) {
    const auto row=selection.load();
    return row==Selection::network || (button==Input::shortcut && row==Selection::split);
}

inline void publish(pause::Sheet page) {
    std::lock_guard lock(guard);
    requested=std::move(page);
}

// EE thread only. Allow for fields in which the UI does not redraw.
inline void tick() {
    if (seen==3) {
        selection=highlighted==Selection::away?Selection::split:highlighted;
        age=3;
    } else if (age && !--age) selection=Selection::away;
    seen=0;
    highlighted=Selection::away;
    if (age) {
        std::lock_guard lock(guard);
        visible=requested;
    } else if (visible.active()) visible={};
}

inline Selection observe(unsigned id,unsigned group,std::u16string_view text,unsigned color) {
    Selection row;
    if (id==0x10600db0 && group==0xa4112543 && text==u"Split Screen") {
        seen|=1;
        row=Selection::split;
    } else if (id==0xd6e43433 && group==0xe0167654 && (text==u"LAN Play" || text==u"System Link")) {
        seen|=2;
        row=Selection::network;
    } else return Selection::away;
    if ((color&0xffffff)==0xffcc00) highlighted=row;
    return row;
}

// Keep the original tilted heading, background, and bottom controls. Only
// suppress the two monitor diagrams while the board displays lobby rows.
inline bool hideDiagram(const unsigned char* ram,unsigned at) {
    if (!visible.active() || at<0x700000 || at>0x1ffff00 || (at&3)) return false;
    auto word=[&](unsigned off) { unsigned v; std::memcpy(&v,ram+at+off,4); return v; };
    return word(0)==0x574ca0 &&
        ((word(8)==0xbb4dc399 && word(12)==0x87172695 && word(0x58)==0x00600060) ||
         (word(8)==0x00f6ef0a && word(12)==0x6cda2908 && word(0x58)==0x004000e0));
}

struct Rows {
    int index=-1;
    int detail=-1;
    bool paused=false;
    pause::Label extra{};
    const auto& sheet() const { return paused?pause::visible:visible; }
    bool repeat(unsigned char* ram,unsigned at,pause::WidgetEdit& edit) {
        if (!edit.widget || edit.widget!=at || (detail<0 && index<=0)) return false;
        edit.end(ram);
        if (detail>=0) {
            if (!extra.text.empty()) return edit.label(ram,at,extra);
            if (size_t(detail)>=sheet().details.size()) return false;
            return edit.label(ram,at,sheet().details[detail],!paused);
        }
        return edit.begin(ram,at,index,visible,true);
    }
    bool root(unsigned char* ram,unsigned at,int row,std::u16string_view text,unsigned color,pause::WidgetEdit& edit) {
        if (row<0 || row>=7 || !pause::enabled(pause::page.load(),pause::settingsRow)) return false;
        constexpr unsigned yellow=0xffffcc00u,purple=0xffaa70aau;
        const auto line=[](std::string value,int slot,unsigned col) {
            const float size=col==yellow?1.06f:.84f;
            return pause::Label{value,0.f,pause::rootTop-pause::rootPitch*slot+(.92f-size)*.015625f,size,col};
        };
        if (row==pause::settingsRow) {
            const bool focus=pause::multiplayerFocus && color==yellow;
            paused=true;
            index=0;
            extra=line("SETTINGS",row+1,focus?purple:color);
            return edit.label(ram,at,line("MULTIPLAYER",row,focus?yellow:purple));
        }
        std::string value(text.begin(),text.end());
        for (auto& ch:value) if (ch>='a' && ch<='z') ch-=32;
        return edit.label(ram,at,line(value,row+(row>pause::settingsRow),color));
    }
    bool begin(unsigned char* ram,unsigned at,Selection row,pause::WidgetEdit& edit) {
        if (row==Selection::away) return false;
        if (!visible.active()) {
            if (row!=Selection::network) return false;
            // Keep the original menu's position and highlight color.
            constexpr char16_t label[]=u"ONLINE / LAN";
            edit.replaceText(ram,at,label,std::size(label));
            unsigned flags;
            std::memcpy(&flags,ram+at+0x6c,4);
            flags&=~0x20000u; // the label temporarily occupies the matrix
            std::memcpy(ram+at+0x6c,&flags,4);
            const unsigned bounds=0x00160280;
            const float x=0.f;
            std::memcpy(ram+at+0x58,&bounds,4);
            std::memcpy(ram+at+0x5c,&x,4);
            return true;
        }
        if (row==Selection::split) return edit.begin(ram,at,pause::Sheet::title,visible,true);
        if (!edit.begin(ram,at,0,visible,true)) return false;
        index=0;
        return true;
    }

    // At 30C6F0 the game has popped the text transform but has yet to
    // restore s1 (the widget) and s2 (the graphics globals). Re-enter the
    // balanced push/draw/pop sequence once per non-empty row. Reuse the
    // current stack frame, including the saved return address.
    bool next(machine::Cpu& cpu,const unsigned char* ram,const pause::WidgetEdit& edit) {
        if (index<0 || !edit.widget || cpu.r[17].w[0]!=edit.widget ||
            cpu.r[18].w[0]!=0x5d0000) return false;
        int n=index+1;
        int count=extra.text.empty()?int(sheet().details.size()):1;
        if (index==0 && detail+1<count) {
            ++detail;
            n=0;
        } else {
            if (paused || !visible.active()) return false;
            detail=-1;
            if (visible.seat>=0) {
                if (index<4) n=index+8;
                else if (index>=8) n=index-7;
            }
            while (n<pause::Sheet::title && visible.text[n].empty()) ++n;
            if (n==pause::Sheet::title) return false;
        }
        unsigned word;
        std::memcpy(&word,ram+0x30c4b8,4);
        if (word!=0x8c435f08) return false;
        index=n;
        machine::set32(cpu.r[2],0x5d0000);
        machine::set32(cpu.r[5],0);
        cpu.pc=0x30c4b8;
        return true;
    }
};
}
