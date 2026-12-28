#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>

namespace cttr::display {
// Written by SDL and consumed at the next GS frame boundary. The guest's
// vblank clock and the audio callback always run on their own timebase.
inline std::atomic<bool> vsync{},uncapped{};
// Window thread only. Paused menu redraws are not game frames.
inline std::uint64_t presented = 0;
inline int refreshHz = 0;  // zero when SDL cannot query the display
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
    int refreshRemainder=0;
    bool overrun=false, measured=false;
    int subdivisions(double available,bool newPair,int syncHz=0) {
        // Matching runs once per pair. Spread that one delay over both
        // halves when choosing a rate, then check each deadline below.
        const double perHalf=newPair ? (std::min(period,available)+period)*.5 : available;
        if (newPair) {
            const double capacity=perHalf/(cost*1.12);
            if (overrun || capacity<samples-.25) {
                samples=std::max(1,samples-1);
                headroom=0;
            } else if (capacity>=samples+1) {
                if (++headroom>=6) {++samples;headroom=0;}
            } else headroom=std::max(0,headroom-2);
            overrun=false;
            if (samples==1 && !measured && perHalf>period*.65) cost=std::max(2.,cost*.94);
            measured=false;
        }
        if (available<cost*1.58) {overrun=true;return 1;}
        // A heavy matching pass can run out of time in the first half
        // while the second still has room for two draws. Use that time
        // without waiting six pairs for a sustained rate increase.
        const int count=samples==1 && perHalf>=cost*2 ? 2 : samples;
        // Avoid queuing more frames than FIFO can display. Carry the
        // fractional slots so e.g. 144 Hz can use 12 slots in five ticks.
        if (syncHz>0) {
            const int slots=refreshRemainder+syncHz;
            refreshRemainder=slots%60;
            return std::clamp(slots/60,1,count);
        }
        return count;
    }
    void reset() {origin=deadline={}; due={}; cost=5.; samples=2; headroom=refreshRemainder=0; overrun=measured=false;}
    void begin(Clock::time_point now) {
        // Use the producer's audio-steered interval for uncapped output too.
        const auto step=std::chrono::duration_cast<Clock::duration>(
            std::chrono::microseconds(periodUs.load(std::memory_order_relaxed)));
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
        measured=true;
        ms=std::clamp(ms,.1,period);
        cost+=(ms-cost)*(ms>cost?.12:.08);
    }
};
}
