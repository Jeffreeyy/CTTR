#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>

namespace cttr::display {
// When sound runs low, stop spending time on optional high-refresh draws.
// Always retain normal gameplay interpolation. Only menus may fall back to
// original frames. Different refill thresholds avoid toggling every field.
enum class Interpolation { full, midpoint, original };
inline std::atomic<Interpolation> allowed{Interpolation::full};
inline Interpolation interpolationLimit() { return allowed.load(std::memory_order_relaxed); }
// A 30 Hz gameplay update can give back one or two draws while audio
// recovers. Retain the normal midpoint-only safety net below 40 ms.
inline std::atomic<int> parkSamples{6};
inline int parkSampleLimit() {return parkSamples.load(std::memory_order_relaxed);}
inline void audioReserve(bool menu, double queuedMs) {
    auto state = interpolationLimit();
    if (queuedMs >= 82.) state = Interpolation::full;
    else if (menu && (queuedMs < 45. || (state == Interpolation::original && queuedMs < 64.)))
        state = Interpolation::original;
    else if (queuedMs < (menu ? 68. : 62.) || state != Interpolation::full)
        state = Interpolation::midpoint;
    allowed.store(state, std::memory_order_relaxed);
    const int limit=menu ? (state==Interpolation::full ? 6 : 2) :
        queuedMs<40. ? 2 : queuedMs<50. ? 3 : queuedMs<62. ? 4 : 6;
    parkSamples.store(limit,std::memory_order_relaxed);
}

// Track a short summary in the existing player log. The renderer and the
// producer overlap, so their times are independent and cannot be added.
inline std::atomic<unsigned> menuDrawUs{};
using MenuClock = std::chrono::steady_clock;
inline void recordMenuDraw(MenuClock::time_point begin) {
    const auto us = unsigned(std::chrono::duration_cast<std::chrono::microseconds>(MenuClock::now()-begin).count());
    auto peak = menuDrawUs.load(std::memory_order_relaxed);
    while (peak < us && !menuDrawUs.compare_exchange_weak(peak, us, std::memory_order_relaxed)) {}
}

struct MenuTiming {
    unsigned frames = 0, late = 0;
    double longest = 0, post = 0, minimum = 1e6;
    MenuClock::time_point last{};
    void tick(bool menu, unsigned frame, MenuClock::time_point start, double postMs, double audioMs) {
        if (menu && last != MenuClock::time_point{}) {
            double work = std::chrono::duration<double,std::milli>(start-last).count();
            longest = std::max(longest,work);
            post = std::max(post,postMs);
            minimum = std::min(minimum,audioMs);
            late += work + postMs > 20.;
            ++frames;
        }
        if (frames >= 60 || (!menu && frames)) {
            const double draw = menuDrawUs.exchange(0,std::memory_order_relaxed)/1000.;
            if (late || draw > 25. || minimum < 50.)
                std::fprintf(stderr,"[menu-time] through frame %u, %u/%u over 20 ms, peaks work=%.1f ms post=%.1f ms render=%.1f ms, min audio=%.1f ms\n",
                             frame,late,frames,longest,post,draw,minimum);
            *this = {};
        }
        // Exclude the clock limiter and the user's F1 pause.
        last = menu ? MenuClock::now() : MenuClock::time_point{};
    }
};
}
