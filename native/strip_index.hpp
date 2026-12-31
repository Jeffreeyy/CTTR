#pragma once
#include <array>
#include <vector>

namespace cttr::render {
// Skid ribbons start within the chassis bounds, then grow rearwards.
// Keep them on the road from the first short strip to the last. Track
// TEX0_1 only in validated packed A+D writes, never in texture data.
struct RaceSurface {
    bool small=false;
    template<class Quad>
    void registers(const Quad* p,unsigned count) {
        if (count<2 || p->half[1]!=0xe || p->half[0]>>60!=1 ||
            (p->half[0]&0x7fff)!=count-1 || ((p->half[0]>>58)&3)) return;
        for (unsigned i=1;i<count;++i)
            if (p[i].half[1]==6) small=((p[i].half[0]>>26)&255)==0x44;
    }
    template<class Quad>
    bool tireMark(const Quad* p,unsigned n) const {
        if (!small || n<4) return false;
        for (unsigned i=0;i<n;++i) {
            const auto& color=p[2+3*i];
            if ((color.half[0]&0xff000000ffull) || (color.half[1]&255)) return false;
        }
        return true;
    }
};

template<class Quad>
inline bool billboard(const Quad* packet,unsigned n) {
    if (n!=4 && (!n || n%6)) return false;
    const unsigned q=unsigned(packet[1].half[1]);
    // Separate VU lanes can round the same reciprocal depth a few
    // representable floats apart. Keep an entire glyph run together.
    for(unsigned i=1;i<n;++i) {
        const unsigned r=unsigned(packet[1+3*i].half[1]);
        if((r>q?r-q:q-r)>4) return false;
    }
    return true;
}

// A turret can turn with the camera while the chassis turns underneath.
// Only trust that motion when the entire matched strip stays within three
// native pixels of its prior screen position at nearly the same depth.
template<class Vertex>
inline bool cameraRelativeStrip(const Vertex* previous,const Vertex* current,unsigned count) {
    if (count<6) return false;
    for (unsigned i=0;i<count;++i) {
        const auto& a=previous[i];
        const auto& b=current[i];
        const float dx=a.x-b.x,dy=a.y-b.y;
        if (!(dx*dx+dy*dy<=48*48 && a.q>=b.q*.985f && a.q<=b.q*1.015f)) return false;
    }
    return true;
}

// A strip can only match another of the same length whose first vertex
// is less than 450 GS units away. With 512-unit cells, all candidates
// are in the same cell or one of its eight neighbors.
class StripIndex {
    struct Node { unsigned key, first; int next; };
    std::array<int, 4096> heads;
    std::vector<Node> nodes;

    static int cell(float position) { return (int(position) + 32768) / 512; }
    static unsigned key(unsigned n, int x, int y) { return (n << 14) | (unsigned(y) << 7) | unsigned(x); }
    static unsigned bucket(unsigned id) { return (id * 0x9e3779b9u) >> 20; }

public:
    StripIndex() { clear(); }
    void clear() { nodes.clear(); heads.fill(-1); }
    void add(unsigned first, unsigned length, float x, float y) {
        const auto id = key(length, cell(x), cell(y));
        int &head = heads[bucket(id)];
        nodes.push_back({id, first, head});
        head = int(nodes.size()) - 1;
    }

    template<class Vertices>
    int match(const Vertices &before, const Vertices &after, unsigned i, unsigned n) const {
        const int x = cell(after[i].x), y = cell(after[i].y);
        float best = 1e9f;
        int match = -1;
        for (int row = y-1; row <= y+1; ++row) {
            for (int col = x-1; col <= x+1; ++col) {
                if (unsigned(row) >= 128 || unsigned(col) >= 128) continue;
                const auto id = key(n, col, row);
                for (int j = heads[bucket(id)]; j >= 0; j = nodes[j].next) {
                    const auto &strip = nodes[j];
                    if (strip.key != id) continue;
                    if(before[strip.first].kart!=after[i].kart) continue;
                    float score = 0;
                    for (unsigned k : {0u, n/3, 2*n/3, n-1}) {
                        const auto &a = before[strip.first+k];
                        const auto &b = after[i+k];
                        float dx = a.x-b.x, dy = a.y-b.y, dz = 8192*(a.q/b.q-1);
                        float du = (a.u-b.u)*1600, dv = (a.v-b.v)*1600;
                        float error = dx*dx + dy*dy + dz*dz + du*du + dv*dv;
                        if (!(error < 450*450)) { score = 1e10f; break; }
                        score += error;
                        if (score > best) break;
                    }
                    // Restore submission order on exact ties, even across cells.
                    if (score < best || (score == best && int(strip.first) < match)) {
                        best = score;
                        match = int(strip.first);
                    }
                }
            }
        }
        return match;
    }
};
}
