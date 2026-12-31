#include "lobby.hpp"
#include "../../native/arena_results.hpp"
#include <map>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "race_window.hpp"
#include <fstream>
#include <iterator>
#include <vector>
#endif
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>

using namespace cttr::online;
using namespace std::chrono_literals;

static Status waitFor(Client& client,auto condition) {
    auto limit=std::chrono::steady_clock::now()+15s;
    while (true) {
        auto state=client.status();
        if (condition(state)) return state;
        if (std::chrono::steady_clock::now()>limit) {
            std::fprintf(stderr,"Timeout, phase %d, error %s\n",int(state.phase),state.error.c_str());
            std::abort();
        }
        std::this_thread::sleep_for(10ms);
    }
}

// The two cameras credited four CPU drivers differently on track two.
// Replay the captured payouts through the same intermission as the game.
static void checkPayouts(Race& game,unsigned leg) {
    auto& local=game.cup[leg-1];
    local.awards={50,100,800,1000,600,300,400,200};
    local.bonuses={40,20,100,60,60,40,100,60};
    if (leg==2) {
        std::swap(local.awards[5],local.awards[6]);
        if (game.host) local.bonuses={60,120,120,120,80,100,80,0};
        else local.bonuses={60,120,80,120,100,100,60,20};
    }
    if (leg==3) {
        local.awards={100,1000,400,800,50,600,300,200};
        local.bonuses={80,60,20,20,20,60,20,40};
        if (!game.host) local.bonuses[0]+=100; // also exercise a disputed human score
    }
    std::map<unsigned,unsigned> memory{{0x611860,0x54cce8},{0x611868,0x60da70}};
    for (unsigned i=0;i<capacity;++i) {
        local.totals[i]=(leg==1?0:game.cup[leg-2].totals[i])+local.awards[i]+local.bonuses[i];
        memory[0x611870+4*i]=local.totals[i];
        memory[0x611890+4*i]=local.awards[i];
        memory[0x6118b0+4*i]=local.bonuses[i];
    }
    const auto deadline=std::chrono::steady_clock::now()+8s;
    auto wait=[&](auto ready) {
        while (!ready()) {
            if (game.reason || std::chrono::steady_clock::now()>=deadline) return false;
            std::this_thread::sleep_for(1ms);
        }
        return true;
    };
    assert(synchronizeCup(game,leg,local,wait,[&](unsigned p,unsigned v) {
        assert(!game.host && p>=0x611870 && p<0x6118d0 && !(p%4));
        memory.at(p)=v;
    }));
    CupRound panel;
    assert(cupPlaces(game.count,[&](unsigned p){return memory.at(p);},&panel)==local.ranks(game.count));
    assert(panel.totals==local.totals && panel.awards==local.awards && panel.bonuses==local.bonuses);
    if (leg==2) {
        const std::array<unsigned,capacity> expected{200,340,1820,2180,1340,840,880,460};
        assert(panel.totals==expected);
    }
    if (leg==3) {
        const std::array<unsigned,capacity> expected{380,1400,2240,3000,1410,1500,1200,700};
        assert(panel.totals==expected && panel.ranks(2)==0x58);
    }
    game.roundsPosted=leg;
}

// Explicit opt-in. The normal CTest run is offline, with no server dependency.
static void integration(const char* server) {
    Client clients[capacity+1];
    const auto room=[](const Status& s){return s.phase==Phase::room;};
    auto& host=clients[0];
    host.connect(server,"","SPEEDY");
    auto initial=waitFor(host,room);
    assert(initial.host && initial.size()==1 && validCode(initial.code) && !initial.canStart());
    assert(initial.mode==Mode::race);
    host.chooseMode(Mode::grandPrix);
    waitFor(host,[](const Status& s){return s.mode==Mode::grandPrix;});
    auto& extra=clients[8];
    extra.connect(server,initial.code,"SPEEDY");
    waitFor(extra,[](const Status& s){return s.error=="Nickname already in room";});
    for (unsigned i=1;i<capacity;i++) {
        auto& client=clients[i];
        client.connect(server,initial.code,"CAR"+std::to_string(i));
        const auto joined=waitFor(client,room);
        assert(!joined.host && joined.slot==i && joined.members[i].driver==i);
        assert(joined.mode==Mode::grandPrix);
        client.chooseMode(Mode::stunt);
    }
    extra.connect(server,initial.code);
    waitFor(extra,[](const Status& s){return s.error=="Room is full";});
    for (unsigned i=0;i<capacity;i++) {
        auto& client=clients[i];
        client.pick((i+1)%capacity,1);
        waitFor(client,[i](const Status& s){return s.members[i].driver==(i+1)%capacity && s.members[i].car==1;});
        client.toggle();
    }
    assert(waitFor(host,[](const Status& s){return s.canStart();}).mode==Mode::grandPrix);
    for (auto mode:{Mode::battle,Mode::stunt,Mode::race,Mode::grandPrix}) {
        host.chooseMode(mode);
        for (unsigned i=0;i<capacity;++i) {
            const auto s=waitFor(clients[i],[mode](const Status& s){return s.mode==mode;});
            assert(!s.ready() && !s.canStart() && s.members[i].car==1);
            clients[i].toggle();
        }
        waitFor(host,[](const Status& s){return s.canStart();});
    }
    std::shared_ptr<Race> links[capacity];
    std::string match;
    auto launch=[&] {
        host.start();
        const auto started=waitFor(host,[](const Status& s){return !s.match.empty();});
        assert(started.match!=match);
        match=started.match;
        for (unsigned i=0;i<capacity;i++) {
            const auto state=waitFor(clients[i],[&](const Status& s){return s.match==match;});
            auto next=clients[i].race();
            assert(next && next!=links[i] && next->seat==i && next->count==capacity);
            assert(!next->standings && !next->acknowledgements && !next->roundsPosted && !next->local.count);
            clients[i].chooseMode(Mode::battle);
            assert(next->mode==Mode::grandPrix && !state.canChooseMode());
            for (unsigned j=0;j<capacity;++j)
                assert(next->racers[j].name==state.members[j].name && next->racers[j].car==1);
            links[i]=next;
        }
    };
    // Exercise the ordered markers and final acknowledgements twice on the
    // real transport, with no disc, game processes or simulated lap data.
    for (unsigned cup=0;cup<2;++cup) {
        launch();
        for (unsigned tick=0;tick<153;tick++) {
            const auto n=links[0]->local.count.load();
            const bool boundary=tick%51==50;
            auto& pose=links[0]->poses[n%Stream::size];
            for (unsigned i=0;i<capacity;i++) {
                for (unsigned j=0;j<3;j++) {
                    pose.values[i*GridPose::stride+j*4]=std::bit_cast<unsigned>(1.f);
                    pose.values[i*GridPose::stride+12+j*4]=std::bit_cast<unsigned>(1.f);
                }
                pose.clashes[i]=static_cast<unsigned char>((n%4)*16+1+(i+1)%capacity);
                pose.values[i*GridPose::stride+9]=std::bit_cast<unsigned>(float(n+i));
            }
            pose.present=true;
            for (unsigned i=0;i<capacity;i++) {
                const Input sample{0x100000000ull*(i+1)+n,boundary?0:n};
                links[i]->local.push(!i && boundary?Race::cupBreak:sample);
            }
            auto until=std::chrono::steady_clock::now()+4s;
            for (auto& r:links) {
                Pads pads;
                while (!r->gather(n,pads)) {
                    assert(!r->reason && std::chrono::steady_clock::now()<until);
                    std::this_thread::sleep_for(2ms);
                }
                assert(r->poses[n%Stream::size].values==pose.values);
                assert(r->poses[n%Stream::size].clashes==pose.clashes);
                assert(r->betweenTracks(n)==boundary);
                for (unsigned j=0;j<capacity;++j) assert(pads[j]==(!j && boundary?0:0x100000000ull*(j+1)+n));
            }
            if (boundary) {
                const unsigned leg=tick/51+1;
                std::thread peers[capacity];
                for (unsigned i=0;i<capacity;++i) peers[i]=std::thread(checkPayouts,std::ref(*links[i]),leg);
                for (auto& peer:peers) peer.join();
                for (auto& r:links) {
                    assert(r->cup[leg-1].totals==links[0]->cup[leg-1].totals);
                    for (unsigned part=1;part<=Race::cupParts;++part) {
                        Pads pads{};
                        assert(r->gather(n+part,pads) && pads==Pads{});
                    }
                }
            }
            std::this_thread::sleep_for(25ms);
        }
        // Check a tie, then the actual cumulative order from the replay.
        const auto results=cup?links[0]->cup.back().ranks(capacity):0x18765431u;
        if (cup) assert(results==0x76341258u);
        links[0]->publishFinish(results);
        for (unsigned i=1;i<capacity;++i) {
            const auto until=std::chrono::steady_clock::now()+8s;
            while (!links[i]->standings.load()) {
                assert(!links[i]->reason && std::chrono::steady_clock::now()<until);
                std::this_thread::sleep_for(2ms);
            }
            assert(links[i]->standings==results && !links[0]->confirmed());
            links[i]->publishFinish(results);
        }
        const auto until=std::chrono::steady_clock::now()+8s;
        while (!links[0]->confirmed()) {
            assert(!links[0]->reason && std::chrono::steady_clock::now()<until);
            std::this_thread::sleep_for(2ms);
        }
        links[0]->end();
        for (unsigned i=0;i<capacity;++i) {
            auto after=waitFor(clients[i],[](const Status& s){return s.match.empty() && !s.ready();});
            assert(after.size()==capacity && after.code==initial.code && after.slot==i);
            assert(after.mode==Mode::grandPrix);
            for (unsigned j=0;j<capacity;++j) {
                const auto& m=after.members[j];
                assert(!m.ready && m.name==links[i]->racers[j].name && m.driver==(j+1)%capacity && m.car==1);
            }
        }
        for (unsigned i=0;i<capacity;++i) clients[i].toggle();
        waitFor(host,[](const Status& s){return s.canStart();});
    }
    std::puts("All eight clients agreed on totals 380 1400 2240 3000 1410 1500 1200 700.");
    std::puts("Eight acknowledged standings, same-room return and eight-seat rematch passed.");
    launch();
    clients[7].stopRace();
    assert(!links[7]->reason && !links[0]->reason);
    // Drop a middle seat before sending any inputs. The following
    // players' assigned seats and queued controller samples must not move.
    clients[4].leave();
    for (unsigned i=0;i<capacity;i++) if (i!=4) {
        waitFor(clients[i],[&](const Status& s){return s.match==match && s.size()==7 && !s.members[4];});
        assert(links[i]->activeCount()==7 && !links[i]->active(4) && links[i]->seat==i);
        links[i]->local.push({0x4000+i,123});
    }
    for (unsigned i=0;i<capacity;i++) if (i!=4) {
        Pads pads{};
        waitFor(clients[i],[&](const Status&){return links[i]->gather(0,pads);});
        for (unsigned j=0;j<capacity;++j) assert(pads[j]==(j==4?0x8080808000000000ull:0x4000+j));
    }
    host.stopRace();
    for (unsigned i=0;i<capacity;i++) if (i!=4)
        waitFor(clients[i],[](const Status& s){return s.match.empty() && s.size()==7 && !s.ready();});
    for (unsigned i=0;i<capacity;i++) if (i!=4) clients[i].toggle();
    waitFor(host,[](const Status& s){return s.canStart();});
    host.start();
    waitFor(clients[7],[](const Status& s){return !s.match.empty();});
    auto last=clients[7].race();
    assert(last && last->count==7 && last->seat==6 && std::string(last->racers[6].name)=="CAR7");
    for (unsigned i=1;i<capacity;i++) if (i!=4) clients[i].leave();
    waitFor(host,[](const Status& s){return !s.match.empty() && s.size()==1;});
    auto solo=host.race();
    assert(solo && solo->activeCount()==1 && !solo->reason);
    solo->local.push({0x4000,42});
    Pads pads{};
    assert(solo->gather(0,pads) && pads[0]==0x4000);
    solo->publishFinish(1);
    assert(solo->confirmed());
    solo->end();
    waitFor(host,[](const Status& s){return s.match.empty() && !s.ready();});
    clients[7].connect(server,initial.code,"CAR7");
    waitFor(clients[7],room);
    host.leave();
    waitFor(clients[7],[](const Status& s){return s.error=="Host closed the room";});
    std::puts("Host-only cancel, guest departure, seven-seat restart and solo finish passed.");
}

#ifdef _WIN32
static void checkCup(const Race& game) {
    assert(game.roundsPosted.load()==game.cup.size());
    std::array<unsigned,capacity> total{};
    for (const auto& event:game.cup) {
        assert(Race::validPlaces(event.places,game.count,game.departed.load()));
        for (unsigned i=0;i<game.count;++i)
            if (game.active(i)) assert((event.lapMask[i]&0xe)==0xe); // laps 1, 2 and 3
        for (unsigned i=0;i<capacity;++i) {
            assert(event.awards[i]);
            total[i]+=event.awards[i]+event.bonuses[i];
            assert(total[i]==event.totals[i]);
        }
    }
    for (unsigned i=0;i<game.count;++i) {
        unsigned rank=1;
        for (auto score:total) rank+=score>total[i];
        assert(rank==Race::place(game.standings,i));
    }
}

constexpr const char* names[]={"ALEX","MILO","RILEY","DANI","AVA","FINN","JAMIE","SAM"};

enum class MouseTest { off, turret, ground };
static void battleMouse(const std::filesystem::path& profile,unsigned seat,MouseTest test,std::wstring& options) {
    // Both seats start as gunners in separate teams. Leave --press behind
    // after setup so the window's real input path can supply the buttons.
    if (!seat) {
        options+=L" --press 4700:cross:6 --press 4800:down:6 --press 4840:right:6";
        if (test==MouseTest::ground)
            options+=L" --press 4876:right:6 --press 4912:right:6 --press 4948:right:6";
        options+=L" --press 5020:cross:6 --press 5210:cross:6 --press 5390:cross:6";
    }
    options+=L" --frame-at 4990 --frame-at 7110 --frame-at 7200 --frame-at 7390 --frame-at 7530";
    const auto controls=profile/"controls",script=controls/"aim.txt";
    assert(std::filesystem::create_directory(controls));
    const int direction=seat?-1:1;
    std::ofstream out(script);
    out<<"6900 motion 0 x "<<direction*5<<" 30\n"
       <<"6960 motion 0 y "<<direction*-6<<" 32\n"
       <<"7040 motion 0 y "<<direction*7<<" 45\n"
       <<"7130 motion 0 x "<<direction*-4<<" 30\n"
       <<"7200 key 0 LMB 60\n"
       <<"7330 motion 0 x "<<direction*6<<" 36\n"
       <<"7420 motion 0 y "<<direction*-5<<" 32\n"
       <<"7540 motion 0 y "<<direction*6<<" 45\n"
       <<"7780 key 0 LMB 90\n"
       <<"7900 key 0 F3 5\n7920 motion 0 x 123 15\n7980 key 0 F3 5\n"
       <<"8020 motion 0 x 2 32\n8130 motion 0 y -6 35\n8310 key 0 I 24\n";
    out.close();
    assert(out && SetEnvironmentVariableW(L"CTTR_PC_CONTROLS",controls.c_str()));
    assert(SetEnvironmentVariableW(L"PS2_PAD_SCRIPT",script.c_str()));
    assert(SetEnvironmentVariableW(L"CTTR_ORBIT_TRACE",L"1"));
}

static std::vector<std::string> checkAim(const std::filesystem::path& profile,MouseTest test) {
    // Compare the angles actually consumed by the two game instances,
    // including the other player's turret and both signs of each axis.
    unsigned horizontal=0,vertical=0;
    std::vector<std::string> trace;
    for (const auto& file:std::filesystem::directory_iterator(profile/"online"/"logs")) {
        std::ifstream log(file.path());
        std::string line;
        while (std::getline(log,line)) {
            if (!line.starts_with("[turret] ")) continue;
            trace.push_back(line);
            char axis[8]{};
            float value=0;
            unsigned seat=0;
            assert(std::sscanf(line.c_str(),"[turret] %7[^=]=%f seat=%u",axis,&value,&seat)==3);
            assert(seat==1 || seat==2);
            const auto bit=1u<<(2*(seat-1)+(value>0));
            const std::string_view kind=axis;
            if (kind=="yaw") {
                assert(std::abs(value)<.2f); // the large flick while released must be ignored
                horizontal|=bit;
            } else if (kind==(test==MouseTest::ground?"range":"pitch")) vertical|=bit;
        }
    }
    assert(horizontal==15 && vertical==15);
    return trace;
}

static void playMatch(Client* clients,const std::string& code,char** args,const char* guestExe,
                      bool full,bool ultrawide,unsigned count,bool finish,Mode mode,bool rematch,bool dropGuest=false,
                      MouseTest mouse=MouseTest::off) {
    namespace fs=std::filesystem;
    const auto base=rematch?fs::absolute(args[4])/"rematch":fs::absolute(args[4]);
    RaceWindow windows[capacity];
    fs::path profiles[capacity];
    // Give a driver time to recover after repeated misses at the ramp.
    // These limits belong to this scripted run, never to a live race.
    const unsigned lastFrame=mouse!=MouseTest::off?8900:finish?(mode==Mode::grandPrix?180000:60000):full?28600:12200;
    const auto* perf=std::getenv("CTTR_LOBBY_PERF");
    const bool timed=mouse==MouseTest::off && perf && std::string_view(perf)=="1";
    if (timed) {
        // The presentation timer requires a capped hardware-rendered run.
        assert(SetEnvironmentVariableW(L"PS2_NO_LIMIT",L"0"));
        assert(SetEnvironmentVariableW(L"CTTR_RENDER",L"1"));
        assert(SetEnvironmentVariableW(L"CTTR_GEOMETRY",L"1"));
    }
    for (unsigned i=0;i<count;++i) {
        auto& client=clients[i];
        waitFor(client,[](const Status& s){return !s.match.empty();});
        profiles[i]=base/(i==0?"host":i==1?"guest":"seat"+std::to_string(i+1));
        fs::create_directories(profiles[i]);
        std::wstring options=L"--frames "+std::to_wstring(lastFrame);
        if (timed) {
            // Separate paths keep the guest from truncating the host's log.
            assert(SetEnvironmentVariableW(L"PS2_FRAME_LOG",(profiles[i]/"fields.txt").c_str()));
            assert(SetEnvironmentVariableW(L"CTTR_PRESENT_LOG",(profiles[i]/"present.txt").c_str()));
        } else {
            // --frames-dir forces single-threaded play, unsuitable for timing.
            options+=L" --frames-dir \""+profiles[i].wstring()+
                L"\" --frame-every 100000 --frame-at 4670 --frame-at 5450 --frame-at 5910 --frame-at 6150";
            for (unsigned f=6400;f<lastFrame;f+=f>=10000?1000:300)
                options+=L" --frame-at "+std::to_wstring(f);
        }
        assert(client.race()->mode==mode);
        if (mouse!=MouseTest::off) {
            battleMouse(profiles[i],i,mouse,options);
            assert(windows[i].launch(client.race(),fs::absolute(i?guestExe:args[2]),fs::absolute(args[3]),profiles[i],options));
            continue;
        }
        // Guest tries to move the browser early. Only the host controls it.
        if (i) options+=L" --press 4390:left:10 --press 4490:cross:8 --press 4840:right:6";
        else {
            if (mode==Mode::race) options+=L" --press 4440:right:6 --press 4540:right:6";
            if (mode==Mode::battle) options+=L" --press 4800:left:6";
            if (mode==Mode::stunt) options+=L" --press 4790:left:6 --press 4830:left:6";
            options+=L" --press 4700:cross:6 --press 4890:cross:6 --press 5070:cross:6";
            if (mode==Mode::race || mode==Mode::battle) options+=L" --press 5240:cross:6";
        }
        options+=L" --press "+std::to_wstring(7000+30*i)+L":cross:"+std::to_wstring(lastFrame);
        if (mode==Mode::battle) options+=L" --press 7000:circle:"+std::to_wstring(lastFrame);
        for (unsigned f=7770;f<(finish?12200:lastFrame);f+=360) {
            options+=L" --press "+std::to_wstring(f)+L":triangle:36";
            options+=L" --press "+std::to_wstring(f+85)+L":circle:42";
            options+=L" --press "+std::to_wstring(f+160)+L":r1:16";
        }
        options+=L" --press "+std::to_wstring(8660+i*10)+(i%2?L":left:18":L":right:20");
        if (finish && (mode==Mode::grandPrix || (mode==Mode::race && dropGuest))) {
            // Keep driving after the first circuit. Periodic steering,
            // weapon and clash inputs help recover from missed ramps.
            for (unsigned f=12500+i*107;f<lastFrame;f+=907) {
                options+=L" --press "+std::to_wstring(f)+((f+i)%2?L":lright:12":L":lleft:14");
                options+=L" --press "+std::to_wstring(f+240)+L":circle:42";
                options+=L" --press "+std::to_wstring(f+511)+L":triangle:12";
            }
        }
        if (i && ultrawide) {
            assert(SetEnvironmentVariableW(L"CTTR_VIEW",L"1280x540"));
            assert(SetEnvironmentVariableW(L"CTTR_HUD",L"80"));
            assert(SetEnvironmentVariableW(L"CTTR_GEOMETRY",L"1"));
        }
        assert(windows[i].launch(client.race(),fs::absolute(i?guestExe:args[2]),fs::absolute(args[3]),profiles[i],options));
    }
    const auto until=std::chrono::steady_clock::now()+(finish?3600s:1800s);
    auto& a=*windows[0].link;
    if (dropGuest) {
        // The last guest never starts its game. Disconnect it while
        // everyone else is loading, before its first controller sample.
        waitFor(clients[count],[&](const Status& s){return !s.match.empty() && a.frame.load()>100;});
        clients[count].leave();
        for (unsigned i=0;i<count;++i) {
            waitFor(clients[i],[&](const Status& s){return !s.match.empty() && s.size()==count;});
            assert(windows[i].link->activeCount()==count && !windows[i].link->active(count));
        }
    }
    unsigned seen=0, high=0, checks=0, autopilotTicks=0;
    bool distinct=false, steering=false;
    unsigned merges=0,drivers=0,fired=0;
    unsigned finished=0,breaks=0,posted[capacity]{};
    auto next=std::chrono::steady_clock::now();
    while (finished<count) {
        unsigned ready=a.available();
        for (unsigned i=0;i<count;++i) {
            if (windows[i].exited()) ++finished;
            const auto& link=*windows[i].link;
            while (posted[i]<link.roundsPosted.load()) {
                const auto& round=link.cup[posted[i]++];
                std::printf("Cup %u leg %u seat %u places %08x lap masks",1u+rematch,posted[i],i,round.places);
                for (unsigned j=0;j<count;++j) std::printf(" %x",round.lapMask[j]);
                std::printf(" awards");
                for (auto v:round.awards) std::printf(" %u",v);
                std::printf(" KO bonuses");
                for (auto v:round.bonuses) std::printf(" %u",v);
                std::printf(" totals");
                for (auto v:round.totals) std::printf(" %u",v);
                std::puts(""); std::fflush(stdout);
            }
            ready=std::min(ready,windows[i].link->available());
            if (std::chrono::steady_clock::now()>until) windows[i].link->end(Race::timeout);
        }
        for (;seen<ready;++seen) {
            // gather writes occupied seats only. Keep unused seats zero
            // on both sides when comparing a race with fewer than eight.
            Pads pads{};
            if (!a.gather(seen,pads)) break;
            if (a.betweenTracks(seen)) {
                std::printf("Cup %u track %u complete at sample %u\n",1u+rematch,++breaks,seen);
                std::fflush(stdout);
            }
            for (unsigned i=1;i<count;++i) {
                Pads other{};
                assert(windows[i].link->gather(seen,other) && other==pads);
            }
            distinct|=(pads[0]&0x4000) && !(pads[1]&0x4000);
            steering|=bool(pads[1]&0x80);
            if (mouse!=MouseTest::off)
                for (unsigned i=0;i<count;++i)
                    if ((pads[i]&0x2200)==0x200) fired|=1u<<i;
            if (a.local.at(seen).check) ++checks;
            const auto& pose=a.poses[seen%Stream::size];
            if (pose.present && checks>12) {
                if (dropGuest && mode==Mode::race) {
                    // The retired guest sent no controls. Its driver's
                    // own autopilot must still take it off the start line.
                    const auto* v=pose.values.data()+count*GridPose::stride;
                    if (std::abs(std::bit_cast<float>(v[24]))>5) ++autopilotTicks;
                }
                for (unsigned i=0;i<count;++i) {
                    const auto* v=pose.values.data()+i*GridPose::stride;
                    if ((pads[i]&0x4000) && std::abs(std::bit_cast<float>(v[24]))>5) drivers|=1u<<i;
                    for (unsigned j=0;j<i;++j) {
                        auto* other=pose.values.data()+j*GridPose::stride;
                        if (std::equal(v,v+12,other)) merges|=(1u<<i)|(1u<<j);
                    }
                }
            }
        }
        if (next<std::chrono::steady_clock::now() || finished==count) {
            next=std::chrono::steady_clock::now()+2s;
            std::printf("%u samples, %u checks",seen,checks);
            for (unsigned i=0;i<count;++i) {
                auto& r=*windows[i].link;
                high=std::max(high,r.frame.load());
                std::printf("  %u/%u/%08x",r.frame.load(),r.reason.load(),r.local.at(seen).check);
            }
            std::puts(""); std::fflush(stdout);
        }
        std::this_thread::sleep_for(4ms);
    }
    if (mouse!=MouseTest::off) {
        assert(high+2>=lastFrame && checks>10 && fired==3);
        assert(a.reason==Race::ended && windows[1].link->reason==Race::ended);
        const auto trace=checkAim(profiles[0],mouse);
        assert(trace==checkAim(profiles[1],mouse));
        std::printf("Both gunners fired. Matched %zu turret updates across both clients.\n",trace.size());
        return;
    }
    std::printf("Moving racers %02x, racers seen sharing cars %02x\n",drivers,merges);
    std::fflush(stdout);
    assert(drivers==((1u<<count)-1));
    if (dropGuest && mode==Mode::race) assert(autopilotTicks>=30);
    if (mode==Mode::battle || (count==capacity && mode!=Mode::stunt)) {
        // Battle pairs the first two seats with separate opponents.
        if (mode!=Mode::battle || count>=3) assert(merges);
    }
    assert((finish || high+2>=lastFrame) && checks>10 && distinct && (count==1 || steering));
    if (finish) {
        const auto places=a.standings.load();
        assert(a.confirmed() && a.validFinish(places));
        if (mode==Mode::race) {
            assert(a.fullField(places));
            std::printf("Race order %08x, CPU drivers %08x\n",places,a.cpuDrivers.load());
        }
        if (mode==Mode::grandPrix) {
            assert(breaks==3);
            checkCup(a);
            for (unsigned i=1;i<count;++i) {
                const auto& guest=*windows[i].link;
                assert(guest.roundsPosted==a.cup.size());
                for (unsigned leg=0;leg<a.cup.size();++leg) {
                    assert(guest.cup[leg].awards==a.cup[leg].awards);
                    assert(guest.cup[leg].bonuses==a.cup[leg].bonuses);
                    assert(guest.cup[leg].totals==a.cup[leg].totals);
                }
            }
        }
        for (unsigned i=0;i<count;++i) {
            assert(windows[i].link->standings==places);
            const auto back=waitFor(clients[i],[](const Status& s){return s.match.empty() && !s.ready();});
            assert(back.code==code && back.size()==count && back.mode==mode);
            for (unsigned j=0;j<count;++j) {
                auto& m=back.members[j];
                assert(m.name==names[j] && m.driver==j && m.car==1 && !m.ready);
            }
            std::printf("Place %u: %s\n",Race::place(places,i),names[i]);
        }
    }
    for (unsigned i=0;i<count;++i) {
        assert(windows[i].link->reason==Race::ended);
        if (timed) assert(fs::exists(profiles[i]/"fields.txt") && fs::exists(profiles[i]/"present.txt"));
        else assert(fs::exists(profiles[i]/"frame_04670.ppm") && fs::exists(profiles[i]/"frame_08500.ppm"));
    }
}

// Optional disc-backed test. Each client owns a real connection, native
// game process, controller and camera. No game data is needed for CTest.
static void playTest(char** args,const char* guestExe,bool full,bool ultrawide,unsigned count,bool finish,Mode mode,bool playAgain,bool dropGuest,MouseTest mouse) {
    assert(count>=2 && count<=capacity);
    Client clients[capacity];
    std::string code;
    for (unsigned i=0;i<count;++i) {
        auto& client=clients[i];
        client.connect(args[1],code,names[i]);
        code=waitFor(client,[](const Status& s){return s.phase==Phase::room;}).code;
        if (!i) client.chooseMode(mode);
        waitFor(client,[mode](const Status& s){return s.mode==mode;});
        client.pick(i,1);
        waitFor(client,[i](const Status& s){return s.members[i].car==1;});
        client.toggle();
    }
    waitFor(clients[0],[](const Status& s){return s.canStart();});
    clients[0].start();
    playMatch(clients,code,args,guestExe,full,ultrawide,count-dropGuest,finish,mode,false,dropGuest,mouse);
    if (!finish || dropGuest) return;
    for (unsigned i=0;i<count;++i) clients[i].toggle();
    waitFor(clients[0],[](const Status& s){return s.canStart();});
    clients[0].start();
    for (unsigned i=0;i<count;++i) {
        const auto again=waitFor(clients[i],[](const Status& s){return !s.match.empty();});
        auto next=clients[i].race();
        assert(next && next->standings==0 && next->roundsPosted==0 && next->seat==i &&
               again.code==code && next->mode==mode);
    }
    std::puts("Returned to the same room and started another match.");
    if (playAgain) {
        playMatch(clients,code,args,guestExe,full,ultrawide,count,finish,mode,true);
        std::puts("Completed both Grand Prix cups and returned to the original room.");
    } else {
        clients[0].stopRace();
        waitFor(clients[count-1],[](const Status& s){return s.match.empty() && !s.ready();});
    }
}
#endif

static void checkStandings() {
    std::map<unsigned,unsigned> memory;
    auto read=[&](unsigned p) { return memory[p]; };
    constexpr unsigned manager=0x700000,control=0x710000,grid=0x720000,teams=0x730000;
    memory[0x511cdc]=manager;
    memory[manager+0x18]=control;
    memory[control]=0x567fb8;
    memory[0x50d8f0]=grid;
    memory[grid+0x190]=4;
    const unsigned points[]={60,80,20,80,50,0,50,10};
    for (unsigned i=0;i<capacity;i++) {
        const unsigned r=0x800000+i*0x1000,battle=r+0x200,stunt=r+0x400;
        memory[grid+0x10+4*i]=r;
        memory[r]=0x53ad10;
        memory[r+0x30]=stunt;
        memory[r+0xf0]=battle;
        memory[battle]=0x53bb58;
        memory[stunt]=0x5685e8;
        memory[battle+8]=memory[stunt+8]=r;
        memory[battle+0x10]=memory[stunt+0xd8]=points[i];
    }
    assert(!arenaPlaces(Mode::stunt,4,read));
    memory[control+0xc]=6;
    assert(arenaPlaces(Mode::stunt,4,read)==0x1413);
    assert(!arenaPlaces(Mode::battle,4,read) && !arenaPlaces(Mode::stunt,3,read));
    memory[grid+0x190]=8;
    memory[control]=0x53b580;
    memory[control+0x120]=teams;
    memory[teams]=0x53b838;
    memory[teams+0x34]=0x06040100;
    memory[teams+0x38]=0x07050302;
    // Pairs 0+2, 1+3, 4+5, 6+7. Computer teams still occupy places.
    assert(arenaPlaces(Mode::battle,8,read)==0x33441212);
    assert(arenaPlaces(Mode::battle,2,read)==0x12);
    memory[teams+0x38]=0x07050300;
    assert(!arenaPlaces(Mode::battle,8,read));
    memory[0x611860]=0x54cce8;
    memory[0x611868]=0x60da70;
    for (unsigned i=0;i<capacity;i++) {
        memory[0x611870+4*i]=points[i]+100;
        memory[0x611890+4*i]=100;
        memory[0x6118b0+4*i]=points[i]>=20?20:0;
    }
    CupRound posted;
    assert(cupPlaces(4,read,&posted)==0x1613);
    for (unsigned i=0;i<capacity;++i) {
        assert(posted.awards[i]==100 && posted.totals[i]==points[i]+100);
        assert(posted.bonuses[i]==(points[i]>=20?20:0));
    }
    memory[0x611890]=0;
    assert(!cupPlaces(4,read,&posted) && posted.awards[0]==100);
    memory[0x611890]=posted.totals[0]+1;
    assert(!cupPlaces(4,read,&posted) && posted.awards[0]==100);
    memory[0x611890]=posted.totals[0];
    assert(!cupPlaces(4,read,&posted) && posted.bonuses[0]==20);
}

int main(int argc,char** argv) {
#ifdef _WIN32
    bool full=false,ultrawide=false,finish=false,playAgain=false,dropGuest=false;
    MouseTest mouse=MouseTest::off;
    Mode mode=Mode::race;
    unsigned count=2;
    while (argc>=6) {
        const std::string_view flag=argv[argc-1];
        if (flag=="--finish") finish=true;
        else if (flag=="--rematch") playAgain=finish=true;
        else if (flag=="--drop-guest") dropGuest=true;
        else if (flag=="--mouse=turret") mouse=MouseTest::turret;
        else if (flag=="--mouse=ground") mouse=MouseTest::ground;
        else if (flag=="--mode=race") mode=Mode::race;
        else if (flag=="--mode=grand-prix") mode=Mode::grandPrix;
        else if (flag=="--mode=battle") mode=Mode::battle;
        else if (flag=="--mode=stunt") mode=Mode::stunt;
        else if (flag=="--full") full=true;
        else if (flag.starts_with("--players=") && flag.size()==11 && flag.back()>='2' && flag.back()<='8') count=flag.back()-'0';
        else if (flag=="--wide-guest") ultrawide=true;
        else break;
        --argc;
    }
    if (argc==5 || argc==6) {
        if (playAgain && (mode!=Mode::grandPrix || dropGuest)) {
            std::fputs("--rematch requires --mode=grand-prix and no --drop-guest\n",stderr);
            return 2;
        }
        if (mouse!=MouseTest::off && (mode!=Mode::battle || count!=2 || dropGuest || finish || full || ultrawide)) {
            std::fputs("Use --mouse=turret or --mouse=ground with --players=2 --mode=battle alone\n",stderr);
            return 2;
        }
        playTest(argv,argc==6?argv[5]:argv[2],full,ultrawide,count,finish,mode,playAgain,dropGuest,mouse);
        return 0;
    }
#endif
    checkStandings();
    assert(Race::validPlaces(0x18765431,8));
    assert(Race::validPlaces(0x81,2));
    assert(!Race::validPlaces(0x123,2) && !Race::validPlaces(0x91,2));
    assert(!Race::validPlaces(0x1234567,8) && !Race::validPlaces(0,0));
    {
        auto match=std::make_unique<Race>();
        match->host=true;
        match->count=3;
        match->drop(0);
        match->drop(3);
        assert(match->activeCount()==3);
        match->local.push({1,1});
        match->stream(1).push({2,1});
        match->stream(2).push({3,1});
        match->drop(1);
        match->drop(1);
        assert(match->activeCount()==2 && !match->active(1));
        Pads pads{};
        assert(match->gather(0,pads) && pads[1]==2);
        match->local.push({4,2});
        assert(!match->gather(1,pads));
        match->stream(2).push({6,2});
        assert(match->gather(1,pads) && pads[0]==4 && pads[1]==0x8080808000000000ull && pads[2]==6);
        assert(Race::validPlaces(0x201,3,match->departed) && !Race::validPlaces(0x21,3,match->departed));
        assert(match->validFinish(0x201) && !match->fullField(0x201));
        assert(match->fullField(0x76543211) && match->validFinish(0x76543211));
        assert(!match->validFinish(0x96543211) && !match->validFinish(0x76540211));
        match->mode=Mode::grandPrix;
        assert(!match->validFinish(0x76543211));
        match->mode=Mode::race;
        match->publishFinish(0x201);
        assert(!match->confirmed());
        match->acknowledgements=4;
        assert(match->confirmed());
    }
    // Measure unequal clocks, the full stream wrap, a slow third peer,
    // and a room containing an older guest that sends no echoes.
    for (unsigned rtt:{18u,30u,31u,60u,61u,104u}) {
        auto h=std::make_unique<Race>(), g=std::make_unique<Race>();
        h->host=true;
        g->seat=1;
        h->delay=g->delay=Race::relayDelay;
        constexpr unsigned start=220;
        for (unsigned n=0;n<start;++n) {
            h->local.push({},n*33);
            g->stream(0).push({},90000+n*33);
            const auto response=g->menuInput(0,90012+n*33);
            h->stream(1).push({response,0},n*33+rtt+12);
            h->stream(2).push({response,0},n*33+100);
            if (n==15) assert(h->chooseDelay(n+1)==4);
        }
        const unsigned expected=rtt<=30?2:rtt<=60?3:4;
        assert(h->chooseDelay(start)==expected);
        h->count=3;
        assert(h->chooseDelay(start)==4);
        h->drop(2);
        assert(h->chooseDelay(start)==expected);
        const Input first{expected==4?0x80808080ffff0000ull:Race::choice+expected,0};
        h->local.push(first);
        g->stream(0).push(first);
        h->startGrid(start);
        g->startGrid(start);
        assert(h->inputDelay()==expected && g->inputDelay()==expected);
        for (unsigned i=0;i<64;i++) h->stream(1).push({0x80808080ffff0000ull,0});
        assert(h->chooseDelay(start+64)==4);
    }
    Race a,b;
    a.host=true;
    b.seat=1;
    {
        auto host=std::make_unique<Race>(), guest=std::make_unique<Race>();
        host->host=true;
        guest->seat=1;
        const std::string match="11223344";
        host->mode=guest->mode=Mode::grandPrix;
        host->local.push(Race::cupBreak);
        guest->local.push({0,0});
        assert(!guest->betweenTracks(0) && host->betweenTracks(0));
        assert(guest->receive(host->message(match,0),match) && guest->betweenTracks(0));
        assert(host->receive(guest->message(match,0),match));
        Pads pads{};
        assert(host->gather(0,pads) && guest->gather(0,pads) && !pads[0]);
        assert(!guest->betweenTracks(1) && !host->reason && !guest->reason);
        CupRound round;
        round.awards.fill(100);
        round.bonuses.fill(40);
        round.totals.fill(140);
        auto ready=[](auto predicate){return predicate();};
        auto noWrites=[](unsigned,unsigned){assert(false);};
        // A missing part must not leave the guest with a partial score.
        for (unsigned i=0;i<Race::cupParts-1;++i) {
            host->local.push(Race::payoutPart(round,1,i));
            const auto part=host->message(match,i+1);
            assert(part.size()==Race::packetSize && guest->receive(part,match));
            assert(!guest->receive(part,match));
        }
        assert(!synchronizeCup(*guest,1,round,ready,noWrites));
        // The last part belongs to a different race.
        host->local.push(Race::payoutPart(round,2,Race::cupParts-1));
        assert(guest->receive(host->message(match,Race::cupParts),match));
        assert(!synchronizeCup(*guest,1,round,ready,noWrites));
        assert(guest->local.count==1 && !guest->roundsPosted);
        auto& last=guest->remote.data[Race::cupParts];
        last=Race::payoutPart(round,1,Race::cupParts-1);
        last.pad^=1; // invalid payout for this difficulty
        assert(!synchronizeCup(*guest,1,round,ready,noWrites));
        last.pad^=1;
        round.bonuses[0]=0;
        round.totals[0]=100;
        unsigned writes=0;
        assert(synchronizeCup(*guest,1,round,ready,[&](unsigned,unsigned){++writes;}));
        assert(writes==3*capacity && round.bonuses[0]==40 && round.totals[0]==140);
        for (unsigned n=1;n<=Race::cupParts;++n) {
            assert(guest->gather(n,pads) && pads==Pads{});
            assert(host->receive(guest->message(match,n),match));
        }
        assert(!host->gather(Race::cupParts,pads) && host->reason==Race::mismatch);
    }
    {
        auto host=std::make_unique<Race>(), guest=std::make_unique<Race>();
        host->host=true;
        guest->seat=1;
        const std::string match="11223344";
        host->poses[0].present=true; // stale ring slot
        host->publishFinish(0x11);
        auto final=host->message(match,0);
        assert(final.size()==Race::packetSize && !host->confirmed());
        assert(!guest->receive(final,"11334455") && !guest->standings);
        assert(!guest->receive(final.substr(0,35)+"0"+final.substr(36),match));
        assert(guest->receive(final,match) && guest->standings==0x11);
        assert(!guest->receive(final,match) && !guest->available());
        guest->publishFinish(0x11);
        assert(host->receive(guest->message(match,0),match) && host->confirmed());
        assert(!host->available() && !host->reason);
    }
    a.local.push({0x01000000ffull,12});
    b.local.push({3,13});
    auto packet=a.message("12345678",0);
    assert(!b.receive(packet,"12345679"));
    assert(!b.receive(packet+"0","12345678"));
    assert(!b.receive(a.message("12345678",1),"12345678"));
    assert(!b.receive("I 12345678 00000000 0123456789abcdef 0000000g","12345678"));
    assert(!b.receive(packet+std::string(GridPose::digits,'f'),"12345678",0));
    GridPose test;
    test.present=true;
    for (unsigned i=0;i<capacity;++i) {
        for (auto k:{0,4,8,12,16,20})
            test.values[i*GridPose::stride+k]=std::bit_cast<unsigned>(1.f);
    }
    test.clashes[0]=16+8;
    std::string encoded;
    test.append(encoded);
    assert(encoded.size()==GridPose::digits);
    GridPose parsed;
    assert(parsed.parse(encoded) && parsed.clashes==test.clashes);
    for (auto wrong:{1,13,17,29,33,49,63}) {
        encoded[encoded.size()-capacity]=GridPose::alphabet[wrong];
        assert(!parsed.parse(encoded) && !parsed.present);
    }
    assert(b.receive(packet,"12345678") && !b.receive(packet,"12345678"));
    std::uint64_t p1,p2;
    assert(!b.pair(0,p1,p2) && b.reason==Race::mismatch);
    Entry code;
    for (int digit=0;digit<8;++digit) code.type(digit);
    assert(code.digits=="01234567" && code.display()=="0123 456(7)");
    code.erase();
    assert(!validCode(code.digits));
    code.cycle(-1);
    assert(code.digits=="01234569");
    code.cycle(1);
    assert(code.digits=="01234560");
    code.move(-7);
    code.cycle(-1);
    assert(code.display()=="(9)123 4560");
    assert(!code.paste("some text 12345678") && !code.paste("123456789"));
    assert(code.paste(" 0000-0001\r\n") && code.digits=="00000001");
    Status state;
    state.host=true;
    assert(update(state,"GRID 00000001 0 0:0 100HOST 171GUEST - - - - - -"));
    assert(state.canStart() && state.members[1].driver==7 && state.members[1].car==1);
    {
        Status next=state;
        assert(!next.changeMode(Mode(4)) && !next.changeMode(Mode::race) && next.canStart());
        assert(next.changeMode(Mode::battle) && !next.allReady() && next.modeRevision==1);
        assert(!update(next,state.snapshot(0)));
        assert(!update(next,"GRID 00000001 0 4:2 100HOST 171GUEST - - - - - -"));
        assert(!update(next,"GRID 00000001 0 1:1 100HOST 171GUEST - - - - - -"));
        Status guest;
        assert(update(guest,next.snapshot(1)) && !guest.changeMode(Mode::race));
        assert(guest.mode==Mode::battle && guest.members==next.members);
        guest.match="11223344";
        assert(next.changeMode(Mode::stunt) && !update(guest,next.snapshot(1)));
    }
    assert(update(state,"GRID 00000001 0 0:0 100HOST:NL 171GUEST:DE - - - - - -"));
    assert(state.members[0].country=="NL" && state.members[1].country=="DE" && state.members[1].name=="GUEST");
    assert(update(state,"GRID 00000001 0 0:0 100HOST:XX 171GUEST:T1 - - - - - -"));
    assert(state.members[0].country.empty() && state.members[1].country.empty());
    assert(update(state,"GRID 00000001 0 0:0 100HOST:NL 171GUEST - - - - - -"));
    assert(update(state,"GRID 00000001 0 0:0 100HOST 171GUEST - - - - - -"));
    assert(state.members[0].country.empty());
    assert(!update(state,"GRID 00000001 0 0:0 100HOST:NL 171HOST:BE - - - - - -"));
    assert(!update(state,"GRID 00000001 0 0:0 100HOST 181GUEST - - - - - -"));
    assert(!update(state,"GRID 00000001 0 0:0 100HOST 111HOST - - - - - -"));
    assert(!update(state,"GRID 00000001 1 0:0 100HOST 111GUEST - - - - - -"));
    Client client;
    client.connect("wss://example.test","bad");
    assert(client.status().phase==Phase::offline && !client.status().error.empty());
    client.connect("");
    assert(!client.status().error.empty());
    client.leave();
    assert(client.status()==Status{});
    if (argc==2) integration(argv[1]);
}
