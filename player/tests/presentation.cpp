// Run with CTTR_RENDER=1 and CTTR_VIEW=3840x2160 or an ultrawide resolution.
#include "native/presentation.hpp"
#include "native/display.hpp"
#include "native/camera.hpp"
#include <cassert>
#include <vector>

static void frontCamera() {
    std::vector<unsigned char> memory(cttr::title::widget+0x100);
    auto* ram=memory.data();
    auto put=[&](unsigned offset,unsigned word) {
        std::memcpy(ram+cttr::title::widget+offset,&word,4);
    };
    put(0,0x574de0); put(8,0x0fbc32ec); put(12,0x7149c225); put(0x8c,cttr::title::at);
    auto angle=std::bit_cast<unsigned>(.95f),ar=std::bit_cast<unsigned>(1.30615f);
    cttr::frontLens(ram,std::bit_cast<unsigned>(2000.f),angle,ar);
    assert(std::bit_cast<float>(angle)==.95f && std::bit_cast<float>(ar)==1.30615f);
    cttr::frontLens(ram,std::bit_cast<unsigned>(1000.f),angle,ar);
    assert(std::bit_cast<float>(ar)==1.30615f*cttr::view().expansion());
    const float vertical=std::tan(.5f*std::bit_cast<float>(angle))/std::bit_cast<float>(ar);
    assert(std::abs(vertical-std::tan(.475f)/1.30615f)<.00001f);
}

int main() {
    frontCamera();
    using namespace cttr;
    assert(view().width > 0);
    const auto full = [](bool idle = false) {
        return beginPresentation(idle,false,true,0);
    };
    assert(!full()); // boot
    worldSubmitted = true;
    assert(full() && !worldSubmitted);
    for (auto mode : {input::Mode::foot,input::Mode::race}) {
        input::current = mode;
        for (int frame = 0; frame < 60; ++frame) {
            worldSubmitted = frame % 17 == 0;
            assert(full(frame % 2 == 0));
        }
    }
    input::current = input::Mode::menus;
    // The guest may clear the archive directory before the final scene draw.
    for (int i = 0; i < 7; ++i) assert(full());
    worldSubmitted = true;
    assert(full());
    for (int i = 0; i < 10; ++i) assert(full(true));
    for (int i = 0; i < 7; ++i) assert(full());
    assert(!full());
    worldSubmitted = true;
    assert(!beginPresentation(false,true,true,1)); // genuine half-frame
    assert(full());

    display::Budget budget;
    using namespace std::chrono;
    auto now = display::Budget::Clock::now();
    budget.begin(now);
    assert(budget.remaining(now) > 16);
    now += milliseconds(200);
    budget.begin(now);
    assert(budget.remaining(now) < 1);
    for (int i = 0; i < 8; ++i) {
        now += microseconds(16683);
        budget.begin(now);
    }
    assert(budget.remaining(now) > 16); // shader stall debt dissipates
    const int steps=budget.subdivisions(budget.remaining(now),true);
    assert(steps>1);
    budget.observe(14.);
    assert(budget.subdivisions(16,false)==steps);
    assert(budget.subdivisions(1.,false)==1);
    budget.reset();
    assert(budget.samples==2 && budget.cost==5.);
    // A single cheap frame must not change the spacing of a turn.
    budget.cost=2.;
    assert(budget.subdivisions(16,true)==2);
    for(int i=0;i<5;++i) assert(budget.subdivisions(16,false)==2);
    for(int i=0;i<5;++i) budget.subdivisions(16,true);
    assert(budget.samples==3);
    budget.overrun=true;
    assert(budget.subdivisions(16,true)==2);
    std::printf("Stable presentation and budget recovery at %dx%d\n",view().width,view().height);
}
