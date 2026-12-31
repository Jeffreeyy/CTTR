// Included in the PCSX2 drawing thread's wire.cpp. Commands and vertex
// data are copies, never pointers into EE RAM. Only this thread drives GS.
namespace geometry {
inline bool enabled() {
    static const bool on = [] {
        const char* mode = std::getenv("CTTR_GEOMETRY");
        return mode && !std::strcmp(mode, "1");
    }();
    return on;
}

inline bool bufferFrames() { return enabled() || cttr::worldMode(); }
// A list can consume a resident texture before uploading its replacement.
// Every replay must start with the same GS memory as the first sample.
struct ReplayMemory {
    // One GS page is 32 blocks, or a 64x32 rectangle in PSMCT32.
    static constexpr unsigned blockBytes=256, pageBytes=32*blockBytes;
    static_assert(GSLocalMemory::m_vmsize%pageBytes==0);
    std::vector<u8> bytes;
    bool first=true;
    void begin() {
        auto& mem=g_gs_renderer->m_mem;
        bytes.assign(mem.m_vm8,mem.m_vm8+GSLocalMemory::m_vmsize);
        first=true;
    }
    void restore() {
        if(first) {first=false;return;}
        // VSync can leave the last draw to the back buffer pending. Finish
        // it while its texture and palette are still resident. Restoring
        // the pages first makes a new countdown glyph sample stale pixels.
        g_gs_renderer->Flush(GSState::UPLOADDIRTYTEX);
        auto& mem=g_gs_renderer->m_mem;
        // Invalidate only sources and palettes on changed pages. Leave
        // hardware render targets (including the displayed image) alone.
        for(unsigned i=0;i<bytes.size();i+=pageBytes) {
            if(!std::memcmp(bytes.data()+i,mem.m_vm8+i,pageBytes)) continue;
            std::memcpy(mem.m_vm8+i,bytes.data()+i,pageBytes);
            const unsigned bp=i/blockBytes;
            mem.m_clut.InvalidateRange(bp,bp+31);
            if(g_texture_cache)
                g_texture_cache->InvalidateVideoMem(mem.GetOffset(bp,1,PSMCT32),GSVector4i(0,0,64,32),false);
        }
    }
};
static ReplayMemory replay,earlierReplay;
static cttr::OrbitArc orbitArc;
static bool hasReplay=false,useEarlier=false;
struct Command { int path; unsigned start, count; bool local=true; };
struct Frame {
    // Grow on demand. A populated two-camera track can exceed the old
    // 16 MiB list and force a mid-picture flush, losing motion history.
    static constexpr unsigned maxQuads=4*1024*1024, maxCommands=256*1024;
    std::vector<Quad> data;
    std::vector<Command> commands;
    void clear() { data.clear(); commands.clear(); }
    cttr::Pose pose{};
    bool earlier=false;
    void selectPanel() {
        if (!pose.panel) return;
        cttr::world::RacePass pass;
        for (auto& c:commands) {
            if (c.path==2 && c.count) pass.registers(data.data()+c.start,c.count);
            if (c.path==1) c.local=pass.panel==pose.panel;
        }
    }
    void draw(bool repeating=false) const {
        if (repeating) (earlier ? earlierReplay : replay).restore();
        if (cttr::captureCamera()) cttr::world::scene().prepare(*this,repeating);
        for (const auto& c : commands) {
            if (c.count) original_transfer(c.path, reinterpret_cast<const u8*>(data.data()+c.start), c.count);
            else original_end(c.path);
        }
        // A frame without a shadow receiver never enters gpu::draw.
        if (repeating && cttr::captureCamera()) cttr::world::scene().casters.wait();
    }
};
static Frame current, previous, middle;
static cttr::render::Worker motion;
static cttr::display::ParkCadence cadence;
// The EE has already advanced its camera while submitting the preceding
// display list. Advance once per list, never on a repeated field.
static cttr::Pose queuedPose{};
static bool verticesReady=false;
static bool pending = false, gap = false, bypass = false;
static unsigned pairs, changed, originals,orbitPairs;
static void discard() {
    cadence={};
    hasReplay=false;
    queuedPose={};
    verticesReady=false;
    current.clear();
    previous.clear();
    pending = gap = bypass = false;
}
static void flush() {
    verticesReady=false;
    if (!bufferFrames()) return;
    if (pending) previous.draw(true);
    current.draw();
    discard();
    bypass = true;
}

struct Vertex {
    float x,y,q,u,v;
    unsigned offset;
    // Keep ownership across both pictures. Shared wheel and weapon
    // materials alone do not identify which vehicle submitted a strip.
    static constexpr unsigned road=~0u; // not a guest vehicle address
    unsigned kart;
    unsigned z, slot;
    int next;
    unsigned key=0;
};
constexpr unsigned slots = 65536;
static int heads[slots], uvHeads[slots];
static std::vector<Vertex> before, after;
static unsigned mix(unsigned x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    return x;
}
static unsigned uvKey(const Vertex& v) {
    return mix(unsigned(int(std::round(v.u*512))) ^
               (unsigned(int(std::round(v.v*512)))*0x9e3779b9u));
}
static const cttr::Actor* packetKart(const cttr::Pose&,const std::vector<Vertex>&,size_t);
static unsigned collect(const Frame& frame, std::vector<Vertex>& out) {
    static std::vector<Vertex> karts;
    karts.clear();
    const bool racing=frame.pose.race && !frame.pose.merging;
    out.clear();
    cttr::render::RaceSurface surface;
    for (const auto& c : frame.commands) {
        if (racing && c.path==2) surface.registers(frame.data.data()+c.start,c.count);
        if (!c.local) continue;
        // Only the clash close-up submits more vehicle parts after the
        // mask. A normal race switches cameras for the rear-view pass.
        if (racing && cttr::world::volumePacket(frame,c)) break;
        if (c.path != 1 || c.count < 10) continue;
        const Quad* packet = frame.data.data() + c.start;
        const unsigned n = unsigned(packet->half[0] & 0x7fff);
        // Only complete packed STQ/RGBA/XYZF2 triangle lists and strips.
        if ((packet->half[1]&0xfff) != 0x412 || c.count != 1+3*n ||
            (packet->half[0] >> 60) != 3) continue;
        // The spinning HUD models use the same packed primitives as the
        // scene. Their Q stays 1 even as their local depth changes. Keep
        // the complete packet out of projection and material matching.
        if (cttr::world::screenPacket(packet,n)) continue;
        // The game submits both the marker and its glyphs as camera-
        // facing quads. Their Q is also used to group name and shadow.
        // Leave this uniform-depth pass together at native cadence.
        const bool road=racing && surface.tireMark(packet,n);
        if (racing && !road && cttr::render::billboard(packet,n)) continue;
        const auto first=out.size();
        for (unsigned j=0; j<n; j++) {
            const unsigned at = c.start+1+j*3;
            const Quad* p = frame.data.data()+at;
            float stq[3];
            std::memcpy(stq,p,sizeof(stq));
            const float q=stq[2];
            if (!(q>0.00001f && q<10)) continue;
            const float u=stq[0]/q, v=stq[1]/q;
            if (!(std::abs(u)<256 && std::abs(v)<256)) continue;
            const float x=float(p[2].half[0]&65535)-32768.f;
            const float y=float((p[2].half[0]>>32)&65535)-frame.pose.centerY();
            const unsigned z=unsigned(p[2].half[1]>>4)&0xffffff;
            out.push_back({x,y,q,u,v,at,road?Vertex::road:0u,z,(n<<16)|j,-1});
        }
        // Race lists interleave the road, karts and more scenery. Group
        // only the decoded vertices, never change GS submission order.
        if (racing && !road && out.size()==first+n) {
            if (const auto* actor=packetKart(frame.pose,out,first)) {
                for (size_t k=first;k<out.size();++k) out[k].kart=actor->id;
                karts.insert(karts.end(),out.begin()+first,out.end());
                out.resize(first);
            }
        }
    }
    const unsigned track=racing ? unsigned(out.size()) : 0;
    out.insert(out.end(),karts.begin(),karts.end());
    return track;
}
// With GS coordinates expressed in sixteenths of a pixel, a rigid change
// of camera maps (x,y,1,Q) to (x' * Q/Q', y' * Q/Q', Q/Q'). Fit this map
// to the static world so adjacent strips agree even when triangle clipping
// changes their UVs. Moving actors use their own correspondences.
struct Camera {
    double m[3][4]={{1,0,0,0},{0,1,0,0},{0,0,1,0}};
    void project(const Vertex& b, float& x, float& y, float& ratio) const {
        auto dot=[&](const double* r) {
            return float(r[0]*b.x+r[1]*b.y+r[2]*8192+r[3]*b.q*163840);
        };
        ratio=dot(m[2])/8192;
        if (!(ratio>0.001f)) { x=y=0; ratio=0; return; }
        x=dot(m[0])/ratio;
        y=dot(m[1])/ratio;
    }
    // Express the camera change directly in the same GS coordinate basis
    // as project(). No nearest-UV fit for moving on-foot scenery.
    void fromPoses(const cttr::Pose& src,const cttr::Pose& dst) {
        const cttr::Vec rays[]={src.right*(1.f/(5120*src.fx)),src.up*(-1.f/(3584*src.fy)),
                               src.forward*(1.f/8192),(src.eye-dst.eye)*(1.f/163840)};
        for(int i=0;i<4;i++) {
            m[0][i]=rays[i].dot(dst.right)*5120*dst.fx;
            m[1][i]=-rays[i].dot(dst.up)*3584*dst.fy;
            m[2][i]=rays[i].dot(dst.forward)*8192;
        }
    }
    bool fit(const std::vector<int>& matches) {
        for (float cutoff : {1800.f, 550.f, 160.f, 48.f, 12.f}) {
            double rows[4][7]={};
            int inliers=0;
            for (size_t j=0;j<after.size();j+=4) {
                if (matches[j]<0) continue;
                const auto& b=after[j];
                if (b.q>.095f || b.q<.001f || std::abs(b.x)>10000 || std::abs(b.y)>9000) continue;
                const auto& a=before[matches[j]];
                float x,y,r;
                project(b,x,y,r);
                const double t=b.q/a.q;
                double dx=x-a.x,dy=y-a.y,dz=(r-t)*8192;
                double err=(dx*dx+dy*dy+dz*dz)/(cutoff*cutoff);
                if (!(err<9)) continue;
                if (err<1) inliers++;
                const double v[7]={b.x/8192.,b.y/8192.,1,b.q*20.,a.x*t/8192.,a.y*t/8192.,t};
                const double w=1/((1+err)*(1+err));
                for (int k=0;k<4;k++)
                    for (int l=0;l<7;l++) rows[k][l]+=w*v[k]*v[l];
            }
            if (inliers<45) return false;
            for (int k=0;k<4;k++) {
                double d=rows[k][k];
                if (!(d>1e-7)) return false;
                for (double& value:rows[k]) value/=d;
                for (int i=0;i<4;i++) if (i!=k) {
                    const double a=rows[i][k];
                    for (int l=0;l<7;l++) rows[i][l]-=a*rows[k][l];
                }
            }
            for (int i=0;i<3;i++) for (int j=0;j<4;j++) m[i][j]=rows[j][4+i];
        }
        return true;
    }
};

static cttr::display::Budget budget;
struct Track {unsigned index; float x,y,ratio;};
// Scenery needs one camera transform, without a Track per vertex per replay.
static unsigned sceneryCount=0;
static std::vector<Track> paths;
static cttr::Pose firstPose;
static bool unlocked=false;
static bool thirds=false;
static int syncRate() {
    return g_gs_device->GetVSyncMode()==GSVSyncMode::FIFO ? cttr::display::refreshHz : 0;
}

static void configure() {
    if(!g_windowed || !cttr::render::pipeline.options.enabled) return;
    const bool sync=cttr::display::vsync.load();
    const bool uncap=enabled() && cttr::display::uncapped.load();
    static int config=-1;
    const int next=int(sync)+2*int(uncap);
    if(config==next) return;
    config=next;
    const auto mode=sync?GSVSyncMode::FIFO:GSVSyncMode::Disabled;
    if(g_gs_device->GetVSyncMode()!=mode) GSSetVSyncMode(mode,false);
    if (g_gs_device)
        std::fprintf(stderr,"[surface] %dx%d\n",g_gs_device->GetWindowWidth(),g_gs_device->GetWindowHeight());
    unlocked=uncap;
    cadence={};
    thirds=false;
    paths.clear();
    sceneryCount=0;
    budget.reset();
    std::fprintf(stderr,"[display] vsync=%d fifo=%d uncapped=%d refresh=%d Hz\n",int(sync),
                 int(g_gs_device->GetVSyncMode()==GSVSyncMode::FIFO),int(uncap),cttr::display::refreshHz);
}
static void blendPose(Frame& sample,const cttr::Pose& next,float t) {
    auto& m=sample.pose;
    const auto& p=firstPose;
    m=next;
    if (!p.fx || !m.fx) return;
    m.interpolateActors(p,t);
    m.eye=p.eye*(1-t)+m.eye*t;
    m.forward=(p.forward*(1-t)+m.forward*t).unit();
    m.right=(p.up*(1-t)+m.up*t).cross(m.forward).unit();
    m.up=m.forward.cross(m.right);
    m.fx=p.fx*(1-t)+m.fx*t;
    m.fy=p.fy*(1-t)+m.fy*t;
}

// Evaluate the same shared vertex paths at an arbitrary point between the
// two simulation snapshots. Preserve perspective, STQ, fog and ADC flags.
static bool sampleVertex(Frame& sample,const Vertex& b,float ax,float ay,float r,float t,bool volume=false) {
    const float prior=(1-t)*r, denom=t+prior;
    const float x=(b.x*t+ax*prior)/denom,y=(b.y*t+ay*prior)/denom;
    const float screenY=y+(sample.pose.centerY()+.5f);
    if (std::abs(x)>=32767 || !(screenY>1.5f && screenY<65535.5f)) return false;
    const float q=b.q/denom;
    // Distant sky uses a different depth offset. Keep the original depth
    // residual and the GS 24-bit wrap instead of saturating near the lens.
    const float depth=float(b.z)+(q-b.q)*16008004.f;
    const unsigned z=unsigned(int(std::round(depth)))&0xffffff;
    Quad* p=sample.data.data()+b.offset;
    if (!volume) {
        float stq[]={b.u*q,b.v*q,q};
        std::memcpy(p,stq,sizeof(stq));
    }
    p[2].half[0]=(p[2].half[0]&0xffff0000ffff0000ull) |
        u64(x+32768.5f) | (u64(screenY)<<32);
    p[2].half[1]=(p[2].half[1]&~0xffffff0ull) | (u64(z)<<4);
    return true;
}
// Shadow volumes carry RGBA/XYZF2 pairs. Reconstruct reciprocal depth
// from the same projection as the receiver and preserve winding and ADC.
struct VolumePath { Vertex v; float x,y,r; };
static std::vector<VolumePath> volumes;
// Vehicle contact shadows follow the moving vehicle. Match whole winding
// packets to the same kart in the previous local view. Clipping can
// change their topology, in which case retain the native mask intact.
static void raceVolumes() {
    struct Mask { unsigned owner,start,count; bool taken=false; };
    auto decode=[](const Frame& f,unsigned at) {
        const auto& pos=f.data[at+2];
        Vertex b{};
        b.offset=at;
        b.x=float(pos.half[0]&65535)-32768.f;
        b.y=float((pos.half[0]>>32)&65535)-f.pose.centerY();
        b.z=(pos.half[1]>>4)&0xffffff;
        b.q=(b.z+7992.f)/16008004.f;
        return b;
    };
    auto visit=[&](const Frame& f,auto emit) {
        for(const auto& c:f.commands) {
            if(!c.local || !cttr::world::volumePacket(f,c)) continue;
            const auto v=decode(f,c.start);
            if(v.q>.5f || v.q<.02f) continue;
            const auto point=f.pose.position(v.x,v.y,v.q);
            unsigned owner=0;
            float best=36;
            for(unsigned k=0;k<f.pose.count;k++) {
                const auto& a=f.pose.actors[k];
                const auto d=point-a.center;
                if(a.kart && d.dot(d)<best) { best=d.dot(d); owner=a.id; }
            }
            if(owner) emit(Mask{owner,c.start,c.count});
        }
    };
    static std::vector<Mask> old;
    old.clear();
    visit(previous,[](Mask m){old.push_back(m);});
    visit(current,[&](Mask m) {
        for(auto& a:old) {
            if(a.taken || a.owner!=m.owner || a.count!=m.count) continue;
            const auto mark=volumes.size();
            for(unsigned j=0;j+1<m.count;j+=2) {
                const auto u=decode(previous,a.start+j),v=decode(current,m.start+j);
                const float r=v.q/u.q;
                if(!(r>.85f && r<1.18f && std::abs(u.x-v.x)<480 && std::abs(u.y-v.y)<360) ||
                   previous.data[a.start+j+1].half[0]!=current.data[m.start+j+1].half[0] ||
                   ((previous.data[a.start+j+2].half[1]^current.data[m.start+j+2].half[1])&(1ull<<47))) break;
                volumes.push_back({v,u.x,u.y,r});
            }
            if(volumes.size()-mark==m.count/2) { a.taken=true; return; }
            volumes.resize(mark);
        }
    });
}
static void captureVolumes(const Camera& camera,const Frame& source=current) {
    for (auto c:source.commands) {
        if (!c.local || c.path!=1 || c.count<7) continue;
        auto packet=source.data.data()+c.start;
        const unsigned n=packet->half[0]&32767;
        if ((packet->half[0]>>60)!=2 || (packet->half[1]&255)!=0x41 ||
            n%3 || c.count!=1+2*n) continue;
        const auto start=volumes.size();
        for(unsigned j=0;j<n;++j) {
            const auto& color=packet[1+2*j];
            const unsigned v=color.half[0]&255;
            if ((v!=8 && v!=255) || ((color.half[0]>>32)&255)!=v ||
                (color.half[1]&0xff000000ffull)!=v) break;
            const auto& pos=packet[2+2*j];
            Vertex b{};
            b.offset=c.start+2*j; // XYZF2 is at offset + 2
            b.x=float(pos.half[0]&65535)-32768.f;
            b.y=float((pos.half[0]>>32)&65535)-source.pose.centerY();
            b.z=(pos.half[1]>>4)&0xffffff;
            b.q=(b.z+7992.f)/16008004.f;
            float x,y,r;
            camera.project(b,x,y,r);
            if(!(r>.55f && r<1.6f)) break;
            volumes.push_back({b,x,y,r});
        }
        // Never transform just part of a winding mask.
        if (volumes.size()!=start+n) volumes.resize(start);
    }
}
static void shadeVolumes(Frame& sample,float t,const Frame& source) {
    for(const auto& p:volumes)
        if (!sampleVertex(sample,p.v,p.x,p.y,p.r,t,true))
            sample.data[p.v.offset+2]=source.data[p.v.offset+2];
}

// Camera projection moves geometry. Environment UVs and vertex lighting
// also move on the kart, independently of its projected outline. Match
// complete strips by topology and nearby screen/depth anchors. Never mix
// screen pixels or interpolate flags, alpha tests, texture IDs or draw state.
struct MaterialSample {
    unsigned index;
    float du,dv;
    unsigned rgb,endRgb;
};
static std::vector<MaterialSample> materials;
struct StripSource { int index=-1; bool cameraRelative=false; };
static std::vector<StripSource> stripSource;
template<class F>
static void visitStrips(const std::vector<Vertex>& vertices,unsigned begin,unsigned end,float minQ,F fn) {
    for(unsigned i=begin;i<end;) {
        const auto& v=vertices[i];
        unsigned n=v.slot>>16;
        if ((v.slot&65535) || n<3 || i+n>end ||
            vertices[i+n-1].offset!=v.offset+3*(n-1)) {++i;continue;}
        if(v.q>minQ && v.q<1.f) fn(i,n);
        i+=n;
    }
}
// The gunner can swing the barrel and muzzle outside the chassis bounds.
// These packets enter the scenery list. Recover their own paths only if
// every texture coordinate and strip restart matches the preceding view.
static void movingAttachments(unsigned oldEnd,unsigned newEnd,float t) {
    static cttr::render::StripIndex nearby;
    nearby.clear();
    visitStrips(before,0,oldEnd,.04f,[](unsigned i,unsigned n){
        if (before[i].kart!=Vertex::road) nearby.add(i,n,before[i].x,before[i].y);
    });
    visitStrips(after,0,newEnd,.04f,[&](unsigned i,unsigned n){
        if (after[i].kart==Vertex::road) return;
        const int match=nearby.match(before,after,i,n);
        if(match<0) return;
        for(unsigned k=0;k<n;++k) {
            const auto& a=before[match+k];
            const auto& b=after[i+k];
            if(std::abs(a.u-b.u)>.002f || std::abs(a.v-b.v)>.002f ||
               std::abs(a.x-b.x)>540 || std::abs(a.y-b.y)>320 ||
               std::abs(a.q/b.q-1)>.09f ||
               ((previous.data[a.offset+2].half[1]^current.data[b.offset+2].half[1])&(1ull<<47))) return;
        }
        for(unsigned k=0;k<n;++k) {
            const auto& a=before[match+k];
            const auto& b=after[i+k];
            if(unlocked) paths.push_back({i+k,a.x,a.y,b.q/a.q});
            sampleVertex(middle,b,a.x,a.y,b.q/a.q,t);
        }
    });
}
static void captureMaterials(const std::vector<int>& owners,unsigned oldBegin,unsigned newBegin) {
    stripSource.resize(after.size());
    std::fill(stripSource.begin()+newBegin,stripSource.end(),StripSource{});
    materials.clear();
    static cttr::render::StripIndex sources;
    sources.clear();
    visitStrips(before,oldBegin,unsigned(before.size()),.045f,[](unsigned i,unsigned n){
        sources.add(i,n,before[i].x,before[i].y);
    });
    visitStrips(after,newBegin,unsigned(after.size()),.045f,[&](unsigned i,unsigned n) {
        const int match=sources.match(before,after,i,n);
        if(match<0) return;
        // A gunner can pivot independently of the chassis. Muzzle
        // flashes change the lighting on a whole strip, not its motion.
        // Keep verified geometric correspondences even when the colour
        // or alpha transition below cannot be interpolated.
        if (current.pose.race && after[i].kart && n>=6) {
            bool same=true;
            for(unsigned k=0;k<n;++k) {
                const auto& a=before[match+k];
                const auto& b=after[i+k];
                if(std::abs(a.u-b.u)>.01f || std::abs(a.v-b.v)>.01f ||
                   std::abs(a.x-b.x)>450 || std::abs(a.y-b.y)>320 ||
                   std::abs(a.q/b.q-1)>.05f ||
                   ((previous.data[a.offset+2].half[1]^current.data[b.offset+2].half[1])&(1ull<<47))) {
                    same=false; break;
                }
            }
            if(same) for(unsigned k=0;k<n;++k) {
                auto& source=stripSource[owners[i+k]];
                if(!source.cameraRelative) source={match+int(k),true};
            }
        }
        const size_t mark=materials.size();
        for(unsigned k=0;k<n;++k) {
            const auto& a=before[match+k];
            const auto& b=after[i+k];
            const Quad* pa=previous.data.data()+a.offset;
            const Quad* pb=current.data.data()+b.offset;
            float du=a.u-b.u,dv=a.v-b.v;
            if (std::abs(du)>.12f || std::abs(dv)>.12f ||
                std::abs(a.x-b.x)+std::abs(a.y-b.y)>620 ||
                std::abs(a.q/b.q-1)>.09f ||
                ((pa[2].half[1]^pb[2].half[1])&(1ull<<47)) ||
                ((pa[1].half[1]^pb[1].half[1])&0xff00000000ull)) {
                materials.resize(mark);
                return;
            }
            unsigned rgb=0,endRgb=0;
            bool changed=false;
            for(unsigned lane=0;lane<3;++lane) {
                unsigned shift=32*(lane&1);
                unsigned start=(pa[1].half[lane/2]>>shift)&255;
                unsigned end=(pb[1].half[lane/2]>>shift)&255;
                if(std::abs(int(start)-int(end))>64) {materials.resize(mark);return;}
                rgb|=start<<(lane*8);
                endRgb|=end<<(lane*8);
                changed|=start!=end;
            }
            if(changed || std::abs(du)+std::abs(dv)>.00001f)
                materials.push_back({i+k,du,dv,rgb,endRgb});
        }
        // Keep a single source position for all material passes at a
        // vertex. Reflective paint may not have a single unchanged UV.
        if (n<6) return;
        const bool fixed=current.pose.race && !current.pose.merging &&
            cttr::render::cameraRelativeStrip(&before[match],&after[i],n);
        for(unsigned k=0;k<n;++k) {
            auto& source=stripSource[owners[i+k]];
            if(source.index<0 || (fixed && !source.cameraRelative)) source={match+int(k),fixed};
        }
    });
}
static void shadeMaterials(Frame& frame,float t) {
    for(const auto& item:materials) {
        const auto& v=after[item.index];
        Quad* p=frame.data.data()+v.offset;
        float q=std::bit_cast<float>(unsigned(p[0].half[1]));
        float uv[]={(v.u+item.du*(1-t))*q,(v.v+item.dv*(1-t))*q};
        std::memcpy(p,uv,sizeof(uv));
        for(unsigned lane=0;lane<3;++lane) {
            unsigned shift=32*(lane&1);
            auto& word=p[1].half[lane/2];
            float start=float((item.rgb>>(8*lane))&255),end=float((item.endRgb>>(8*lane))&255);
            word=(word&~(255ull<<shift)) | (u64(start+(end-start)*t+.5f)<<shift);
        }
    }
}

// Reproject the nearer endpoint for a large orbit. This keeps the original
// visibility list close to the sampled view, especially at screen edges.
// The old packet is needed only in the first half, before the frame swap.
static void sampleOrbit(Frame& sample,const Frame& next,float t) {
    const bool early=useEarlier && t<.5f;
    const auto& source=early ? previous : next;
    const auto& vertices=early ? before : after;
    sample=source;
    sample.earlier=early;
    sample.pose=next.pose;
    sample.pose.interpolateActors(firstPose,t);
    orbitArc.sample(sample.pose,firstPose,next.pose,t);
    Camera camera;
    camera.fromPoses(source.pose,sample.pose);
    for (const auto& v:vertices) {
        float x,y,r;
        camera.project(v,x,y,r);
        if (r>.4f && r<2.f) sampleVertex(sample,v,x,y,r,0.f);
    }
    volumes.clear();
    captureVolumes(camera,source);
    shadeVolumes(sample,0.f,source);
}
// Both scratch buffers contain this packet after two samples. Recompute
// each pose from the original endpoints. Restore rejected vertices so
// clipped geometry never retains coordinates from the last sample.
static void makeSample(Frame& sample,const Frame& next,float t,bool reuse=false) {
    if (orbitArc.radius) {
        sampleOrbit(sample,next,t);
        return;
    }
    if (!reuse) sample=next;
    auto restore=[&](const Vertex& v) {
        sample.data[v.offset]=next.data[v.offset];
        sample.data[v.offset+2]=next.data[v.offset+2];
    };
    blendPose(sample,next.pose,t);
    Camera transform;
    if (sample.pose.fx) transform.fromPoses(next.pose,sample.pose);
    for(unsigned j=0;j<sceneryCount;++j) {
        const auto& v=after[j];
        float x,y,r;
        transform.project(v,x,y,r);
        if (!(r>.4f && r<(next.pose.race?4.f:2.f) && sampleVertex(sample,v,x,y,r,0.f))) restore(v);
    }
    for(auto path:paths) {
        const auto& v=after[path.index];
        if (!sampleVertex(sample,v,path.x,path.y,path.ratio,t)) restore(v);
    }
    shadeVolumes(sample,t,next);
    shadeMaterials(sample,t);
}
// One simulation step spans two fields. Alternate scratch frames
// so the next pose can be calculated while the GS submits the current one.
static void drawSeries(const Frame& next,bool second,u32 field) {
    static Frame other;
    using namespace cttr::display;
    using Ms=Budget::Duration;
    const int series=cadence.count;
    const int split=series/2;
    const int last=second ? series : split;
    for (int i=second?split+1:1;i<=last;++i) {
        const auto begin=Clock::now();
        auto& frame=(i&1)?middle:other;
        if (i<series && cadence.fraction(i+1)<1.f) {
            auto& out=(i&1)?other:middle;
            motion.start([&out,&next,t=cadence.fraction(i+1),reuse=i>1]{makeSample(out,next,t,reuse);});
        }
        due=cadence.target(i);
        (cadence.fraction(i)>=1.f ? next : frame).draw(true);
        if (i<last) {
            GSvsync(field,true);
            cttr::render::pipeline.finish();
            budget.observe(Ms(Clock::now()-begin-slept).count());
            ++budget.extra;
        }
        motion.wait();
    }
}
static void subframes(const Frame& next,float start,u32 field) {
    if(!unlocked || (!sceneryCount && paths.empty()) || cttr::display::interpolationLimit()!=cttr::display::Interpolation::full) return;
    using Clock=cttr::display::Budget::Clock;
    using Ms=cttr::display::Budget::Duration;
    // Subdivide both motion and wall time. Rendering the whole set in a
    // burst left the last pose on screen for most of the game tick.
    const auto first=Clock::now();
    const auto span=budget.deadline-budget.origin;
    cttr::display::due=budget.deadline;
    const double available=budget.remaining(first);
    int count=budget.subdivisions(available,start==0.f,syncRate());
    if (thirds) {
        if (start==0.f) {
            cttr::display::due=budget.third(false);
            return;
        }
        count=std::min(count,2);
    }
    if(cttr::view().trace) std::fprintf(stderr,"[sample] start=%.1f count=%d available=%.2f cost=%.2f\n",start,count,available,budget.cost);
    if(count<2) return;
    static Frame sample;
    for(int i=1;i<count;++i) {
        auto begin=Clock::now();
        if(budget.remaining(begin)<budget.cost*1.52) {
            budget.overrun=true;
            break;
        }
        cttr::display::due=thirds ? budget.third(true) : budget.origin+span*i/count;
        const float t=thirds ? 2.f/3 : start+.5f*float(i)/count;
        makeSample(sample,next,t);
        sample.draw(true);
        GSvsync(field,true);
        cttr::render::pipeline.finish();
        budget.observe(Ms(Clock::now()-begin-cttr::display::slept).count());
        ++budget.extra;
    }
    cttr::display::due=budget.deadline;
}

// Racing submits cars and track geometry in separate packets. A wheel
// can extend below the chassis and a gunner above it. Attach the entire
// packet to one car so a triangle never straddles two motion transforms.
static const cttr::Actor* packetKart(const cttr::Pose& pose,const std::vector<Vertex>& vertices,size_t first) {
    const auto& b=vertices[first];
    const unsigned n=b.slot>>16;
    if ((b.slot&65535) || n<3 || first+n>vertices.size() || b.q<.005f ||
        vertices[first+n-1].offset!=b.offset+3*(n-1)) return nullptr;
    auto pos=pose.position(b.x,b.y,b.q);
    const cttr::Actor* best=nullptr;
    float nearest=1e9f;
    for(unsigned k=0;k<pose.count;++k) {
        const auto& actor=pose.actors[k];
        if (!actor.kart) continue;
        auto d=pos-actor.center;
        if (d.dot(d)>49) continue;
        // Combined cars have a wider track and their hanging wheels
        // can extend below the solo car bound while airborne. During
        // assembly the physics wheel list can still be empty.
        const bool large=!actor.wheelCount || actor.wheelCount==cttr::Actor::maxWheels;
        float score=0;
        for(unsigned j=0;j<n;++j) {
            const auto& v=vertices[first+j];
            auto q=actor.relative(pose.position(v.x,v.y,v.q));
            if(std::abs(q.x)>(large?3.8f:2.6f) || std::abs(q.z)>(large?5.8f:5.f) ||
               q.y<(large?-4.4f:-1.65f) || q.y>4.4f) {score=1e10f;break;}
            score+=q.dot(q);
        }
        if(score<nearest){nearest=score;best=&actor;}
    }
    return best;
}
static bool interpolate() {
    const auto start=cttr::display::Clock::now();
    orbitArc={};
    useEarlier=false;
    const bool foot=current.pose.fx ? !std::strncmp(current.pose.level,"onfoot_",7)
                                    : cttr::input::current.load()==cttr::input::Mode::foot;
    const bool race=current.pose.race;
    const bool direct=(race || foot) && previous.pose.fx && current.pose.fx &&
                      !std::strcmp(previous.pose.level,current.pose.level);
    const bool aligned=foot && direct;
    const bool clash=direct && current.pose.merging;
    if (direct) {
        const auto travel=current.pose.eye-previous.pose.eye;
        if (travel.dot(travel)>64 || current.pose.forward.dot(previous.pose.forward)<.85f) {
            orbitArc=cttr::OrbitArc::fit(previous.pose,current.pose);
            if (!orbitArc.radius) return false;
        }
        if (std::abs(current.pose.fx/previous.pose.fx-1)>.15f) return false;
    }
    // The last interpolation already unpacked the previous packet.
    // Rebuild only after a gap, flush or change of cadence.
    static unsigned trackEnd=0;
    unsigned oldTrack=trackEnd;
    if (!verticesReady) oldTrack=collect(previous,before);
    else before.swap(after);
    const bool copyAhead=!orbitArc.radius && unlocked && direct;
    if (copyAhead) motion.start([]{middle=current;});
    trackEnd=collect(current,after);
    motion.wait();
    verticesReady=true;
    if (before.size()<100 || after.size()<100) return false;
    paths.clear();
    firstPose=previous.pose;
    const int hz=direct && unlocked ? syncRate() : 0;
    const int series=cadence.plan(hz,start,cttr::display::periodUs.load(std::memory_order_relaxed),
                                  cttr::display::parkSampleLimit());
    if (orbitArc.radius) {
        useEarlier=hasReplay && series>=3;
        thirds=false;
        sceneryCount=unsigned(after.size());
        sampleOrbit(middle,current,series ? cadence.fraction(1) : .5f);
        changed+=sceneryCount;
        ++orbitPairs;
        ++pairs;
        return true;
    }
    // Static packets already have an exact camera transform. Exclude
    // them from UV searches on both sides of the simulation update.
    auto boundary=[](const Frame& frame) {
        for(auto c:frame.commands)
            if(c.local && cttr::world::volumePacket(frame,c)) return c.start;
        return unsigned(frame.data.size());
    };
    const unsigned actorsBegin=foot || clash ? boundary(current) : 0;
    // On foot collect() preserves packet order. The mask is a separate
    // packet, so this cut cannot split a strip.
    auto firstActor=[](const auto& vertices,unsigned offset) {
        return unsigned(std::lower_bound(vertices.begin(),vertices.end(),offset,
            [](const Vertex& v,unsigned at){return v.offset<at;})-vertices.begin());
    };
    const unsigned oldBegin=aligned ? firstActor(before,boundary(previous)) : direct ? oldTrack : 0;
    const unsigned newBegin=aligned ? firstActor(after,actorsBegin) : direct ? trackEnd : 0;
    if (!clash) {
        std::fill_n(uvHeads,slots,-1);
        for (int i=int(oldBegin);i<int(before.size());i++) {
            auto& a=before[i];
            a.key=uvKey(a);
            int& bucket=uvHeads[a.key%slots];
            a.next=bucket;
            bucket=i;
        }
    }
    const bool kartTransforms=race && direct;
    static cttr::render::SharedMatches shared;
    auto findMatch=[](const Vertex& b) {
        int best=-1;
        float score=2500.f*2500.f;
        int limit=40;
        const unsigned key=uvKey(b);
        for (int i=uvHeads[key%slots]; i>=0 && limit--; i=before[i].next) {
            const auto& a=before[i];
            if (a.kart!=b.kart || a.key!=key || std::abs(a.u-b.u)>.001f || std::abs(a.v-b.v)>.001f) continue;
            float depth=(a.q-b.q)/b.q;
            if (std::abs(depth)>.25f) continue;
            const float dx=a.x-b.x,dy=a.y-b.y;
            float dist=dx*dx+dy*dy+depth*depth*64000000.f;
            if (dist<score) { score=dist; best=i; if(dist==0) break; }
        }
        return best;
    };
    static std::vector<int> matches;
    unsigned moved=0, matched=0;
    if (!kartTransforms && !aligned) {
        matches.clear();
        for (const auto& b:after) {
            // Strip restarts and material passes repeat exact vertices.
            if(!matches.empty()) {
                const auto& prev=after[matches.size()-1];
                if(b.x==prev.x && b.y==prev.y && b.q==prev.q && b.u==prev.u && b.v==prev.v) {
                    const int same=matches.back();
                    matches.push_back(same);
                    matched+=same>=0;
                    continue;
                }
            }
            const int best=findMatch(b);
            matches.push_back(best);
            if (best>=0) matched++;
        }
    }
    if (!direct && matched*2<after.size()) return false;
    Camera camera;
    if (direct) camera.fromPoses(current.pose,previous.pose);
    const bool rigid=direct || camera.fit(matches);
    if (!copyAhead) middle=current;
    sceneryCount=newBegin;
    const bool full=direct && unlocked && cttr::display::interpolationLimit()==cttr::display::Interpolation::full;
    thirds=!series && full && budget.useThirds(hz);
    const float t=series ? cadence.fraction(1) : thirds ? 1.f/3 : .5f;
    blendPose(middle,current.pose,t);
    if (foot && !rigid) return false;
    unsigned sceneryMoved=0;
    auto project=[&] {
        Camera intermediate;
        intermediate.fromPoses(current.pose,middle.pose);
        for (size_t i=0;i<newBegin;++i) {
            const Vertex& b=after[i];
            float x,y,r;
            intermediate.project(b,x,y,r);
            if (r>.4f && r<(race?4.f:2.f)) {
                if (std::abs(x-b.x)+std::abs(y-b.y)>.25f) ++sceneryMoved;
                sampleVertex(middle,b,x,y,r,0.f);
            }
        }
    };
    if (series && newBegin) motion.start(project);
    else if (newBegin) project();
    // Shared positions can have unrelated UVs at material boundaries.
    // Choose a single trajectory per geometric vertex, including across
    // clipped road strips and the kart's repeated material passes.
    static std::vector<int> owners;
    owners.resize(after.size());
    std::fill_n(heads,slots,-1);
    auto score=[](const Vertex& b,int j) {
        if (j<0) return 1e20f;
        const auto& a=before[j];
        float x=b.x-a.x,y=b.y-a.y,z=(b.q/a.q-1)*8192.f;
        return x*x+y*y+z*z;
    };
    for (int i=int(newBegin);i<int(after.size());++i) {
        auto& b=after[i];
        unsigned h=mix((unsigned(int(b.x))<<16)^unsigned(int(b.y))^(b.z>>5))%slots;
        int j=heads[h];
        while(j>=0 && (b.kart!=after[j].kart || b.x!=after[j].x || b.y!=after[j].y || (b.z>>5)!=(after[j].z>>5))) j=after[j].next;
        if (j<0) { b.next=heads[h]; heads[h]=i; j=i; }
        else if (!kartTransforms && !aligned && score(b,matches[i])<score(b,matches[j])) matches[j]=matches[i];
        owners[i]=j;
    }
    captureMaterials(owners,oldBegin,newBegin);
    if (aligned || (kartTransforms && !clash)) shared.reset(owners,int(newBegin));
    if (foot && !aligned) {
        // Static wall and terrain strips can have identical layouts and UVs.
        // Never blend their materials or positions with another strip.
        std::erase_if(materials,[&](auto& m){return after[m.index].offset<actorsBegin;});
    }
    const cttr::Actor *actor=nullptr,*prior=nullptr;
    int wheel=-1;
    size_t packetEnd=0;
    for (size_t i=newBegin;i<after.size();i++) {
        const Vertex& b=after[i];
        float ax=0,ay=0,r=0;
        if (rigid && (!kartTransforms || clash)) camera.project(b,ax,ay,r);
        bool world=rigid && r>.55f && r<1.6f;
        // A body panel can have many identical UVs. Reproject the whole
        // rigid kart through its previous simulation transform, including
        // unmatched vertices. Keep ground geometry on the camera solution.
        bool body=false;
        if (kartTransforms && current.pose.count) {
            const auto& now=current.pose;
            const auto& old=previous.pose;
            if (i>=packetEnd) {
                actor=clash ? packetKart(now,after,i) : now.find(b.kart);
                wheel=-1;
                packetEnd=i+(actor ? b.slot>>16 : 1);
                prior=actor ? old.find(actor->id) : nullptr;
                if (prior) {
                    auto travel=actor->center-prior->center;
                    if (!prior->kart || travel.dot(travel)>64 || actor->forward.dot(prior->forward)<.5f)
                        prior=nullptr;
                }
                if (prior && !clash && actor->wheelCount==prior->wheelCount) {
                    wheel=actor->wheelAt(actor->relative(now.position(b.x,b.y,b.q)));
                    for(size_t j=i+1;wheel>=0 && j<packetEnd;++j) {
                        const auto& p=after[j];
                        if(actor->wheelAt(actor->relative(now.position(p.x,p.y,p.q)))!=wheel) wheel=-1;
                    }
                    if(wheel>=0) {
                        const auto shift=prior->wheel[wheel]-actor->wheel[wheel];
                        if(shift.dot(shift)>.25f) wheel=-1;
                    }
                }
            }
            if (actor && !prior) continue;
            if (actor) {
                auto v=actor->relative(now.position(b.x,b.y,b.q));
                if(wheel>=0) v=v+(prior->wheel[wheel]-actor->wheel[wheel]);
                auto d=prior->point(v)-old.eye;
                float z=d.dot(old.forward);
                if(!(z*b.q>.4f && z*b.q<2.f)) continue;
                ax=d.dot(old.right)*5120*old.fx/z;
                ay=-d.dot(old.up)*3584*old.fy/z;
                r=z*b.q;
                body=world=true;
            }
        }
        const auto [strip,cameraRelative]=stripSource[owners[i]];
        int match=-1;
        if (aligned) {
            // A valid distant reprojection always wins below. Only search
            // when a match can change the result, including every UV seam
            // of the same position in the original submission order.
            if (strip<0 && (!world || b.q>.085f))
                match=shared.resolve(owners[i],after,findMatch,score);
        } else if (!kartTransforms) match=matches[owners[i]];
        else if (body && !clash && wheel<0) match=strip>=0 ? strip : shared.resolve(owners[i],after,findMatch,score);
        if (foot && b.offset<actorsBegin) match=-1;
        // A detached panel can move farther than a wheel or driver. Share
        // one verified strip across its seams, avoiding UV matches to the
        // other car. Unmatched pieces keep the rigid motion.
        if (strip>=0 && ((foot && b.offset>actorsBegin) || (clash && (body || b.offset>actorsBegin)))) {
            const auto& a=before[strip];
            ax=a.x; ay=a.y; r=b.q/a.q;
            world=true;
            match=-1;
        }
        if (body && match>=0) {
            // Camera-relative strips (e.g. the gunner's turret) can move
            // well outside the chassis prediction. Keep the tighter check
            // for wheels, suspension and other independently moving parts.
            const auto& a=before[match];
            const float dx=ax-a.x,dy=ay-a.y,dz=(r-b.q/a.q)*8192.f;
            if (cameraRelative || ((strip>=0 || a.slot==after[owners[i]].slot) && dx*dx+dy*dy+dz*dz<128.f*128.f)) {
                ax=a.x; ay=a.y; r=b.q/a.q;
            }
            match=-1;
        }
        if (match>=0) {
            const Vertex& a=before[match];
            // Prefer a rigid reprojection for static surfaces even at close
            // range. Reject distant UV aliases on animated bodywork.
            float ex=ax-a.x,ey=ay-a.y,ez=(r-b.q/a.q)*8192;
            float err=ex*ex+ey*ey+ez*ez;
            float motion=score(b,match);
            if ((!world && motion<500.f*500.f) ||
                (world && (!foot || a.slot==b.slot) && b.q>.085f && err>16.f*16.f && motion<320.f*320.f)) {
                ax=a.x; ay=a.y; r=b.q/a.q;
            } else if (!world) continue;
        } else if (!world) continue;
        if (!(std::abs(ax-b.x)<6000 && std::abs(ay-b.y)<6000)) continue;
        const float x=(b.x+ax*r)/(1+r), y=(b.y+ay*r)/(1+r);
        if (std::abs(x)>=32767 || std::abs(y)>=32767) continue;
        if (std::abs(x-b.x)+std::abs(y-b.y)>.5f) moved++;
        if (unlocked) paths.push_back({unsigned(i),ax,ay,r});
        sampleVertex(middle,b,ax,ay,r,t);
    }
    motion.wait();
    if(kartTransforms && !clash) movingAttachments(oldBegin,newBegin,t);
    moved+=sceneryMoved;
    if (moved<10) return false;
    volumes.clear();
    // Race masks travel with the cars. The scenery transform makes
    // their shadows jump away from the wheels on alternate pictures.
    if (rigid && !race) captureVolumes(camera);
    if (kartTransforms && !clash) raceVolumes();
    shadeVolumes(middle,t,current);
    shadeMaterials(middle,t);
    changed+=moved;
    pairs++;
    return true;
}
static void present(u32 field) {
    if (unlocked) budget.begin(cttr::display::Budget::Clock::now(),cadence.count || (pending && thirds));
    if (!bufferFrames()) return;
    if (bypass) { bypass=false; return; }
    if (pending) {
        if (cadence.count && cttr::display::parkSampleLimit()>=3)
            drawSeries(previous,true,field);
        else {
            if (!cadence.count) subframes(previous,.5f,field);
            previous.draw(true);
        }
        pending=false;
    }
    if (current.commands.empty()) {
        if (gap) {cadence={};verticesReady=false;hasReplay=false;previous.clear();queuedPose={};}
        gap=true;
        return;
    }
    const auto& live=cttr::drawingPose;
    const bool delayed=live.fx && (live.race || !std::strncmp(live.level,"onfoot_",7)) &&
        queuedPose.fx && !std::strcmp(live.level,queuedPose.level);
    current.pose=delayed ? queuedPose : live;
    queuedPose=live;
    current.selectPanel();
    originals++;
    // Phase 3 includes a few ordinary racing frames at either end.
    // Only switch packet layouts once the close-up is in this list.
    if (current.pose.merging)
        current.pose.merging=std::any_of(current.data.rbegin(),current.data.rend(),cttr::clashScissor<Quad>);
    // Never match a rear-view packet to a newly assembled vehicle.
    const bool transition=current.pose.merging!=previous.pose.merging ||
                          current.pose.panel!=previous.pose.panel ||
                          current.pose.race!=previous.pose.race;
    // Finish any pending original above. A low audio reserve means the
    // producer needs this refresh more than an optional replay does.
    const bool noCamera=cttr::online::game && cttr::input::current.load()==cttr::input::Mode::splitRace &&
                        !current.pose.panel;
    if (enabled() && gap && !transition && !noCamera && !previous.data.empty() &&
        cttr::display::interpolationLimit()!=cttr::display::Interpolation::original && interpolate()) {
        // The two endpoint packets can reference different resident textures.
        // Restore the corresponding set of pages before replaying either.
        if (useEarlier) std::swap(earlierReplay,replay);
        replay.begin();
        replay.first=!useEarlier;
        hasReplay=true;
        if (cadence.count) drawSeries(current,false,field);
        else {
            subframes(current,0.f,field);
            middle.draw(true);
        }
        pending=true;
    } else {cadence={};verticesReady=false;hasReplay=false;current.draw();}
    std::swap(previous,current);
    current.clear();
    gap=false;
}
static void report() {
    if(orbitPairs) std::fprintf(stderr,"[orbit] interpolated %u fast mouse turns\n",orbitPairs);
    if(budget.extra) std::fprintf(stderr,"[display] additional frames=%u\n",budget.extra);
    if (enabled())
        std::fprintf(stderr,"[geometry] %u game frames, %u midpoints, %u moved vertices\n",originals,pairs,changed);
}
} // namespace geometry

void transfer(int path, const std::uint8_t* data, std::uint32_t count) {
    if (!count) return;
    using namespace geometry;
    if (bufferFrames() && !bypass) {
        const unsigned start=unsigned(current.data.size());
        if (count<=Frame::maxQuads-start && current.commands.size()<Frame::maxCommands) {
            current.commands.push_back({path,start,count});
            current.data.resize(start+count);
            std::memcpy(current.data.data()+start,data,size_t(count)*16);
            return;
        }
        flush();
    }
    original_transfer(path,data,count);
}
void end_packet(int path) {
    if (geometry::bufferFrames() && !geometry::bypass) {
        if (geometry::current.commands.size()<geometry::Frame::maxCommands) {
            geometry::current.commands.push_back({path,0,0});
            return;
        }
        geometry::flush();
    }
    original_end(path);
}
