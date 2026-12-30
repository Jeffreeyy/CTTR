#pragma once
#include "pose.hpp"
#include "display.hpp"
#include "player/host/race.hpp"
#include <chrono>
#include <thread>
namespace cttr::gpu {
inline bool enabled() {
    static bool value=[] {
        const auto* key=std::getenv("CTTR_GPU");
        return worldMode() ? key && !std::strcmp(key,"1") : captureCamera();
    }();
    return value;
}
// Apply the same deadline at both swap chains, after submitting GPU work.
// Bound added latency and let the audio-steered producer set the long-run rate.
inline thread_local bool sceneStarted=false;
inline void pacePresent() {
    static const bool active=[]{
        auto x=std::getenv("CTTR_GEOMETRY"),u=std::getenv("PS2_NO_LIMIT");
        return view().width && x && !std::strcmp(x,"1") && (!u || !std::strcmp(u,"0"));
    }();
    display::slept={};
    // The local race window stays hidden during deterministic setup.
    if(!active || !(sceneStarted || cttr::scene) || cttr::online::preparing()) return;
    using Clock=std::chrono::steady_clock;
    using namespace std::chrono;
    struct Timing {
        Clock::time_point last{},deadline{};
        std::FILE* log=nullptr;
        Timing() {
            if(auto path=std::getenv("CTTR_PRESENT_LOG")) log=std::fopen(path,"w");
        }
        ~Timing(){if(log) std::fclose(log);}
    };
    static thread_local Timing t;
    auto now=Clock::now();
    if(t.last!=Clock::time_point{}) {
        auto target=std::min(now+microseconds(15800),
                     std::max(t.last+microseconds(14500),t.deadline+microseconds(display::periodUs.load(std::memory_order_relaxed))));
        // FIFO synchronizes to the monitor. Keep the 60 Hz scheduler on
        // faster displays too, where FIFO alone permits back-to-back frames.
        if(display::uncapped) target=std::max(now,display::due);
        const auto submitted=now;
        if(target>now && !display::sleepForFrame(target-now) && target>now+milliseconds(2))
            std::this_thread::sleep_until(target-microseconds(1400));
        while((now=Clock::now())<target) std::this_thread::yield();
        display::slept=now-submitted;
        // Limit phase recovery to about 2 ms per refresh. A long stall,
        // resize or suspended window starts a fresh cadence.
        t.deadline=now-t.last>milliseconds(34) ? now : std::max(target,now-milliseconds(6));
        if(t.log) std::fprintf(t.log,"%.4f\n",duration<double,std::milli>(now-t.last).count());
    } else t.deadline=now;
    t.last=now;
}
// Set only when the device successfully creates the world-space pipeline.
inline thread_local bool projectOnDevice=false;
struct ShadowBatch;
struct Pass {
    ShadowBatch* shadow=nullptr;
    const void* vertices=nullptr;
    unsigned count=0;
    bool lighting=false;
    float params[32]{};
};
inline thread_local Pass pass;
}
