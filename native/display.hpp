#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>

namespace cttr::display {
// Written by SDL and consumed at the next GS frame boundary. The guest's
// vblank clock and the audio callback always run on their own timebase.
inline std::atomic<bool> vsync{},uncapped{};
// Follow the producer's small audio queue correction. A second fixed
// limiter prevents the queue from recovering when the device runs ahead.
inline std::atomic<int> periodUs{16683};

// The renderer may spend the slack between EE refreshes on more samples.
// Reserve time for the required frame. Carry overruns forward so a slow GPU
// doesn't get more work while the producer is waiting for it.
using Clock=std::chrono::steady_clock;
// Set by geometry for a particular sample and consumed just before present.
inline thread_local Clock::time_point due{};
inline thread_local Clock::duration slept{};
struct Budget {
    using Clock=std::chrono::steady_clock;
    using Duration=std::chrono::duration<double,std::milli>;
    static constexpr double period=1001./60.;
    Clock::time_point origin{},deadline{};
    double cost=5.;
    unsigned extra=0;
    int samples=2;
    int headroom=0;
    bool overrun=false;
    int subdivisions(double available,bool newPair) {
        // Matching delays the first sample. Budget for that delay on
        // both halves, and only raise the rate after sustained headroom.
        if (newPair) {
            const double setup=std::max(0.,period-available);
            const double capacity=period/(cost*1.12+setup);
            if (overrun || capacity<samples-.25) {
                samples=std::max(1,samples-1);
                headroom=0;
            } else if (capacity>=samples+1) {
                if (++headroom>=6) {++samples;headroom=0;}
            } else headroom=std::max(0,headroom-2);
            overrun=false;
            if (samples==1 && available>period*.65) cost=std::max(2.,cost*.94);
        }
        if (available<cost*1.58) {overrun=true;return 1;}
        return samples;
    }
    void reset() {origin=deadline={}; due={}; cost=5.; samples=2; headroom=0; overrun=false;}
    void begin(Clock::time_point now) {
        const auto step=std::chrono::duration_cast<Clock::duration>(Duration(period));
        // Anchor to the guest clock. A short late update consumes slack,
        // never the endpoint. Discard large overruns before sampling again.
        due={};
        if (origin==deadline || deadline-now>step) deadline=now;
        if (now-deadline>=step) {origin=deadline=now;return;}
        origin=deadline;
        // Correct phase gradually, including after a missed producer tick.
        // Using min(now,deadline) here permanently lost the entire budget
        // after a single late frame with an otherwise steady producer.
        // Presentation can finish a little beyond the target while FIFO
        // releases the back buffer. Do not compound that latency every tick.
        const auto error=now-origin;
        const auto late=std::max(Clock::duration::zero(),error-step/5);
        deadline=origin+step+std::clamp((error<Clock::duration::zero()?error:late)/4,-step/24,step/24);
        if (cost>period*.5) cost*=.94;
    }
    double remaining(Clock::time_point now) const {return Duration(deadline-now).count();}
    void observe(double ms) {
        ms=std::clamp(ms,.1,period);
        cost+=(ms-cost)*(ms>cost?.12:.08);
    }
};
}
