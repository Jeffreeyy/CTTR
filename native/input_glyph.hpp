#pragma once
#include "pixel_font.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace cttr::ui {
enum class Device { keyboard, mouse, xbox, playstation, positions, nintendo };
inline bool pc(Device d) { return d==Device::keyboard || d==Device::mouse; }
}

namespace cttr::glyph {
using ui::Device;
// Same order as the gamepad bits. Stick movement is distinct from a click.
enum Button { select, l3, r3, start, up, right, down, left, l2, r2, l1, r1,
              triangle, circle, cross, square, leftStick, rightStick, dpad, count };
struct Icon {
    std::string label;
    Device device=Device::keyboard;
    int button=-1;
    bool operator==(const Icon&) const = default;
};
using Layout=std::array<Icon,count>;

inline Icon key(std::string name) {
    constexpr std::string_view mouse[]={"Left Mouse","Right Mouse","Middle Mouse","Mouse X1","Mouse X2","Wheel Up","Wheel Down","Wheel","Mouse"};
    for (int i=0;i<int(std::size(mouse));i++) if (name==mouse[i]) return {name,Device::mouse,i};
    if (name=="Return") name="Enter";
    if (name=="Backspace") name="Bksp";
    if (name=="Left Shift") name="Shift";
    if (name=="Left Ctrl" || name=="Left Control") name="Ctrl";
    if (name=="Left Alt") name="Alt";
    if (name.starts_with("Right ")) name="R"+name.substr(6);
    if (name.starts_with("Keypad ")) name="Num"+name.substr(7);
    if (name.empty() || name=="none") name="-";
    return {name};
}
inline Icon pad(Device d,int b) {
    if (b<0 || b>=count) return key("-");
    if (ui::pc(d)) d=Device::positions;
    const bool ps=d==Device::playstation, sw=d==Device::nintendo, xbox=d==Device::xbox;
    const char* names[]={ps?"Share":sw?"-":"Back", "L3","R3",ps?"Options":xbox?"Menu":sw?"+":"Start",
        "Up","Right","Down","Left",ps?"L2":sw?"ZL":"LT",ps?"R2":sw?"ZR":"RT",
        ps?"L1":sw?"L":"LB",ps?"R1":sw?"R":"RB",ps?"Triangle":sw?"X":xbox?"Y":"Top",
        ps?"Circle":sw?"A":xbox?"B":"Right",ps?"Cross":sw?"B":xbox?"A":"Bottom",
        ps?"Square":sw?"Y":xbox?"X":"Left","LS","RS","D-pad"};
    return {names[b],d,b};
}

constexpr std::uint32_t color(int r,int g,int b) {return 0xff000000u|(b<<16)|(g<<8)|r;}
inline bool face(const Icon& g) {return !ui::pc(g.device) && g.button>=triangle && g.button<=square;}
inline int width(const Icon& g) {
    if (face(g) || g.device==Device::mouse || g.button==dpad) return 15;
    return std::max(15,int(g.label.size())*6+6);
}

// Pixel units for the game's button textures, including pause menu glyphs.
template<class Canvas>
void draw(Canvas& c,int x,int y,int s,const Icon& g) {
    constexpr auto ink=color(18,13,35), paper=color(255,253,241), shade=color(160,160,197), gold=color(255,191,45);
    constexpr auto blue=color(108,192,255), red=color(255,121,124), green=color(130,236,141);
    auto box=[&](int a,int b,int w,int h,auto col){c.fill(x+a*s,y+b*s,w*s,h*s,col);};
    auto rect=[&](int a,int b,int w,int h,auto col){
        box(a+1,b,w-2,h,col); box(a,b+1,w,h-2,col);
    };
    auto disc=[&](int r,auto col) {
        for(int j=-r;j<=r;j++) {
            int dx=r;
            while(dx*dx+j*j>r*r+r/2) --dx;
            box(7-dx,7+j,2*dx+1,1,col);
        }
    };
    const int b=g.button;
    if (g.device==Device::mouse) {
        rect(2,1,11,13,ink);
        rect(3,2,9,11,paper);
        box(3,7,9,1,ink);
        box(7,2,1,5,ink);
        if (b<2) box(b?8:3,2,4,5,gold);
        if (b==2) {box(6,2,3,5,ink); box(7,3,1,3,gold);}
        if (b==3 || b==4) {rect(0,4,9,11,ink); c.text(x+2*s,y+6*s,s,b==3?"1":"2",gold);}
        if (b>=5) {
            rect(3,2,9,11,ink);
            box(7,3,1,9,gold);
            if (b==8) {
                box(3,7,9,1,gold);
                box(4,6,1,3,gold);box(10,6,1,3,gold);
            }
            for (int i=0;i<3;i++) {
                if (b!=6) box(7-i,3+i,1+2*i,1,gold);
                if (b!=5) box(7-i,11-i,1+2*i,1,gold);
            }
        }
        return;
    }
    if (b==dpad) {
        if (g.device==Device::keyboard) {
            rect(0,0,15,15,ink); rect(1,1,13,13,paper);
            box(7,3,1,9,ink);box(3,7,9,1,ink);
            for (int i=0;i<3;i++) {
                box(7-i,2+i,1,1,ink); box(7+i,2+i,1,1,ink);
                box(7-i,12-i,1,1,ink);box(7+i,12-i,1,1,ink);
                box(2+i,7-i,1,1,ink); box(2+i,7+i,1,1,ink);
                box(12-i,7-i,1,1,ink);box(12-i,7+i,1,1,ink);
            }
        } else {
            box(0,4,15,7,ink); box(4,0,7,15,ink);
            box(1,5,13,5,paper);box(5,1,5,13,paper);
            box(6,6,3,3,shade);
        }
        return;
    }
    if (b==leftStick || b==rightStick) {
        disc(7,ink);disc(6,shade);disc(5,paper);
        c.text(x+2*s,y+4*s,s,g.label,ink);
        return;
    }
    if (face(g)) {
        disc(7,ink);
        if (g.device==Device::positions) {
            const int dx[]={6,10,6,2},dy[]={2,6,10,6};
            for(int j=0;j<4;j++) box(dx[j],dy[j],3,3,triangle+j==b?gold:shade);
        } else if (g.device==Device::playstation) {
            if (b==cross) for(int j=0;j<7;j++) {box(3+j,4+j,3,1,blue);box(9-j,4+j,3,1,blue);}
            if (b==circle) {disc(5,red);disc(3,ink);}
            if (b==square) {box(3,3,9,9,color(255,150,219));box(5,5,5,5,ink);}
            if (b==triangle) {
                for(int j=0;j<8;j++) {box(6-j/2,3+j,2,1,green);box(7+j/2,3+j,2,1,green);}
                box(3,10,9,1,green);
            }
        } else {
            disc(6,g.device==Device::nintendo?paper:b==cross?green:b==circle?red:b==triangle?gold:blue);
            c.text(x+5*s,y+4*s,s,g.label,ink);
        }
        return;
    }
    const int w=width(g);
    rect(0,0,w,15,ink);rect(1,1,w-2,13,shade);rect(1,1,w-2,11,paper);
    c.text(x+(w-int(g.label.size())*6+1)*s/2,y+3*s,s,g.label,ink);
}
}
