#pragma once
#include "pause.hpp"
#include <array>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace cttr::pause {
struct Label {
    std::string text;
    float x,y,size;
    unsigned color;
    bool left=false;
};
// SDL publishes menu data only. The EE consumes one coherent page for the
// whole frame, through the game's own Scrooby text widgets.
struct Sheet {
    static constexpr int title=7;
    std::array<std::string,8> text{};
    std::array<unsigned,7> alternatives{};
    std::array<std::string,8> roster{};
    std::array<bool,8> ready{};
    bool standings=false;
    bool characterSelect=false;
    bool modeSelect=false;
    std::vector<Label> details;
    std::array<unsigned,8> places{};
    int seat=-1;
    int selected=-1;
    // The logical item can change while the highlighted slot stays put
    // (for example, when paging through bindings with the shoulders).
    int section=-1, item=-1;
    bool contrast=false;
    bool active() const { return selected>=0 && selected<title; }
};
inline std::mutex sheetMutex;
inline Sheet requested,visible;
inline void publishSheet(Sheet next) {
    std::lock_guard lock(sheetMutex);
    requested=std::move(next);
}
// Only the EE reads or changes this flag. Compare the selections the
// player actually sees, coalescing any redundant SDL events in a field.
inline bool moveSoundPending=false;
inline void latch() {
    if (!page.load()) {
        moveSoundPending=false;
        if (visible.active()) visible={};
        return;
    }
    std::lock_guard lock(sheetMutex);
    if (!requested.active() || !visible.active() || requested.section!=visible.section)
        moveSoundPending=false;
    else if (requested.item!=visible.item)
        moveSoundPending=true;
    visible=requested;
}

// SLUS-21191. At 30C4D4 the renderer has pushed the parent transform.
// Draw these rows without the old selection's scale matrix. Its unused
// 64 bytes can hold the temporary UTF-16 label until the shadow and face
// have both been drawn. Never overwrite the shared localization strings.
struct WidgetEdit {
    unsigned widget=0;
    std::array<unsigned char,0x60> original{};
    unsigned pointer=0,scale=0;
    void end(unsigned char* ram) {
        if (!widget) return;
        auto* w=ram+widget;
        std::memcpy(w+0x10,original.data(),original.size());
        std::memcpy(w+0x8c,&pointer,4);
        std::memcpy(w+0x9c,&scale,4);
        widget=0;
    }

    // Called only for a validated US text widget. Classic prompts must
    // preserve animations, so use the matrix only when already disabled.
    void prompt(unsigned char* ram,unsigned at,const std::u16string& text) {
        unsigned flags;
        std::memcpy(&flags,ram+at+0x6c,4);
        if ((flags&0x20000u) || text.size()>31) return;
        replaceText(ram,at,text.c_str(),text.size()+1);
    }

    void redirect(unsigned char* ram,unsigned at,unsigned address) {
        auto* w=ram+at;
        widget=at;
        std::memcpy(original.data(),w+0x10,original.size());
        std::memcpy(&pointer,w+0x8c,4);
        std::memcpy(&scale,w+0x9c,4);
        std::memcpy(w+0x8c,&address,4);
    }

    void replaceText(unsigned char* ram,unsigned at,const char16_t* text,size_t units) {
        redirect(ram,at,at+0x10);
        std::memcpy(ram+at+0x10,text,units*sizeof(char16_t));
    }

    bool label(unsigned char* ram,unsigned at,const Label& line,bool board=false) {
        if (line.text.size()>31 || at<0x700000 || at>0x1ffff00 || (at&3)) return false;
        auto* w=ram+at;
        unsigned type,flags;
        std::memcpy(&type,w,4);
        std::memcpy(&flags,w+0x6c,4);
        if (type!=0x574de0 || (flags&255)!=4) return false;
        std::array<char16_t,32> text{};
        for (size_t i=0;i<line.text.size();i++) text[i]=static_cast<unsigned char>(line.text[i]);
        replaceText(ram,at,text.data(),line.text.size()+1);
        auto put=[&](int off,auto v){static_assert(sizeof(v)==4);std::memcpy(w+off,&v,4);};
        put(0x6c,flags&~(line.left?0x200ffu:0x20000u));
        put(0x50,line.color);
        put(0x54,line.color);
        put(0x58,0x00160280u);
        put(0x5c,line.x+(line.left?.5f:0.f));
        put(0x60,line.y-(board?boardOffset:0.f));
        put(0x64,0.f);
        put(0x68,0.f);
        put(0x9c,line.size);
        return true;
    }

    bool begin(unsigned char* ram,unsigned at,int row,const Sheet& sheet,bool board=false) {
        const bool pair=board && sheet.seat>=0 && (row<4 || (row>=8 && row<12));
        const int seat=row>=8?row-4:row;
        if (pair) row=seat%4;
        if (!sheet.active() || row<0 || row>Sheet::title || at<0x700000 || at>0x1ffff00 || (at&3)) return false;
        const auto& text=pair?sheet.roster[seat]:sheet.text[row];
        if (text.size()>31) return false;
        auto* w=ram+at;
        auto word=[&](int off){ unsigned n; std::memcpy(&n,w+off,4); return n; };
        if (word(0)!=0x574de0 || (word(0x6c)&255)!=4) return false; // centered text
        auto put=[&](int off,auto value){static_assert(sizeof(value)==4); std::memcpy(w+off,&value,4);};
        std::array<char16_t,32> label{};
        for (size_t i=0;i<text.size();++i) label[i]=static_cast<unsigned char>(text[i]);
        replaceText(ram,at,label.data(),text.size()+1);
        put(0x6c,word(0x6c)&~0x20000u);
        const bool heading=row==Sheet::title, selected=row==sheet.selected;
        const bool table=sheet.standings && row<4 && (pair || sheet.seat<0);
        const auto rank=table?sheet.places[seat]:0u;
        const unsigned color=rank?(rank==1?0xffffcc00u:rank==2?0xffdedfffu:rank==3?0xffffad71u:0xffffffffu):
            sheet.standings && row==4?0xff96eb83u:pair?(seat==sheet.seat?0xffffffffu:sheet.ready[seat]?0xff96eb83u:0xffc48abdu):heading?0xffff6600u:selected?0xffffcc00u:sheet.contrast?0xffffffffu:0xffaa70aau;
        put(0x50,color);
        put(0x54,color);
        // All seven lines use the full centered canvas. In particular
        // PREFERENCES normally has a much narrower, offset text box.
        const float base=pair?(table?.84f:.68f):heading?(board?1.2f:1.5f):22.f/24;
        float width=0;
        bool icon=false;
        for (unsigned char ch:text) {
            if (ch>=0xb7 && ch<=0xbd) { width+=2.f; icon=true; }
            else width+=ch==' '?0.6f:ch=='I' || ch=='1' || ch=='/'?0.65f:ch=='W' || ch=='M'?1.45f:1.f;
        }
        const float limit=pair?10.3f:heading?25.f:selected?17.2f:16.f;
        const float normal=icon?.72f:base;
        const float size=std::min(normal*(selected?(icon?1.08f:1.2f):1.f),limit/std::max(1.f,width));
        put(0x58,heading?0x00240280u:0x00160280u);
        // Center the full span, including the part of a multi-key sprite
        // that extends beyond the native single-character advance.
        const unsigned extras=heading?0:sheet.alternatives[row];
        put(0x5c,pair?(seat<4?-.142f:.142f):extras?-.024f*size*extras:0.f);
        const float y=heading?(board?.508f:.609375f):.5234375f-row*.05f-(board?boardOffset:0.f);
        put(0x60,y+(base-size)*.015625f);
        put(0x64,0.f);
        put(0x68,0.f);
        put(0x9c,size);
        return true;
    }
};
}
