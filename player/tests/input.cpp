#include "native/orbit.hpp"
#include "native/prompts.hpp"
#include "player/host/race.hpp"
#include <cassert>
#include <fstream>
#include <vector>

using namespace cttr::input;
int main(int argc,char** argv) {
    std::vector<unsigned char> ram(0x860000);
    auto place=[&](unsigned at,const char* text) {
        std::memset(ram.data()+at,0,80);
        std::memcpy(ram.data()+at,text,std::strlen(text));
    };
    Level state;
    place(0x79d2f0,"art/levels/onfoot_midway/track_english.p3d");
    assert(state.read(ram.data())==Mode::foot);
    place(0x79d2f0,"");
    place(0x79b770,"art/levels/adventure1/track_english.p3d");
    assert(state.read(ram.data())==Mode::race);
    for (auto theme:{"adventure","dino","egypt","fairy","solar"}) {
        for (auto id:{"1","2","3"}) for (auto variant:{"","_TS"}) {
            auto path=std::string("art/levels/")+theme+id+"/track_english"+variant;
            place(0x79b770,(path+".p3d").c_str());
            assert(state.read(ram.data())==Mode::race);
            place(0x79b770,(path+"_low_poly.p3d").c_str());
            assert(state.read(ram.data())==Mode::splitRace);
        }
    }
    place(0x79b770,"art/levels/solar_arena/track_english.p3d");
    assert(state.read(ram.data())==Mode::race);
    place(0x79b770,"art/levels/adventure_arena/track_english_low_poly.p3d");
    assert(state.read(ram.data())==Mode::splitRace && driving(Mode::splitRace));
    place(0x79b770,"art/levels/bonus1_arena/track_english_low_poly.p3d");
    assert(state.read(ram.data())==Mode::splitRace);
    place(0x79b770,"art/levels/fairy_A_arena/track_english.p3d");
    assert(state.read(ram.data())==Mode::race);
    place(0x79b770,"art/levels/solar_arena/track_other.p3d");
    assert(state.read(ram.data())==Mode::menus);
    place(0x79b770,"art/levels/onfoot_adventure/track_english.p3d");
    for(int i=0;i<12;++i) state.read(ram.data());
    assert(state.read(ram.data())==Mode::foot);

    // Windowed legacy layouts also need level detection for native shortcuts.
    cttr::input::update(ram.data(),true);
    assert(current==Mode::foot);
    current=Mode::menus;
    Mouse mouse;
    auto sample=[&](int f){mouse.sample(f,2.4,.28,3);};
    mouse.move(4,0);
    mouse.move(6,0);
    sample(1);
    assert(mouse.x==68 && mouse.y==128);
    sample(2);
    assert(mouse.x==68);
    sample(3);
    assert(mouse.x==128 && mouse.y==128);
    mouse.move(50,-50);
    sample(4);
    assert(mouse.x+mouse.y==256 && mouse.x>0);
    mouse.move(-20,10);
    mouse.reset();
    sample(5);
    assert(mouse.x==128 && mouse.y==128);
    mouse.move(10000,0);
    sample(10);
    assert(mouse.x==0);
    sample(1); // earlier savestate
    assert(mouse.x==128);

    using namespace cttr::prompts;
    constexpr unsigned at=0x710000,widget=0x700000;
    auto word=[&](unsigned addr,unsigned value){std::memcpy(&ram[addr],&value,4);};
    constexpr unsigned roster=0x620000,ai=0x630000,player=0x640000;
    constexpr unsigned clash=0x650000,role=0x660000;
    word(0x50d8f0,roster); word(roster+0x190,2);
    word(roster+0x10,ai); word(roster+0x14,player);
    word(ai,0x53ad10); word(player,0x53ad10); word(player+0x18,1);
    word(player+0xf4,clash); word(player+0x14,role);
    for(unsigned phase:{4u,6u,7u}) {
        word(clash+0x48,phase);
        word(role+0x24,1); assert(playerRaceState(ram.data()).gunner);
        word(role+0x24,0); assert(!playerRaceState(ram.data()).gunner);
    }
    word(role+0x24,1); word(clash+0x48,0); assert(!playerRaceState(ram.data()).gunner);
    constexpr unsigned car=0x670000,turret=0x680000;
    word(clash+0x48,4); word(player+0x1c,car); word(car+0x20c,turret);
    word(turret+0x24,player); word(turret+0x28,car);
    TurretMouse aim;
    gunnerActive=true;
    aim.move(10,-6,2.4,0);
    aim.move(15,-4,2.4,0);
    unsigned dx=0,dy=0;
    aim.apply(ram.data(),turret+0x1000,dx,false);
    assert(dx==0 && !aim.pitchTest(ram.data(),turret+0x1000,0));
    assert(aim.pitchTest(ram.data(),turret,0));
    aim.apply(ram.data(),turret,dx,false);
    aim.apply(ram.data(),turret,dy,true);
    assert(std::abs(std::bit_cast<float>(dx)-.060f)<1e-6f);
    assert(std::abs(std::bit_cast<float>(dy)-.024f)<1e-6f);
    assert(!aim.pitchTest(ram.data(),turret,0));
    assert(!aim.yaw && !aim.pitch);
    aim.move(25,-10,2.4,3);
    aim.apply(ram.data(),turret,dx,false);
    aim.apply(ram.data(),turret,dy,true);
    assert(std::abs(std::bit_cast<float>(dx)+.060f)<1e-6f);
    assert(std::abs(std::bit_cast<float>(dy)+.024f)<1e-6f);
    // Resting the mouse suppresses drift and idle recentering. Other
    // turrets and a deliberate switch back to the stick retain pad aim.
    const unsigned pad=std::bit_cast<unsigned>(.125f);
    word(turret+0xfc,std::bit_cast<unsigned>(1.f));
    aim.stick(133,125);
    dx=pad;
    aim.apply(ram.data(),turret+0x1000,dx,false);
    assert(dx==pad && aim.pitchTest(ram.data(),turret+0x1000,pad)==pad);
    aim.apply(ram.data(),turret,dx,false);
    assert(!dx && !aim.pitchTest(ram.data(),turret,pad));
    assert(!ram[turret+0xff] && !ram[turret+0xfe]);
    aim.move(1,1,2.4,0);
    aim.stick(128,200);
    dx=pad;
    aim.apply(ram.data(),turret,dx,false);
    assert(dx==pad && aim.pitchTest(ram.data(),turret,pad)==pad && !aim.yaw && !aim.pitch);
    aim.move(1,1,2.4,0);
    aim.release();
    assert(!aim.active && !aim.yaw && !aim.pitch);
    // Drop targeting subtracts the stick delta from distance. Up places
    // farther away, down comes closer and a stationary mouse holds still.
    for (int invert:{0,2}) {
        aim.move(0,-100,2.4,invert);
        aim.apply(ram.data(),turret,dy,true,true);
        const float range=std::bit_cast<float>(dy);
        assert(invert ? range>7 : range<-7);
        aim.apply(ram.data(),turret,dy,true,true);
        assert(std::bit_cast<float>(dy)==0);
        aim.move(0,100,2.4,invert);
        aim.apply(ram.data(),turret,dy,true,true);
        assert(std::bit_cast<float>(dy)==-range);
    }

    // Battle can pair two humans with different partners. Exercise the
    // real input packet and ensure a guest aims independently of seat one.
    constexpr unsigned otherCar=car+0x1000, otherTurret=turret+0x1000;
    constexpr unsigned otherRole=role+0x1000;
    word(ai+0x18,1); word(ai+0x14,otherRole); word(ai+0xf4,clash);
    word(ai+0x1c,otherCar); word(otherCar+0x20c,otherTurret);
    word(otherTurret+0x24,ai); word(otherTurret+0x28,otherCar);
    localSeat=1;
    assert(localRaceState(ram.data()).gunner && !playerRaceState(ram.data()).gunner);
    assert(!playerRaceState(ram.data(),turret,0).gunner && !playerRaceState(ram.data(),turret,2).gunner);
    word(otherRole+0x24,1);
    constexpr std::uint64_t fire=0x80808080ffff0200ull;
    constexpr std::uint64_t analog=0x80808080ff470300ull;
    TurretMouse hostAim;
    hostAim.move(-42,65,2.4,0);
    aim.move(16,-12,2.4,0);
    cttr::online::Race host,guest;
    guest.seat=1;
    host.local.push({hostAim.sample(fire),0});
    guest.local.push({aim.sample(analog),0});
    assert(!aim.yaw && !aim.pitch && !hostAim.yaw && !hostAim.pitch);
    assert(host.receive(guest.message("12345678",0),"12345678"));
    assert(guest.receive(host.message("12345678",0),"12345678"));
    cttr::online::Pads hostPads{},guestPads{};
    assert(host.gather(0,hostPads) && guest.gather(0,guestPads) && hostPads==guestPads);
    // Local gunner input can be disabled or already queued for a later
    // sample. Only the shared axes govern this update on either peer.
    gunnerActive=false;
    aim.move(40,50,2.4,0);
    for (unsigned i:{0u,1u}) {
        localSeat=i;
        auto& pending=i?aim:hostAim;
        auto& pads=i?guestPads:hostPads;
        pads[2]=0x8080808000000000ull;
        pending.replay(pads);
        assert(pads[0]==fire && pads[1]==analog && pads[2]==0x8080808000000000ull);
        pending.apply(ram.data(),otherTurret,dx,false);
        pending.apply(ram.data(),otherTurret,dy,true);
        assert(std::abs(std::bit_cast<float>(dx)+.1008f)<1e-6f);
        assert(std::abs(std::bit_cast<float>(dy)+.156f)<1e-6f);
        assert(pending.pitchTest(ram.data(),turret,0));
        pending.apply(ram.data(),turret,dx,false);
        pending.apply(ram.data(),turret,dy,true,true);
        assert(std::abs(std::bit_cast<float>(dx)-.0384f)<1e-6f);
        assert(std::abs(std::bit_cast<float>(dy)+.0288f*47/1.570796327f)<1e-6f);
        assert(!pending.pitchTest(ram.data(),turret,pad));
        pending.apply(ram.data(),turret,dx,false);
        assert(dx==0);
        pending.replay(pads);
        assert(pending.pitchTest(ram.data(),turret,pad)==pad);
    }
    assert(aim.yaw && aim.pitch);
    // A seat near the end of the grid keeps its identity with holes,
    // including role changes and switching back to analog controls.
    word(roster+0x190,8); word(roster+0x14,0); word(roster+0x10+4*7,player);
    localSeat=7;
    gunnerActive=true;
    assert(localRaceState(ram.data()).gunner);
    cttr::online::Pads last{};
    last[7]=aim.sample(fire);
    aim.replay(last);
    assert(last[7]==fire && aim.pitchTest(ram.data(),turret,0));
    word(role+0x24,0);
    assert(!localRaceState(ram.data()).gunner && !aim.pitchTest(ram.data(),turret,0));
    word(role+0x24,1);
    constexpr std::uint64_t bothAnalog=0x1870a39542470300ull;
    assert(aim.sample(bothAnalog)==bothAnalog && !aim.active);
    gunnerActive=false;
    word(roster+0x190,2); word(roster+0x14,player);
    localSeat=firstHuman;
    word(ai+0x18,0);
    word(player+0xf4,0xfffffff0); assert(!playerRaceState(ram.data()).gunner);
    word(widget,0x574de0); word(widget+0x8c,at);
    auto check=[&](std::u16string src,std::u16string expected) {
        size_t bytes=(src.size()+1)*2;
        std::memcpy(&ram[at],src.c_str(),bytes);
        ram[at+bytes]=99;
        std::array<unsigned char,0x100> before;
        std::memcpy(before.data(),&ram[widget],before.size());
        draw.begin(ram.data(),widget);
        unsigned address;
        std::memcpy(&address,&ram[widget+0x8c],4);
        assert(address==(expected.size()>src.size()?widget+0x10:at));
        assert(!std::memcmp(&ram[address],expected.c_str(),(expected.size()+1)*2));
        assert(ram[at+bytes]==99);
        draw.end(ram.data());
        assert(!std::memcmp(before.data(),&ram[widget],before.size()));
        assert(!std::memcmp(&ram[at],src.c_str(),bytes) && ram[at+bytes]==99);
    };
    publish({"Space","Left Ctrl","E","Left Mouse"});
    check(u"Press \xb9 to Jump.",u"Space to Jump.");
    check(u"Press \xbc to Spin Attack.",u"LMB to Spin Attack.");
    check(u"Press \xbb to talk.",u"Press E to talk.");
    check(u"Press \xb9, \xba to do a Body Slam.",u"Space, Ctrl do a Body Slam.");
    check(u"\xb9 SELECT",u"Space OK");
    check(u"\xb9",u"Space");
    check(u"\xbc",u"LMB");
    check(u"\xba",u"Ctrl");
    publish({"A","B","Y","X"});
    check(u"\xb9 SELECT",u"A SELECT");
    publish({"Space","Left Ctrl","E","Left Mouse"});
    word(widget+0x6c,0x30204); // retain an active animation matrix
    check(u"\xb9",u"\xb9");
    word(widget+0x6c,0);
    publish({});
    check(u"\xb9",u"\xb9");
    interactive=true;
    constexpr unsigned font=0x720000;
    word(widget+0x84,font);
    check(u"\xb9 SELECT",u"\xb9 SELECT"); // unknown font
    word(font,0x57e648); word(font+8,0x94371965); word(font+12,0xc5d52508);
    check(u"\xb9 SELECT",u"\xb9  SELECT");
    check(u"SELECT\xb9",u"SELECT  \xb9");
    check(u"\xb9  SELECT",u"\xb9  SELECT");
    check(u"Press \xb9, \xba.",u"Press  \xb9,  \xba.");
    check(u"\xb3 BACK ",u"\xb3  BACK ");
    word(widget+0x6c,0x30204);
    check(u"\xb9 SELECT",u"\xb9 SELECT");
    word(widget+0x6c,0); word(widget+0x84,0);
    interactive=false;
    using namespace cttr::pause;
    assert(hit(640,206,1280,720,16.f/9)==0);
    assert(hit(1280,494,2560,720,16.f/9)==6);
    assert(hit(129,206,1280,720,16.f/9)<0);
    // First draw during the opening fade. Neither a published pause
    // page nor the end-of-transition text color is available yet.
    assert(!page);
    word(widget+8,0xf493de3a);
    word(widget+12,0xec5fd445);
    word(widget+0x50,0x33aa70aa);
    check(u"PREFERENCES",u"PREFERENCES"); // no interactive window
    interactive=true;
    check(u"PREFERENCES",u"SETTINGS");
    word(widget+12,0);
    check(u"PREFERENCES",u"PREFERENCES"); // same text on another screen
    assert(!page);
    for(auto name:{u"PAUSE",u"Continue",u"Restart",u"MISSIONS",u"SOUND",u"SAVE GAME",u"PREFERENCES",u"Main Menu"})
        observe(name,name==std::u16string_view(u"Continue")?0xffffcc00u:
            name==std::u16string_view(u"Restart")?0xff362134u:0xffaa70aau);
    cttr::pause::tick();
    assert(page==0x7d1);
    RootCursor cursor;
    assert(!cursor.step(0x7d5,1) && !cursor.step(0x7d6,1) && multiplayerFocus);
    assert(!cursor.step(0x7d6,0));
    assert(cursor.step(0x7d6,1) && !multiplayerFocus && cursor.step(0x7d6,1));
    assert(!cursor.step(0x7d6,0) && cursor.step(0x7d6,-1) && multiplayerFocus);
    assert(!cursor.step(0,0) && !multiplayerFocus);
    for (int i=0;i<8;i++) assert(rootHit(960,307+63*i,1920,1080,16.f/9)==i);
    interactive=true;
    word(widget+0x50,0xffaa70aa);
    check(u"PREFERENCES",u"SETTINGS");
    word(widget+0x50,0xffff8800);
    check(u"PREFERENCES",u"PREFERENCES");
    check(u"BACK \xb3",u"BACK \xb3");
    assert(backHint);
    interactive=false;
    Pointer pointer;
    pointer.click(1,page,0);
    assert(pointer.sample(page,0)==Action::none);
    pointer.click(3,page,0);
    assert(pointer.sample(page,0)==Action::down);
    assert(pointer.sample(page,3)==Action::none);
    assert(pointer.sample(0x7d3,7)==Action::down);
    assert(pointer.sample(0x7d4,14)==Action::confirm);
    assert(pointer.sample(0x7d4,18)==Action::none);
    pointer.click(4,page,20);
    assert(pointer.sample(0,21)==Action::none);
    assert(pointer.sample(page,22)==Action::none);
    if(argc==2) {
        // Check the actual US widget layout and the restoration of every
        // edited byte against a throwaway Midway replay.
        std::vector<unsigned char> captured(0x2000000);
        std::ifstream dump(argv[1],std::ios::binary);
        assert(dump.read(reinterpret_cast<char*>(captured.data()),captured.size()));
        publish({"Space","Left Ctrl","E","Left Mouse"});
        auto before=captured;
        unsigned widgets=0;
        for(unsigned addr=0x700000;addr<=0x1ffff00;addr+=4) {
            unsigned type=0;
            std::memcpy(&type,&captured[addr],4);
            if(type!=0x574de0) continue;
            draw.begin(captured.data(),addr);
            if(draw.bytes || draw.edit.widget) ++widgets;
            draw.end(captured.data());
        }
        assert(widgets && before==captured);
        std::printf("%u loaded prompts substituted and restored\n",widgets);
    }
    publish({});
    check(u"Press \xbc to Spin Attack.",u"Press \xbc to Spin Attack.");

    current=Mode::foot;
    Orbit camera;
    word(widget,0x557dc0);
    auto f=[](float v){return std::bit_cast<unsigned>(v);};
    auto get=[&](unsigned off){float v;std::memcpy(&v,&ram[widget+off],4);return v;};
    word(widget+0x1dc,f(0));word(widget+0x1d8,f(1.2f));
    unsigned radius=f(12);
    camera.follow=false; camera.distance=125; camera.fov=10;
    camera.move(1,1,2.4,3);
    camera.apply(ram.data(),widget,radius);
    assert(radius==f(15) && std::abs(get(0x1dc)+.0024f)<1e-6f);
    assert(std::abs(std::bit_cast<float>(camera.lens(f(1)))-1.174533f)<1e-5f);
    assert(std::abs(std::bit_cast<float>(camera.damping(widget,f(.217f)))-.065f)<1e-6f);
    assert(camera.damping(widget,f(.03f))==f(.03f));
    for(int i=0;i<4;++i) camera.tick();
    float eased=std::bit_cast<float>(camera.damping(widget,f(.217f)));
    assert(eased>.065f && eased<.217f);
    word(widget+0x1dc,f(.25f));
    camera.apply(ram.data(),widget,radius);
    assert(std::abs(get(0x1dc)+.0024f)<1e-6f);
    camera.release();
    word(widget+0x1dc,f(.25f));
    camera.apply(ram.data(),widget,radius);
    assert(get(0x1dc)==.25f);
    word(widget+0x1d8,f(1.2f));
    camera.distance=100;
    for(int i=0;i<16;++i) {
        camera.move(25,0,2.4,0);
        camera.apply(ram.data(),widget,radius);
        if(i>=7) assert(std::abs(get(0x1d8)-.90f)<1e-5f);
    }
    camera.release();
    word(widget+0x1d8,f(1.2f));
    camera.move(25,10,2.4,0);
    camera.apply(ram.data(),widget,radius);
    assert(std::abs(get(0x1d8)-1.224f)<1e-5f);
    camera.release();
    word(widget+0x1d8,f(1.2f));
    camera.move(1,0,2.4,0);
    camera.apply(ram.data(),widget,radius);
    const float nudged=get(0x1d8);
    assert(nudged>1.199f && nudged<=1.2f);
    for(int i=0;i<12;++i) camera.apply(ram.data(),widget,radius);
    assert(get(0x1d8)==nudged);
}
