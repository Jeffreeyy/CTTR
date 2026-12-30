#pragma once
#include "input_glyph.hpp"
#include <atomic>
#include <chrono>
#include <mutex>

namespace cttr::glyph {
// Window publishes complete layouts. The graphics thread owns the texture
// cache and needs the lock only when a binding, style or device changes.
inline std::mutex guard;
inline Layout current;
struct Cards {
    Layout foot,race;
    Icon aim,shoot,power;
    bool operator==(const Cards&) const = default;
};
inline Cards cards;
inline bool outlined=false;
inline std::atomic<unsigned> revision{};
inline std::atomic<bool> wide{};
inline std::chrono::steady_clock::time_point previewStart;
inline void publish(Layout next,bool outline=false,const Cards* sheets=nullptr) {
    std::lock_guard lock(guard);
    if (next==current && outlined==outline && (!sheets || *sheets==cards)) return;
    if (sheets) cards=*sheets;
    if (next[square].preview!=current[square].preview)
        previewStart=std::chrono::steady_clock::now();
    current=std::move(next);
    outlined=outline;
    wide=std::any_of(current.begin(),current.end(),[](const Icon& i){return i.group==Group::alternatives;});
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

// Two control diagrams are shipped as padded tiles. The last, narrow
// strip on the right is shared between both pictures.
constexpr int flop=count, firstCard=flop+1, firstGuide=firstCard+16, textureCount=firstGuide+6;
// Extras > Controller uses three smaller transparent diagrams with live
// text around them. Only two tiles in each diagram contain artwork.
constexpr std::uint64_t guides[]={
    0xbf5ba38e56892856ull,0x96a1b986cc3a34ccull, // on foot
    0x27a617400e3a990full,0xe21cefa14a0aba86ull, // driver
    0xe4d936f74fcd386full,0xddda97f0dbb166e9ull  // gunner
};
inline constexpr int guideHeight(int i) {return (i&1)?64:128;}
constexpr std::uint64_t tiles[]={
    0xee9e6a571c107828ull,0xe5af5cce1437c0b0ull,0x125f38a093fcbc50ull,0xc8784391d1615dc0ull,
    0xc76d4e3924fb89adull,0x8e31ac7764439be0ull,0x553797b634489575ull,0x304c020c01f734ddull,
    0xa2459102be9686bbull,0x4c2fccf07a441acaull,0x3486439047d5eaf5ull,0xc8784391d1615dc0ull,
    0xa36c04bdb517f9f9ull,0x892bc81a643da15eull,0xb499bddb5d28484cull,0x304c020c01f734ddull
};
inline constexpr int tileWidth(int i) {
    constexpr int widths[]={256,256,128,32};
    return widths[i%4];
}
inline bool candidate(int w,int h) {
    return ((w==32 || w==64) && h==32) || (w==64 && h==64) ||
        (h==256 && (w==32 || w==128 || w==256)) || (w==256 && (h==128 || h==64));
}
inline int textureId(std::uint64_t id,int w,int h) {
    if (w==256 && (h==128 || h==64)) {
        for (int i=0;i<int(std::size(guides));++i)
            if (id==guides[i] && h==guideHeight(i)) return firstGuide+i;
        return -1;
    }
    if (w==64 && h==32 && (id==0xdd9895c2f78e45f9ull || id==0xeb15fa81f8b48471ull)) return flop;
    if (h==256) {
        for (int i=0;i<16;++i) if (tiles[i]==id && w==tileWidth(i)) return firstCard+i;
        return -1;
    }
    return w==h?sprite(id,w):-1;
}

// One texture per native text slot. Grow the slot around its center for
// alternate bindings. Matching spaces in the string reserve the advance.
inline float step(const Icon& icon) {
    if (icon.group==Group::alternatives) return 1.42f;
    if (icon.group==Group::sequence) return 1.16f;
    return .86f;
}
inline float span(const Icon& icon) {
    if (icon.group==Group::steering) return 2.9f;
    return 1.f+step(icon)*extraColumns(icon);
}
template<class X>
void widen(int button,unsigned vertices,X x) {
    if (button<0 || button>=count || !vertices || !wide.load(std::memory_order_relaxed)) return;
    float scale;
    {
        std::lock_guard lock(guard);
        scale=span(current[button]);
    }
    if (scale<=1) return;
    int lo=x(0),hi=lo;
    for (unsigned i=1;i<vertices;++i) {
        lo=std::min(lo,int(x(i)));
        hi=std::max(hi,int(x(i)));
    }
    const float mid=.5f*(lo+hi);
    for (unsigned i=0;i<vertices;++i)
        x(i)=unsigned(std::clamp(mid+(x(i)-mid)*scale+.5f,0.f,65535.f));
}

struct Sprite {
    static constexpr int size=128;
    std::vector<std::uint32_t> pixels;
    explicit Sprite(const Icon& icon,bool outline=false,int resolution=size,int slot=-1);
};
// Native settings can use these five slots for multiple keys at once.
// Give the label between them enough texels when the quad is widened.
inline constexpr int textureWidth(int id) {
    if (id>=firstGuide) return 512;
    if (id>=firstCard) return tileWidth(id-firstCard);
    if (id==rightStick) return garage::panelSize;
    return id==cross || id==circle || id==square || id==leftStick ? 256 : Sprite::size;
}
inline constexpr int textureHeight(int id) {
    if (id>=firstGuide) return guideHeight(id-firstGuide)*2;
    return id>=firstCard?256:textureWidth(id);
}
std::vector<std::uint32_t> controlTile(int index,unsigned& stamp);
std::vector<std::uint32_t> guideTile(int index,unsigned& stamp);

template<class Texture>
inline void update(Texture* texture,int button,unsigned& version) {
    if (version==revision.load()) return;
    if (button>=firstCard) {
        unsigned stamp;
        const auto tile=button>=firstGuide?guideTile(button-firstGuide,stamp):controlTile(button-firstCard,stamp);
        if (texture->Update(texture->GetRect(),tile.data(),textureWidth(button)*4)) version=stamp;
        return;
    }
    Icon icon;
    std::chrono::steady_clock::time_point start;
    unsigned stamp;
    bool outline;
    {
        std::lock_guard lock(guard);
        if (button==flop) {
            icon=cards.foot[cross];
            icon.extra={cards.foot[circle]};
            icon.group=Group::sequence;
        } else icon=current[button];
        start=previewStart;
        outline=outlined;
        stamp=revision.load();
    }
    if (icon.panel && button==rightStick) {
        if (texture->Update(texture->GetRect(),icon.panel->data(),garage::panelSize*4)) version=stamp;
        return;
    }
    if (icon.preview) {
        using namespace std::chrono;
        const auto seconds=duration<float>(steady_clock::now()-start).count();
        const unsigned frame=unsigned(seconds*30);
        const unsigned key=0x80000000u|(stamp<<16)|(frame&65535u);
        if (key==version) return;
        const int size=textureWidth(button);
        auto pixels=garage::render(*icon.preview,size,seconds);
        if (texture->Update(texture->GetRect(),pixels.data(),size*4)) version=key;
        return;
    }
    const Sprite glyph(icon,outline,textureWidth(button),button);
    if (texture->Update(texture->GetRect(),glyph.pixels.data(),textureWidth(button)*4)) version=stamp;
}
}
