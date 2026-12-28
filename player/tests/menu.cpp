#include "quickmenu.hpp"
#include "native/menu_state.hpp"
#include "native/title_prompt.hpp"
#include <cassert>
#include <set>

int main() {
    using namespace cttr::ui;
    using C=quickmenu::Command;
    native=true;
    geometry=true;
    postAvailable=true;
    slot="3";
    quickmenu::Menu m;
    quickmenu::Picture p;
    quickmenu::Values v;
    v.key_rows.resize(20,{"Jump","Space"});
    m.open();
    m.set_picture_entries(false);
    auto draw=[&](int w=1280,int h=720){
        m.draw(w,h,v,p);
        assert(p.x>=0 && p.y>=0 && p.x+p.width<=w && p.y+p.height<=h);
    };
    draw();
    std::set<std::vector<std::uint32_t>> pictures;
    for (auto d:{Device::keyboard,Device::mouse,Device::xbox,Device::nintendo,Device::positions,Device::playstation}) {
        device=d; draw(); pictures.insert(p.rgba);
    }
    assert(pictures.size()==6);
    m.move(1); draw();
    assert(!pictures.contains(p.rgba)); // moving the highlight changes the paused panel
    m.move(4); m.choose(); draw();
    m.change(1); m.move(1); m.change(1);
    assert(player==1 && cttr::controllers[1].dead[0]==1 && !cttr::controllers[0].dead[0]);
    assert(m.back()); draw();
    m.move(-2); m.choose(); draw();
    m.move(1); m.change(-1);
    assert(cttr::live::hud==95);
    m.move(1); m.change(1); assert(cttr::live::post==1);
    m.move(4); draw(); // VSync
    assert(m.side()==C::adjust && !cttr::display::uncapped);
    m.change(1); draw();
    assert(cttr::display::vsync && cttr::display::uncapped && savedUncap==-1);
    std::istringstream autoSync(serialize());
    m.change(-1);
    assert(!cttr::display::vsync && !cttr::display::uncapped);
    assert(restore(autoSync) && cttr::display::vsync && cttr::display::uncapped);
    // Click Frame rate, then check an explicit cap survives VSync changes and a reload.
    assert(m.select_at(p.x+p.width/2,p.y+(47+7*16)*p.width/316));
    assert(m.choose()==C::adjust);
    m.change(m.click_step()); draw();
    assert(!cttr::display::uncapped && savedUncap==0);
    m.move(-1); m.change(1); m.change(1);
    assert(cttr::display::vsync && !cttr::display::uncapped);
    std::istringstream capped(serialize());
    m.move(1); m.change(1);
    assert(cttr::display::uncapped);
    assert(restore(capped) && cttr::display::vsync && !cttr::display::uncapped);
    assert(m.back()); draw(); m.move(3);
    assert(m.choose()==C::change_keys); draw();
    draw(320,240);
    assert(m.select_at(p.x+p.width/2,p.y+34*p.width/374));
    assert(m.choose()==C::key_edit && m.capturing());
    m.stop_capture(); assert(m.back()); draw();
    m.move(2); assert(m.choose()==C::none && m.quit_armed());
    m.move(1); assert(!m.quit_armed() && m.choose()==C::resume);
    for (auto [w,h]:{std::pair{240,180},{320,240},{640,480},{720,900},{1280,720},{3840,2160},{5120,1440}}) {
        draw(w,h);
        assert(!m.select_at(p.x-1,p.y));
        assert(m.select_at(p.x+p.width/2,p.y+47*p.width/316));
        assert(m.choose()==C::resume);
        quickmenu::Menu::draw_note(w,h,"Controller file changed while playing. New controls loaded.",p);
        assert(p.x>=0 && p.y>=0 && p.x+p.width<=w && p.y+p.height<=h);
    }
    std::istringstream bad("CTTR1 200 1 1 2 80");
    assert(!restore(bad) && cttr::live::volume==100);
    std::vector<std::uint8_t> ram(0xf00000);
    constexpr unsigned at=0xea5294, widget=0xebe2d0;
    const auto put=[&](unsigned offset,unsigned word){ std::memcpy(&ram[widget+offset],&word,4); };
    std::memcpy(&ram[at],u"Press  START  button",42);
    ram[at+42]=99;
    cttr::title::publish("Esc");
    cttr::title::update(ram.data());
    assert(!std::memcmp(&ram[at],u"Press  START  button",42));
    put(0,0x574de0); put(8,0x0fbc32ec); put(12,0x7149c225); put(0x6c,0x10204); put(0x8c,at);
    cttr::title::update(ram.data());
    assert(!std::memcmp(&ram[at],u"Press Esc",sizeof(u"Press Esc")));
    cttr::title::publish("Options");
    cttr::title::update(ram.data());
    assert(!std::memcmp(&ram[at],u"Press Options",sizeof(u"Press Options")) && ram[at+42]==99);
    short samples[]={-32768,32767,0};
    cttr::live::volume=50;
    cttr::live::attenuate(samples,3);
    assert(samples[0]==-16384 && samples[1]==16383 && samples[2]==0);
}
