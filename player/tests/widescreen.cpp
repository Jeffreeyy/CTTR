// Synthetic GS draws only. No window, graphics device, game or disc required.
#include "native/hud.hpp"
#include "native/presentation.hpp"
#include "native/camera.hpp"
#include <array>
#include <cassert>

namespace {
using namespace cttr;
constexpr int left=27648,top=29184;
struct Vertex {
    struct { unsigned short X,Y; unsigned Z; } XYZ;
    struct { float Q; } RGBAQ;
    struct { float S=0,T=0; } ST{};
};
using Quad=std::array<Vertex,6>;
Quad quad(int x0,int y0,int x1,int y1,unsigned z=0x2edb03,float q=2.f) {
    const auto point=[&](int x,int y) -> Vertex {
        return {{std::uint16_t(left+x*16),std::uint16_t(top+y*16),z},{q}};
    };
    return {point(x0,y0),point(x1,y0),point(x1,y1),point(x0,y0),point(x1,y1),point(x0,y1)};
}

void menuSigns() {
    MenuPan pan;
    std::array<Vertex,16> sky{};
    constexpr float wide=32.f/9*.75f, submenu=.0553232f, mainMenu=.0605751f;
    auto sample=[&](float q,float expansion) {
        sky[0].RGBAQ.Q=q;
        sky[0].ST={.47916f*q,.12272f*q};
        pan.begin(sky.data(),sky.size(),expansion);
    };
    auto offset=[&](Quad mesh,bool detail=false) {
        const auto before=mesh;
        pan.apply(mesh.data(),mesh.size(),left,detail);
        const int dx=mesh[0].XYZ.X-before[0].XYZ.X;
        for (unsigned i=0;i<mesh.size();++i) {
            assert(mesh[i].XYZ.X==before[i].XYZ.X+dx);
            assert(mesh[i].XYZ.Y==before[i].XYZ.Y && mesh[i].XYZ.Z==before[i].XYZ.Z);
        }
        return dx;
    };
    // At 32:9 the post, its separate bolts and the lamp glow all
    // protrude into the left edge while the submenu is open.
    const auto post=quad(40,200,133,299,976903,.062f);
    const auto glow=quad(120,50,148,100,976903,.061f);
    const auto board=quad(476,0,538,65,123,.14f);
    sample(submenu,wide);
    const int dx=offset(post);
    assert(post[2].XYZ.X+dx<left);
    assert(offset(quad(30,264,36,286,999532,.0634f))==dx && offset(glow,true)==dx);
    assert(offset(quad(187,10,447,415,1327438,.084f))==0);
    assert(offset(quad(40,200,133,299))==0); // flat UI

    sample(mainMenu,wide);
    assert(board[0].XYZ.X+offset(board)>left+640*16);
    assert(offset(quad(200,20,419,415,976903,.062f))==0 && offset(glow,true)==0);
    sample((submenu+mainMenu)*.5f,wide);
    assert(offset(post)==0 && offset(board)==0);
    sample(submenu,1.f);
    assert(offset(post)==0);
    sample(submenu,wide);
    sky[0].ST.S=0;
    pan.begin(sky.data(),sky.size(),wide);
    assert(offset(post)==0); // unrelated backdrop clears the previous pan

    // The rotor precedes the sky, but its glow comes after the sign.
    // They must share the same offset while the camera is moving.
    sample(.0569664f,wide);
    auto rotor=quad(63,198,71,216,1095500,.0694f);
    const int start=rotor[0].XYZ.X;
    assert(pan.beacon(rotor.data(),rotor.size(),wide,true));
    const int rotorDx=rotor[0].XYZ.X-start;
    assert(rotorDx<0 && rotorDx!=offset(post));
    sample(.056629f,wide);
    assert(offset(post)==rotorDx && offset(glow,true)==rotorDx);
    sample(submenu,wide);
    auto flash=quad(239,78,251,111,2140950,.13467f);
    assert(pan.beacon(flash.data(),flash.size(),wide,false));
    assert(flash[2].XYZ.X<left);
    sample(mainMenu,wide);
    assert(pan.beacon(rotor.data(),rotor.size(),wide,false));
    assert(rotor[2].XYZ.X<left);

    // Clip only the sliding panel draw. Its vertices and the vertical
    // bounds must stay aligned with the rest of the board.
    struct Rect { int x,y,z,w; } clip{0,0,640,448};
    std::array<Vertex,89> panels{};
    panels[0].RGBAQ.Q=panels[0].ST.T=.076f;
    assert(!shutters(panels.data(),panels.size(),1.f,clip));
    assert(clip.x==0 && clip.z==640);
    assert(shutters(panels.data(),panels.size(),wide,clip));
    assert(clip.x==200 && clip.z==440 && clip.y==0 && clip.w==448);
    panels[0].ST.S=.1f;
    assert(!shutters(panels.data(),panels.size(),wide,clip));
}

void overlays() {
    input::current=input::Mode::race;
    for (int height : {448,480}) {
        auto inset=quad(1,5,639,height-5,0xf4240f,1);
        layout(inset.data(),inset.size(),left,top,height);
        assert(inset[0].XYZ.X==left && inset[0].XYZ.Y==top);
        assert(inset[2].XYZ.X==left+640*16 && inset[2].XYZ.Y==top+height*16);
        for (auto cover : {quad(0,0,640,height),quad(-1,-1,641,height+1),
                           quad(0,0,640,56),quad(0,height-56,640,height)}) {
            std::array<Vertex,12> draw;
            auto text=quad(56,60,156,84);
            std::copy(cover.begin(),cover.end(),draw.begin());
            std::copy(text.begin(),text.end(),draw.begin()+6);
            layout(draw.data(),draw.size(),left,top,height);
            for (int i=0;i<6;++i) {
                assert(draw[i].XYZ.X==cover[i].XYZ.X && draw[i].XYZ.Y==cover[i].XYZ.Y);
                assert(draw[i+6].XYZ.Y>text[i].XYZ.Y);
            }
        }
    }
    for (auto ui : {quad(56,60,156,84),quad(56,60,156,84,0xf4240f,1),
                    quad(56,60,156,84,0xe10101,1)}) {
        if (ui[0].XYZ.Z==0xe10101) ui[2].XYZ.Z++; // rotating icon
        layout(ui.data(),ui.size(),left,top);
        const auto dx=ui[1].XYZ.X-ui[0].XYZ.X,dy=ui[2].XYZ.Y-ui[0].XYZ.Y;
        const float safe=std::min(1.f,view().expansion());
        assert(std::abs(dx-50*16*safe/view().expansion())<=1 && std::abs(dy-12*16*safe)<=1);
    }
    auto depth=quad(0,0,256,256);
    depth.back().RGBAQ.Q=.25f;
    const auto before=depth;
    layout(depth.data(),depth.size(),left,top);
    assert(depth[0].XYZ.X==before[0].XYZ.X && depth[0].XYZ.Y==before[0].XYZ.Y);

    // At 50% HUD size the pause target is still on the same row.
    for (auto mode : {input::Mode::menus,input::Mode::foot}) {
        input::current=mode;
        prompts::paused=mode==input::Mode::foot;
        auto row=quad(200,120,440,136);
        layout(row.data(),row.size(),left,top);
        const float safe=std::min(1.f,view().expansion());
        assert(std::abs(row.front().XYZ.Y-(top+224*16-104*16*safe))<=1);
        assert(std::abs(row.front().XYZ.X-(left+320*16-120*16*safe/view().expansion()))<=1);
        const int x=view().width/2,y=int(view().height*(224-96*safe)/448);
        assert(pause::hit(x,y,view().width,view().height,view().ratio())==0);
    }
    prompts::paused=false;
    auto fade=quad(0,5,640,443);
    live::hud=100;
    layout(fade.data(),fade.size(),left,top);
    assert(fade[0].XYZ.Y==top && fade[2].XYZ.Y==top+448*16);
    live::hud=50;
    auto radar=quad(25,283,165,423,0xf4240f,1);
    layout(radar.data(),radar.size(),left,top);
    assert(std::abs(radar[0].XYZ.X-left-25*8/std::max(1.f,view().expansion()))<=1);
    assert(std::abs(top+448*16-radar[2].XYZ.Y-25*8*std::min(1.f,view().expansion()))<=1);
    auto title=quad(205,30,435,60);
    layout(title.data(),title.size(),left,top);
    assert(title[0].XYZ.X+title[1].XYZ.X==2*(left+320*16));
}

// Each tile arrives in a separate draw on the same HUD plane.
Quad tile(int x,int y,int x1,int y1,int w,int h) {
    auto draw=quad(x,y,x1,y1);
    for (auto& v:draw) {
        v.ST.S=v.XYZ.X==left+x*16 ? 2.f/w : 2.f-2.f/w;
        v.ST.T=v.XYZ.Y==top+y*16 ? 2.f-2.f/h : 2.f/h;
    }
    layout(draw.data(),draw.size(),left,top);
    return draw;
}

void loadingScreen() {
    constexpr int x[]={150,404,466,496},y[]={5,237,352,379};
    constexpr int widths[]={256,64,32},heights[]={256,128,32};
    live::hud=50;
    const HudScale menu(view(),true);
    for (auto mode : {input::Mode::foot,input::Mode::race}) {
        input::current=mode;
        Quad art[3][3];
        for (int r=0;r<3;++r) for (int c=0;c<3;++c) {
            auto& draw=art[r][c];
            draw=tile(x[c],y[r],x[c+1],y[r+1],widths[c],heights[r]);
            const auto p=draw[0].XYZ;
            if (c) assert(p.X==art[r][c-1][1].XYZ.X);
            if (r) assert(p.Y==art[r-1][c][2].XYZ.Y);
            assert(std::abs(p.X-left-320*16-(x[c]-320)*16*menu.x)<=1);
            assert(std::abs(p.Y-top-224*16-(y[r]-224)*16*menu.y)<=1);
        }
        for (int start : {62,109,152}) {
            auto indicator=quad(start,340,start+32,372);
            layout(indicator.data(),indicator.size(),left,top);
            assert(std::abs(indicator[0].XYZ.X-left-320*16-(start-320)*16*menu.x)<=1);
        }
    }
    // The following gameplay HUD must immediately use the slider again.
    auto gauge=quad(40,340,104,404);
    layout(gauge.data(),gauge.size(),left,top);
    assert(std::abs(gauge[0].XYZ.X-left-40*16*HudScale(view()).x)<=1);
}

void raceHud() {
    input::current=input::Mode::race;
    prompts::paused=false;
    struct Clip { int x,y,z,w; };
    for (auto [hud,paused] : {std::pair{50,false},{73,false},{100,false},{50,true}}) {
        prompts::paused=paused;
        live::hud=hud;
        auto glyph=quad(248,390,280,422), map=glyph;
        layout(glyph.data(),6,left,top,448,true);
        layout(map.data(),6,left,top);
        const HudScale promptSize(view(),paused);
        assert(std::abs(int(glyph[0].XYZ.X)-left-320*16+72*16*promptSize.x)<=1);
        if (!paused) assert(std::abs(int(map[0].XYZ.X)-left-248*16*promptSize.x)<=1);
        // Continue after a finish is on the right, but Play Again and
        // all the other results belong to a single centered panel.
        auto next=quad(384,350,416,382), playAgain=next;
        layout(next.data(),6,left,top,448,true);
        if (!paused) assert(std::abs(int(next[0].XYZ.X)-left-640*16+256*16*promptSize.x)<=1);
        prompts::results=true;
        layout(playAgain.data(),6,left,top,448,true);
        prompts::results=false;
        const HudScale sheet(view(),true);
        assert(std::abs(int(playAgain[0].XYZ.X)-left-320*16-64*16*sheet.x)<=1);
        for (bool finish : {false,true}) {
            const int x=finish?150:220, seam=finish?404:355, end=finish?530:420;
            const int y=finish?67:141, mid=finish?123:264, bottom=finish?151:323;
            const int w=finish?256:64;
            auto a=tile(x,y,seam,mid,w,64), b=tile(seam,y,end,mid,w/2,64);
            auto c=tile(x,mid,seam,bottom,w,32), d=tile(seam,mid,end,bottom,w/2,32);
            assert(a[1].XYZ.X==b[0].XYZ.X && c[1].XYZ.X==d[0].XYZ.X);
            assert(a[2].XYZ.Y==c[1].XYZ.Y && b[2].XYZ.Y==d[1].XYZ.Y);
            assert(a[0].XYZ.Y==b[0].XYZ.Y && a[0].XYZ.X==c[0].XYZ.X);
        }
        if (!paused) {
            const auto trophy=tile(50,67,87,107,64,64);
            const HudScale size(view());
            assert(std::abs(trophy[0].XYZ.X-left-50*16*size.x)<=1);
        }

        auto bezel=quad(185,-14,454,95);
        layout(bezel.data(),bezel.size(),left,top);
        auto glass=quad(192,33,447,90,0,.2f);
        auto shadow=glass;
        for (auto& v:shadow) { v.XYZ.X-=left; v.XYZ.Y-=top; }
        Clip world{192,33,447,90},composite{192,33,448,92};
        assert(layoutMirror(glass.data(),glass.size(),left,top,world));
        assert(layoutMirror(shadow.data(),shadow.size(),0,0,composite));
        assert(world.x==composite.x && world.z==composite.z && world.y==composite.y && world.w==composite.w);
        for (unsigned i=0;i<glass.size();++i) {
            const auto& p=glass[i].XYZ;
            assert(p.X-left==shadow[i].XYZ.X && p.Y-top==shadow[i].XYZ.Y);
            assert(p.X>=bezel[0].XYZ.X && p.X<=bezel[2].XYZ.X);
            assert(p.Y>=bezel[0].XYZ.Y && p.Y<=bezel[2].XYZ.Y);
            assert(std::min(std::abs(p.X-left-world.x*16),std::abs(p.X-left-world.z*16))<=9);
            assert(std::min(std::abs(p.Y-top-world.y*16),std::abs(p.Y-top-world.w*16))<=9);
        }
        Clip main{0,0,640,448};
        assert(!layoutMirror(glass.data(),glass.size(),left,top,main));
    }
    prompts::paused=false;
    // Guard bands affect only the visibility calculation for the reflected lens.
    for (float angle : {1.56593f,-1.56593f}) {
        auto h=std::bit_cast<unsigned>(angle),v=std::bit_cast<unsigned>(.243f);
        mirrorVisibility(h,v);
        if (angle>0) assert(std::bit_cast<float>(h)==angle && std::bit_cast<float>(v)==.243f);
        else assert(std::bit_cast<float>(h)<angle && std::bit_cast<float>(v)>.243f);
    }
}

void video(int lines,bool inverted) {
    const int start=(448-lines)/2,end=start+lines,seam=inverted ? end-256 : start+256;
    int x[4]{},y[3]{};
    for (int row=0;row<2;++row) for (int col=0;col<3;++col) {
        auto tile=quad(col*256,row ? seam:start,std::min(640,256*(col+1)),row ? end:seam,0xf423be,1);
        // Test a fractional raster offset as well as exact boundaries.
        if (inverted) for (auto& v:tile) {v.XYZ.X-=8;v.XYZ.Y-=8;}
        assert(movie::layoutTile(tile.data(),tile.size(),left,top,view().expansion())==lines);
        if (row==0 && col==1) beginPresentation(false,false,true,0,lines);
        auto a=tile.front().XYZ,b=tile[2].XYZ;
        if (col || row) assert(x[col]==a.X);
        if (row || col) assert(y[row]==a.Y);
        x[col]=a.X; x[col+1]=b.X;
        y[row]=a.Y; y[row+1]=b.Y;
    }
    assert(x[0]<=left && x[3]>=left+640*16);
    assert(y[0]<=top && y[2]>=top+448*16);
    const float w=float(x[3]-x[0])/(640*16),h=float(y[2]-y[0])/(448*16);
    assert(std::abs(w-640.f/638.f)<.0002f || h==1);
    assert(std::abs(view().ratio()*w/h-(lines==336 ? 16.f/9 : 4.f/3))<.001f);
    worldSubmitted=true;
    assert(beginPresentation(false,false,true,0,lines) && !scene);
    assert(!beginPresentation(true,true,true,1,lines));
    worldSubmitted=true;
    assert(beginPresentation(false,false,true,0) && scene);
}
}

int main() {
    using namespace cttr;
    assert(view().width);
    live::hud=50;
    menuSigns();
    overlays();
    loadingScreen();
    raceHud();
    for (int lines : {336,448}) for (bool inverted : {true,false}) video(lines,inverted);
    auto panel=quad(0,0,256,256);
    assert(!movie::layoutTile(panel.data(),panel.size(),left,top,view().expansion()));
    assert(panel[0].XYZ.X==left);
    const auto ratio=cameraAspect(std::bit_cast<unsigned>(.75f));
    assert(std::bit_cast<float>(ratio)==.75f*view().expansion());
    const auto logo=movie::fit(448,2.5f,220);
    assert(logo.y<=1.341f && std::abs(logo.x*2.5f-logo.y)<.001f);
    assert(movie::fit(448,2.5f,255).x>1.f);
    for (auto [w,h] : {std::pair{1024,768},{1920,1080},{3440,1440},{2560,720},{720,900}}) {
        setDrawable(w,h);
        setDrawable(0,0); // minimized windows keep the last valid size
        assert(view().ratio()==float(w)/h);
        assert(view().width<=configuredView().width && view().height<=configuredView().height);
        video(448,false);
        video(336,false);
    }
}
