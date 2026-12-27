#pragma once
#include "gpu_pass.hpp"
#include "live.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace cttr::render {
struct Effects {
    bool fxaa, subpixel, mipmaps, lighting, shadows, detail, grade, dynamic, advanced;
    bool needsPass() const { return fxaa || subpixel || detail || grade || shadows || advanced; }
};
inline const Effects& effects() {
    static const Effects config = [] {
        auto on=[](const char* key) {
            const char* s = std::getenv(key);
            return s && !std::strcmp(s,"1");
        };
        if (!on("CTTR_RENDER")) return Effects{};
        Effects e{on("CTTR_FXAA"), on("CTTR_SUBPIXEL"), on("CTTR_MIPS"), on("CTTR_LIGHT"),
                  on("CTTR_SHADOWS"), on("CTTR_DETAIL"), on("CTTR_GRADE"), on("CTTR_DYNAMIC"), on("CTTR_ADVANCED")};
        std::fprintf(stderr,"[cttr-effects] fxaa=%d subpixel=%d mips=%d light=%d shadows=%d detail=%d grade=%d dynamic=%d advanced=%d\n",
                     e.fxaa,e.subpixel,e.mipmaps,e.lighting,e.shadows,e.detail,e.grade,e.dynamic,e.advanced);
        return e;
    }();
    return config;
}
// The render thread issues both the mask filter and the final composite.
inline thread_local float shadowRadius = 0;
inline void constants(float (&params)[4]) {
    const auto& e=effects();
    if (shadowRadius > 0) {
        params[0]=shadowRadius;
        params[1]=e.advanced ? 1.f : 0.f;
        params[2]=params[3]=0.f;
        return;
    }
    params[0]=0.f;
    const int mask=live::post.load(std::memory_order_relaxed);
    const auto enabled=[mask](int bit,bool initial){ return mask<0 ? initial : (mask&bit)!=0; };
    params[1]=(enabled(1,e.fxaa) ? 1.f : 0.f) + (scene && enabled(2,e.subpixel) ? 2.f : 0.f);
    params[2]=scene && enabled(4,e.detail) ? 1.f : 0.f;
    params[3]=scene && enabled(8,e.grade) ? 1.f : 0.f;
}
}
