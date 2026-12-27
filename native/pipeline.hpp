#pragma once
#include <cstdio>
#include "effects.hpp"
#include "display.hpp"
#include "pc_input.hpp"
#include "world.hpp"
#include <cstdlib>
#include <string_view>

namespace cttr::render {
struct Options {
    bool enabled{}, trace{}, fxaa{};
    unsigned anisotropy{};
    static Options load() {
        auto value = [](const char* name) -> std::string_view {
            const char* text = std::getenv(name);
            return text ? text : "";
        };
        if (value("CTTR_RENDER") != "1") return {};
        Options result{true, value("CTTR_TRACE") == "1", effects().needsPass()};
        auto af = value("CTTR_AF");
        if (af == "2") result.anisotropy = 2;
        else if (af == "4") result.anisotropy = 4;
        else if (af == "8") result.anisotropy = 8;
        else if (af == "16") result.anisotropy = 16;
        return result;
    }
};

// All calls are serialized on the drawing thread. No GPU objects survive submit.
struct Extent { int width{}, height{}; };
struct Batch {
    Extent color, depth, clip, bounds;
    unsigned triangles;
    float scale;
    bool filtered;
};

// Gather additive, depth-tested particle batches in one refresh. The next
// refresh can light opaque geometry even when particles are submitted last.
struct Emitter {
    float x,y,q,radius,r,g,b;
};
struct LightList {
    Emitter lights[8]{};
    unsigned count{};
    void add(Emitter e) {
        if (count < 8) lights[count++] = e;
        else {
            unsigned smallest=0;
            for (unsigned i=1;i<8;i++)
                if (lights[i].radius < lights[smallest].radius) smallest=i;
            if (e.radius > lights[smallest].radius) lights[smallest]=e;
        }
    }
};
class Pipeline {
    Batch largest{};
    unsigned batches{}, triangles{}, filtered{}, refresh{};
public:
    Options options{};
    LightList active{}, incoming{};
    void begin() {
        *this = {};
        options = Options::load();
    }
    void observe(const Batch& draw) {
        ++batches;
        triangles += draw.triangles;
        filtered += draw.filtered;
        if (draw.bounds.width * draw.bounds.height > largest.bounds.width * largest.bounds.height)
            largest = draw;
    }
    void finish() {
        if (effects().dynamic && batches) {
            active=incoming;
            incoming={};
            if (options.trace && active.count)
                std::fprintf(stderr,"[lights] count=%u x=%.3f y=%.3f\n",active.count,active.lights[0].x,active.lights[0].y);
        }
        if (!options.trace) { batches=0; return; }
        ++refresh;
        const auto& d = largest;
        if (batches)
            std::fprintf(stderr, "[cttr-draw] refresh=%u batches=%u triangles=%u af_batches=%u scale=%g color=%dx%d depth=%dx%d clip=%dx%d bounds=%dx%d\n",
                refresh, batches, triangles, filtered, double(d.scale), d.color.width, d.color.height,
                d.depth.width, d.depth.height, d.clip.width, d.clip.height, d.bounds.width, d.bounds.height);
        largest = {};
        batches = triangles = filtered = 0;
    }
};
inline Pipeline pipeline;
}
