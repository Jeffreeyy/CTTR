#pragma once
#include "gpu_pass.hpp"
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <span>
#include <vector>
#include <cstdio>
#include <string>

namespace cttr::world {
// Both directional shadow grids stay parallel to these axes as the camera turns.
inline const Vec sun=Vec{-.48f,.84f,-.27f}.unit();
inline const Vec across=sun.cross({0,0,1}).unit();
inline const Vec along=sun.cross(across);
}

namespace cttr::gpu {
struct Face {Vec a,b,c;};
struct Record {
    Face face{};
    unsigned seen=0,hits=0;
};
struct alignas(32) Vertex { float x,y,z,w; float pad[4]{}; };
static_assert(sizeof(Vertex)==32);

struct Geometry {
    struct Tile {Vec lo,hi;unsigned count;};
    static_assert(sizeof(Tile)==28 && sizeof(Face)==36);
    std::vector<Face> faces,track,localFaces;
    std::vector<Tile> tiles;
    // CTS1 tiles can contain thousands of triangles. Keep contiguous runs in
    // disc order and bound them once in both lamp and directional light space.
    struct Group {
        unsigned first,end;
        Vec lo,hi;
        float left,right,bottom,top;
    };
    std::vector<Group> groups;
    std::vector<unsigned> active;
    // Consecutive active tiles share one draw, including partial end groups.
    struct Range {unsigned first,end;};
    std::vector<Range> ranges;
    static constexpr unsigned groupSize=32;
    void indexTrack() {
        groups.clear();
        unsigned first=0;
        for(const auto& tile:tiles) {
            const auto end=first+tile.count;
            while(first<end) {
                const Vec p=track[first].a;
                const float x=p.dot(world::across),y=p.dot(world::along);
                Group g{first,std::min(first+groupSize,end),p,p,x,x,y,y};
                auto include=[&](Vec v) {
                    g.lo={std::min(g.lo.x,v.x),std::min(g.lo.y,v.y),std::min(g.lo.z,v.z)};
                    g.hi={std::max(g.hi.x,v.x),std::max(g.hi.y,v.y),std::max(g.hi.z,v.z)};
                    float u=v.dot(world::across),w=v.dot(world::along);
                    g.left=std::min(g.left,u); g.right=std::max(g.right,u);
                    g.bottom=std::min(g.bottom,w); g.top=std::max(g.top,w);
                };
                for(;first<g.end;++first) {
                    const auto& f=track[first];
                    include(f.a); include(f.b); include(f.c);
                }
                groups.push_back(g);
            }
        }
    }
    std::string level;
    std::uint64_t revision=0;
    unsigned submitted=0;
    void load(const char* id) {
        if (level==id) return;
        ++revision;
        track.clear(); tiles.clear(); groups.clear(); active.clear(); ranges.clear(); level=id;
        const char* dir=std::getenv("CTTR_CASTERS");
        if (!dir || !*dir || level.empty() || level.find_first_not_of("abcdefghijklmnopqrstuvwxyz_0123456789")!=std::string::npos) return;
        auto file=std::fopen((std::string(dir)+"/"+level+".bin").c_str(),"rb");
        if (!file) return;
        unsigned header[2];
        bool ok=std::fread(header,8,1,file)==1 && !std::memcmp(header,"CTS1",4) && header[1]<=10000;
        auto valid=[](Vec p){return p.dot(p)<3.f*16000*16000;};
        for(unsigned i=0;ok && i<header[1];++i) {
            Tile t;
            size_t first=track.size();
            ok=std::fread(&t,sizeof(t),1,file)==1 && t.count<=250000-first && valid(t.lo) && valid(t.hi);
            if (!ok) break;
            tiles.push_back(t);
            track.resize(first+t.count);
            ok=std::fread(track.data()+first,sizeof(Face),t.count,file)==t.count;
        }
        std::fclose(file);
        if (!ok || !std::all_of(track.begin(),track.end(),[&](const Face& f){return valid(f.a)&&valid(f.b)&&valid(f.c);})) {
            tiles.clear();track.clear();
        }
    }
    std::vector<Record> cache;
    std::vector<Vertex> upload;
    unsigned stamp=0,retained=0,actorFaces=0;
    bool shaded=false,continuous=false;
    bool history=true;
    bool visibleOnly=std::getenv("CTTR_TEST_VISIBLE_ONLY")!=nullptr;
    Geometry() {
        auto key=std::getenv("CTTR_HISTORY");
        history=!key || std::strcmp(key,"0");
    }
    void start(bool cut) {
        continuous=!cut && stamp!=0;
        // A flat screen has no triangles. Invalidate once and defer
        // clearing the history buffer until a real caster arrives.
        if (cut || !stamp) cache.clear();
        faces.clear();
        active.clear();
        ranges.clear();
        actorFaces=retained=submitted=0;
        shaded=false;
        ++stamp;
    }
    void add(Vec a,Vec b,Vec c) {
        if (faces.size()>=65536) return;
        faces.push_back({a,b,c});
        if (!history || !track.empty()) return;
        if (cache.empty()) cache.resize(32768);
        // Reobserve the same triangle on different frames before treating it
        // as static. A bounded direct-mapped cache never holds GS pointers.
        Vec m=(a+b+c)*(1.f/3);
        auto grid=[](float v){return unsigned(int(std::round(v*5)));};
        unsigned slot=(grid(m.x)*73856093u ^ grid(m.y)*19349663u ^ grid(m.z)*83492791u)&32767;
        auto& rec=cache[slot];
        auto nearby=[](Vec v){return v.dot(v)<.0064f;};
        if (rec.seen && nearby(rec.face.a-a) && nearby(rec.face.b-b) && nearby(rec.face.c-c)) {
            if (rec.seen!=stamp) rec.hits=std::min(rec.hits+1,20u);
        } else rec.hits=1;
        rec.seen=stamp;
        rec.face={a,b,c};
    }
    static unsigned outside(const Pose& pose,Vec p) {
        Vec v=p-pose.eye;
        float z=v.dot(pose.forward);
        float x=v.dot(pose.right)*pose.fx,y=v.dot(pose.up)*pose.fy;
        return (z<0?16:0)|(x>z?1:0)|(x< -z?2:0)|(y>z?4:0)|(y< -z?8:0);
    }
    // Camera visibility is diagnostic only. Off-screen geometry casts shadows.
    unsigned outsideCount(const Pose& pose) const {
        unsigned count=0;
        for(auto index:active) {
            const auto& g=groups[index];
            for(unsigned j=g.first;j<g.end;++j) {
                const auto& f=track[j];
                if (outside(pose,f.a)&outside(pose,f.b)&outside(pose,f.c)) ++count;
            }
        }
        return count;
    }
    void finish(const Pose& pose) {
        auto outside=[&](Vec p) {return Geometry::outside(pose,p);};
        // Build low-poly, simulation-driven silhouettes only where the
        // camera clips the actor. Visible triangles retain the game's mesh.
        for(unsigned i=0;i<pose.count && !visibleOnly;++i) {
            const Actor& actor=pose.actors[i];
            auto hull=[&](Vec center,Vec half) {
                Vec corners[8];unsigned mask=0;
                for(unsigned j=0;j<8;++j) {
                    corners[j]=actor.point(center+Vec{j&1?half.x:-half.x,j&2?half.y:-half.y,j&4?half.z:-half.z});
                    mask|=outside(corners[j]);
                }
                if(!mask) return;
                constexpr int quads[6][4]={{0,1,3,2},{4,6,7,5},{0,4,5,1},{2,3,7,6},{0,2,6,4},{1,5,7,3}};
                for(auto& q:quads) {
                    auto a=corners[q[0]],b=corners[q[1]],c=corners[q[2]],d=corners[q[3]];
                    faces.push_back({a,b,c});
                    faces.push_back({a,c,d});
                    actorFaces+=2;
                }
            };
            // Closed tapered sections share animated joint centers. Include
            // the entire section when it crosses a camera plane so the light
            // pass never gets an open silhouette at a viewport boundary.
            auto section=[&](Vec start,Vec end,float r0,float r1) {
                Vec axis=(end-start).unit();
                if(axis.dot(axis)<.9f) return;
                Vec u=axis.cross(std::abs(axis.y)<.9f?Vec{0,1,0}:Vec{1,0,0}).unit();
                Vec v=axis.cross(u);
                constexpr float c=.70710678f;
                constexpr float xs[]={1,c,0,-c,-1,-c,0,c},ys[]={0,c,1,c,0,-c,-1,-c};
                Vec a[8],b[8];
                unsigned mask=0;
                for(int k=0;k<8;++k) {
                    Vec radial=u*xs[k]+v*ys[k];
                    a[k]=actor.point(start+radial*r0);
                    b[k]=actor.point(end+radial*r1);
                    mask|=outside(a[k])|outside(b[k]);
                }
                if(!mask) return;
                for(int k=0;k<8;++k) {
                    int n=(k+1)%8;
                    faces.push_back({a[k],a[n],b[k]});
                    faces.push_back({b[k],a[n],b[n]});
                    if(k && k<7) {
                        faces.push_back({a[0],a[n],a[k]});
                        faces.push_back({b[0],b[k],b[n]});
                    }
                }
                actorFaces+=28;
            };
            if(actor.kart) {
                hull({0,-.05f,0},{1.07f,.54f,2.25f});
                if(actor.wheelCount>=4) {
                    for(unsigned k=0;k<actor.wheelCount;++k) {
                        Vec d=actor.axle[k]*.22f;
                        float r=actor.wheelCount==5 && k==4?.82f:.56f;
                        section(actor.wheel[k]-d,actor.wheel[k]+d,r,r);
                    }
                } else for(float x:{-1.f,1.f}) for(float z:{-1.94f,1.56f})
                    hull({x,-.45f,z},{.25f,.6f,.6f});
            }
            if(actor.animated) {
                auto p=actor.joint;
                section(p[0],p[1],.21f,.31f);
                section(p[1],p[2],.32f,.34f);
                section(p[4],p[2]+(p[2]-p[1])*.36f,.25f,.34f);
                section(p[2],p[3],.22f,.12f);
                for(int side=0;side<2;++side) {
                    section(p[2],p[5+side],.2f,.09f);
                    int arm=7+4*side,leg=15+4*side;
                    section(p[1],p[arm],.18f,.15f);
                    section(p[arm],p[arm+1],.14f,.1f);
                    section(p[arm+1],p[arm+2],.1f,.12f);
                    section(p[arm+2],p[arm+3],.13f,.095f);
                    section(p[0],p[leg],.16f,.14f);
                    section(p[leg],p[leg+1],.14f,.105f);
                    section(p[leg+1],p[leg+2],.105f,.09f);
                    section(p[leg+2],p[leg+3],.14f,.16f);
                }
            } else if(actor.kart) hull({0,.86f,-.35f},{.48f,.5f,.5f});
            else {
                hull({0,.57f,0},{.43f,.6f,.32f});
                hull({0,1.39f,0},{.5f,.42f,.44f});
                for(float x:{-.23f,.23f}) hull({x,-.21f,0},{.17f,.28f,.22f});
            }
        }
        load(pose.level);
        // Enclose both directional frusta (31 + sqrt(46^2*2 + 128^2))
        // and nearby lamp volumes. Tiles can straddle the camera or light.
        if (groups.empty() && !track.empty()) indexTrack();
        unsigned first=0,group=0;
        for(const auto& t:tiles) {
            unsigned end=group+(t.count+groupSize-1)/groupSize;
            Vec a=t.lo-pose.eye,b=pose.eye-t.hi;
            Vec d{std::max({a.x,b.x,0.f}),std::max({a.y,b.y,0.f}),std::max({a.z,b.z,0.f})};
            if (d.dot(d)<176*176) {
                if (visibleOnly) {
                    for(unsigned j=first;j<first+t.count;++j) {
                        const auto& f=track[j];
                        if (outside(f.a)&outside(f.b)&outside(f.c)) continue;
                        ++submitted;
                        faces.push_back(f);
                    }
                } else {
                    submitted+=t.count;
                    if (t.count) {
                        if (!ranges.empty() && ranges.back().end==first) ranges.back().end+=t.count;
                        else ranges.push_back({first,first+t.count});
                    }
                    for(unsigned i=group;i<end;++i) active.push_back(i);
                }
            }
            group=end;
            first+=t.count;
        }
        if (submitted) return;
        for(auto& rec:cache) {
            if (stamp-rec.seen>120) {rec.hits=0;continue;}
            if (rec.hits<4 || rec.seen==stamp) continue;
            const auto& f=rec.face;
            if (!(outside(f.a)&outside(f.b)&outside(f.c))) continue;
            Vec d=f.a-pose.eye;
            if (d.dot(d)>110*110) continue;
            faces.push_back(f);
            if (++retained>=8192) break;
        }
    }
    void prepareCube(Vec center,float radius) {
        // Cull once for all six faces. A point outside the sphere cannot
        // block a segment between the lamp and a receiver within its reach.
        localFaces.clear();
        auto append=[&](const Face& f) {
            Vec a=f.a-center,b=f.b-center,c=f.c-center;
            auto beyond=[&](float x,float y,float z) {
                return std::min({x,y,z})>radius || std::max({x,y,z})< -radius;
            };
            if (!beyond(a.x,b.x,c.x) && !beyond(a.y,b.y,c.y) && !beyond(a.z,b.z,c.z))
                localFaces.push_back(f);
        };
        for(const auto& f:faces) append(f);
        for(auto index:active) {
            const auto& g=groups[index];
            Vec a=g.lo-center,b=g.hi-center;
            if (a.x>radius || b.x< -radius || a.y>radius || b.y< -radius || a.z>radius || b.z< -radius) continue;
            for(unsigned j=g.first;j<g.end;++j) append(track[j]);
        }
    }
    template<class Project> void appendProjected(std::span<const Face> source,Project fn) {
        for(const auto& f:source) {
            Vertex a=fn(f.a),b=fn(f.b),c=fn(f.c);
            if (std::max({a.w,b.w,c.w})<=0 ||
                (a.x>a.w && b.x>b.w && c.x>c.w) || (a.x< -a.w && b.x< -b.w && c.x< -c.w) ||
                (a.y>a.w && b.y>b.w && c.y>c.w) || (a.y< -a.w && b.y< -b.w && c.y< -c.w)) continue;
            upload.push_back(a);upload.push_back(b);upload.push_back(c);
        }
    }
    void projectSun(Vec origin,float span,std::span<const Face> characters={}) {
        auto project=[&](Vec v) {
            return Vertex{(v.dot(world::across)-origin.x)*2/span,-(v.dot(world::along)-origin.y)*2/span,
                          .5f+(v.dot(world::sun)-origin.z)/256,1};
        };
        upload.clear();
        if (!characters.empty()) {
            appendProjected(characters,project);
            return;
        }
        appendProjected(faces,project);
        for(auto index:active) {
            const auto& g=groups[index];
            // Match the exact clip comparisons, including edges and straddlers.
            if ((g.left-origin.x)*2/span>1 || (g.right-origin.x)*2/span< -1 ||
                (g.bottom-origin.y)*2/span>1 || (g.top-origin.y)*2/span< -1) continue;
            appendProjected(std::span(track).subspan(g.first,g.end-g.first),project);
        }
    }
};

// One set of world-space triangles can feed both directional maps or
// all six lamp views. Upload references live only for this scene draw.
struct ShadowBatch {
    std::span<const Face> faces;
    const Geometry* scenery=nullptr;
    std::uint64_t address=0,fence=0;
    std::uint64_t* lastUse=nullptr;
    struct Constants {
        Vec origin; float span;
        Vec across; float lampFace;
        Vec along; float pad0;
        Vec sun; float pad1;
    } projection{};
    static_assert(sizeof(Constants)==64);
    void directional(Vec origin,float span) {
        projection={origin,span,world::across,0,world::along,0,world::sun,0};
    }
    void lamp(Vec position,int face) {
        projection={position,0,{},float(face),{},0,{},0};
    }
};

// The GS lends the caster worker a completed upload slot for one scene.
// Only the GS touches the fence, once for each command list using the data.
struct ShadowUpload {
    std::byte* data=nullptr;
    std::uint64_t address=0;
    std::uint64_t* lastUse=nullptr;
    size_t capacity=0;
    void stage(std::span<const Face> world,std::span<const Face> actors) {
        if (!data) return;
        if (world.size_bytes()+actors.size_bytes()>capacity) {
            *this={}; // The normal stream can still draw the entire scene.
            return;
        }
        if (!world.empty()) std::memcpy(data,world.data(),world.size_bytes());
        if (!actors.empty()) std::memcpy(data+world.size_bytes(),actors.data(),actors.size_bytes());
        // Publish writes to write-combined memory before signaling the GS.
        std::atomic_thread_fence(std::memory_order_seq_cst);
    }
    void bind(ShadowBatch& world,ShadowBatch& actors) const {
        if (!data) return;
        world.address=address;
        actors.address=address+world.faces.size_bytes();
        world.lastUse=actors.lastUse=lastUse;
    }
};
inline thread_local ShadowUpload (*acquireUpload)()=nullptr;
}
