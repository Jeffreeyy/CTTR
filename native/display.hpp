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

#ifdef _WIN32
// Sleep through most of a frame wait. Return false for the portable
// fallback when the host does not support high-resolution timers.
bool sleepForFrame(std::chrono::nanoseconds left);
#else
inline bool sleepForFrame(std::chrono::nanoseconds) { return false; }
#endif
using Clock=std::chrono::steady_clock;
// Set by geometry for a particular sample and consumed just before present.
inline thread_local Clock::time_point due{};
inline thread_local Clock::duration slept{};
// Park and race pictures occupy two NTSC fields. Budget the whole picture:
// matching and unpacking happen only once, before the first sample.
// FIFO absorbs the remaining variation between individual submissions.
struct ParkCadence {
    Clock::time_point next{},first{};
    Clock::duration interval{};
    int carry=0, count=0;
    int startPhase=0, span=0;
    // At 144 Hz a picture has about 4.8 slots. Round only the draw
    // count. Sampling at i/count alternates 1/4 and 1/5 of a game
    // step even on a perfectly paced display.
    float fraction(int i) const {
        return span ? (i*1000000-startPhase)/float(span) : float(i)/count;
    }
    static bool supported(int hz) {return hz>=120 && hz<=150;}
    int plan(int hz,Clock::time_point now,int fieldUs,int limit=6) {
        using namespace std::chrono;
        if (!supported(hz) || limit<3) { *this={}; return 0; }
        const auto period=microseconds(2*fieldUs);
        if (next==Clock::time_point{} || next>now+period || now>next+period) next=now;
        const auto late=now-next;
        startPhase=carry;
        span=hz*2*fieldUs;
        const int slots=carry+span;
        interval=duration_cast<Clock::duration>(seconds(1))/hz;
        // Leave half a slot for filling the next packet and matching.
        // Carry the fractional monitor interval across both fields.
        first=next+interval/2-interval*carry/1000000;
        carry=slots%1000000;
        next+=period;
        count=slots/1000000;
        // One long 5-draw update is normal at 144 Hz. Give back an
        // optional slot on sustained lateness, then fall back to the
        // per-field budget if the producer is still getting blocked.
        if (late>interval*3/2) --count;
        if (late>interval*3) --count;
        if (count<3 || count>6 || late>interval*4) { *this={}; return 0; }
        if (count!=slots/1000000) span=0;
        if (count>limit) {
            span=0;
            count=limit;
            // Spread a reduced series across the whole picture. Do not
            // rush the first few samples and then hold the endpoint.
            interval=duration_cast<Clock::duration>(period)/count;
            first=next-period+interval/2;
        }
        return count;
    }
    Clock::time_point target(int i) const {return first+interval*(i-1);}
};
// The renderer may spend the slack between EE refreshes on more samples.
// Reserve time for the required frame. Carry overruns forward so a slow GPU
// doesn't get more work while the producer is waiting for it.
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
    // At three draws per game update, two equal halves produce intervals
    // of 16.7, 8.3, 8.3 ms. Only split a pair into thirds once the budget
    // has backed off to one sample per field but still measured an extra.
    // Leave lighter scenes free to recover to four draws, and avoid
    // promising a third draw when one sample approaches 10 ms.
    bool useThirds(int syncHz) const {
        return (syncHz==0 || syncHz>=120) && measured && samples==1 &&
               cost*2.35>=period && cost*1.75<period;
    }
    Clock::time_point third(bool second) const {
        return origin+(deadline-origin)*(second ? 1 : 2)/3;
    }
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
    void begin(Clock::time_point now,bool earlySplit=false) {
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
        // An intentional early first sample leaves time for two more.
        // Keep the endpoint on the guest clock in that case.
        const auto error=(earlySplit ? std::max(origin,now) : now)-origin;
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
