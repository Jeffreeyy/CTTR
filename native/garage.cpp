// US front-end Pure3D previews. Read only the requested, bounded records
// from the player's disc. No game data is written to the installation.
#include "garage.hpp"
#include "iso.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <cstdio>
#include <stdexcept>
#include <string_view>

namespace cttr::garage {
namespace {
using Bytes=std::string_view;
void check(bool good) {
    if (!good) throw std::runtime_error("invalid front-end model");
}
template<class T=unsigned> T get(Bytes b,size_t at) {
    check(at<=b.size() && sizeof(T)<=b.size()-at);
    T v;
    std::memcpy(&v,b.data()+at,sizeof v);
    return v;
}
Bytes name(Bytes b,unsigned at=0) {
    unsigned len=get<unsigned char>(b,at);
    check(at+1+len<=b.size());
    auto text=b.substr(at+1,len);
    return text.substr(0,text.find('\0'));
}
template<class F> void chunks(Bytes b,F visit) {
    while (!b.empty()) {
        auto tag=get(b,0),inner=get(b,4),total=get(b,8);
        check(inner>=12 && inner<=total && total<=b.size());
        visit(tag,b.substr(12,inner-12),b.substr(inner,total-inner));
        b.remove_prefix(total);
    }
}
Bytes child(Bytes b,unsigned tag) {
    Bytes value;
    chunks(b,[&](unsigned t,Bytes h,Bytes k){if (t==tag && value.empty()) value=k.empty()?h:k;});
    return value;
}

struct Disc {
    std::ifstream file;
    std::uint64_t base;
    std::array<std::pair<unsigned,unsigned>,77> entries;
    explicit Disc(const std::filesystem::path& iso):file(iso,std::ios::binary) {
        auto archive=machine::disc::image.find("COMMON/FRONTEND.RCF");
        check(archive && archive->size<=32000000);
        base=std::uint64_t(archive->sector)*2048;
        char header[1024];
        check(bool(file.seekg(base).read(header,sizeof header)));
        Bytes index(header,sizeof header);
        check(index.starts_with("ATG CORE CEMENT LIBRARY") && get(index,56)==entries.size());
        unsigned p=60;
        for (auto& [offset,size]:entries) {
            offset=get(index,p+4);
            size=get(index,p+8);
            check(offset<=archive->size && size<=archive->size-offset);
            p+=12;
        }
        // Directory records are hash-sorted. Physical order follows the
        // fixed SLUS-21191 front-end load list, including unused vehicles.
        std::sort(entries.begin(),entries.end());
    }
    std::string read(unsigned index) {
        auto [p,size]=entries.at(index);
        check(size>=12 && size<=256*1024);
        std::string data(size,0);
        check(bool(file.seekg(base+p).read(data.data(),size)));
        check(data.starts_with("P3D\xff") && get(data,4)==12 && get(data,8)==size);
        return data;
    }
};

struct Vec {
    float x,y,z;
    Vec operator+(Vec v) const {return {x+v.x,y+v.y,z+v.z};}
    Vec operator-(Vec v) const {return {x-v.x,y-v.y,z-v.z};}
    Vec operator*(float k) const {return {x*k,y*k,z*k};}
    float dot(Vec v) const {return x*v.x+y*v.y+z*v.z;}
    Vec cross(Vec v) const {return {y*v.z-z*v.y,z*v.x-x*v.z,x*v.y-y*v.x};}
};
struct Frame {
    Vec x,y,z,p;
    Vec rotate(Vec v) const { return x*v.x+y*v.y+z*v.z; }
    Vec point(Vec v) const { return p+rotate(v); }
    Vec local(Vec v) const { v=v-p;return {x.dot(v),y.dot(v),z.dot(v)}; }
    Frame compose(Frame b) const { return {rotate(b.x),rotate(b.y),rotate(b.z),point(b.p)}; }
};
struct Bone { Frame bind,posed; };

// Pose the skin with a key from the character selector's select_loop clip.
// The packed ROT channel stores XYZ with non-negative quaternion W.
std::vector<Bone> skeleton(Bytes data,Bytes animation,unsigned frame) {
    std::map<Bytes,Bytes> channels;
    chunks(animation,[&](unsigned tag,Bytes h,Bytes k) {
        if (tag!=0x121000 || name(h,4)!="select_loop") return;
        chunks(child(k,0x121002),[&](unsigned type,Bytes header,Bytes group) {
            if (type==0x121001) channels[name(header,4)]=group;
        });
    });
    std::vector<Bone> bones;
    chunks(data,[&](unsigned tag,Bytes h,Bytes) {
        if (tag!=0x23001) return;
        const auto joint=name(h);
        const unsigned p=1+get<unsigned char>(h,0),parent=get(h,p);
        Frame bind{get<Vec>(h,p+4),get<Vec>(h,p+20),get<Vec>(h,p+36),get<Vec>(h,p+52)};
        auto pose=bind;
        chunks(channels[joint],[&](unsigned type,Bytes track,Bytes) {
            if (type!=0x121112 && type!=0x121104) return;
            const auto n=get(track,8);
            check(n && n<=1024);
            unsigned key=0;
            while (key+1<n && get<std::uint16_t>(track,14+2*key)<=frame) ++key;
            if (type==0x121112) {
                auto v=get<std::array<std::int16_t,3>>(track,12+2*n+6*key);
                Vec q{v[0]/32767.f,v[1]/32767.f,v[2]/32767.f};
                float w=std::sqrt(std::max(0.f,1.f-q.dot(q)));
                auto rotate=[&](Vec a){ return a+q.cross(q.cross(a)+a*w)*2; };
                pose={rotate({1,0,0}),rotate({0,1,0}),rotate({0,0,1}),pose.p};
            } else pose.p=get<Vec>(track,12+2*n+12*key);
        });
        if (!bones.empty()) {
            check(parent<bones.size());
            bind=bones[parent].bind.compose(bind);
            pose=bones[parent].posed.compose(pose);
        }
        bones.push_back({bind,pose});
    });
    return bones;
}

struct Texture {
    int w,h;
    std::vector<unsigned> pixels;
    explicit Texture(Bytes d) {
        check(d.substr(4,4)=="P3DI" && get(d,20)==8 && get(d,24)==1024);
        w=get(d,12);h=get(d,16);
        check(w>0 && w<=256 && h>0 && h<=256 && 1056+w*h==d.size());
        pixels.reserve(w*h);
        for (int y=0;y<h;y++) for (int x=0;x<w;x++) {
            // PS2 indexed textures use 16x16 blocks and swapped CLUT
            // banks 1 and 2. Narrow wheel maps are stored linearly.
            unsigned at=y*w+x;
            if (w>=64) {
                const int column=((y&~3)/2+(y&1))&7;
                const int swap=((y+2)&4);
                at=(y&~15)*w+(x&~15)*2+column*w*2+((x+swap)&7)*4+((y>>1)&1)+((x>>2)&2);
            }
            unsigned i=get<unsigned char>(d,1056+at);
            i=(i&~24u)|((i&8)<<1)|((i&16)>>1);
            pixels.push_back(get(d,32+4*i));
        }
    }
    unsigned sample(float u,float v) const {
        return pixels[(int(v*h+32*h)%h)*w+int(u*w+32*w)%w];
    }
};
struct Vertex { Vec p;float u,v;bool restart; };
struct Part {
    Texture texture;
    std::vector<Vertex> vertices;
    void decode(Bytes stream,Bytes palette,const std::vector<Bone>& bones) {
        // VIF UNPACK commands for one strip: UV, normals, positions and
        // (skinned meshes only) local bone indices and relative weights.
        size_t pos=12;
        while ((pos=stream.find(Bytes("\0\x80\x03\x6c",4),pos))!=Bytes::npos) {
            auto n=get(stream,pos+4);
            check(n>0 && n<=128);
            auto unpack=[&](unsigned cmd,size_t start) {
                for (auto at=start;at<=start+48;at+=4)
                    if (get(stream,at)==(cmd|(n<<16))) return at+4;
                throw std::runtime_error("unexpected vertex stream");
            };
            const size_t uv=unpack(0x74008003,pos+64);
            const size_t normal=uv+n*8+12;
            const auto stride=get<unsigned char>(stream,normal-1)==0x6f?2:bones.empty()?3:6;
            const size_t xyz=unpack(0x78008005,normal+((n*stride+3)&~3u));
            pos=xyz+n*12;
            size_t indices=0,weights=0;
            if (!bones.empty()) {
                indices=unpack(0x6e00c006,pos);
                weights=unpack(0x6d008007,indices+n*4);
                pos=weights+n*8;
            }
            for (unsigned i=0;i<n;++i) {
                Vec p=get<Vec>(stream,xyz+i*12);
                if (indices) {
                    const auto ids=get<std::array<unsigned char,4>>(stream,indices+4*i);
                    const auto w=get<std::array<std::uint16_t,4>>(stream,weights+8*i);
                    const float first=w[0]/4096.f,second=first*w[1]/4096.f;
                    auto skin=[&](unsigned k) {
                        auto& bone=bones.at(get(palette,4+ids[k]));
                        return bone.posed.point(bone.bind.local(p));
                    };
                    p=skin(0)*first+skin(1)*second+skin(2)*(1-first-second);
                }
                const float u=get<float>(stream,uv+i*8),v=get<float>(stream,uv+i*8+4);
                check(p.dot(p)<10000 && std::abs(u)<16 && std::abs(v)<16);
                vertices.push_back({p,u,v,i<2 || bool(get(stream,uv+i*8)&1)});
            }
        }
        check(!vertices.empty());
    }
};
}

struct Model {
    bool driver;
    std::vector<Part> parts;
    Model(Bytes mesh,Bytes animation,unsigned frame=0):driver(!animation.empty()) {
        mesh.remove_prefix(12);
        std::vector<Bone> bones;
        if (driver) {
            bones=skeleton(child(mesh,0x23000),animation.substr(12),frame);
            check(!bones.empty());
        }
        std::map<Bytes,Bytes> textures,shaders;
        chunks(mesh,[&](unsigned t,Bytes h,Bytes k) {
            if (t==0x19000) textures[name(h)]=child(child(k,0x19001),0x19002);
            if (t==0x11000) shaders[name(h)]=name(child(k,0x11002),4);
            if (t!=(driver?0x10001:0x10000)) return;
            chunks(k,[&](unsigned tag,Bytes header,Bytes group) {
                if (tag!=0x10020) return;
                const auto texture=shaders.at(name(header,4));
                if (texture.empty() || texture=="blackGlow.tga") return;
                check(parts.size()<16);
                auto& part=parts.emplace_back(Texture(textures.at(texture)));
                part.decode(child(group,0x10012),child(group,0x1000d),bones);
            });
        });
        check(!parts.empty());
    }
};

Selection load(const std::filesystem::path& iso,unsigned driver,unsigned car) {
    // Match the eight drivers and 27 + driver*3 + car catalog entries
    // consumed by grid_controls.inc. Indices refer to the US load list.
    constexpr unsigned drivers[]={21,23,24,25,26,27,28,29};
    constexpr unsigned clips[]={30,31,35,34,37,32,33,36};
    // Some selection loops start on the ground or mid-turn. Sample a
    // recognizable front-facing stance for the compact side-by-side view.
    constexpr unsigned stance[]={42,0,0,21,0,42,0,0};
    constexpr unsigned cars[][3]={{71,56,53},{60,74,65},{62,72,55},{51,63,75},
                                  {48,49,58},{73,46,57},{61,47,52},{59,54,64}};
    if (driver>=8 || car>=3) return {};
    try {
        Disc disc(iso);
        return {std::make_shared<Model>(disc.read(drivers[driver]),disc.read(clips[driver]),stance[driver]),
                std::make_shared<Model>(disc.read(cars[driver][car]),Bytes{})};
    } catch (const std::exception& e) {
        std::fprintf(stderr,"[garage] preview unavailable: %s\n",e.what());
        return {};
    }
}

// Orthographic turntable with a depth buffer, directional fill and a
// soft contact shadow. The menu applies the same transforms as its text.
std::vector<std::uint32_t> render(const Model& m,int size,float seconds) {
    const float yaw=m.driver?3.14f+.23f*std::sin(seconds*1.35f):-.79f+seconds*.48f;
    const float pitch=m.driver?.06f:.26f;
    const Vec right{std::cos(yaw),0,std::sin(yaw)};
    const Vec front{-right.z,0,right.x};
    const Vec up=Vec{0,std::cos(pitch),0}-front*std::sin(pitch);
    const Vec toward=right.cross(up);
    auto project=[&](Vec p){return Vec{right.dot(p),-up.dot(p),toward.dot(p)};};
    Vec lo{100,100,100},hi{-100,-100,-100};
    for (auto& part:m.parts) for (auto& v:part.vertices) {
        const auto p=project(v.p);
        lo.x=std::min(lo.x,p.x);lo.y=std::min(lo.y,p.y);
        hi.x=std::max(hi.x,p.x);hi.y=std::max(hi.y,p.y);
    }
    const float scale=size*.9f/std::max({.1f,hi.x-lo.x,hi.y-lo.y});
    const Vec offset=Vec{size*.5f,size*.48f,0}-(lo+hi)*(.5f*scale);
    std::vector<std::uint32_t> pixels(size*size);
    std::vector<float> depth(size*size,-1.e6f);
    const float floor=hi.y*scale+offset.y;
    for (int y=0;y<size;y++) for (int x=0;x<size;x++) {
        const float dx=(x-size*.5f)/(size*(m.driver?.32f:.46f)),dy=(y-floor+size*.025f)/(size*.08f);
        const float alpha=std::max(0.f,1-dx*dx-dy*dy);
        pixels[y*size+x]=unsigned(88*alpha*alpha)<<24;
    }
    for (auto& part:m.parts) {
        Vec a{},b{},c{};
        for (size_t t=0;t<part.vertices.size();t++) {
            const auto& v=part.vertices[t];
            a=b;b=c;c=project(v.p)*scale+offset;
            if (v.restart) continue;
            const Vec ab=b-a,ac=c-a,normal=ab.cross(ac);
            if (std::abs(normal.z)<.001f) continue;
            const float light=std::clamp(.88f+std::copysign(.32f,normal.z)*normal.dot({-.42f,-.74f,.52f})/
                                          std::sqrt(normal.dot(normal)),.62f,1.18f);
            const float inv=1/normal.z;
            const int endX=std::min(size-1,int(std::max({a.x,b.x,c.x})));
            const int endY=std::min(size-1,int(std::max({a.y,b.y,c.y})));
            for (int y=std::max(0,int(std::min({a.y,b.y,c.y})));y<=endY;++y)
            for (int x=std::max(0,int(std::min({a.x,b.x,c.x})));x<=endX;++x) {
                const float dx=x+.5f-a.x,dy=y+.5f-a.y;
                float j=(dx*ac.y-dy*ac.x)*inv,k=(dy*ab.x-dx*ab.y)*inv,i=1-j-k;
                if (std::min({i,j,k})<-.00001f) continue;
                float z=a.z*i+b.z*j+c.z*k;
                const int at=y*size+x;
                if (z<=depth[at]) continue;
                const auto& va=part.vertices[t-2];
                const auto& vb=part.vertices[t-1];
                unsigned p=part.texture.sample(i*va.u+j*vb.u+k*v.u,i*va.v+j*vb.v+k*v.v);
                if ((p>>24)<50) continue;
                auto channel=[&](int shift){return std::min(255u,unsigned(((p>>shift)&255)*light));};
                pixels[at]=0x80000000u|channel(0)|(channel(8)<<8)|(channel(16)<<16);
                depth[at]=z;
            }
        }
    }
    // Text sprites in this font use a bottom-up texture.
    for (int y=0;y<size/2;y++)
        std::swap_ranges(pixels.begin()+y*size,pixels.begin()+(y+1)*size,pixels.begin()+(size-1-y)*size);
    return pixels;
}
}
