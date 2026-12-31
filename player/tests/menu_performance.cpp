// Virtual audio callbacks and synthetic geometry. No window, device or disc.
#include "native/menu_timing.hpp"
#include "native/strip_index.hpp"
#include "native/vertex_match.hpp"
#include "stretch.hpp"
#include <cassert>
#include <chrono>
#include <cstdint>
#include <random>

static void audioPacing() {
    ps2sound::PipeConfig config;
    config.stretch = false;
    config.protect_stalls = true;
    config.restart_ms = 90;
    ps2sound::SoundPipe pipe(config);
    std::int16_t in[2*801], out[2*512];
    std::mt19937 noise(9);
    for (auto &value : in) value = std::int16_t(noise());
    double callback = 0, clock = 0;
    for (int tick = 0; tick < 600; ++tick) {
        while (callback < clock) {
            pipe.render(out, 512, callback);
            callback += 512./48000;
        }
        // A field contributes 800.8 stereo samples. A late field can
        // draw down the reserve without slowing playback or losing audio.
        pipe.push(in, tick % 5 == 0 ? 800 : 801, clock);
        pipe.frame(clock);
        assert(pipe.tempo() == 1.);
        assert(pipe.queued_ms() < 130.);
        clock += 1001./60000.;
        if (tick == 120) clock += .035;
    }
    const auto stats = pipe.stats();
    assert(stats.played && !stats.dropped && !stats.stretched && !stats.dry && !stats.silence);
}

struct Vertex { float x,y,q,u,v; unsigned kart=0; };
struct Strip { unsigned first, length; };
using Vertices = std::vector<Vertex>;

static int reference(const Vertices &a, const Vertices &b, const std::vector<Strip> &strips, unsigned i, unsigned n) {
    float best = 1e9f;
    int match = -1;
    for (auto s : strips) {
        if (s.length != n) continue;
        float score = 0;
        for (auto k : {0u, n/3, 2*n/3, n-1}) {
            auto &v = a[s.first+k], &w = b[i+k];
            float dx=v.x-w.x, dy=v.y-w.y, dz=8192*(v.q/w.q-1);
            float du=(v.u-w.u)*1600, dv=(v.v-w.v)*1600;
            float error=dx*dx+dy*dy+dz*dz+du*du+dv*dv;
            if (!(error < 450*450)) {score=1e10f;break;}
            score+=error;
            if (score>=best) break;
        }
        if (score<best) {best=score;match=int(s.first);}
    }
    return match;
}

static void materials() {
    struct Quad { unsigned long long half[2]; } sprites[37]{};
    for(unsigned k=0;k<12;++k) sprites[1+3*k].half[1]=0x3d000000;
    cttr::render::RaceSurface surface;
    assert(!surface.tireMark(sprites,4));
    sprites[0].half[0]=0x1000000000008001ull;
    sprites[0].half[1]=0xe;
    sprites[1].half[0]=0x44ull<<26;
    sprites[1].half[1]=6;
    surface.registers(sprites,2);
    assert(surface.tireMark(sprites,4));
    sprites[5].half[1]=0x100000001ull;
    assert(!surface.tireMark(sprites,4));
    sprites[5].half[1]=0;
    sprites[1].half[1]=0x3d000000;
    using cttr::render::billboard;
    assert(billboard(sprites,4) && billboard(sprites,12));
    assert(!billboard(sprites,0) && !billboard(sprites,5));
    sprites[34].half[1]++;
    sprites[4].half[1]--;
    assert(billboard(sprites,12));
    sprites[34].half[1]+=8;
    assert(!billboard(sprites,12));
    // A matched turret stays still even during a fast pan. A single
    // departing corner or change of depth invalidates the entire strip.
    Vertex turret[6]{},prior[6]{};
    for (int i=0;i<6;++i) {
        turret[i]={float(i*32),1800,.18f};
        prior[i]={float(i*32+4),1802,.181f};
    }
    using cttr::render::cameraRelativeStrip;
    assert(cameraRelativeStrip(prior,turret,6));
    assert(!cameraRelativeStrip(prior,turret,3));
    prior[4].x+=120;
    assert(!cameraRelativeStrip(prior,turret,6));
    prior[4]=turret[4];
    prior[1].q=.21f;
    assert(!cameraRelativeStrip(prior,turret,6));

    cttr::render::StripIndex index;
    // Two karts can submit the same wheel mesh in almost the same
    // position while passing. Only the original vehicle is a candidate.
    Vertices tires(12,Vertex{12,18,.2f,.25f,.25f,7});
    Vertices next(6,Vertex{12,18,.2f,.25f,.25f,8});
    index.add(0,6,12,18);
    assert(index.match(tires,next,0,6)==-1);
    for(unsigned i=6;i<12;++i) { tires[i].kart=8; tires[i].x=16; }
    index.add(6,6,16,18);
    assert(index.match(tires,next,0,6)==6);
    index.clear();
    std::mt19937 rng(43);
    Vertices a,b;
    std::vector<Strip> strips;
    for (unsigned j=0;j<3200;++j) {
        unsigned i=unsigned(a.size()), n=3+rng()%14;
        int x=int(rng()%10000)-5000, y=int(rng()%7200)-3600;
        int dx=int(rng()%1000)-500, dy=int(rng()%500)-250;
        for (unsigned k=0;k<n;++k) {
            float px=float(x+int(k)*5), py=float(y+int(k)*2);
            a.push_back({px,py,.5f,.2f,.4f});
            b.push_back({px+dx,py+dy,.5f,.2f,.4f});
        }
        strips.push_back({i,n});
        index.add(i,n,a[i].x,a[i].y);
    }
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    std::vector<int> expected;
    for (auto s : strips) expected.push_back(reference(a,b,strips,s.first,s.length));
    const auto mid = Clock::now();
    size_t i = 0;
    index.clear();
    for (auto s : strips) index.add(s.first,s.length,a[s.first].x,a[s.first].y);
    for (auto s : strips) {
        int found = index.match(a,b,s.first,s.length);
        assert(expected[i++] == found);
    }
    const auto end = Clock::now();
    using Ms = std::chrono::duration<double,std::milli>;
    std::printf("%zu strips, full search %.2f ms, indexed %.2f ms\n",i,Ms(mid-start).count(),Ms(end-mid).count());

    // Exact ties must choose the earlier submitted strip, even across a
    // cell boundary. Exactly 450 units is outside the scoring threshold.
    index.clear();
    a.assign(6,Vertex{1,0,.5f,0,0});
    b.assign(3,Vertex{0,0,.5f,0,0});
    for (int k=3;k<6;++k) a[k].x=-1;
    index.add(0,3,1,0);
    index.add(3,3,-1,0);
    assert(index.match(a,b,0,3)==0);
    for (auto &v:b) v.x=451;
    assert(index.match(a,b,0,3)==-1);
    index.clear();
    assert(index.match(a,b,0,3)==-1);
}

static void kartMatches() {
    // Interleaved seam copies share one result. Preserve the earliest
    // equally good candidate, even if a different copy requests it first.
    cttr::render::SharedMatches matches;
    const std::vector<int> owners{0,1,0,0,4,1};
    const std::vector<int> vertices{0,1,2,3,4,5};
    const int distance[]{7,9,3,3,-1,2};
    int calls=0;
    auto find=[&](int i) { ++calls; return distance[i]<0 ? -1 : i; };
    auto score=[&](int, int j) { return j<0 ? 100 : distance[j]; };
    matches.reset(owners);
    assert(matches.resolve(owners[3],vertices,find,score)==2 && calls==3);
    assert(matches.resolve(owners[0],vertices,find,score)==2 && calls==3);
    assert(matches.resolve(owners[4],vertices,find,score)==-1 && calls==4);
    assert(matches.resolve(owners[4],vertices,find,score)==-1 && calls==4);
    // The unused group was never searched. A new pair invalidates all results.
    matches.reset(owners);
    assert(matches.resolve(0,vertices,find,score)==2 && calls==7);
    assert(matches.resolve(1,vertices,find,score)==5 && calls==9);

    // On foot the prefix belongs to scenery and has no initialized
    // ownership. A distant copy can still supply the closest UV match
    // when a near copy of the position requests one later.
    matches.reset({-1,-1,2,3,2,2},2);
    assert(matches.resolve(2,vertices,find,score)==5 && calls==12);
    assert(matches.resolve(2,vertices,find,score)==5 && calls==12);
    matches.reset({-1,-1,2,3,4,5},2);
    assert(matches.resolve(2,vertices,find,score)==2 && calls==13);
    matches.reset({-1,-1},2); // scenery only
}

int main() {
    using namespace cttr::display;
    audioReserve(true, 65);
    assert(interpolationLimit() == Interpolation::midpoint);
    audioReserve(true, 40);
    assert(interpolationLimit() == Interpolation::original);
    audioReserve(true, 55);
    assert(interpolationLimit() == Interpolation::original);
    audioReserve(true, 78);
    assert(interpolationLimit() == Interpolation::midpoint);
    audioReserve(true, 85);
    assert(interpolationLimit() == Interpolation::full);
    audioReserve(true, 10);
    audioReserve(false, 10);
    assert(interpolationLimit() == Interpolation::midpoint);
    assert(parkSampleLimit()==2);
    audioReserve(false, 42);
    assert(parkSampleLimit()==3);
    audioReserve(false, 55);
    assert(parkSampleLimit()==4);
    audioReserve(false, 65);
    assert(parkSampleLimit()==6 && interpolationLimit()==Interpolation::midpoint);
    audioReserve(false, 85);
    assert(interpolationLimit() == Interpolation::full);
    audioReserve(false, 65);
    assert(interpolationLimit() == Interpolation::full);
    audioReserve(false, 60);
    assert(interpolationLimit() == Interpolation::midpoint);
    audioReserve(false, 77);
    assert(interpolationLimit() == Interpolation::midpoint);
    audioReserve(false, 82);
    assert(interpolationLimit() == Interpolation::full);
    kartMatches();
    audioPacing();
    materials();
}
