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
    overlays();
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
