// US front-end Pure3D previews. Read only the requested, bounded records
// from the player's disc. No game data is written to the installation.
#include "garage.hpp"
#include "grid.hpp"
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
        check(size>=12 && size<=(index==1?5*1024*1024:256*1024));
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
    Vec unit() const { return *this*(1/std::sqrt(dot(*this))); }
};
struct Frame {
    Vec x,y,z,p;
    Vec rotate(Vec v) const { return x*v.x+y*v.y+z*v.z; }
    Vec point(Vec v) const { return p+rotate(v); }
    Frame inverse() const {
        return {{x.x,y.x,z.x},{x.y,y.y,z.y},{x.z,y.z,z.z},{-x.dot(p),-y.dot(p),-z.dot(p)}};
    }
    Frame compose(Frame b) const { return {rotate(b.x),rotate(b.y),rotate(b.z),point(b.p)}; }
    Frame blend(Frame b,float t) const {
        const Vec right=(x*(1-t)+b.x*t).unit();
        const Vec forward=right.cross(y*(1-t)+b.y*t).unit();
        return {right,forward.cross(right),forward,p*(1-t)+b.p*t};
    }
};
using Pose=std::vector<Frame>;
constexpr unsigned transition=15;
float smooth(float t) { return t*t*(3-2*t); }
struct Motion {
    std::vector<Pose> intro,loop;
};

// Expand sparse Pure3D keys at the selector's native 30 Hz once, before
// publishing the model. The GS thread only applies the resulting matrices.
void channel(unsigned type,Bytes track,std::vector<Pose>& frames,unsigned joint) {
    if (type!=0x121112 && (type<0x121102 || type>0x121104)) return;
    const bool packed=type==0x121112,partial=type==0x121102 || type==0x121103;
    const unsigned start=partial?26:12,n=get(track,start-4);
    check(n && n<=frames.size());
    const unsigned values=start+2*n;
    auto time=[&](unsigned i){return get<std::uint16_t>(track,start+i*2);};
    auto translation=[&](unsigned key) {
        if (!partial) return get<Vec>(track,values+12*key);
        // 1D stores the changing axis. 2D stores the omitted axis.
        const unsigned axis=get<std::uint16_t>(track,8);
        check(axis<3);
        auto p=get<std::array<float,3>>(track,10);
        unsigned offset=values+4*key*(type-0x121101);
        for (unsigned i=0;i<3;i++) if ((axis==i)==(type==0x121102)) {
            p[i]=get<float>(track,offset);
            offset+=4;
        }
        return Vec{p[0],p[1],p[2]};
    };
    auto rotation=[&](unsigned key) {
        const auto v=get<std::array<std::int16_t,3>>(track,values+6*key);
        return Vec{v[0]/32767.f,v[1]/32767.f,v[2]/32767.f};
    };
    unsigned key=0;
    for (unsigned f=0;f<frames.size();f++) {
        while (key+1<n && time(key+1)<=f) ++key;
        const unsigned next=std::min(n-1,key+1);
        const float t=next==key || f<=time(key)?0.f:float(f-time(key))/(time(next)-time(key));
        auto& pose=frames[f][joint];
        if (!packed) {
            pose.p=translation(key)*(1-t)+translation(next)*t;
            continue;
        }
        // Packed XYZ implies non-negative W. Interpolate on the short
        // arc, including turns through 180 degrees where the sign flips.
        const Vec a=rotation(key),b=rotation(next);
        const float wa=std::sqrt(std::max(0.f,1-a.dot(a))),wb=std::sqrt(std::max(0.f,1-b.dot(b)));
        const float u=a.dot(b)+wa*wb<0?-t:t;
        Vec q=a*(1-t)+b*u;
        float w=wa*(1-t)+wb*u;
        const float inv=1/std::sqrt(q.dot(q)+w*w);
        q=q*inv;
        w*=inv;
        auto rotate=[&](Vec v){ return v+q.cross(q.cross(v)+v*w)*2; };
        pose={rotate({1,0,0}),rotate({0,1,0}),rotate({0,0,1}),pose.p};
    }
}

Motion skeleton(Bytes data,Bytes animation) {
    std::map<Bytes,unsigned> joints;
    std::vector<unsigned> parents;
    Pose local,bind;
    chunks(data,[&](unsigned tag,Bytes h,Bytes) {
        if (tag!=0x23001) return;
        const auto joint=name(h);
        const unsigned p=1+get<unsigned char>(h,0),parent=get(h,p);
        check(bind.size()<128 && (bind.empty() || parent<bind.size()));
        joints[joint]=unsigned(bind.size());
        parents.push_back(parent);
        local.push_back({get<Vec>(h,p+4),get<Vec>(h,p+20),get<Vec>(h,p+36),get<Vec>(h,p+52)});
        bind.push_back(bind.empty()?local.back():bind[parent].compose(local.back()));
    });
    check(!bind.empty());
    for (auto& frame:bind) frame=frame.inverse();
    Motion motion;
    chunks(animation,[&](unsigned tag,Bytes h,Bytes k) {
        if (tag!=0x121000) return;
        auto clip=name(h,4);
        if (clip!="select_start" && clip!="select_loop") return;
        auto& frames=clip=="select_start"?motion.intro:motion.loop;
        const auto count=get<float>(h,h.size()-12);
        check(count>=1 && count<=256 && get<float>(h,h.size()-8)==30 && frames.empty());
        frames.assign(unsigned(count),local);
        chunks(child(k,0x121002),[&](unsigned type,Bytes header,Bytes group) {
            if (type!=0x121001) return;
            const auto joint=joints.find(name(header,4));
            if (joint==joints.end()) return;
            chunks(group,[&](unsigned t,Bytes track,Bytes){channel(t,track,frames,joint->second);});
        });
    });
    check(!motion.loop.empty() && !motion.intro.empty());
    // The selection flourish can end in a very different pose. Ease
    // the local joints back into the idle clip before repeating it.
    const auto last=motion.loop.back();
    for (unsigned f=1;f<=transition;f++) {
        auto& next=motion.loop.emplace_back(last);
        const float t=smooth(float(f)/transition);
        for (size_t i=0;i<next.size();i++) next[i]=last[i].blend(motion.intro.front()[i],t);
    }
    for (auto* clip:{&motion.intro,&motion.loop}) for (auto& pose:*clip) {
        for (size_t i=1;i<pose.size();i++) pose[i]=pose[parents[i]].compose(pose[i]);
        for (size_t i=0;i<pose.size();i++) pose[i]=pose[i].compose(bind[i]);
    }
    return motion;
}

struct Texture {
    int w,h;
    std::vector<unsigned> pixels;
    explicit Texture(Bytes d,bool sprite=false) {
        check(d.substr(4,4)=="P3DI" && get(d,20)==8 && get(d,24)==1024);
        w=get(d,12);h=get(d,16);
        check(w>0 && w<=256 && h>0 && h<=256 && 1056+w*h==d.size());
        pixels.reserve(w*h);
        for (int y=0;y<h;y++) for (int x=0;x<w;x++) {
            // PS2 indexed textures use 16x16 blocks and swapped CLUT
            // banks 1 and 2. Tall UI tiles and narrow wheel maps
            // are stored linearly.
            unsigned at=y*w+x;
            if (sprite?w>=h:w>=64) {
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
struct Vertex {
    Vec p;
    float u,v;
    bool restart;
    std::array<unsigned char,3> joints{};
    float first=0,second=0;
    Vec position(const Pose& pose) const {
        if (pose.empty()) return p;
        return pose[joints[0]].point(p)*first+pose[joints[1]].point(p)*second+
               pose[joints[2]].point(p)*(1-first-second);
    }
};
struct Part {
    Texture texture;
    std::vector<Vertex> vertices;
    void decode(Bytes stream,Bytes palette,unsigned bones) {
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
            const auto stride=get<unsigned char>(stream,normal-1)==0x6f?2:bones?6:3;
            const size_t xyz=unpack(0x78008005,normal+((n*stride+3)&~3u));
            pos=xyz+n*12;
            size_t indices=0,weights=0;
            if (bones) {
                indices=unpack(0x6e00c006,pos);
                weights=unpack(0x6d008007,indices+n*4);
                pos=weights+n*8;
            }
            for (unsigned i=0;i<n;++i) {
                const Vec p=get<Vec>(stream,xyz+i*12);
                const float u=get<float>(stream,uv+i*8),v=get<float>(stream,uv+i*8+4);
                check(p.dot(p)<10000 && std::abs(u)<16 && std::abs(v)<16);
                auto& vertex=vertices.emplace_back(Vertex{p,u,v,i<2 || bool(get(stream,uv+i*8)&1)});
                if (indices) {
                    const auto ids=get<std::array<unsigned char,4>>(stream,indices+4*i);
                    const auto w=get<std::array<std::uint16_t,4>>(stream,weights+8*i);
                    vertex.first=w[0]/4096.f;
                    vertex.second=vertex.first*w[1]/4096.f;
                    for (int k=0;k<3;k++) {
                        const auto index=get(palette,4+ids[k]);
                        check(index<bones);
                        vertex.joints[k]=static_cast<unsigned char>(index);
                    }
                }
            }
        }
        check(!vertices.empty());
    }
};
}

struct Model {
    bool driver;
    std::vector<Part> parts;
    Motion motion;
    struct Bounds { Vec lo{100,100,100},hi{-100,-100,-100}; };
    Bounds idle,full;
    Model(Bytes mesh,Bytes animation):driver(!animation.empty()) {
        mesh.remove_prefix(12);
        if (driver) motion=skeleton(child(mesh,0x23000),animation.substr(12));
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
                part.decode(child(group,0x10012),child(group,0x1000d),driver?unsigned(motion.loop.front().size()):0);
            });
        });
        check(!parts.empty());
        // Keep the camera and ground plane steady through jumps and
        // spins. Measure both clips and the car's full turning circle.
        auto measure=[&](const Pose& pose,Bounds& bounds) {
            auto& [lo,hi]=bounds;
            for (const auto& part:parts) for (const auto& v:part.vertices) {
                Vec p=v.position(pose);
                check(p.dot(p)<10000);
                const float r=driver?0.f:std::sqrt(p.x*p.x+p.z*p.z);
                lo.x=std::min(lo.x,driver?-p.x:-r);
                hi.x=std::max(hi.x,driver?-p.x:r);
                lo.y=std::min(lo.y,-p.y);
                hi.y=std::max(hi.y,-p.y);
            }
        };
        if (!driver) measure({},idle);
        for (auto& pose:motion.intro) measure(pose,idle);
        full=idle;
        for (auto& pose:motion.loop) measure(pose,full);
    }
};

// The selector shares one front-end resource with other menus. Keep only
// its portraits, equipment, mode icons and controls. The turret images are tiled in
// three columns and three rows, each tile with a one-texel gutter.
struct Artwork {
    std::map<std::string,std::vector<Texture>> sprites;
    explicit Artwork(Bytes data) {
        chunks(data.substr(12),[&](unsigned tag,Bytes h,Bytes k) {
            if (tag!=0x19005) return;
            const auto id=name(h);
            if (!(id.starts_with("menu_character_") || id.starts_with("menu_wpn_") ||
                  id.starts_with("turret_") || id.starts_with("car_icon_") ||
                  id.starts_with("menu_player_") || id.starts_with("menu_arrow_") ||
                  id=="menu_icon_race.png" || id=="menu_icon_grandprix.png" ||
                  id=="menu_icon_battlearena.png" || id=="menu_icon_stunttrack.png")) return;
            auto& tiles=sprites[std::string(id)];
            chunks(k,[&](unsigned type,Bytes,Bytes image) {
                if (type!=0x19001) return;
                check(tiles.size()<9);
                tiles.emplace_back(child(image,0x19002),true);
            });
            check(tiles.size()==(id.starts_with("turret_")?9:1));
        });
    }

    Panel drawModes(unsigned selected) const {
        auto result=std::make_shared<std::vector<std::uint32_t>>(panelSize*panelSize);
        constexpr const char* names[]={"race","grandprix","battlearena","stunttrack"};
        for (unsigned i=0;i<4;i++) {
            const auto& icon=sprites.at(std::string("menu_icon_")+names[i]+".png").front();
            const int size=i==selected?80:68;
            const int width=i==1?size*3/2:size;
            const unsigned tint=i==selected?0x00ccff:0xaa70aa;
            for (int y=0;y<size;y++) for (int x=0;x<width;x++) {
                const auto p=icon.pixels[(icon.h-1-y*icon.h/size)*icon.w+
                    x*(i==1?icon.w*3/4:icon.w)/width];
                const int px=136+240*(i%2)+x-width/2, py=179+148*(i/2)+y-size/2;
                (*result)[(panelSize-1-py)*panelSize+px]=(p&0xff000000u)|(p&0xff?tint:0u);
            }
        }
        return result;
    }

    Panel draw(unsigned driver,unsigned car,bool choosingCar) const {
        auto result=std::make_shared<std::vector<std::uint32_t>>(panelSize*panelSize);
        auto put=[&](int x,int y,unsigned pixel) {
            if (unsigned(x)<panelSize && unsigned(y)<panelSize)
                (*result)[(panelSize-1-y)*panelSize+x]=pixel;
        };
        auto sprite=[&](const std::string& id,int cx,int cy,int side,unsigned tint=0xffffff,int alpha=128) {
            const auto& tiles=sprites.at(id+".png");
            const int size=tiles.size()==1?tiles[0].w:192;
            // Tile rows run down the image. Texels within each tile
            // run up, as in the other PS2 font sprites.
            auto tile=[](int v){return v<126?0:v<188?1:2;};
            constexpr int origin[]={0,126,188};
            for (int y=0;y<side;y++) for (int x=0;x<side;x++) {
                int u=(2*x+1)*size/(2*side),v=(2*y+1)*size/(2*side);
                int t=0;
                if (tiles.size()>1) {
                    t=tile(v)*3+tile(u);
                    u+=1-origin[tile(u)];
                    v+=1-origin[tile(v)];
                }
                const auto& image=tiles[t];
                check(u<image.w && v<image.h);
                const auto p=image.pixels[(image.h-1-v)*image.w+u];
                if (!(p>>24)) continue;
                auto channel=[&](int shift){return ((p>>shift)&255)*((tint>>shift)&255)/255;};
                put(cx-side/2+x,cy-side/2+y,(((p>>24)*alpha/128)<<24)|
                    channel(0)|(channel(8)<<8)|(channel(16)<<16));
            }
        };
        constexpr unsigned orange=0x0074f5;
        for (int y=93;y<422;y++) for (int x=254;x<259;x++) put(x,y,0x38200921);
        for (unsigned i=0;i<8;i++) {
            const int x=32+int(i)*64;
            if (i==driver) {
                if (choosingCar) sprite("menu_player_select",x,154,62,orange,77);
                sprite("menu_player_ring",x,154,62,orange);
            }
            sprite(std::string("menu_character_")+online::characters[i],x,154,50,0xffffff,i==driver?128:57);
            if (i==driver) sprite("menu_player_tab",x-18,136,26,orange);
        }
        const std::string who=online::characters[driver];
        if (choosingCar) {
            // One-based shield, speed and traction indices in the US car list.
            constexpr unsigned stats[][3]={{2,3,1},{3,2,1},{1,2,3},{3,1,2},
                                            {2,3,1},{2,3,1},{1,2,3},{3,2,1}};
            constexpr const char* badges[]={"car_icon_shield","car_icon_speed","car_icon_traction"};
            sprite("menu_character_"+who,30,215,44);
            sprite(badges[stats[driver][car]-1],226,215,44);
            sprite("menu_arrow_left",18,290,32,orange);
            sprite("menu_arrow_right",238,290,32,orange);
            sprite("menu_player_tab",128,374,34,orange);
        } else {
            sprite("menu_wpn_"+who,226,215,44);
            sprite("turret_"+who,181,310,134);
        }
        return result;
    }
};

Panel Catalog::modePanel(const std::filesystem::path& iso,unsigned selected) {
    if (selected>=modes.size()) return {};
    try {
        if (!art) art=std::make_shared<Artwork>(Disc(iso).read(1));
        if (!modes[selected]) modes[selected]=art->drawModes(selected);
        return modes[selected];
    } catch (const std::exception& e) {
        std::fprintf(stderr,"[garage] mode icons unavailable: %s\n",e.what());
        return {};
    }
}

Selection Catalog::load(const std::filesystem::path& iso,unsigned driver,unsigned car,bool choosingCar) {
    // Match the eight drivers and 27 + driver*3 + car catalog entries
    // consumed by grid_controls.inc. Indices refer to the US load list.
    constexpr unsigned meshes[]={21,23,24,25,26,27,28,29};
    constexpr unsigned clips[]={30,31,35,34,37,32,33,36};
    constexpr unsigned vehicles[][3]={{71,56,53},{60,74,65},{62,72,55},{51,63,75},
                                  {48,49,58},{73,46,57},{61,47,52},{59,54,64}};
    if (driver>=8 || car>=3) return {};
    const unsigned key=choosingCar?8+driver*3+car:driver;
    if (key==last) return current;
    last=key;
    try {
        auto& model=choosingCar?cars[driver*3+car]:drivers[driver];
        if (!model) {
            Disc disc(iso);
            if (!art) art=std::make_shared<Artwork>(disc.read(1));
            if (choosingCar) model=std::make_shared<Model>(disc.read(vehicles[driver][car]),Bytes{});
            else model=std::make_shared<Model>(disc.read(meshes[driver]),disc.read(clips[driver]));
        }
        current={model,art->draw(driver,car,choosingCar)};
    } catch (const std::exception& e) {
        std::fprintf(stderr,"[garage] preview unavailable: %s\n",e.what());
        current={};
    }
    return current;
}

// Orthographic turntable with a depth buffer, directional fill and a
// soft contact shadow. The menu applies the same transforms as its text.
std::vector<std::uint32_t> render(const Model& m,int size,float seconds) {
    const Pose rest;
    const Pose* pose=&rest;
    auto [lo,hi]=m.idle;
    if (m.driver) {
        const auto& [intro,loop]=m.motion;
        const auto period=intro.size()+loop.size();
        const auto f=unsigned(seconds*30)%period;
        pose=f<intro.size()?&intro[f]:&loop[f-intro.size()];
        // Ease out ahead of the flourish so seated characters still
        // fill their preview and high jumps stay inside the frame.
        const float t=smooth(std::min({1.f,float(period-f)/transition,
            std::max(0.f,1.f+(float(f)-float(intro.size()))/transition)}));
        lo=lo*(1-t)+m.full.lo*t;
        hi=hi*(1-t)+m.full.hi*t;
    }
    const float yaw=m.driver?3.14159265f:-.79f+seconds*.72f;
    const float pitch=m.driver?0.f:.26f;
    const Vec right{std::cos(yaw),0,std::sin(yaw)};
    const Vec front{-right.z,0,right.x};
    const Vec up=Vec{0,std::cos(pitch),0}-front*std::sin(pitch);
    const Vec toward=right.cross(up);
    auto project=[&](Vec p){return Vec{right.dot(p),-up.dot(p),toward.dot(p)};};
    const float scale=size*.95f/std::max({.1f,hi.x-lo.x,hi.y-lo.y});
    const Vec offset=Vec{size*.5f,size*.48f,0}-(lo+hi)*(.5f*scale);
    std::vector<std::uint32_t> pixels(size*size);
    std::vector<float> depth(size*size,-1.e6f);
    const float floor=(m.driver?std::min(.06f,hi.y):hi.y+hi.x*.15f)*scale+offset.y;
    const float shadowX=std::clamp(offset.x,size*.32f,size*.68f);
    for (int y=0;y<size;y++) for (int x=0;x<size;x++) {
        const float dx=(x-shadowX)/(size*(m.driver?.32f:.46f)),dy=(y-floor+size*.025f)/(size*.08f);
        const float alpha=std::max(0.f,1-dx*dx-dy*dy);
        pixels[y*size+x]=unsigned((m.driver?38:77)*alpha*alpha)<<24;
    }
    for (auto& part:m.parts) {
        Vec a{},b{},c{};
        for (size_t t=0;t<part.vertices.size();t++) {
            const auto& v=part.vertices[t];
            a=b;b=c;c=project(v.position(*pose))*scale+offset;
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
