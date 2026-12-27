// Run with CTTR_RENDER=1 and CTTR_VIEW=3840x2160 or an ultrawide resolution.
#include "native/presentation.hpp"
#include "native/display.hpp"
#include <cassert>

int main() {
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
