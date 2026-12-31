// Run with CTTR_RENDER=1 and CTTR_VIEW=3840x2160 or an ultrawide resolution.
#include "native/presentation.hpp"
#include "native/display.hpp"
#include "native/camera.hpp"
#include "native/clash.hpp"
#include <cassert>
#include <vector>

namespace cttr::machine {
static std::uint64_t field=100;
static unsigned slices;
static bool interrupt;
std::uint64_t frame_count() { return field; }
bool preempt(Cpu& c) {
    assert(c.budget<=0);
    c.budget=128;
    if (++slices%3==0) ++field;
    return interrupt;
}
}

static void clashPass() {
    struct Context {
        struct { struct { int x,y,z,w; } in; } scissor;
        struct { int OFX,OFY; } XYOFFSET;
        struct { unsigned FBP,FBW; } FRAME;
        struct { unsigned TBP0; } TEX0;
    } ctx{{{0,0,640,896}},{0,0},{0x176,5},{0x8c0}};
    struct { bool TME,FST; } sprite{true,true};
    struct { std::uint64_t half[2]; } packet{{0x037f0000027f0000ull,0x41}};
    assert(cttr::clashScissor(packet));
    packet.half[0]=0x0059002101be00c0ull;
    assert(!cttr::clashScissor(packet));
    cttr::input::current=cttr::input::Mode::race;
    assert(cttr::clashBlur(ctx,sprite));
    ctx.FRAME={0x19a,5}; ctx.TEX0.TBP0=0x2ec0;
    assert(cttr::clashBlur(ctx,sprite));
    ctx.FRAME={0x46,10};
    assert(cttr::clashBlur(ctx,sprite));
    ctx.scissor.in.w=448;
    assert(!cttr::clashBlur(ctx,sprite)); // normal race post-processing
    ctx.scissor.in.w=896; ctx.TEX0.TBP0=0x3480;
    assert(!cttr::clashBlur(ctx,sprite));
    cttr::input::current=cttr::input::Mode::menus;
    ctx.TEX0.TBP0=0x2ec0;
    assert(!cttr::clashBlur(ctx,sprite));
}

static void menuPacing() {
    using namespace cttr::machine;
    Cpu c{};
    c.budget=64;
    std::vector<unsigned char> memory(kRamSize);
    auto* ram=memory.data();
    c.r[4].w[0]=16;
    c.r[31].w[0]=0x1d2670;
    assert(!cttr::waitForMenuField(c,ram)); // no scene
    cttr::camera(0x2d919c,1,0);
    c.r[31].w[0]=0x1d2550; // loading
    assert(!cttr::waitForMenuField(c,ram));
    c.r[31].w[0]=0x1d2670;
    ram[16]=1; // gameplay
    assert(!cttr::waitForMenuField(c,ram));
    assert(c.budget==64 && slices==0);
    ram[16]=0;
    interrupt=true;
    assert(cttr::waitForMenuField(c,ram) && slices==1);
    interrupt=false;
    assert(!cttr::waitForMenuField(c,ram) && slices==3 && field==101);
    assert(!cttr::waitForMenuField(c,ram) && slices==3);

    // The title runs the active list without a world camera. The Start
    // prompt may be hidden after moving to the next front-end screen.
    ram[16]=1;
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
    assert(!cttr::waitForMenuField(c,ram) && slices==3);
    interrupt=true;
    assert(cttr::waitForMenuField(c,ram) && slices==4);
    interrupt=false;
    assert(!cttr::waitForMenuField(c,ram) && slices==6 && field==102);
    for (unsigned i=1;i<=16;++i)
        assert(!cttr::waitForMenuField(c,ram) && field==102+i);
    for (auto mode : {cttr::input::Mode::foot,cttr::input::Mode::race}) {
        cttr::input::current=mode;
        assert(!cttr::waitForMenuField(c,ram) && field==118);
    }
    cttr::input::current=cttr::input::Mode::menus;
    c.r[31].w[0]=0x1d2550;
    assert(!cttr::waitForMenuField(c,ram) && field==118);
    c.r[31].w[0]=0x1d2670;
    put(0x8c,0);
    assert(!cttr::waitForMenuField(c,ram) && field==118);
}

static void mouseOrbit() {
    using namespace cttr;
    auto pose=[](float angle) {
        Pose p{};
        p.up={0,1,0};
        p.forward={std::sin(angle),0,std::cos(angle)};
        p.right=p.up.cross(p.forward);
        p.eye=Vec{5,3,-4}-p.forward*12;
        p.fx=1.42f;
        p.fy=2;
        std::strcpy(p.level,"onfoot_midway");
        p.mouseCamera=7;
        p.mousePan=true;
        return p;
    };
    for (float direction:{1.f,-1.f}) {
        // A fast turn crossing the yaw wrap. The orbital path keeps a
        // fixed distance to the player even when the eye moves >8 units.
        const auto a=pose(direction*2.9f);
        auto b=pose(direction*3.86f);
        auto arc=OrbitArc::fit(a,b);
        assert(std::abs(arc.radius-12)<.0001f);
        for (int i=0;i<=5;++i) {
            const float t=i/5.f;
            Pose sample{};
            arc.sample(sample,a,b,t);
            const auto ideal=pose(direction*(2.9f+.96f*t));
            const auto error=ideal.eye-sample.eye;
            assert(error.dot(error)<1e-8f && sample.forward.dot(ideal.forward)>.99999f);
            assert(sample.right.cross(sample.up).dot(sample.forward)>.99999f);
        }
        b.mousePan=false;
        assert(!OrbitArc::fit(a,b).radius);
        b.mousePan=true;
        ++b.mouseCamera;
        assert(!OrbitArc::fit(a,b).radius);
        --b.mouseCamera;
        b.eye.y+=8;
        assert(!OrbitArc::fit(a,b).radius);
        b=pose(direction*3.86f);
        b.fx*=1.3f;
        assert(!OrbitArc::fit(a,b).radius);
        b=pose(direction*3.86f);
        std::strcpy(b.level,"onfoot_elsewhere");
        assert(!OrbitArc::fit(a,b).radius);
        assert(!OrbitArc::fit(a,pose(direction*5.7f)).radius);
    }
}

int main() {
    using namespace cttr;
    mouseOrbit();
    menuPacing();
    clashPass();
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
    // At 59.94 fields/s, 30,000 pictures last 1001 seconds. Include
    // fractional refresh slots and both directions of audio steering.
    for (int hz : {120,144,150}) {
        display::ParkCadence cadence;
        auto start=now, last=now;
        int frames=0;
        long long simulated=0;
        for (int i=0;i<30000;++i) {
            const int us=i%3==0 ? 16684 : 16683;
            const int n=cadence.plan(hz,start,us);
            assert(n>=4 && n<=6);
            for (int j=1;j<=n;++j) {
                auto at=cadence.target(j);
                const auto t=cadence.fraction(j);
                assert(t>0 && t<=1.f);
                assert(std::abs(simulated+2.0*us*t-(frames+1)*1e6/hz)<.01);
                if (frames) assert(std::abs(duration_cast<nanoseconds>(at-last-cadence.interval).count())<10);
                last=at;
                ++frames;
            }
            simulated+=2*us;
            start+=microseconds(2*us);
        }
        assert(frames==1001*hz);
        assert(cadence.plan(60,start,16683)==0 && !cadence.carry);
    }
    display::ParkCadence park;
    assert(!park.plan(0,now,16683));
    assert(park.plan(144,now,16520)==4);
    assert(park.plan(144,park.next,16800)==5);
    assert(park.plan(144,park.next+milliseconds(12),16683)==4);
    assert(!park.plan(144,park.next+milliseconds(30),16683));
    assert(park.plan(144,now+seconds(1),16683)==4);
    assert(park.plan(144,park.next,16683,3)==3);
    assert(park.target(3)<park.next && park.target(3)-park.target(2)>milliseconds(11));
    assert(park.plan(144,park.next,16683,4)==4);
    assert(!park.plan(144,park.next,16683,2));
    assert(park.plan(144,now+seconds(2),16683,6)==4);
    display::periodUs = 16520;
    budget.begin(now);
    assert(budget.remaining(now) > 16.51 && budget.remaining(now) < 16.53);
    display::periodUs = 16683;
    budget.reset();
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
    // A one-time matching delay still leaves room for four 6 ms draws across the pair.
    budget.reset();
    budget.cost=6.;
    assert(budget.subdivisions(11.,true)==2);
    assert(budget.subdivisions(16.,false)==2);
    assert(budget.subdivisions(3.,true)==1); // never borrow the required frame's time
    for (int i=0;i<20;++i) budget.subdivisions(10.,true);
    assert(budget.samples>=2); // recover even if matching consistently takes over 6 ms

    // A missed sample during a clash must not strand the other half at 60 Hz.
    budget.reset();
    budget.samples=1;
    assert(budget.subdivisions(3.,true)==1);
    assert(budget.subdivisions(16.,false)==2);
    assert(budget.subdivisions(16.,false,60)==1);
    assert(budget.subdivisions(6.,false)==1);

    // Busy park views can fit one draw after matching, then two on
    // the following field. Space all three without moving the endpoint.
    budget.reset();
    budget.cost=7.5;
    budget.begin(now);
    assert(!budget.useThirds(144));
    assert(budget.subdivisions(10.,true,144)==1);
    budget.begin(budget.deadline);
    assert(budget.subdivisions(16.,false,144)==2);
    budget.observe(7.5);
    assert(budget.useThirds(144) && budget.useThirds(0));
    assert(!budget.useThirds(60) && !budget.useThirds(75));
    now=budget.deadline;
    budget.begin(now);
    const auto first=budget.third(false);
    budget.begin(first,true);
    const auto second=budget.third(true);
    assert(first-now==microseconds(11122));
    assert(second-first==first-now && budget.deadline-second==first-now);
    budget.cost=5.;
    assert(!budget.useThirds(144));
    budget.cost=11.;
    assert(!budget.useThirds(144));

    // FIFO limits only extra presents. Fractional refresh rates relative
    // to the guest must not round down to the next multiple of 60.
    for (int hz : {59,60,75,120,144,165,240}) {
        budget.reset();
        budget.samples=4;
        int frames=0;
        for (int i=0;i<60;++i) frames+=budget.subdivisions(16.,false,hz);
        assert(frames==std::max(60,hz));
        assert(budget.subdivisions(16.,false)==4);
    }
    std::printf("Stable presentation and budget recovery at %dx%d\n",view().width,view().height);
}
