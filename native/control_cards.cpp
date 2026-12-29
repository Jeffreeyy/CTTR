#include "prompt_textures.hpp"
#include "control_guide.hpp"
#include "pixel_font.hpp"
#include <cstdlib>

namespace cttr::glyph {
namespace {
// These posters are not a live text layer. Render a complete sheet once
// per layout, then cut it at the same one-pixel gutters as the disc tiles.
constexpr unsigned gold=0x8034caff,orange=0x80166eff,white=0x80e8faff;
constexpr unsigned shade=0x801a0c11,rule=0x80513249;
struct Poster {
    unsigned version=0;
    std::vector<unsigned> pixels;
    void box(int x,int y,int w,int h,unsigned color) {
        for (int j=y;j<y+h;++j) std::fill_n(&pixels[j*640+x],w,color);
    }
    void text(int x,int y,std::string_view label,int scale,unsigned color) {
        for (char c:label) {
            const char* dots=kFont[c-32];
            for (int j=0;j<7;++j) for (int i=0;i<5;++i)
                if (dots[j*6+i]=='#') box(x+i*scale,y+j*scale,scale,scale,color);
            x+=6*scale;
        }
    }
    void heading(int cx,int y,std::string_view title) {
        int x=cx-int(title.size())*9+1;
        text(x+2,y+3,title,3,shade);
        text(x,y,title,3,gold);
    }
    void row(int x,int y,std::string_view label,const Icon& icon,bool outline) {
        box(x,y+30,248,1,rule);
        const Sprite image(icon,outline);
        constexpr int size=56;
        const int height=int(size/span(icon)+.5f);
        for (int j=0;j<height;++j) for (int i=0;i<size;++i) {
            // Sample the supersampled artwork in top-down poster coordinates.
            const auto p=image.pixels[(127-(j*128+64)/height)*128+(i*128+64)/size];
            const unsigned alpha=p>>24;
            if (!alpha) continue;
            auto& dst=pixels[(y-height/2+j)*640+x+i];
            unsigned out=0x80000000;
            for (int shift:{0,8,16})
                out|=((((p>>shift)&255)*alpha+((dst>>shift)&255)*(128-alpha))/128)<<shift;
            dst=out;
        }
        text(x+68,y-7,label,2,white);
    }
    void render(const Cards& data,bool race,bool outline,unsigned stamp) {
        version=stamp;
        pixels.assign(640*480,shade);
        for (int y=0;y<480;++y) {
            int glow=(240-std::abs(y-240))/10;
            box(0,y,640,1,0x80231320u+glow*0x010001u);
        }
        box(36,52,568,376,shade);
        box(36,52,568,4,orange);
        box(36,424,568,4,orange);
        box(319,83,2,314,rule);
        if (race) {
            const auto& pad=data.race;
            heading(178,72,"DRIVER");
            heading(462,72,"GUNNER");
            row(54,132,"STEER",pad[leftStick],outline);
            row(54,193,"ACCELERATE",pad[cross],outline);
            row(54,254,"BRAKE / REVERSE",pad[square],outline);
            row(54,315,"CLASH",pad[triangle],outline);
            row(54,376,"USE POWERUP",pad[circle],outline);
            row(338,132,"AIM TURRET",data.aim,outline);
            row(338,193,"SHOOT",data.shoot,outline);
            row(338,254,"SWITCH WEAPONS",pad[square],outline);
            row(338,315,"UNCLASH",pad[triangle],outline);
            row(338,376,"USE POWERUP",data.power,outline);
        } else {
            const auto& pad=data.foot;
            box(306,62,28,58,shade);
            heading(320,86,"ON FOOT");
            row(54,162,"MOVE",pad[leftStick],outline);
            row(54,230,"ROTATE CAMERA",pad[rightStick],outline);
            row(54,298,"FIRST PERSON",pad[l1],outline);
            row(54,366,"PAUSE",pad[start],outline);
            row(338,162,"JUMP",pad[cross],outline);
            row(338,230,"SPIN ATTACK",pad[square],outline);
            row(338,298,"BELLY FLOP",pad[circle],outline);
            row(338,366,"INTERACT",pad[triangle],outline);
        }
    }
};
}

std::vector<std::uint32_t> guideTile(int index,unsigned& stamp) {
    Cards data;
    bool outline;
    {
        std::lock_guard lock(guard);
        data=cards;
        outline=outlined;
        stamp=revision.load();
    }
    const auto& layout=index<2?data.foot:data.race;
    const int page=index/2;
    constexpr int width=512;
    const int height=guideHeight(index)*2;
    std::vector<std::uint32_t> tile(width*height);
    // Both strips have one source pixel of overlap on each edge. Use
    // one coordinate system so the row near the seam is continuous.
    const int top=index%2?252:0;
    for (int i=0;i<8;i++) {
        const auto& row=guideRows[page][i];
        if (!row.widget) continue;
        const int cy=62+(i%4)*84-top;
        if (cy<-44 || cy>=height+44) continue;
        Icon icon=row.action==aimTurret?data.aim:row.action==fireTurret?data.shoot:
                  row.action==gunnerPower?data.power:layout[row.action];
        if (!page && row.action==circle && layout[cross].label!="Unbound" && icon.label!="Unbound") {
            icon=layout[cross];
            icon.extra={layout[circle]};
            icon.group=Group::sequence;
        } else if (row.alternate>=0) {
            auto add=[&](const Icon& key) {
                if (key.label=="Unbound" || key==icon) return;
                if (icon.label=="Unbound") icon=key;
                else icon.extra.push_back(key);
            };
            if (row.action==fireTurret) add(layout[cross]);
            add(layout[row.alternate]);
            if (!icon.extra.empty()) icon.group=Group::alternatives;
        }
        const int h=icon.extra.size()==2?58:80;
        const int w=int(h*span(icon)+.5f);
        const int x0=i<4?48:width-42-w;
        const Sprite image(icon,outline,256);
        for (int y=0;y<h;y++) {
            const int ty=cy-h/2+y;
            if (ty<0 || ty>=height) continue;
            const int sy=255-(y*256+128)/h;
            for (int x=0;x<w;x++)
                tile[(height-1-ty)*width+x0+x]=image.pixels[sy*256+(x*256+128)/w];
        }
    }
    return tile;
}

std::vector<std::uint32_t> controlTile(int index,unsigned& stamp) {
    static thread_local Poster posters[2];
    Poster& sheet=posters[index/8];
    if (sheet.version!=revision.load() || sheet.pixels.empty()) {
        Cards snapshot;
        bool outline;
        {
            std::lock_guard lock(guard);
            snapshot=cards;
            outline=outlined;
            stamp=revision.load();
        }
        sheet.render(snapshot,index<8,outline,stamp);
    }
    stamp=sheet.version;
    constexpr int start[]={0,254,508,634};
    const int width=tileWidth(index);
    std::vector<std::uint32_t> tile(width*256);
    for (int y=0;y<256;y++) {
        const int row=std::clamp(((index/4)%2)*254+y-1,0,479);
        for (int x=0;x<width;x++) {
            const int col=std::clamp(start[index%4]+x-1,0,639);
            tile[(255-y)*width+x]=sheet.pixels[row*640+col];
        }
    }
    return tile;
}
}
