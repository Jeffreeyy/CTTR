#pragma once
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
namespace cttr {
// Drawing-thread hints for pacing and effects.
inline bool worldSubmitted = false, scene = false;
inline std::atomic<bool> frontEnd{};
struct View {
    int width = 0, height = 0;
    float hud = 1;
    bool trace = false;
    float clientAspect = 0;
    float ratio() const { return clientAspect ? clientAspect : width ? float(width)/height : 4.f/3; }
    bool wide() const { return ratio()>4.f/3; }
    float expansion() const { return ratio() * .75f; }
};
inline const View& configuredView() {
    static const View result = [] {
        View v;
        const char* mode = std::getenv("CTTR_RENDER");
        if (!mode || std::strcmp(mode,"1")) return v;
        v.trace = std::getenv("CTTR_PROBE") != nullptr;
        if (auto text = std::getenv("CTTR_VIEW")) {
            int w=0,h=0;
            if (std::sscanf(text,"%dx%d",&w,&h)==2 && w>=240 && w<=8192 && h>=240 && h<=8192) {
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

// SDL publishes both drawable dimensions together. The GPU and guest
// threads can each take a consistent snapshot, including during F11.
inline std::atomic<std::uint64_t> drawable{};
inline void setDrawable(int w,int h) {
    if (w>0 && h>0)
        drawable.store((std::uint64_t(w)<<32)|unsigned(h),std::memory_order_relaxed);
}
inline View view() {
    View v=configuredView();
    const auto size=drawable.load(std::memory_order_relaxed);
    if (!v.width || !size) return v;
    const int w=int(size>>32),h=int(std::uint32_t(size));
    // Keep supersampling within the requested render size. Projection
    // uses the exact window ratio, independent of resolve rounding.
    v.clientAspect=float(w)/h;
    if (std::int64_t(w)*v.height>std::int64_t(h)*v.width)
        v.height=std::max(1,int(v.width/v.clientAspect+.5f));
    else
        v.width=std::max(1,int(v.height*v.clientAspect+.5f));
    return v;
}
}
