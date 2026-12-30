#include "prompt_textures.hpp"
#include "kenney/atlas.hpp"
#include "pixel_font.hpp"
#include <cmath>

namespace cttr::glyph {
namespace {
// Keep Kenney's internal cutouts legible on both bright park scenery and
// the shaded pause panel. Alpha 128 is fully opaque on the GS.
constexpr unsigned ink=0x801d1010;
struct Tile {
    static constexpr int size=128;
    unsigned pixels[size*size]{};

    explicit Tile(Group group,bool reverse=false) {
        // Keep connectors off the keycaps. The shadow protects their
        // silhouette when the panel shows bright scenery behind it.
        auto mark=[&](int x,int y,int radius,unsigned color) {
            for (int j=y-radius;j<=y+radius;j++)
                std::fill_n(pixels+j*size+x-radius,2*radius+1,color);
        };
        for (bool shadow:{true,false}) {
            const unsigned color=shadow?ink:0x8054daff;
            const int radius=shadow?6:3;
            if (group==Group::sequence) {
                const int tip=reverse?48:80;
                for (int i=-16;i<=16;i++) {
                    mark(64+i,64,radius,color);
                    mark(tip+(reverse?1:-1)*std::abs(i),64+i,radius,color);
                }
            } else {
                for (int k=0;k<2;k++) {
                    const char* dots=kFont["OR"[k]-32];
                    for (int j=0;j<7;j++) for (int i=0;i<5;i++)
                        if (dots[j*6+i]=='#') mark(64+(6*k+i-5)*5,64+(j-3)*5,radius,color);
                }
            }
        }
    }

    Tile(const Icon& icon,bool outline) {
        const auto* image=outline?findImage(icon.art+"_outline"):nullptr;
        if (outline && (icon.art=="keyboard_arrows" || icon.art.ends_with("_dpad")))
            image=findImage(icon.art+"_none");
        if (!image) image=findImage(icon.art); // sticks and motion have one shared drawing
        const bool custom=!image;
        if (custom) image=findImage(outline?"generic_button_square_outline":"generic_button_square");
        if (!image) return;
        // Build the contrast edge once per new texture. Two sliding
        // passes avoid a whole neighborhood of palette reads per pixel.
        unsigned char horizontal[size*size];
        for (int y=0;y<size;y++) for (int x=0;x<size;x++) {
            unsigned a=0;
            for (int i=std::max(0,x-3);i<=std::min(size-1,x+3);i++)
                a=std::max(a,image->pixel(i,y)>>24);
            horizontal[y*size+x]=static_cast<unsigned char>(a);
        }
        for (int y=0;y<size;y++) for (int x=0;x<size;x++) {
            const unsigned p=image->pixel(x,y);
            const int a=p>>24;
            if (a==128) { pixels[y*size+x]=p; continue; }
            int edge=0;
            for (int j=std::max(0,y-3);j<=std::min(size-1,y+3);j++)
                edge=std::max(edge,int(horizontal[j*size+x]));
            if (!edge) continue;
            const int back=(128-a)*edge/128;
            unsigned out=unsigned(a+back)<<24;
            for (int shift:{0,8,16})
                out|=((((p>>shift)&255)*a+((ink>>shift)&255)*back)/(a+back))<<shift;
            pixels[y*size+x]=out;
        }
        // Unusual SDL scancodes have no named key in the pack. Label a
        // blank Kenney cap, keeping the side and keypad qualifier intact.
        if (custom) {
            auto name=icon.label;
            if (name.starts_with("key ")) name="#"+name.substr(4);
            const int n=int(name.size());
            const int lines=n>6?2:1, cols=(n+lines-1)/lines;
            const int scale=std::clamp(76/std::max(1,6*cols),1,6);
            for (int k=0;k<n;++k) {
                unsigned char ch=name[k];
                if (ch>='a' && ch<='z') ch-=32;
                const auto* dots=kFont[(ch>=32 && ch<=126?ch:'?')-32];
                int x0=64+((k%cols)*6-(std::min(cols,n-(k/cols)*cols)*6-1)/2)*scale;
                int y0=64+(k/cols*9-lines*9/2)*scale;
                for (int j=0;j<8*scale;j++) for (int i=0;i<5*scale;i++)
                    if (dots[j/scale*6+i/scale]=='#' && unsigned(x0+i)<size && unsigned(y0+j)<size)
                        pixels[(y0+j)*size+x0+i]=outline?0x80ffffff:ink;
            }
        }
    }
};
}

Sprite::Sprite(const Icon& icon,bool outline,int resolution,int slot):pixels(resolution*resolution) {
    if (icon.group==Group::flags) {
        const int pitch=resolution/4,side=pitch*9/16;
        for (int i=0;i<4 && i<int(icon.extra.size());i++) {
            const auto* flag=findImage(icon.extra[i].art);
            if (!flag) continue;
            for (int y=0;y<side;y++) for (int x=0;x<side;x++) {
                int row=resolution-1-i*pitch-(pitch-side)/2-y;
                pixels[row*resolution+(resolution-side)/2+x]=flag->pixel(x*128/side,y*128/side);
            }
        }
        return;
    }
    if (icon.group==Group::box) {
        const int edge=resolution/30;
        for (int y=0;y<resolution;y++) for (int x=0;x<resolution;x++) {
            int margin=std::min({x,y,resolution-1-x,resolution-1-y});
            pixels[y*resolution+x]=margin<edge?0x80aa70aa:0x30140816;
        }
        return;
    }
    const float width=span(icon);
    auto place=[&](const Tile& tile,float cx,float cy,float zoom) {
        for (int y=0;y<resolution;y++) for (int x=0;x<resolution;x++) {
            const int tx=int(std::floor(64+((x+.5f)/resolution-cx)*width*128/zoom));
            const int ty=int(std::floor(64+((y+.5f)/resolution-cy)*128/zoom));
            if (unsigned(tx)>=128 || unsigned(ty)>=128) continue;
            const unsigned pixel=tile.pixels[ty*128+tx];
            if (pixel) pixels[(resolution-1-y)*resolution+x]=pixel;
        }
    };
    if (slot==select && icon.extra.empty()) {
        // Disable uses a 64-pixel Select graphic beside 32-pixel buttons.
        // Keep its replacement at text size, aligned to the adjacent label.
        place(Tile(icon,outline),.64f,.39f,.5f);
    } else if (icon.group==Group::directions && icon.extra.size()==3) {
        place(Tile(icon,outline),.5f,.30f,.39f);
        for (int i=0;i<3;i++) place(Tile(icon.extra[i],outline),.18f+.32f*i,.65f,.39f);
    } else if (icon.group==Group::steering && icon.extra.size()==1) {
        place(Tile(Group::sequence,true),.085f,.5f,1.14f);
        place(Tile(icon,outline),.335f,.5f,1.f);
        place(Tile(icon.extra[0],outline),.665f,.5f,1.f);
        place(Tile(Group::sequence),.915f,.5f,1.14f);
    } else {
        const unsigned n=unsigned(icon.extra.size())+1;
        const float spacing=step(icon);
        for (unsigned i=0;i<n;++i) {
            const float dx=(float(i)-.5f*(n-1))*spacing;
            if (i && (icon.group==Group::alternatives || icon.group==Group::sequence))
                place(Tile(icon.group),.5f+(dx-.5f*spacing)/width,.5f,1.f);
            place(Tile(i?icon.extra[i-1]:icon,outline),.5f+dx/width,.5f,1.f);
        }
    }
}
}
