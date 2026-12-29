#include "quickmenu.hpp"
#include "native/menu_state.hpp"
#include "native/title_prompt.hpp"
#include "native/prompts.hpp"
#include "native/pause_sound.hpp"
#include <cassert>
#include <set>
#include "native/device_input.hpp"
#include "native/prompt_textures.hpp"
#include "native/kenney/atlas.hpp"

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
        assert(page.selected==0 && page.text[6]=="\xb8  BACK");
        assert(icons[cttr::glyph::r1].device==d);
    }
    choose(4); // Input
    assert(draw().text[5]=="ICON STYLE - FILLED");
    m.move(5); m.change(-1);
    assert(draw().text[5]=="ICON STYLE - OUTLINE" && outline && dirty);
    std::istringstream outlinedSettings(serialize());
    m.change(1);
    assert(!outline && restore(outlinedSettings) && outline);
    std::istringstream duplicate(serialize()+"OUTLINE 0\n");
    assert(!restore(duplicate) && outline);
    m.change(1); m.move(-5);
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
    m.move(1); m.change(-1); assert(hints()==Device::quest);
    m.change(1); assert(hints()==Device::playstation);
    for (int i=1;i<=familyCount;i++) {
        m.change(1);
        assert(prompts==i%familyCount);
        assert(hints()==(prompts?families[prompts].device:device));
        assert(draw().text[2].size()<=31);
    }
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
    assert(m.game_page(v,&menuIcons).text[6]=="\xb8  CANCEL");
    assert(menuIcons[cttr::glyph::r1]==cttr::glyph::key("Esc"));
    m.stop_capture();
    v.key_rows[0].icons={cttr::glyph::key("Space"),cttr::glyph::key("Enter"),cttr::glyph::key("Keypad Enter")};
    page=m.game_page(v,&menuIcons);
    assert(page.text[0]=="JUMP         \xb9" && page.alternatives[0]==2);
    assert(menuIcons[cttr::glyph::cross].group==cttr::glyph::Group::alternatives);
    assert(m.game_page(v).text[0]=="JUMP - SPACE OR ENTER OR NUMENT");
    assert(menuIcons[cttr::glyph::cross].extra.size()==2);
    // A long custom binding must not end up in a stack of tiny keycaps.
    // The continuation, adjacent actions and camera options remain editable.
    v.key_rows[0].icons.push_back(cttr::glyph::key("H"));
    v.key_rows[0].icons.push_back(cttr::glyph::key("P"));
    page=m.game_page(v,&menuIcons);
    assert(page.text[1]=="OR      \xba" && page.alternatives[1]==1);
    assert(menuIcons[cttr::glyph::circle].label=="H" &&
           menuIcons[cttr::glyph::circle].extra.front().label=="P");
    assert(m.pick_row(4,1) && m.key_row()==3);
    assert(m.pick_row(1,1) && m.key_row()==0 && m.choose()==C::key_edit);
    assert(m.game_page(v,&menuIcons).text[1]=="JUMP - PRESS KEY");
    m.stop_capture();
    v.key_rows[0].icons.resize(3);
    assert(m.game_page(v,&menuIcons).selected==0 && m.key_row()==0);
    assert(m.pick_row(3,1));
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
    outline=true;
    assert(restore(legacy) && !outline && pad.source(g::cross)==g::cross);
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
    std::set<decltype(g::Sprite::pixels)> art;
    for (auto name:{"Space","Enter","Left Mouse","Middle Mouse","Right Mouse","Mouse X1","Mouse X2","Wheel Up","Wheel Down"})
        art.insert(g::Sprite(g::key(name)).pixels);
    assert(art.size()==9);
    auto pair=g::key("A");
    pair.extra={g::key("D")};
    for (bool outline:{false,true}) {
        pair.group=g::Group::plain;
        const auto plain=g::Sprite(pair,outline).pixels;
        pair.group=g::Group::alternatives;
        const auto choices=g::Sprite(pair,outline).pixels;
        pair.group=g::Group::sequence;
        const auto sequence=g::Sprite(pair,outline).pixels;
        constexpr unsigned gold=0x8054daff;
        assert(std::count(plain.begin(),plain.end(),gold)==0);
        assert(std::count(choices.begin(),choices.end(),gold)>0);
        assert(std::count(sequence.begin(),sequence.end(),gold)>0);
        assert(choices!=sequence);
    }
    const auto movement=g::directions({g::key("W"),g::key("A"),g::key("S"),g::key("D")});
    assert(movement.group==g::Group::directions && g::span(movement)==1.f);
    assert(identify(Device::positions,"DualSense Wireless Controller",0,0)==Device::ps5);
    assert(identify(Device::xbox,"Steam Deck Controller",0,0)==Device::deck);
    assert(identify(Device::xbox,"Valve",0x28de,0x1142)==Device::steam);
    assert(identify(Device::positions,"Virtual",0x28de,0x11ff)==Device::positions);
    assert(identify(Device::nintendo,"Switch 2 Pro Controller",0,0)==Device::switch2);
    assert(identify(Device::positions,"Wii U Pro Controller",0,0)==Device::wiiU);
    assert(identify(Device::positions,"Mayflash GameCube",0,0)==Device::gamecube);
    assert(identify(Device::positions,"Meta Quest Touch",0,0)==Device::quest);
    assert(g::pad(Device::quest,g::r1).art=="quest_grip_right");
    assert(g::pad(Device::quest,g::l2).art=="quest_trigger_left");
    assert(g::pad(Device::quest,g::dpad).art=="quest_stick_l");
    assert(g::pad(Device::nintendo,g::cross,true).label=="A");
    assert(g::pad(Device::nintendo,g::cross,false).label=="B");
    assert(identify(Device::joyLeft,"Nintendo Switch Joy-Con (L/R)",0,0)==Device::nintendo);
    assert(g::pad(Device::joyLeft,g::cross,true).art=="switch_down");
    assert(g::pad(Device::joyLeft,g::cross,false).art=="switch_right");
    assert(g::pad(Device::joyRight,g::cross,true).label=="X");
    assert(g::pad(Device::joyRight,g::cross,false).label=="A");
    assert(g::pad(Device::joyRight,g::leftStick).art=="switch_stick_r");
    assert(g::pad(Device::ps5,g::select).art=="playstation5_button_create");
    assert(g::pad(Device::gamecube,g::rightStick).art=="gamecube_stick_c");
    assert(g::pad(Device::deck,g::r1).art=="steamdeck_button_r1");
    assert(g::key("NumEnter").art!=g::key("Enter").art);
    for (auto key:{"A","0","F12","Esc","Left Ctrl","Left Shift","Tab","Enter","Space","Keypad Enter",
                   "Mouse X1","Mouse X2","Left Mouse","Middle Mouse","Right Mouse","Wheel Up","Wheel Down",
                   "Wheel","Bksp","Up","Down","PageDown","CapsLock","Numlock",";","/","-","=","[","]","\\"}) {
        const auto icon=g::key(key);
        assert(g::findImage(icon.art) && g::findImage(icon.art+"_outline"));
        assert(g::Sprite(icon).pixels!=g::Sprite(icon,true).pixels);
    }
    for (auto family:families) {
        art.clear();
        for (int i=0;i<g::count;++i) {
            const auto icon=g::pad(family.device,i);
            if (icon.art.empty()) {assert(i==g::guide);continue;}
            if (!g::findImage(icon.art)) std::fprintf(stderr,"Missing art %s\n",icon.art.c_str());
            assert(g::findImage(icon.art));
            if (i>=g::triangle && i<=g::square && icon.label!="Unbound")
                art.insert(g::Sprite(icon).pixels);
        }
        assert(art.size()==(family.device==Device::playdate?2:4));
    }
    assert(g::textureId(0xdd9895c2f78e45f9ull,64,32)==g::flop);
    assert(g::textureId(0xdd9895c2f78e45f9ull,32,32)<0);
    for (int i=0;i<int(std::size(g::guides));++i) {
        const auto h=g::guideHeight(i);
        assert(g::candidate(256,h));
        assert(g::textureId(g::guides[i],256,h)==g::firstGuide+i);
        assert(g::textureId(g::guides[i],256,h==128?64:128)==-1);
        assert(g::textureId(g::guides[i],128,h)==-1);
    }
    for (int i=0;i<16;++i) {
        int id=g::textureId(g::tiles[i],g::tileWidth(i),256);
        assert(id>=g::firstCard && id<g::textureCount);
        assert(g::textureId(g::tiles[i],64,256)<0);
    }
    // A cached texture changes without reloading the level or re-creating
    // the source. Identical layouts and ordinary frames need no upload.
    struct Texture {
        int uploads=0;
        decltype(g::Sprite::pixels) pixels{};
        int GetRect() const { return 0; }
        bool Update(int,const void* bytes,int pitch) {
            assert(pitch==128*4 || pitch==256*4);
            pixels.resize((pitch/4)*(pitch/4));
            std::memcpy(pixels.data(),bytes,pixels.size()*4);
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
    const auto filled=texture.pixels;
    g::publish(layout,true);
    g::update(&texture,vendor,stamp);
    assert(texture.pixels!=filled && texture.pixels==g::Sprite(g::key("R"),true).pixels);
    g::Cards sheets;
    for (int i=0;i<g::count;++i) sheets.race[i]=sheets.foot[i]=g::pad(Device::deck,i);
    sheets.aim=sheets.race[g::leftStick];
    sheets.shoot=sheets.race[g::cross];
    sheets.power=sheets.race[g::circle];
    g::publish(layout,false,&sheets);
    unsigned tileStamp;
    const auto footTile=g::controlTile(9,tileStamp);
    const auto carTile=g::controlTile(1,tileStamp);
    const auto footGuide=g::guideTile(0,tileStamp);
    const auto driverGuide=g::guideTile(2,tileStamp);
    for (int i=0;i<int(std::size(g::guides));++i) {
        auto strip=g::guideTile(i,tileStamp);
        assert(strip.size()==unsigned(g::textureWidth(g::firstGuide+i)*g::textureHeight(g::firstGuide+i)));
        assert(std::any_of(strip.begin(),strip.end(),[](auto p){return p!=0;}));
        assert(strip.front()==0 && strip.back()==0);
    }
    assert(footTile!=carTile && tileStamp==g::revision);
    for (int i=0;i<16;++i)
        assert(g::controlTile(i,tileStamp).size()==256u*g::tileWidth(i));
    g::update(&texture,g::flop,stamp);
    const auto combo=texture.pixels;
    sheets.foot[g::cross]=g::key("Space");
    g::publish(layout,false,&sheets);
    g::update(&texture,g::flop,stamp);
    assert(combo!=texture.pixels && footTile!=g::controlTile(9,tileStamp));
    assert(footGuide!=g::guideTile(0,tileStamp));
    assert(driverGuide==g::guideTile(2,tileStamp));
    assert(carTile==g::controlTile(1,tileStamp));
    g::publish(layout,true,&sheets);
    assert(carTile!=g::controlTile(1,tileStamp));
    assert(driverGuide!=g::guideTile(2,tileStamp));
    g::publish(menuIcons);
    unsigned xs[]={1000,1100,1000,1100,1100,1000};
    g::widen(g::cross,6,[&](unsigned i)->auto&{return xs[i];});
    assert(xs[0]==858 && xs[1]==1242 && xs[0]+xs[1]==2100);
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
    {
        namespace prompts=cttr::prompts;
        const unsigned p=0xeb2540, label=0xea9c12;
        auto word=[&](unsigned off,unsigned value) {std::memcpy(&ram[p+off],&value,4);};
        word(0,0x574de0); word(8,0xbabfdd3c); word(0x6c,0x10204); word(0x8c,label);
        std::memcpy(&ram[label],u"\xb9 READY",sizeof(u"\xb9 READY"));
        const auto before=ram;
        prompts::draw.begin(ram.data(),p);
        assert(prompts::lobby && !std::memcmp(&ram[p+0x10],u"\xb7  READY",sizeof(u"\xb7  READY")));
        prompts::draw.end(ram.data());
        assert(before==ram);
        for (int i=0;i<5;++i) prompts::tick();
        assert(!prompts::lobby);
    }
    {
        // The labels and their alignment are temporary. Other editions
        // or menus using an object at this address must stay untouched.
        const auto& row=g::guideRows[1][1];
        const unsigned p=row.widget;
        auto word=[&](unsigned off,unsigned value) {std::memcpy(&ram[p+off],&value,4);};
        word(0,0x574de0); word(0x6c,0x10200); word(0x8c,at);
        cttr::prompts::draw.begin(ram.data(),p);
        assert(!cttr::prompts::draw.edit.widget);
        cttr::prompts::draw.end(ram.data());
        word(8,row.id);
        const auto before=ram;
        cttr::prompts::draw.begin(ram.data(),p);
        assert(cttr::prompts::draw.edit.widget==p);
        assert(!std::memcmp(&ram[p+0x10],u"ACCELERATE",sizeof(u"ACCELERATE")));
        cttr::prompts::draw.end(ram.data());
        assert(before==ram);
    }
    titleDraw("Esc",cttr::title::original); // not the title widget yet
    put(0,0x574de0); put(8,0x0fbc32ec); put(12,0x7149c225); put(0x6c,0x30204); put(0x8c,at);
    titleDraw("Esc",u"Press Esc to start");
    {
        constexpr unsigned donor=0xebb1f0,font=0xa91040;
        auto word=[&](unsigned where,unsigned n){std::memcpy(&ram[where],&n,4);};
        word(donor,0x574de0); word(donor+8,0x88f191f8); word(donor+12,0x92064731);
        word(donor+0x84,font);
        word(font,0x57e648); word(font+8,0x94371965); word(font+12,0xc5d52508);
        put(0x84,0x8c0b20);
        const auto before=ram;
        cttr::title::publish("Esc",true);
        cttr::prompts::draw.begin(ram.data(),widget);
        assert(!std::memcmp(&ram[at],u"PRESS  \xb8  TO START",sizeof(u"PRESS  \xb8  TO START")));
        assert(!std::memcmp(&ram[widget+0x84],&font,4));
        cttr::prompts::draw.end(ram.data());
        assert(ram==before);
    }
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
