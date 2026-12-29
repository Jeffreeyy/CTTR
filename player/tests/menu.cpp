#include "quickmenu.hpp"
#include "native/menu_state.hpp"
#include "native/title_prompt.hpp"
#include "native/prompts.hpp"
#include "native/pause_sound.hpp"
#include <cassert>
#include <set>
#include "native/device_input.hpp"
#include "native/prompt_textures.hpp"

int main() {
    using namespace cttr::ui;
    using C=quickmenu::Command;
    native=true;
    geometry=true;
    postAvailable=true;
    quickmenu::Menu m;
    quickmenu::Values v;
    v.pc_profiles=true;
    v.key_rows.resize(20,{"Jump","Space",{cttr::glyph::key("Space")}});
    m.open(true);
    m.set_picture_entries(false);
    auto draw=[&] {
        auto sheet=m.game_page(v);
        assert(sheet.active() && !sheet.text[sheet.selected].empty());
        return sheet;
    };
    assert(draw().selected==0);
    m.move(1);
    assert(draw().selected==1);
    auto choose=[&](int step,C command=C::none) {
        m.move(step);
        assert(m.choose()==command);
        draw();
    };
    auto back=[&] {assert(m.back());draw();};
    choose(0); // Settings
    for (auto d:{Device::keyboard,Device::mouse,Device::xbox,Device::nintendo,Device::positions,Device::playstation}) {
        device=d;
        cttr::glyph::Layout icons{};
        const auto page=m.game_page(v,&icons);
        assert(page.selected==0 && page.text[6]=="\xb8 BACK");
        assert(icons[cttr::glyph::r1].device==d);
    }
    choose(4); // Input
    choose(4); // controller tuning
    m.change(1); m.move(1); m.change(1);
    assert(player==1 && cttr::controllers[1].dead[0]==1 && !cttr::controllers[0].dead[0]);
    back(); back(); // Settings retains Input
    choose(-4); // Graphics
    m.change(-1);
    assert(cttr::live::hud==95);
    m.move(1); m.change(1); assert(cttr::live::post==1);
    back();
    choose(1); // Display
    assert(m.side()==C::fullscreen);
    m.move(1); draw(); // VSync
    assert(m.side()==C::adjust && !cttr::display::uncapped);
    m.change(1); draw();
    assert(cttr::display::vsync && cttr::display::uncapped && savedUncap==-1);
    std::istringstream autoSync(serialize());
    m.change(-1);
    assert(!cttr::display::vsync && !cttr::display::uncapped);
    assert(restore(autoSync) && cttr::display::vsync && cttr::display::uncapped);
    // Click Frame rate, then check an explicit cap survives VSync changes and a reload.
    assert(m.pick_row(2,1));
    assert(m.choose()==C::adjust);
    m.change(m.click_step()); draw();
    assert(!cttr::display::uncapped && savedUncap==0);
    m.move(-1); m.change(1); m.change(1);
    assert(cttr::display::vsync && !cttr::display::uncapped);
    std::istringstream capped(serialize());
    m.move(1); m.change(1);
    assert(cttr::display::uncapped);
    assert(restore(capped) && cttr::display::vsync && !cttr::display::uncapped);
    back();
    choose(1); // Audio
    m.change(-1); assert(cttr::live::volume==95);
    m.change(1); assert(cttr::live::volume==100);
    back();
    choose(1); // Accessibility
    m.change(1); assert(pauseAway==1);
    m.move(1); m.change(1); assert(contrast==1);
    m.move(1); m.change(-1); assert(hints()==Device::nintendo);
    m.change(1); assert(hints()==Device::playstation);
    back();
    choose(1); // Input
    choose(0,C::change_keys);
    assert(m.pick_row(0,1));
    assert(m.choose()==C::key_edit && m.capturing());
    m.stop_capture(); back();
    choose(1,C::race_keys);
    m.move(19); draw();
    assert(m.key_row()==19 && m.choose()==C::key_edit && m.capturing());
    back();
    choose(2,C::pad_keys);
    assert(m.on_buttons_page() && m.choose()==C::key_edit && m.capturing());
    m.stop_capture();
    m.move(-2); draw();
    assert(m.choose()==C::none && m.choose()==C::key_defaults);
    back(); back(); back();
    m.move(3); assert(m.choose()==C::none && m.quit_armed());
    m.move(1); assert(!m.quit_armed() && m.choose()==C::resume);
    m.open(); draw(); // Native pause goes straight to Settings
    v.game_audio=true;
    choose(3);
    choose(3,C::preferences);
    back();
    choose(-1);
    choose(1,C::mix);
    back();
    assert(!m.back());
    choose(3,C::resume);
    // In-game pages use the pause screen's seven centered labels. Exercise
    // them without a renderer, a disc, or a running game.
    namespace pause=cttr::pause;
    pause::Shortcut request;
    request.request(pause::Shortcut::utilities,10);
    assert(request.pulse(10) && request.pulse(12) && !request.pulse(13));
    assert(!request.update(0,20) && request.update(0x7d1,30)==pause::Shortcut::utilities);
    assert(!request.pulse(31) && !request.update(0x7d1,31));
    request.request(pause::Shortcut::bindings,40);
    assert(!request.update(0,170) && !request.update(0x7d1,180));
    request.request(pause::Shortcut::resume,190);
    assert(request.pulse(191) && !request.update(0,192) && !request.pulse(193));
    v.layout="On foot";
    v.key_rows[3]={"Interact","E",{cttr::glyph::key("E")}};
    v.key_rows[4]={"Spin","Left Mouse",{cttr::glyph::key("Left Mouse")}};
    m.open(true);
    auto page=m.game_page(v);
    assert(page.text[1]=="SETTINGS" && page.selected==0);
    assert(m.pick_row(1,1) && m.choose()==C::none);
    page=m.game_page(v);
    assert(page.text[7]=="SETTINGS" && page.selected==0);
    assert(page.text[0]=="GRAPHICS" && page.text[1]=="DISPLAY" && page.text[2]=="AUDIO");
    assert(page.text[3]=="ACCESSIBILITY" && page.text[4]=="INPUT" && page.text[6]=="BACK");
    assert(!m.pick_row(5,1) && !m.pick_row(-1,1) && !m.pick_row(7,1));
    for (int i=0;i<5;++i) {
        assert(m.pick_row(i,1) && m.choose()==C::none);
        const auto sub=m.game_page(v);
        assert(sub.text[7]==page.text[i] && sub.active());
        assert(m.back() && m.game_page(v).selected==i);
    }
    assert(m.choose()==C::none);
    page=m.game_page(v);
    assert(page.text[0]=="ON-FOOT BINDINGS" && page.text[1]=="RACING BINDINGS");
    assert(m.choose()==C::change_keys);
    page=m.game_page(v);
    assert(page.text[3]=="INTERACT - E" && page.text[4]=="SPIN - LMB");
    cttr::glyph::Layout menuIcons;
    device=Device::keyboard;
    page=m.game_page(v,&menuIcons);
    assert(page.text[3]=="INTERACT  \xb7" && page.text[4]=="SPIN  \xbd");
    assert(menuIcons[cttr::glyph::rightStick]==cttr::glyph::key("E"));
    assert(menuIcons[cttr::glyph::leftStick]==cttr::glyph::key("Left Mouse"));
    assert(menuIcons[cttr::glyph::r1]==cttr::glyph::key("Esc"));
    m.turn_page(-1);
    assert(m.key_row()==15 && m.game_page(v).text[7]=="ON FOOT  4/4");
    m.turn_page(1);
    assert(m.key_row()==0 && m.game_page(v).text[7]=="ON FOOT  1/4");
    assert(m.pick_row(3,-1) && m.click_step()==-1 && m.choose()==C::key_edit);
    assert(m.game_page(v).text[3]=="INTERACT - PRESS KEY" && !m.pick_row(1,1));
    device=Device::mouse;
    assert(m.game_page(v,&menuIcons).text[6]=="\xb8 CANCEL");
    assert(menuIcons[cttr::glyph::r1]==cttr::glyph::key("Esc"));
    m.stop_capture();
    m.move(2);
    page=m.game_page(v);
    assert(page.selected==0 && page.text[7]=="ON FOOT  2/4");
    assert(m.pick_row(4,1) && m.key_row()==9);
    assert(m.pick_row(5,1) && m.choose()==C::none && m.game_page(v).text[5]=="RESTORE DEFAULTS?");
    assert(m.pick_row(6,1) && m.choose()==C::none && m.game_page(v).text[7]=="INPUT");
    assert(m.pick_row(4,1) && m.choose()==C::none);
    page=m.game_page(v);
    m.move(6);
    assert(m.game_page(v).selected==0 && m.key_row()==6);
    m.close();
    assert(!m.is_open() && !m.game_page(v).active());

    // The pause update should request the original cursor sound once per
    // visible move. Device changes, repeated hover and redraws stay silent.
    {
        std::vector<unsigned char> data(0x600000);
        constexpr unsigned manager=0x580000;
        auto put=[&](unsigned addr,unsigned value){std::memcpy(data.data()+addr,&value,4);};
        put(0x244138,0x27bdffe0);
        put(0x512b68,manager);
        put(0x512c7c,0x590000);
        put(manager+408,0x5a0000);
        pause::page=0x7d6;
        m.open();
        auto redraw=[&] {
            pause::publishSheet(m.game_page(v));
            pause::latch();
        };
        auto checkMove=[&](bool expected) {
            redraw();
            cttr::machine::Cpu cpu{};
            cpu.r[29].w[0]=0x5ff000;
            cpu.r[31].w[0]=0x233b74;
            assert(pause::beginMoveSound(cpu,data.data())==expected);
            if (expected) {
                assert(cpu.r[4].w[0]==manager && cpu.r[5].w[0]==1);
                assert(cpu.pc==0x244138 && cpu.r[31].w[0]==0x233cb4);
                assert(cpu.r[29].w[0]==0x5ff000);
                assert(!pause::beginMoveSound(cpu,data.data()));
                cpu.r[31].w[0]=0x233b74;
                assert(!pause::beginMoveSound(cpu,data.data()));
            } else assert(!cpu.pc && cpu.r[31].w[0]==0x233b74);
        };
        checkMove(false);
        m.move(1); checkMove(true);
        checkMove(false);
        m.move(-1); checkMove(true);
        m.move(-1); checkMove(true); // wrap to Back
        assert(m.pick_row(4,1)); checkMove(true);
        assert(m.pick_row(4,-1)); checkMove(false);
        assert(m.choose()==C::none); checkMove(false); // Input
        assert(m.choose()==C::change_keys); checkMove(false);
        m.turn_page(1); checkMove(true); // same physical slot
        m.move(1); redraw();
        pause::publishSheet({});
        pause::latch();
        assert(!pause::moveSoundPending); // no late sound after closing
        m.close();
        pause::page=0;
    }

    // Run the real widget bridge with a small synthetic localization table.
    // The disabled Restart slot must work in Settings, the narrow
    // Preferences widget must become full width, and no bytes may leak.
    {
        std::vector<unsigned char> data(0x710000);
        constexpr unsigned at=0x700000,source=0x701000;
        auto get=[&](unsigned off){unsigned n;std::memcpy(&n,data.data()+at+off,4);return n;};
        auto put=[&](unsigned off,unsigned n){std::memcpy(data.data()+at+off,&n,4);};
        put(0,0x574de0); put(0x8c,source);
        put(0x6c,0x30204); put(0x58,0x001b00b3);
        put(0x5c,0x3eb80000); put(0x60,0x3e880000); put(0x9c,0x3f800000);
        cttr::prompts::interactive=true;
        m.open();
        page=m.game_page(v);
        pause::page=0x7d6;
        pause::publishSheet(page);
        pause::latch();
        pause::publishSheet({});
        const std::u16string stock[]={u"Continue",u"Restart",u"MISSIONS",u"SOUND",u"SAVE GAME",u"PREFERENCES",u"Main Menu",u"PAUSE"};
        for (int i=0;i<8;i++) {
            put(0x50,i==5?0xffffcc00u:i==1?0xff362134u:0xffaa70aau);
            std::memcpy(data.data()+source,stock[i].c_str(),(stock[i].size()+1)*2);
            const auto before=data;
            cttr::prompts::draw.begin(data.data(),at);
            const std::u16string expected(page.text[i].begin(),page.text[i].end());
            assert(get(0x8c)==at+0x10 && !(get(0x6c)&0x20000));
            assert(!std::memcmp(data.data()+get(0x8c),expected.c_str(),(expected.size()+1)*2));
            if (i<7) assert(get(0x58)==0x160280 && !get(0x5c));
            if (!i) assert(get(0x54)==0xffffcc00u);
            if (i==7) assert(get(0x54)==0xffff6600u);
            cttr::prompts::draw.end(data.data());
            assert(before==data);
        }
        cttr::prompts::tick();
        assert(pause::page==0x7d6 && !pause::visible.active());
        page.text[3]=std::string(32,'x');
        assert(!cttr::prompts::draw.edit.begin(data.data(),at,3,page));
        cttr::prompts::interactive=false;
        pause::page=0;
        m.close();
    }
    namespace g=cttr::glyph;
    auto& pad=cttr::controllers[1];
    pad.assign(g::cross,g::r2);
    assert(pad.source(g::cross)==g::r2 && pad.source(g::r2)==g::cross);
    rememberPad();
    std::istringstream mapped(serialize());
    pad=cttr::Controller{};
    assert(restore(mapped) && pad.source(g::cross)==g::r2);
    std::istringstream corrupt(serialize()+"PAD 4 3");
    assert(!restore(corrupt) && pad.source(g::cross)==g::r2);
    std::istringstream legacy("CTTR1 100 0 0 0 0\n"
        "0 0 100 100 0 0 -1 100\n0 0 100 100 0 0 -1 100\n"
        "0 0 100 100 0 0 -1 100\n0 0 100 100 0 0 -1 100\n");
    assert(restore(legacy) && pad.source(g::cross)==g::cross);
    AxisActivity motion;
    for (unsigned a=0;a<6;a++) {
        assert(!motion.moved(a,1500));
        assert(motion.moved(a,22000));
        assert(!motion.moved(a,22222));
        assert(!motion.moved(a,13000));
        assert(!motion.moved(a,0));
        assert(motion.moved(a,a<4?-12000:5000));
    }
    assert(!motion.moved(6,25000));
    assert(g::sprite(0x774fb6d19b1081f7ull,32)==g::cross);
    const int vendor=g::sprite(0xccda5d0353b8c0bfull,32);
    assert(vendor==g::triangle && g::sprite(0x1179b6ea473ddc1bull,32)==vendor);
    assert(g::sprite(0xccda5d0353b8c0bfull,64)<0);
    assert(g::sprite(0x774fb6d19b1081f7ull,64)<0 && g::sprite(99,32)<0);
    std::set<std::array<std::uint32_t,g::Sprite::size*g::Sprite::size>> art;
    for (auto name:{"Space","Enter","Left Mouse","Middle Mouse","Right Mouse","Mouse X1","Mouse X2","Wheel Up","Wheel Down"})
        art.insert(g::Sprite(g::key(name)).pixels);
    for (auto d:{Device::xbox,Device::playstation,Device::nintendo,Device::positions})
        for (int i=g::triangle;i<=g::square;i++) art.insert(g::Sprite(g::pad(d,i)).pixels);
    assert(art.size()==25);
    // A cached texture changes without reloading the level or re-creating
    // the source. Identical layouts and ordinary frames need no upload.
    struct Texture {
        int uploads=0;
        decltype(g::Sprite::pixels) pixels{};
        int GetRect() const { return 0; }
        bool Update(int,const void* bytes,int pitch) {
            std::memcpy(pixels.data(),bytes,sizeof(pixels));
            assert(pitch==g::Sprite::size*4);
            ++uploads;
            return true;
        }
    } texture;
    unsigned stamp=0;
    g::Layout layout{};
    for (auto icon:{g::key("Enter"),g::key("Left Mouse"),g::pad(Device::xbox,g::cross),g::key("Space")}) {
        layout[g::cross]=icon;
        const int before=texture.uploads;
        for(int i=0;i<2;++i) {
            g::publish(layout);
            g::update(&texture,g::cross,stamp);
        }
        assert(texture.uploads==before+1);
    }
    for (auto icon:{g::key("E"),g::pad(Device::xbox,g::triangle),g::key("Mouse X1"),g::key("R")}) {
        layout[g::triangle]=icon;
        g::publish(layout);
        g::update(&texture,vendor,stamp);
        assert(texture.pixels==g::Sprite(icon).pixels);
    }
    std::istringstream bad("CTTR1 200 1 1 2 80");
    assert(!restore(bad) && cttr::live::volume==100);
    std::vector<std::uint8_t> ram(0xf00000);
    constexpr unsigned at=0xea5294, widget=0xebe2d0;
    const auto put=[&](unsigned offset,unsigned word){ std::memcpy(&ram[widget+offset],&word,4); };
    std::memcpy(&ram[at],u"Press  START  button",42);
    ram[at+42]=99;
    auto titleDraw=[&](const std::string& binding,const char16_t* expected) {
        const auto before=ram;
        cttr::title::publish(binding);
        cttr::prompts::draw.begin(ram.data(),widget);
        assert(!std::memcmp(&ram[at],expected,(std::char_traits<char16_t>::length(expected)+1)*2));
        assert(ram[at+42]==99);
        cttr::prompts::draw.end(ram.data());
        assert(ram==before);
    };
    cttr::prompts::interactive=true;
    titleDraw("Esc",cttr::title::original); // not the title widget yet
    put(0,0x574de0); put(8,0x0fbc32ec); put(12,0x7149c225); put(0x6c,0x30204); put(0x8c,at);
    titleDraw("Esc",u"Press Esc to start");
    titleDraw(g::pad(Device::xbox,g::start).label,u"Press Menu to start");
    titleDraw(g::pad(Device::playstation,g::start).label,u"Press Options");
    titleDraw(g::pad(Device::nintendo,g::start).label,u"Press + to start");
    titleDraw("Right Mouse",u"Press Right Mouse");
    titleDraw("F",u"Press F to start");
    titleDraw("Start",cttr::title::original);
    titleDraw("An invalid long label",cttr::title::original);
    titleDraw("",cttr::title::original);
    cttr::prompts::interactive=false;
    titleDraw("Esc",cttr::title::original);
    cttr::prompts::interactive=true;
    std::memcpy(&ram[at],u"Press a button",sizeof(u"Press a button"));
    titleDraw("Esc",u"Press a button"); // another localized string
    std::memset(&ram[at],0,sizeof(cttr::title::Text));
    std::memcpy(&ram[at],u"Press Esc",sizeof(u"Press Esc")); // legacy quick save
    titleDraw("Menu",u"Press Menu to start");
    titleDraw("Start",cttr::title::original);
    titleDraw("Esc",u"Press Esc to start");
    short samples[]={-32768,32767,0};
    cttr::live::volume=50;
    cttr::live::attenuate(samples,3);
    assert(samples[0]==-16384 && samples[1]==16383 && samples[2]==0);
}
