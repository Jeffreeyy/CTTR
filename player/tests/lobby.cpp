#include "lobby.hpp"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "race_window.hpp"
#include <fstream>
#include <iterator>
#endif
#include <cassert>
#include <chrono>
#include <cstdio>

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

// Explicit opt-in. The normal CTest run is offline, with no server dependency.
static void integration(const char* server) {
    Client clients[capacity+1];
    const auto room=[](const Status& s){return s.phase==Phase::room;};
    auto& host=clients[0];
    host.connect(server,"","SPEEDY");
    auto initial=waitFor(host,room);
    assert(initial.host && initial.size()==1 && validCode(initial.code) && !initial.canStart());
    auto& extra=clients[8];
    extra.connect(server,initial.code,"SPEEDY");
    waitFor(extra,[](const Status& s){return s.error=="Nickname already in room";});
    for (unsigned i=1;i<capacity;i++) {
        auto& client=clients[i];
        client.connect(server,initial.code,"CAR"+std::to_string(i));
        const auto joined=waitFor(client,room);
        assert(!joined.host && joined.slot==i && joined.members[i].driver==i);
    }
    extra.connect(server,initial.code);
    waitFor(extra,[](const Status& s){return s.error=="Room is full";});
    for (unsigned i=0;i<capacity;i++) {
        auto& client=clients[i];
        client.pick(1,1);
        waitFor(client,[i](const Status& s){return s.members[i].driver==(i+1)%capacity && s.members[i].car==1;});
        client.toggle();
    }
    waitFor(host,[](const Status& s){return s.canStart();});
    host.start();
    std::shared_ptr<Race> links[capacity];
    for (unsigned i=0;i<capacity;i++) {
        const auto state=waitFor(clients[i],[](const Status& s){return !s.match.empty();});
        auto& r=links[i];
        r=clients[i].race();
        assert(state.match==host.status().match && r && r->seat==i && r->count==capacity);
        for (unsigned j=0;j<capacity;++j) assert(r->racers[j].name==state.members[j].name && r->racers[j].car==1);
    }
    for (unsigned n=0;n<150;n++) {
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
        for (unsigned i=0;i<capacity;i++) links[i]->local.push({0x100000000ull*(i+1)+n,n});
        auto until=std::chrono::steady_clock::now()+4s;
        for (auto& r:links) {
            Pads pads;
            while (!r->gather(n,pads)) {
                assert(!r->reason && std::chrono::steady_clock::now()<until);
                std::this_thread::sleep_for(2ms);
            }
            assert(r->poses[n%Stream::size].values==pose.values);
            assert(r->poses[n%Stream::size].clashes==pose.clashes);
            for (unsigned j=0;j<capacity;++j) assert(pads[j]==0x100000000ull*(j+1)+n);
        }
        std::this_thread::sleep_for(25ms);
    }
    // The host and the last guest tie for first. The match must stay
    // alive until the last guest has acknowledged the same table.
    constexpr unsigned results=0x18765431;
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
        for (unsigned j=0;j<capacity;++j) {
            const auto& m=after.members[j];
            assert(!m.ready && m.name==links[i]->racers[j].name && m.driver==(j+1)%capacity && m.car==1);
        }
    }
    for (unsigned i=0;i<capacity;++i) clients[i].toggle();
    waitFor(host,[](const Status& s){return s.canStart();});
    host.start();
    for (unsigned i=0;i<capacity;++i) {
        waitFor(clients[i],[](const Status& s){return !s.match.empty();});
        auto next=clients[i].race();
        assert(next && next!=links[i] && !next->standings && next->seat==i);
    }
    std::puts("Eight acknowledged standings, same-room return and eight-seat rematch passed.");
    clients[4].leave();
    for (unsigned i=0;i<capacity;i++) if (i!=4)
        waitFor(clients[i],[](const Status& s){return s.match.empty() && s.size()==7 && !s.ready();});
    for (unsigned i=0;i<capacity;i++) if (i!=4) clients[i].toggle();
    waitFor(host,[](const Status& s){return s.canStart();});
    host.start();
    waitFor(clients[7],[](const Status& s){return !s.match.empty();});
    auto last=clients[7].race();
    assert(last && last->count==7 && last->seat==6 && std::string(last->racers[6].name)=="CAR7");
    clients[7].stopRace();
    waitFor(host,[](const Status& s){return s.match.empty() && !s.ready();});
    host.leave();
    waitFor(clients[7],[](const Status& s){return s.error=="Host closed the room";});
    std::puts("Eight seats, 1200 controller samples, late departure and seven-seat restart passed.");
}

#ifdef _WIN32
// Optional disc-backed test. Each client owns a real connection, native
// game process, controller and camera. No game data is needed for CTest.
static void playTest(char** args,const char* guestExe,bool full,bool ultrawide,unsigned count,bool finish) {
    namespace fs=std::filesystem;
    assert(count>=2 && count<=capacity);
    Client clients[capacity];
    constexpr const char* names[]={"ALEX","MILO","RILEY","DANI","AVA","FINN","JAMIE","SAM"};
    std::string code;
    for (unsigned i=0;i<count;++i) {
        auto& client=clients[i];
        client.connect(args[1],code,names[i]);
        code=waitFor(client,[](const Status& s){return s.phase==Phase::room;}).code;
        client.pick(0,1);
        waitFor(client,[i](const Status& s){return s.members[i].car==1;});
        client.toggle();
    }
    waitFor(clients[0],[](const Status& s){return s.canStart();});
    clients[0].start();
    RaceWindow windows[capacity];
    fs::path profiles[capacity];
    // Give a driver time to recover after repeated misses at the ramp.
    // These limits belong to this scripted run, never to a live race.
    const unsigned lastFrame=finish?60000:full?28600:12200;
    for (unsigned i=0;i<count;++i) {
        auto& client=clients[i];
        waitFor(client,[](const Status& s){return !s.match.empty();});
        profiles[i]=fs::absolute(args[4])/(i==0?"host":i==1?"guest":"seat"+std::to_string(i+1));
        fs::create_directories(profiles[i]);
        std::wstring options=L"--frames "+std::to_wstring(lastFrame)+L" --frames-dir \""+profiles[i].wstring()+
            L"\" --frame-every 100000 --frame-at 4670 --frame-at 5450 --frame-at 5910 --frame-at 6150";
        for (unsigned f=6400;f<lastFrame;f+=f>=10000?1000:300)
            options+=L" --frame-at "+std::to_wstring(f);
        // Guest attempts to move the track early. Host picks Deep Sea Driving.
        options+=i? L" --press 4390:left:10 --press 4490:cross:8 --press 4840:right:6":
            L" --press 4440:right:6 --press 4540:right:6 --press 4700:cross:6"
            L" --press 4890:cross:6 --press 5070:cross:6 --press 5240:cross:6";
        options+=L" --press "+std::to_wstring(7000+30*i)+L":cross:"+std::to_wstring(lastFrame);
        for (unsigned f=7770;f<(finish?12200:lastFrame);f+=360) {
            options+=L" --press "+std::to_wstring(f)+L":triangle:36";
            options+=L" --press "+std::to_wstring(f+85)+L":circle:42";
            options+=L" --press "+std::to_wstring(f+160)+L":r1:16";
        }
        options+=L" --press "+std::to_wstring(8660+i*10)+(i%2?L":left:18":L":right:20");
        if (i && ultrawide) {
            assert(SetEnvironmentVariableW(L"CTTR_VIEW",L"1280x540"));
            assert(SetEnvironmentVariableW(L"CTTR_HUD",L"80"));
            assert(SetEnvironmentVariableW(L"CTTR_GEOMETRY",L"1"));
        }
        assert(windows[i].launch(client.race(),fs::absolute(i?guestExe:args[2]),fs::absolute(args[3]),profiles[i],options));
    }
    const auto until=std::chrono::steady_clock::now()+(finish?3600s:1800s);
    auto& a=*windows[0].link;
    unsigned seen=0, high=0, checks=0;
    bool distinct=false, steering=false;
    unsigned merges=0,drivers=0;
    unsigned finished=0;
    auto next=std::chrono::steady_clock::now();
    while (finished<count) {
        unsigned ready=a.available();
        for (unsigned i=0;i<count;++i) {
            if (windows[i].exited()) ++finished;
            ready=std::min(ready,windows[i].link->available());
            if (std::chrono::steady_clock::now()>until) windows[i].link->end(Race::timeout);
        }
        for (;seen<ready;++seen) {
            // gather writes occupied seats only. Keep unused seats zero
            // on both sides when comparing a race with fewer than eight.
            Pads pads{};
            if (!a.gather(seen,pads)) break;
            for (unsigned i=1;i<count;++i) {
                Pads other{};
                assert(windows[i].link->gather(seen,other) && other==pads);
            }
            distinct|=(pads[0]&0x4000) && !(pads[1]&0x4000);
            steering|=bool(pads[1]&0x80);
            if (a.local.at(seen).check) ++checks;
            const auto& pose=a.poses[seen%Stream::size];
            if (pose.present && checks>12) {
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
    std::printf("Moving racers %02x, racers seen sharing cars %02x\n",drivers,merges);
    std::fflush(stdout);
    assert(drivers==((1u<<count)-1));
    if (count==capacity) assert(merges);
    assert((finish || high+2>=lastFrame) && checks>10 && distinct && steering);
    if (finish) {
        const auto places=a.standings.load();
        assert(a.confirmed() && Race::validPlaces(places,count));
        for (unsigned i=0;i<count;++i) {
            assert(windows[i].link->standings==places);
            const auto back=waitFor(clients[i],[](const Status& s){return s.match.empty() && !s.ready();});
            assert(back.code==code && back.size()==count);
            for (unsigned j=0;j<count;++j) {
                auto& m=back.members[j];
                assert(m.name==names[j] && m.driver==j && m.car==1 && !m.ready);
            }
            std::printf("Place %u: %s\n",Race::place(places,i),names[i]);
        }
        for (unsigned i=0;i<count;++i) clients[i].toggle();
        waitFor(clients[0],[](const Status& s){return s.canStart();});
        clients[0].start();
        for (unsigned i=0;i<count;++i) {
            const auto again=waitFor(clients[i],[](const Status& s){return !s.match.empty();});
            auto next=clients[i].race();
            assert(next && next->standings==0 && next->seat==i && again.code==code);
        }
        clients[0].stopRace();
        waitFor(clients[count-1],[](const Status& s){return s.match.empty() && !s.ready();});
        std::puts("Returned to the same room and started another match.");
    }
    for (unsigned i=0;i<count;++i) {
        assert(windows[i].link->reason==Race::ended);
        assert(fs::exists(profiles[i]/"frame_04670.ppm") && fs::exists(profiles[i]/"frame_08500.ppm"));
    }
}
#endif

int main(int argc,char** argv) {
#ifdef _WIN32
    bool full=false,ultrawide=false,finish=false;
    unsigned count=2;
    while (argc>=6) {
        const std::string_view flag=argv[argc-1];
        if (flag=="--finish") finish=true;
        else if (flag=="--full") full=true;
        else if (flag.starts_with("--players=") && flag.size()==11 && flag.back()>='2' && flag.back()<='8') count=flag.back()-'0';
        else if (flag=="--wide-guest") ultrawide=true;
        else break;
        --argc;
    }
    if (argc==5 || argc==6) { playTest(argv,argc==6?argv[5]:argv[2],full,ultrawide,count,finish); return 0; }
#endif
    assert(Race::validPlaces(0x18765431,8));
    assert(Race::validPlaces(0x81,2));
    assert(!Race::validPlaces(0x123,2) && !Race::validPlaces(0x91,2));
    assert(!Race::validPlaces(0x1234567,8) && !Race::validPlaces(0,0));
    Race a,b;
    a.host=true;
    b.seat=1;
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
    assert(update(state,"GRID 00000001 0 100HOST 171GUEST - - - - - -"));
    assert(state.canStart() && state.members[1].driver==7 && state.members[1].car==1);
    assert(update(state,"GRID 00000001 0 100HOST:NL 171GUEST:DE - - - - - -"));
    assert(state.members[0].country=="NL" && state.members[1].country=="DE" && state.members[1].name=="GUEST");
    assert(update(state,"GRID 00000001 0 100HOST:XX 171GUEST:T1 - - - - - -"));
    assert(state.members[0].country.empty() && state.members[1].country.empty());
    assert(update(state,"GRID 00000001 0 100HOST:NL 171GUEST - - - - - -"));
    assert(update(state,"GRID 00000001 0 100HOST 171GUEST - - - - - -"));
    assert(state.members[0].country.empty());
    assert(!update(state,"GRID 00000001 0 100HOST:NL 171HOST:BE - - - - - -"));
    assert(!update(state,"GRID 00000001 0 100HOST 181GUEST - - - - - -"));
    assert(!update(state,"GRID 00000001 0 100HOST 111HOST - - - - - -"));
    assert(!update(state,"GRID 00000001 1 100HOST 111GUEST - - - - - -"));
    Client client;
    client.connect("wss://example.test","bad");
    assert(client.status().phase==Phase::offline && !client.status().error.empty());
    client.connect("");
    assert(!client.status().error.empty());
    client.leave();
    assert(client.status()==Status{});
    if (argc==2) integration(argv[1]);
}
