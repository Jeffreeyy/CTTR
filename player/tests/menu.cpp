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
#include "iso.hpp"

// Exercise the two front-end widgets through the same callbacks as the
// interpreter and accelerated player. No running game or disc required.
static void multiplayerBoard(std::vector<std::uint8_t>& ram) {
    namespace b=cttr::board;
    using C=quickmenu::Command;
    constexpr unsigned split=0xebdad0,network=0xebdc20,diagram=0xebde10;
    constexpr unsigned yellow=0xffffcc00u,purple=0xffaa70aau;
    auto put=[&](unsigned at,unsigned n){ std::memcpy(&ram[at],&n,4); };
    auto get=[&](unsigned at){ unsigned n; std::memcpy(&n,&ram[at],4); return n; };
    auto label=[&](unsigned at,const std::string& expected) {
        const std::u16string text(expected.begin(),expected.end());
        assert(!std::memcmp(&ram[get(at+0x8c)],text.c_str(),(text.size()+1)*2));
    };
    for (auto at:{split,network}) {
        put(at,0x574de0); put(at+0x6c,0x30204);
        put(at+0x10,0x3f800000); put(at+0x8c,at-0x10000);
    }
    put(split+8,0x10600db0); put(split+12,0xa4112543); put(split+0x50,yellow);
    put(network+8,0xd6e43433); put(network+0x50,purple);
    std::memcpy(&ram[split-0x10000],u"Split Screen",sizeof(u"Split Screen"));
    std::memcpy(&ram[network-0x10000],u"System Link",sizeof(u"System Link"));
    put(diagram,0x574ca0); put(diagram+8,0x00f6ef0a);
    put(diagram+12,0x6cda2908); put(diagram+0x58,0x004000e0);
    put(0x30c4b8,0x8c435f08);
    auto& draw=cttr::prompts::draw;
    auto root=[&](unsigned at,const char* expected) {
        draw.begin(ram.data(),at);
        label(at,expected);
        draw.end(ram.data());
    };
    b::enabled=true;
    root(split,"Split Screen");
    root(network,"System Link"); // same name, wrong resource group
    cttr::prompts::tick();
    assert(!b::handles(b::Input::shortcut) && !b::handles(b::Input::confirm));
    put(network+12,0xe0167654);
    root(split,"Split Screen");
    root(network,"ONLINE / LAN");
    cttr::prompts::tick();
    assert(b::handles(b::Input::shortcut) && !b::handles(b::Input::confirm));
    assert(!b::hideDiagram(ram.data(),diagram));
    put(split+0x50,purple); put(network+0x50,yellow);
    std::memcpy(&ram[network-0x10000],u"LAN Play",sizeof(u"LAN Play"));
    const auto original=ram;
    root(split,"Split Screen");
    root(network,"ONLINE / LAN");
    quickmenu::Menu menu;
    quickmenu::Values v;
    v.multiplayer=v.configured=true;
    menu.open_board();
    const auto page=menu.game_page(v);
    assert(menu.on_board() && page.text[7]=="ONLINE PLAY" && page.text[0]=="HOST LOBBY");
    b::publish(page);
    cttr::prompts::tick();
    assert(b::handles(b::Input::confirm) && b::handles(b::Input::shortcut));
    assert(b::hideDiagram(ram.data(),diagram) && !b::hideDiagram(ram.data(),split));
    root(split,"ONLINE PLAY");
    cttr::machine::Cpu cpu{};
    cpu.r[17].w[0]=network;
    cpu.r[18].w[0]=0x5d0000;
    for (int i:{0,1,2,3,4,5,6}) {
        draw.begin(ram.data(),network);
        assert(draw.rows.index==i);
        label(network,page.text[i]);
        assert(get(network+0x54)==(i==page.selected?yellow:purple));
        assert(cttr::pause::hit(960,410+72*i,1920,1080,16.f/9,true)==i);
        assert(draw.rows.next(cpu,ram.data(),draw.edit)==(i!=6));
        if (i!=6) assert(cpu.pc==0x30c4b8 && cpu.r[2].w[0]==0x5d0000 && !cpu.r[5].w[0]);
    }
    draw.end(ram.data());
    assert(ram==original);
    assert(menu.pick_row(0,1) && menu.choose()==C::hostRoom);
    assert(menu.pick_row(1,1) && menu.choose()==C::none);
    assert(menu.game_page(v).text[7]=="JOIN LOBBY" && menu.on_board());
    assert(menu.code.paste("0021 3004") && menu.choose()==C::joinRoom);
    assert(menu.game_page(v).text[7]=="ONLINE PLAY" && !menu.back());
    v.lobby.host=true;
    assert(cttr::online::update(v.lobby,"GRID 00213004 0 0:0 100ALEX 010SAM - - - - - -"));
    assert(menu.game_page(v).text[4]=="MARK NOT READY");
    assert(menu.pick_row(6,1) && menu.choose()==C::none);
    const auto picks=menu.game_page(v);
    assert(picks.text[7]=="DRIVERS AND CARS" && picks.roster[0]=="ALEX - CRASH 1");
    assert(picks.roster[1]=="SAM - CORTEX 1" && picks.roster[7]=="8 OPEN");
    assert(picks.text[4]=="COPY ROOM CODE - 0021 3004" && picks.text[5]=="CLOSE LOBBY");
    assert(menu.pick_row(6,1) && menu.choose()==C::none);
    assert(menu.game_page(v).text[4]=="MARK NOT READY" && menu.pick_row(4,1));
    assert(cttr::online::update(v.lobby,"GRID 00213004 0 0:0 100ALEX 110SAM - - - - - -"));
    assert(menu.game_page(v).text[4]=="START RACE" && menu.choose()==C::startRace);
    v.lobby.match="2ee06d40";
    assert(menu.game_page(v).text[7]=="RACE SETUP");
    auto loading=menu.game_page(v);
    assert(loading.text[1]=="YOU - ALEX" && loading.selected==3 && menu.choose()==C::none);
    assert(loading.text[6]=="CANCEL LOADING" && menu.pick_row(6,1) && menu.choose()==C::none);
    assert(menu.game_page(v).text[6]=="CONFIRM FOR EVERYONE" && menu.back());
    assert(menu.game_page(v).selected==3 && menu.choose()==C::none);
    menu.move(1);
    assert(menu.choose()==C::none && menu.choose()==C::endRace);
    v.matchControls=true;
    assert(menu.game_page(v).text[3]=="RESUME" && menu.choose()==C::resumeRace);
    assert(menu.game_page(v).text[6]=="END MATCH");
    v.matchControls=false;
    v.lobby.host=false;
    v.lobby.slot=1;
    assert(menu.game_page(v).text[1]=="YOU - SAM");
    assert(!menu.pick_row(6,1) && menu.choose()==C::none);
    menu.move(-1);
    assert(menu.game_page(v).text[6].empty() && menu.choose()==C::none);
    v.lobby.reset();
    assert(menu.game_page(v).selected==4 && menu.choose()==C::ready);
    assert(menu.pick_row(5,1) && menu.choose()==C::none);
    // Text-only selection still has both steps. No pick is sent while
    // browsing, and Back from the first stage cancels the draft.
    const auto selector=menu.game_page(v);
    assert(selector.text[7]=="CHARACTER SELECT" && selector.text[2]=="< CORTEX >");
    menu.move(-1);
    menu.move(-1);
    assert(menu.game_page(v).text[2]=="< VON CLUTCH >");
    assert(menu.choose()==C::none && menu.game_page(v).text[2]=="< CAR 1 / 3 >");
    menu.move(-1);
    assert(menu.game_page(v).text[2]=="< CAR 3 / 3 >");
    assert(menu.back() && menu.game_page(v).text[2]=="< VON CLUTCH >");
    assert(menu.back() && menu.game_page(v).text[5]=="CORTEX - CAR 1");
    assert(menu.pick_row(5,1) && menu.choose()==C::none);
    assert(menu.game_page(v).text[2]=="< CORTEX >");
    menu.move(1);
    assert(menu.choose()==C::none && menu.game_page(v).text[4]=="PASADENA");
    menu.move(1);
    assert(menu.choose()==C::confirmPick && menu.on_lobby());
    assert(menu.choice.driver==2 && menu.choice.car==1 && !v.lobby.ready());
    assert(menu.game_page(v).selected==4);
    // The tilted title borrows only the validated single-player string.
    constexpr unsigned heading=0xebdcd0,donor=0xebd610;
    for (auto at:{heading,donor}) {
        put(at,0x574de0); put(at+0x6c,0x30201); put(at+0x8c,at-0x10000);
    }
    put(heading+8,0x32ecc114); put(heading+12,0x86272f7f); put(donor+8,0xdebb0f26);
    std::memcpy(&ram[heading-0x10000],u"Multiplayer",sizeof(u"Multiplayer"));
    std::memcpy(&ram[donor-0x10000],u"Character Select",sizeof(u"Character Select"));
    const auto saved=ram;
    auto illustrated=selector;
    illustrated.characterSelect=true;
    b::publish(illustrated);
    root(split,"ONLINE PLAY");
    root(network,"HOST LOBBY");
    cttr::prompts::tick();
    root(heading,"Character Select");
    assert(ram==saved);
    put(donor+8,0);
    root(heading,"Multiplayer");
    b::publish({});
    {
        using namespace cttr::online;
        Race race;
        race.count=8;
        race.seat=7;
        race.standings=0x18765431;
        for (unsigned i=0;i<race.count;++i) std::snprintf(race.racers[i].name,9,"PLAYER%02u",i);
        menu.show_results(race);
        const auto standings=menu.game_page(v);
        assert(standings.text[7]=="FINAL STANDINGS" && standings.selected==6 && standings.seat==1);
        assert(standings.roster[0]=="1ST  PLAYER00" && standings.roster[1]=="1ST  PLAYER07");
        assert(standings.roster[7]=="8TH  PLAYER06" && standings.text[4]=="PLAYER07 - YOU PLACED 1ST");
        assert(standings.text[6]=="RETURN TO LOBBY" && menu.choose()==C::none);
        assert(menu.game_page(v).text[4]=="READY UP" && !menu.showing_results());
        // Two pairs crossed together. The last finisher was in the
        // third seat, so the highlight must move to the bottom right.
        race.seat=2; race.standings=0x67335811;
        menu.show_results(race);
        const auto teams=menu.game_page(v);
        assert(teams.seat==7 && teams.text[4]=="PLAYER02 - YOU PLACED 8TH");
        assert(teams.roster[2]=="3RD  PLAYER04" && teams.roster[3]=="3RD  PLAYER05");
        assert(teams.roster[4]=="5TH  PLAYER03" && teams.roster[7]=="8TH  PLAYER02");
        assert(menu.back() && menu.on_lobby() && !menu.showing_results());
        race.count=2; race.seat=0; race.standings=0x18;
        menu.show_results(race);
        auto pair=menu.game_page(v);
        assert(pair.text[0]=="1ST  PLAYER01" && pair.text[1]=="8TH  PLAYER00" && pair.seat==-1);
        assert(menu.back() && menu.on_lobby() && !menu.showing_results());
        race.standings=0x65432178;
        race.cpuDrivers=0x56743800;
        race.drop(1);
        menu.show_results(race);
        const auto solo=menu.game_page(v);
        assert(solo.standings && solo.seat==7 && solo.roster[0]=="1ST  CPU Von Clutch");
        assert(solo.roster[6]=="7TH  AI - PLAYER01" && solo.roster[7]=="8TH  PLAYER00");
        assert(menu.game_page(v).standings && menu.back() && !menu.showing_results());
        race.standings=0x87654321;
        menu.show_results(race);
        const auto winner=menu.game_page(v);
        assert(winner.standings && winner.seat==0 && winner.text[4]=="PLAYER00 - YOU PLACED 1ST");
        assert(winner.roster[1]=="2ND  AI - PLAYER01" && winner.roster[7]=="8TH  CPU Coco");
        assert(menu.choose()==C::none && menu.on_lobby() && !menu.showing_results());
        race.standings=0;
        menu.show_results(race);
        assert(menu.game_page(v).text[4]=="READY UP");
    }
    menu.close();
    b::publish({});
    cttr::prompts::tick();
    assert(!b::hideDiagram(ram.data(),diagram) && !menu.on_board());
    for (int i=0;i<3;i++) cttr::prompts::tick();
    assert(!b::handles(b::Input::shortcut) && !b::handles(b::Input::confirm));
    b::enabled=false;
}

// The race child has its own US multiplayer catalog, widget edits and
// virtual controllers. Ordinary local multiplayer must remain unchanged.
static void raceSetup(std::vector<std::uint8_t>& ram) {
    using namespace cttr::online;
    auto word=[&](unsigned at,unsigned n){ std::memcpy(&ram[at],&n,4); };
    auto entry=[](unsigned n){ return 0x511ce8+20*n; };
    for (unsigned i=0;i<66;i++) ram[entry(i)+4]=1;
    auto record=[&](unsigned n,unsigned addr,const char* name) {
        word(entry(n),addr);
        std::memcpy(&ram[addr],name,std::strlen(name)+1);
    };
    record(0,0x555558,"adventure1");
    record(24,0x555658,"speed_fast");
    record(27,0x555688,"crashtripod");
    assert(!openRaceCatalog(ram.data()) && ram[entry(0)+4]);
    record(50,0x5557b8,"vcsteamer");
    auto expected=ram;
    for (unsigned n=0;n<51;++n) expected[entry(n)+4]=0;
    assert(openRaceCatalog(ram.data()) && ram==expected);

    // Check both the short label and the longer guest label, which uses
    // scratch space in the widget. Drawing must restore the whole widget.
    auto label=[&](unsigned at,unsigned id,const char16_t* src,const char16_t* dst) {
        constexpr unsigned location=0x789000;
        word(at,0x574de0); word(at+8,id); word(at+0x6c,0x10204); word(at+0x8c,location);
        std::memcpy(&ram[location],src,(std::char_traits<char16_t>::length(src)+1)*2);
        const auto before=ram;
        auto& draw=cttr::prompts::draw;
        draw.begin(ram.data(),at);
        unsigned p;
        std::memcpy(&p,&ram[at+0x8c],4);
        assert(!std::memcmp(&ram[p],dst,(std::char_traits<char16_t>::length(dst)+1)*2));
        draw.end(ram.data());
        assert(before==ram);
    };
    label(0xebc0d0,0xdebb0f26,u"Level Selection",u"Level Selection");
    game=std::make_shared<Race>();
    game->mode=Mode::grandPrix;
    label(0xeb9630,0,u"Grand Prix",u"Host - Cup");
    game->mode=Mode::battle;
    label(0xebc0d0,0xdebb0f26,u"Level Selection",u"Host - Arena");
    label(0xed5e80,0xdebb0f26,u"Level Options",u"Host - Battle");
    game->mode=Mode::stunt;
    label(0xed5e80,0xdebb0f26,u"Level Options",u"Host - Time");
    game->mode=Mode::race;
    label(0xebc0d0,0xdebb0f26,u"Level Selection",u"Host - Track");
    label(0xed0e10,0xe8ed8787,u"PLAYER",u"HOST");
    label(0xed1760,0xe8ed8786,u"2P",u"GUEST");
    struct Pad { unsigned buttons=0; int axis=128; bool connected=true; } pads[2];
    constexpr unsigned cross=0x4000, cancel=0x1000;
    pads[1]={cross|0x80,0};
    setup.apply(pads,false);
    assert(pads[1].buttons==0 && pads[1].axis==128 && pads[1].connected);
    pads[0].buttons=cancel;
    setup.apply(pads,false);
    assert(!game->controlsOpen && !pads[0].buttons);
    game->host=true;
    pads[0].buttons=cancel;
    setup.apply(pads,false);
    assert(game->controlsOpen && !pads[0].buttons);
    game->controlsOpen=false;
    label(0xed5e80,0xdebb0f26,u"Level Options",u"Host - Laps");
    pads[0].buttons=0;
    pads[1].buttons=cross;
    setup.apply(pads,false);
    assert(!pads[1].buttons);
    pads[0].buttons=cancel;
    setup.apply(pads,false);
    assert(pads[0].buttons==cancel);

    assert(std::u16string_view(setup.observe(0,0,u"\xb9 Start Now"))==u" ");
    assert(!setup.observe(0,0,u"Start"));
    setup.observe(0xeb1b20,0xbabfdd3d,u"PRESS \xb9 TO JOIN");
    assert(game->stage==Race::loading);
    setup.apply(pads,false);
    assert(pads[0].buttons==cross && !pads[1].buttons);
    for (int i=0;i<9;++i) setup.apply(pads,false);
    setup.observe(0xeb2540,0xbabfdd3c,u"\xb9 READY");
    setup.apply(pads,false);
    assert(!pads[0].buttons && pads[1].buttons==cross);
    label(0xebd610,0xdebb0f26,u"Character Select",u" ");
    pads[0].buttons=0x20; pads[1].buttons=0x80;
    setup.apply(pads,false);
    assert(!pads[0].buttons && !pads[1].buttons);
    label(0xeb8970,0x2999f329,u"Proceed to game?",u" ");
    for (unsigned f=1;f<=82;++f) {
        setup.apply(pads,false);
        assert(!pads[1].buttons);
        if (f==28) assert(pads[0].buttons==0x20);
        if (f==60) assert(pads[0].buttons==cross);
    }
    assert(setup.committed);
    game->count=8;
    setup.finished=6;
    assert(std::u16string_view(setup.observe(0,0,u"\xb9 CONTINUE"))==u"FINISHED  6 / 8");
    setup.finished=8;
    game->mode=Mode::grandPrix;
    assert(std::u16string_view(setup.observe(0,0,u"CONTINUE"))==u"NEXT TRACK...");
    setup.leg=3;
    assert(std::u16string_view(setup.observe(0,0,u"\xb9 CONTINUE"))==u"FINAL STANDINGS...");
    setup={};
    game.reset();
}

// Optional local disc check. Sample both stages without loading a save.
static void checkGarage(const std::filesystem::path& path) {
    using namespace cttr;
    assert(machine::disc::image.open(path));
    std::set<std::vector<std::uint32_t>> drivers,cars;
    garage::Catalog catalog;
    std::set<std::vector<std::uint32_t>> panels;
    for (unsigned i=0;i<4;i++) {
        auto panel=catalog.modePanel(path,i);
        assert(panel && panel==catalog.modePanel(path,i));
        assert(std::count_if(panel->begin(),panel->end(),[](auto p){return (p>>24) && (p&0xffffff)==0xccff;})>200);
        panels.insert(*panel);
    }
    assert(panels.size()==4 && !catalog.modePanel(path,4));
    auto sample=[](const garage::Selection& selection) {
        assert(selection && selection.panel->size()==garage::panelSize*garage::panelSize);
        const auto& p=selection.model;
        auto image=garage::render(*p,128,0);
        assert(std::count_if(image.begin(),image.end(),[](auto v){return (v>>24)==128;})>500);
        assert(image!=garage::render(*p,128,1));
        return image;
    };
    for (unsigned i=0;i<8;i++) {
        auto driver=catalog.load(path,i,0,false);
        drivers.insert(sample(driver));
        // Check a second pose during the flourish and a complete
        // return to idle, with no accumulated turntable rotation.
        constexpr unsigned start[]={141,29,97,96,210,91,156,165};
        constexpr unsigned loop[]={71,55,93,67,110,79,56,65};
        const auto idle=garage::render(*driver.model,96,0);
        auto frame=[&](unsigned f) {return garage::render(*driver.model,96,(f+.5f)/30);};
        assert(idle!=frame(start[i]+loop[i]/2));
        assert(idle==frame(start[i]+loop[i]+15));
        assert(driver.panel==catalog.load(path,i,1,false).panel);
        for (unsigned j=0;j<3;j++) cars.insert(sample(catalog.load(path,i,j,true)));
        assert(driver.model==catalog.load(path,i,0,false).model);
    }
    assert(drivers.size()==8 && cars.size()==24);
    assert(!catalog.load(path,8,0,false) && !catalog.load(path,0,3,true));
    // Check the selector's actual glyphs, portrait hit boxes and arrows
    // with an eight-player room on both menu surfaces.
    for (bool board:{false,true}) {
        using C=quickmenu::Command;
        quickmenu::Menu menu;
        quickmenu::Values values;
        auto& room=values.lobby;
        assert(online::update(room,"GRID 00213004 7 0:0 100HOST 011A 021B 031C 041D 051E 061F 072SAM"));
        menu.open_lobby(board);
        menu.game_page(values);
        assert(menu.pick_row(5,1) && menu.choose()==C::none);
        auto show=[&] {
            glyph::Layout icons{};
            const auto& pick=menu.choice;
            values.preview=catalog.load(path,pick.driver,pick.car,pick.cars);
            auto sheet=menu.game_page(values,&icons);
            assert(sheet.active() && sheet.characterSelect==board && sheet.details.size()>=12);
            assert(icons[glyph::square].preview==values.preview.model);
            assert(icons[glyph::rightStick].panel==values.preview.panel);
            assert(sheet.details[2].text=="8");
        };
        show();
        const auto click=[&](int x,int y) {return menu.click_preview(x,y,1920,1080,16.f/9);};
        assert(click(board?513:651,board?336:368)==C::none);
        assert(menu.choice.driver==0 && !menu.choice.cars);
        show();
        assert(click(board?710:783,600)==C::none && menu.choice.cars);
        show();
        assert(click(board?924:935,board?608:555)==C::none && menu.choice.car==0);
        assert(click(board?484:632,board?608:555)==C::none && menu.choice.car==2);
        assert(click(board?710:783,600)==C::confirmPick && menu.on_lobby());
    }
}

static void checkModes(bool board) {
    using namespace cttr::online;
    using C=quickmenu::Command;
    quickmenu::Menu menu;
    quickmenu::Values v;
    auto& room=v.lobby;
    room.host=true;
    assert(update(room,"GRID 00213004 0 0:0 100HOST 110SAM - - - - - -"));
    menu.open_lobby(board);
    auto show=[&]{ return menu.game_page(v); };
    auto enter=[&] {
        assert(show().text[3].starts_with("GAME MODE - "));
        assert(menu.pick_row(3,1) && menu.choose()==C::none);
        auto page=show();
        assert(menu.choosing_mode() && page.modeSelect==board && page.details.size()==4);
        assert(page.details[0].text=="RACE" && page.details[1].text=="GRAND PRIX");
        assert(page.details[2].text=="BATTLE ARENA" && page.details[3].text=="STUNT ARENA");
        assert(menu.draftMode==room.mode);
    };
    enter();
    menu.move_mode(1,0);
    assert(menu.draftMode==Mode::grandPrix);
    menu.move(1);
    assert(menu.draftMode==Mode::stunt && show().details[3].color==0xffffcc00);
    assert(menu.back() && menu.on_lobby() && show().text[4]=="START RACE" && room.canStart());
    for (unsigned i:{3,2,1,0}) {
        enter();
        assert(menu.click_mode(0,0,1920,1080,16.f/9)==C::none);
        const int x=960+(i%2?1:-1)*(board?240:165);
        const int y=board?(i>=2?720:424):(i>=2?632:428);
        assert(menu.click_mode(x,y,1920,1080,16.f/9)==C::confirmMode);
        assert(menu.on_lobby() && menu.draftMode==Mode(i) && room.changeMode(menu.draftMode));
        assert(show().selected==4 && show().text[4]=="READY UP");
    }
    enter();
    room.match="11223344";
    assert(show().text[7]=="RACE SETUP" && !menu.choosing_mode() && !menu.pick_row(3,1));
    room.match.clear();
    room.host=false;
    room.slot=1;
    room.mode=Mode::battle;
    assert(show().text[3]=="GAME MODE - BATTLE ARENA" && !menu.pick_row(3,1));
    for (unsigned i=0;i<8;i++) { menu.move(1); assert(show().selected>=4); }
}

int main(int argc,char** argv) {
    for (bool board:{false,true}) checkModes(board);
    if (argc==2) checkGarage(argv[1]);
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

    // Both pause entry points use the same seven widgets. The connection
    // changes asynchronously while a row is highlighted.
    {
        quickmenu::Menu lobby;
        quickmenu::Values values;
        values.multiplayer=true;
        auto show=[&] {
            auto view=lobby.game_page(values);
            assert(view.active());
            for (const auto& text:view.text) assert(text.size()<=31);
            return view;
        };
        auto click=[&](int row,C expected=C::none) {
            assert(lobby.pick_row(row,1) && lobby.choose()==expected);
            return show();
        };
        lobby.open();
        assert(show().text[5].empty() && !lobby.pick_row(5,1));
        lobby.open_lobby();
        assert(show().text[0]=="HOST LOBBY" && !lobby.on_board() && !lobby.back());
        lobby.open(true);
        assert(show().text[2]=="MULTIPLAYER" && show().text[5]=="QUIT TO DESKTOP");
        assert(click(2).text[0]=="HOST LOBBY");
        values.lan=true;
        assert(click(2,C::network).text[2]=="NETWORK - LAN");
        values.lan=false;
        assert(click(2,C::network).text[2]=="NETWORK - ONLINE");
        assert(click(3,C::nickname).text[7]=="NAME SELECTION");
        assert(lobby.choose()==C::none && lobby.draftName=="A");
        lobby.move(1);
        assert(lobby.choose()==C::none && lobby.draftName=="AN");
        lobby.move(1);
        assert(lobby.choose()==C::none && lobby.draftName=="A");
        lobby.nameGrid.move(1,0);
        assert(lobby.choose()==C::none && lobby.draftName.empty());
        lobby.nameGrid.move(1,0);
        assert(lobby.choose()==C::none && lobby.draftName=="1");
        for (char c:std::string("RACER123")) lobby.type_name(c);
        assert(lobby.draftName=="1RACER12" && lobby.nameGrid.cell==38);
        assert(lobby.pick_name(1262,665,1920,1080,16.f/9));
        assert(lobby.choose()==C::saveName && lobby.on_lobby());
        show();
        click(0,C::hostRoom);
        values.lobby.phase=cttr::online::Phase::connecting;
        values.lobby.host=true;
        assert(show().text[7]=="CREATING LOBBY");
        click(0,C::leaveRoom);
        values.lobby={};
        assert(show().text[1]=="JOIN LOBBY");
        assert(click(1).text[0]=="(-)--- ----" && lobby.editing_digit());
        assert(click(0).text[5]=="ENTER ALL 8 DIGITS");
        click(2,C::pasteCode);
        assert(lobby.code.paste("0021 3004"));
        assert(click(3).text[0]=="(-)--- ----");
        for (int digit:{0,0,2,1,3,0,0,4}) lobby.code.type(digit);
        assert(click(0,C::joinRoom).text[7]=="MULTIPLAYER");
        assert(lobby.code.digits=="00213004" && lobby.on_lobby());
        values.lobby.phase=cttr::online::Phase::connecting;
        assert(show().text[7]=="JOINING LOBBY");
        lobby.retry_code("Room not found");
        assert(show().text[5]=="ROOM NOT FOUND" && lobby.code.digits=="00213004");
        click(0,C::joinRoom);
        assert(cttr::online::update(values.lobby,"GRID 00213004 1 0:0 100HOST 010SAM - - - - - -"));
        assert(show().text[7]=="ROOM 0021 3004   2/8" && show().roster[1]=="YOU SAM");
        {
            cttr::glyph::Layout layout{};
            assert(lobby.game_page(values,&layout).details.size()==8);
            values.lobby.members[1].country="ZZ";
            assert(lobby.game_page(values,&layout).details.size()==8);
            assert(layout[cttr::glyph::square].extra.empty());
            values.lobby.members[0].country="NL";
            auto flags=lobby.game_page(values,&layout);
            assert(flags.details.size()==9 && flags.details[0].text=="HOST OK");
            auto& strip=layout[cttr::glyph::square];
            assert(strip.extra[0].art=="flag_NL" && strip.extra[1].art.empty());
            auto sprite=cttr::glyph::Sprite(strip,false,256);
            auto from=sprite.pixels.begin()+256*192;
            assert(std::all_of(sprite.pixels.begin(),from,[](auto p){return p==0;}));
            assert(std::any_of(from,sprite.pixels.end(),[](auto p){return p!=0;}));
            values.lobby.members[0].country.clear();
        }
        click(4,C::ready);
        values.lobby.members[1].ready=true;
        assert(show().text[4]=="MARK NOT READY" && show().ready[1]);
        assert(click(5).text[2]=="MARK NOT READY");
        lobby.move(1);
        assert(lobby.choice.driver==1 && lobby.choose()==C::ready);
        values.lobby.members[1].ready=false;
        assert(show().text[2]=="< CORTEX >" && lobby.choose()==C::none);
        assert(show().text[2]=="< CAR 1 / 3 >");
        values.lobby.match="2ee06d40";
        assert(show().text[7]=="RACE SETUP" && lobby.on_lobby());
        values.lobby.reset();
        show();
        assert(!lobby.pick_row(2,1));
        assert(click(6).text[5]=="LEAVE LOBBY");
        click(4,C::copyCode);
        click(5,C::leaveRoom);
        values.lobby={};
        values.lobby.error="Host closed the room";
        assert(show().text[5]=="HOST CLOSED THE ROOM" && show().selected==0);
    }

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
    const auto arrows=g::directions({g::key("Up"),g::key("Left"),g::key("Down"),g::key("Right")});
    assert(arrows.group==g::Group::directions && arrows.extra.size()==3 && g::span(arrows)==1.f);
    assert(arrows.art=="keyboard_arrow_up" && arrows.extra[2].art=="keyboard_arrow_right");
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
            assert(pitch==128*4 || pitch==256*4 || pitch==cttr::garage::panelSize*4);
            pixels.resize((pitch/4)*(pitch/4));
            std::memcpy(pixels.data(),bytes,pixels.size()*4);
            ++uploads;
            return true;
        }
    } texture;
    unsigned stamp=0;
    g::Layout layout{};
    assert(g::textureId(0x493b84f4a0735939ull,64,64)==g::select);
    for (auto icon:{g::key("V"),g::key("R"),g::pad(Device::xbox,g::select)}) {
        layout[g::select]=icon;
        g::publish(layout);
        g::update(&texture,g::select,stamp);
        auto coverage=[](const auto& pixels) {
            return std::count_if(pixels.begin(),pixels.end(),[](auto p){return p!=0;});
        };
        auto full=coverage(g::Sprite(icon).pixels);
        auto small=coverage(texture.pixels);
        assert(full && small>full*.22 && small<full*.28);
    }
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
    multiplayerBoard(ram);
    raceSetup(ram);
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
