#pragma once
#include "input_glyph.hpp"
#include <atomic>
#include <mutex>

namespace cttr::glyph {
// Window publishes complete layouts. The graphics thread owns the texture
// cache and needs the lock only when a binding or active device changes.
inline std::mutex guard;
inline Layout current;
inline std::atomic<unsigned> revision{};
inline void publish(Layout next) {
    std::lock_guard lock(guard);
    if (next==current) return;
    current=std::move(next);
    ++revision;
}

// SLUS-21191 uses individual indexed sprites for these controls, including
// the small standalone prompts and the ones embedded in tutorial text.
// Match only known images, never a character in an unrelated text font.
inline int sprite(std::uint64_t id,int size) {
    if (size==64) return id==0x493b84f4a0735939ull ? select : -1;
    if (size!=32) return -1;
    switch (id) {
    case 0x774fb6d19b1081f7ull: return cross;
    case 0xf2e1ec16d8ed4c11ull: return circle;
    case 0x1179b6ea473ddc1bull: // inline and menu triangle
    case 0xccda5d0353b8c0bfull: // park interaction marker above NPCs
        return triangle;
    case 0x0e9c8048eaca2b4aull: return square;
    case 0xdc4fe68c4508635eull: return leftStick;
    case 0xab52133e9bf1dd3bull: return rightStick;
    case 0xd13c560172dd5fb5ull: return dpad;
    case 0xa18f902866f81f18ull: return r1;
    default: return -1;
    }
}

struct Sprite {
    static constexpr int size=96;
    std::array<std::uint32_t,size*size> pixels{};
    int units=15,rows=15;
    // The game samples these icons bottom to top, with opaque alpha at 128.
    void fill(int x,int y,int w,int h,std::uint32_t ink) {
        const int x0=x*size/units,x1=(x+w)*size/units;
        const int offset=(size-15*size/rows)/2;
        for(int i=offset+y*size/rows;i<offset+(y+h)*size/rows;i++)
            std::fill_n(pixels.data()+(size-1-i)*size+x0,x1-x0,(ink&0xffffffu)|0x80000000u);
    }
    void text(int x,int y,int,const std::string& str,std::uint32_t ink) {
        for (unsigned char ch:str) {
            const char* dots=kFont[(ch>=32 && ch<=126?ch:'?')-32];
            for(int j=0;j<8;j++) for(int i=0;i<5;i++)
                if (dots[j*6+i]=='#') fill(x+i,y+j,1,1,ink);
            x+=6;
        }
    }
    explicit Sprite(Icon icon) {
        if (icon.label=="NumEnter") icon.label="NEnt";
        if (icon.label=="Options") icon.label="Opt";
        if (icon.label=="RShift") icon.label="RShft";
        if (icon.label.size()>5) icon.label.resize(5);
        units=width(icon);
        // Long keycaps keep their landscape shape inside a square sprite.
        rows=std::max(15,units*2/3);
        draw(*this,0,0,1,icon);
    }
};

template<class Texture>
inline void update(Texture* texture,int button,unsigned& version) {
    if (version==revision.load()) return;
    Icon icon;
    unsigned stamp;
    {
        std::lock_guard lock(guard);
        icon=current[button];
        stamp=revision.load();
    }
    const Sprite glyph(icon);
    if (texture->Update(texture->GetRect(),glyph.pixels.data(),Sprite::size*4)) version=stamp;
}
}
