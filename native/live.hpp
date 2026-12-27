#pragma once
#include <atomic>

namespace cttr::live {
// Written on the SDL thread. Leave headless runs and unmodified profiles alone.
inline std::atomic<int> hud{0}, post{-1}, volume{100};
inline float hudScale(float original) {
    const int value=hud.load(std::memory_order_relaxed);
    return value ? value*.01f : original;
}
inline void attenuate(short* samples, int count) {
    const int gain=volume.load(std::memory_order_relaxed);
    if (gain<100)
        for (int i=0;i<count;++i) samples[i]=short(samples[i]*gain/100);
}
}
