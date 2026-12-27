#pragma once
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
namespace cttr {
// Set only on the drawing thread. Flat movie and UI passes keep their original aspect.
inline bool worldSubmitted = false, scene = false;
struct View {
    int width = 0, height = 0;
    float hud = 1;
    bool trace = false;
    float ratio() const { return width ? float(width)/height : 4.f/3; }
    float expansion() const { return ratio() * .75f; }
};
inline const View& view() {
    static const View result = [] {
        View v;
        const char* mode = std::getenv("CTTR_RENDER");
        if (!mode || std::strcmp(mode,"1")) return v;
        v.trace = std::getenv("CTTR_PROBE") != nullptr;
        if (auto text = std::getenv("CTTR_VIEW")) {
            int w=0,h=0;
            if (std::sscanf(text,"%dx%d",&w,&h)==2 && w>=1280 && w<=5120 && h>=720 && h<=2160 && w*3>=h*4 && w<=h*4) {
                v.width=w; v.height=h;
            }
        }
        if (auto text = std::getenv("CTTR_HUD")) {
            int p=std::atoi(text);
            if (p>=50 && p<=100) v.hud=p*.01f;
        }
        return v;
    }();
    return result;
}
}
