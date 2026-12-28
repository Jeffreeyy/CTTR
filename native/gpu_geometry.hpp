#pragma once
#include "gpu_pass.hpp"
#include <algorithm>
#include <vector>
#include <cstdio>
#include <string>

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
    std::string level;
    unsigned submitted=0,unseen=0;
    void load(const char* id) {
        if (level==id) return;
        track.clear(); tiles.clear(); level=id;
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
        actorFaces=retained=submitted=unseen=0;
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
        auto near=[](Vec v){return v.dot(v)<.0064f;};
        if (rec.seen && near(rec.face.a-a) && near(rec.face.b-b) && near(rec.face.c-c)) {
            if (rec.seen!=stamp) rec.hits=std::min(rec.hits+1,20u);
        } else rec.hits=1;
        rec.seen=stamp;
        rec.face={a,b,c};
    }
    void finish(const Pose& pose) {
        auto outside=[&](Vec p) {
            Vec v=p-pose.eye;
            float z=v.dot(pose.forward);
            float x=v.dot(pose.right)*pose.fx,y=v.dot(pose.up)*pose.fy;
            return (z<0?16:0)|(x>z?1:0)|(x< -z?2:0)|(y>z?4:0)|(y< -z?8:0);
        };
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
                        float r=k==4?.82f:.56f;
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
        unsigned first=0;
        for(const auto& t:tiles) {
            Vec a=t.lo-pose.eye,b=pose.eye-t.hi;
            Vec d{std::max({a.x,b.x,0.f}),std::max({a.y,b.y,0.f}),std::max({a.z,b.z,0.f})};
            if (d.dot(d)<176*176) {
                for(unsigned j=first;j<first+t.count;++j) {
                    const auto& f=track[j];
                    if (outside(f.a)&outside(f.b)&outside(f.c)) {
                        if (visibleOnly) continue;
                        ++unseen;
                    }
                    ++submitted;
                    faces.push_back(f);
                }
            }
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
        for(const auto& f:faces) {
            Vec a=f.a-center,b=f.b-center,c=f.c-center;
            auto beyond=[&](float x,float y,float z) {
                return std::min({x,y,z})>radius || std::max({x,y,z})< -radius;
            };
            if (!beyond(a.x,b.x,c.x) && !beyond(a.y,b.y,c.y) && !beyond(a.z,b.z,c.z))
                localFaces.push_back(f);
        }
    }
    template<class Project> void project(Project fn,bool cube=false) {
        upload.clear();
        for(const auto& f:(cube?localFaces:faces)) {
            Vertex a=fn(f.a),b=fn(f.b),c=fn(f.c);
            if (std::max({a.w,b.w,c.w})<=0 ||
                (a.x>a.w && b.x>b.w && c.x>c.w) || (a.x< -a.w && b.x< -b.w && c.x< -c.w) ||
                (a.y>a.w && b.y>b.w && c.y>c.w) || (a.y< -a.w && b.y< -b.w && c.y< -c.w)) continue;
            upload.push_back(a);upload.push_back(b);upload.push_back(c);
        }
    }
};
}
