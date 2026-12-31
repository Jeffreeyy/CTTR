// The front end has two controller ports. The race has eight native
// Player records. Give each occupied record its own driving controller,
// leaving the other input consumers (menus, cameras, audio) untouched.
struct GridControls {
    bool active=false;
    unsigned tick=0,count=0;
    unsigned autopilot=0,gunners=0;
    // Stunt has no AI entrants. Other modes fill the eight racer records.
    unsigned fieldSize=online::capacity;
    online::Pads pads{};
    online::GridPose::Clashes events{};
    bool replay=false;
    bool cpuRequests=false;
    bool wrecked[online::capacity]{};
    void syncWrecks(const online::GridPose& pose) {
        const auto ro=read(0x50d8f0);
        for (unsigned i=0;i<fieldSize;++i) {
            const bool was=wrecked[i];
            wrecked[i]=pose.present && (pose.clashes[i]&32);
            if (!was || wrecked[i]) continue;
            const auto racer=read(ro+0x10+4*i);
            const auto cc=read(racer+0xf4);
            const auto action=read(cc+0x3c);
            if (index(racer)!=i || read(cc+0x38)!=racer || read(cc+0x48)!=1 ||
                action<0x600000 || action>0x1fffed8 || read(action+0xd8)!=cc) continue;
            // A respawn cancels an unpaired request through the normal
            // cancellation path on the following animation update.
            const unsigned cancel=1;
            std::memcpy(g_ram+action+0xe0,&cancel,4);
            std::memcpy(g_ram+action+0xe4,&cc,4);
        }
    }
    unsigned index(unsigned racer) const {
        auto ro=read(0x50d8f0);
        if (ro && ro<=0x1fffe00 && racer && read(racer)==0x53ad10) {
            for (unsigned i=0;i<fieldSize;++i)
                if (read(ro+0x10+i*4)==racer) return i;
        }
        return online::capacity;
    }
    unsigned read(unsigned p) const {
        if (p>0x1fffffc) return 0;
        unsigned v;
        std::memcpy(&v,g_ram+p,4);
        return v;
    }
    unsigned player(unsigned i) const {
        const auto pm=read(0x512b64);
        if (pm<0x600000 || pm>0x1ffffc0 || i>=online::capacity) return 0;
        const auto p=read(pm+16+i*4);
        return p>=0x600000 && p<=0x1ffff00 && read(p)==0x55add8?p:0;
    }
    bool install(const online::Race& race) {
        if (race.count<2 || race.count>online::capacity || race.seat>=race.count) return false;
        // Wait until the game has committed its two front-end entries.
        for (unsigned i=0;i<2;++i) {
            const unsigned p=player(i);
            if (!p || read(p+12)!=i || !read(p+16) || !read(p+0x34) || !read(p+0x54)) return false;
        }
        unsigned cars[online::capacity]{};
        for (unsigned i=0;i<race.count;++i) {
            const auto& pick=race.racers[i];
            if (!player(i) || pick.driver>=std::size(online::characters) || pick.car>=3 ||
                pick.name[online::maxName] || !online::validName(pick.name)) return false;
            cars[i]=read(0x511ce8+20*(27+pick.driver*3+pick.car));
            if (cars[i]<0x555688 || cars[i]>0x5557b8 || !std::memchr(g_ram+cars[i],0,32)) return false;
        }
        const unsigned second=std::max(1u,race.seat);
        for (unsigned i=0;i<race.count;++i) {
            const auto& pick=race.racers[i];
            const unsigned p=player(i);
            auto put=[&](unsigned off,unsigned v){std::memcpy(g_ram+p+off,&v,4);};
            auto name=[&](unsigned off,const char* s) {
                std::memset(g_ram+p+off,0,32);
                std::memcpy(g_ram+p+off,s,std::strlen(s));
            };
            put(0xc,i); put(0x10,1);
            name(0x14,race.active(i)?pick.name:race.mode==online::Mode::stunt?"AWAY":"CPU");
            name(0x34,reinterpret_cast<const char*>(g_ram+cars[i]));
            name(0x54,online::characters[pick.driver]);
            // Only allocate the two views the original renderer expects.
            put(0x8c,i==0 || i==second); put(0x90,i); put(0x94,i==second);
        }
        count=race.count;
        fieldSize=race.mode==online::Mode::stunt?count:online::capacity;
        active=gridLive=true;
        return true;
    }
    bool transform(online::GridPose& pose,bool host) const {
        const auto ro=read(0x50d8f0);
        if (!ro || ro>0x1fffe00 || read(ro+0x190)!=fieldSize) return false;
        if (!host && !pose.present) return false;
        struct Vehicle { unsigned model,body; };
        Vehicle vehicles[online::capacity]{};
        auto valid=[](unsigned p){return p>=0x600000 && p<=0x1fffe00 && !(p&3);};
        for (unsigned i=0;i<fieldSize;++i) {
            const unsigned r=read(ro+0x10+4*i);
            const auto car=read(r+0x1c);
            if (!valid(r) || read(r)!=0x53ad10 || !valid(car) || read(car)!=0x53e030) return false;
            const auto chassis=read(car+0x114);
            const auto collider=read(chassis+0x68);
            const auto body=read(collider+0x28);
            if (!valid(chassis) || read(chassis+0x64)!=car || !valid(collider) ||
                read(collider)!=0x58d200 || read(collider+0x48)!=car ||
                !valid(body) || read(body+0xe8)!=collider) return false;
            vehicles[i]={car,body};
        }
        // Correct both the transform used by the renderer and the rigid
        // body used by the next collision step. The fourth column is padding.
        for (unsigned i=0;i<fieldSize;++i) {
            const auto [model,body]=vehicles[i];
            auto* data=pose.values.data()+online::GridPose::stride*i;
            if (host) {
                if (read(model+0x40c)) pose.clashes[i]|=32;
                for (unsigned row=0;row<4;++row) {
                    std::memcpy(data+row*3,g_ram+model+0x124+16*row,12);
                    std::memcpy(data+12+row*3,g_ram+body+4+16*row,12);
                }
                std::memcpy(data+24,g_ram+body+0x44,24);
            } else {
                // Animation offsets the model from its rigid body while
                // forming or breaking a team. Keep those transforms distinct.
                bool changed=false;
                for (unsigned row=0;row<4;++row)
                    changed|=std::memcmp(data+12+row*3,g_ram+body+4+16*row,12)!=0;
                for (unsigned row=0;row<4;++row) {
                    std::memcpy(g_ram+model+0x124+16*row,data+row*3,12);
                    std::memcpy(g_ram+body+4+16*row,data+12+row*3,12);
                }
                if (changed) {
                    // The next integration starts at the world-space COM.
                    for (unsigned j=0;j<3;j++) {
                        float center=std::bit_cast<float>(data[21+j]);
                        for (unsigned k=0;k<3;k++)
                            center+=std::bit_cast<float>(data[12+k*3+j])*std::bit_cast<float>(read(body+0xbc+4*k));
                        std::memcpy(g_ram+body+0xc8+4*j,&center,4);
                    }
                    std::memcpy(g_ram+read(model+0x114),data+9,12);
                }
                std::memcpy(g_ram+body+0x44,data+24,24);
            }
        }
        if (host) {
            // Keep the fixed datagram size and the same matrix validation
            // for every mode. Unused Stunt slots carry identity transforms.
            for (unsigned i=fieldSize;i<online::capacity;++i)
                for (auto k:{0,4,8,12,16,20})
                    pose.values[i*online::GridPose::stride+k]=std::bit_cast<unsigned>(1.f);
            pose.present=pose.valid();
        }
        return pose.present;
    }
    // US RaceData holds the same rank and lap count that drive the HUD.
    // The local cameras may be at different points in an impact animation.
    // Only the host commits places, including ties for a shared finish.
    unsigned ranks=0, completeTicks=0;
    std::array<unsigned,online::capacity> lapMask{};
    unsigned cupClock=0, lastOrder=0;
    bool unloaded=false;
    void rememberDrivers(online::Race& game) const {
        unsigned drivers=0;
        const auto ro=read(0x50d8f0);
        for (unsigned i=count;i<fieldSize;++i) {
            const auto racer=read(ro+0x10+i*4);
            if (index(racer)!=i) continue;
            const auto name=read(racer+0xfc);
            if (name<0x600000 || name>0x1ffffe0) continue;
            for (unsigned j=0;j<std::size(online::characters);++j)
                if (!std::strncmp(reinterpret_cast<const char*>(g_ram+name),online::characters[j],32))
                    drivers|=(j+1)<<(4*i);
        }
        game.cpuDrivers.store(drivers);
    }
    bool checkFinish(online::Race& game) {
        if (game.mode==online::Mode::stunt || game.mode==online::Mode::battle) {
            if (!ranks) ranks=online::arenaPlaces(game.mode,count,[this](unsigned p){return read(p);});
            if (ranks) online::setup.finished=game.activeCount();
            if (game.host && ranks && ++completeTicks==60) {
                game.publishFinish(ranks);
                return finishRace(game);
            }
            return false;
        }
        const auto ro=read(0x50d8f0);
        // Freeze each actual crossing. Once the last human finishes,
        // score the remaining AI at its live position, including takeovers.
        unsigned done=0;
        const bool race=game.mode==online::Mode::race;
        for (unsigned i=0;i<(race?fieldSize:count);++i) {
            if (!race && !game.active(i)) continue;
            if (!online::Race::place(ranks,i)) {
                const auto r=read(ro+0x10+i*4);
                const auto stats=read(r+0x2c);
                if (index(r)!=i || stats<0x600000 || stats>0x1ffff90 ||
                    read(stats)!=0x55dc70 || read(stats+8)!=r) continue;
                const auto laps=read(stats+0x3c);
                const auto progress=read(stats+0x40);
                const auto place=progress&255u;
                const auto completed=(progress>>8)&255;
                if (game.mode==online::Mode::grandPrix && completed<32) lapMask[i]|=1u<<completed;
                if (!laps || !place || place>online::capacity) continue;
                // Keep the last valid place through respawns and teardown.
                lastOrder=(lastOrder & ~(15u<<(4*i))) | (place<<(4*i));
                if (completed<laps) continue;
                ranks|=place<<(4*i);
                std::fprintf(stderr,"[finish] seat %u place %u at tick %u\n",i+1,place,tick);
            }
            if (game.active(i)) ++done;
        }
        online::setup.finished=done;
        if (game.mode==online::Mode::grandPrix) {
            if (done==game.activeCount()) ++completeTicks;
            return false;
        }
        // Leave the final driver time to see their finish animation.
        if (game.host && done==game.activeCount() && ++completeTicks>=60) {
            // If a non-participant never supplied valid race stats, fall
            // back to the original compact result after a short grace.
            const bool full=game.fullField(lastOrder);
            if (!full && completeTicks<120) return false;
            const auto seats=0xffffffffu >> (4*(online::capacity-count));
            game.publishFinish(full ? lastOrder : ranks & seats);
            return finishRace(game);
        }
        return false;
    }
    unsigned previous=0;
    unsigned check() const {
        const auto ro=read(0x50d8f0);
        if (!ro || ro>0x1fffe00 || read(ro+0x190)!=fieldSize) return 0;
        unsigned hash=fieldSize, cars[online::capacity]{};
        for (unsigned i=0;i<fieldSize;i++) {
            const unsigned r=read(ro+0x10+4*i);
            if (read(r)!=0x53ad10) return 0;
            const auto car=read(r+0x1c);
            if (car<0x600000 || car>0x1fffe00) return 0;
            for (unsigned j=0;j<3;++j) hash=(hash^read(car+0x154+j*4))*16777619u;
            // Impact animations can differ by one step. Compare the
            // actual pairing of drivers sharing a vehicle on this step.
            cars[i]=car;
            unsigned driver=0;
            while (cars[driver]!=car) ++driver;
            hash=(hash^driver)*16777619u;
        }
        return hash;
    }
    // Private US EE scratch area below the executable. The native
    // input map stores per-action press edges at +0x1c, stride 24.
    static constexpr unsigned base=0x80000, stride=0x400, device=128;
    unsigned control(unsigned p,unsigned original) {
        const unsigned i=read(p+0x90);
        if (i>=count || p!=player(i)) return original;
        const unsigned dest=base+stride*i;
        if (read(dest)==0x544898) return dest;
        const auto src=read(player(0)+0xa4);
        if (!src || src>0x1fffc00 || read(src)!=0x544898 || read(src+0x310)!=27) return original;
        std::memcpy(g_ram+dest,g_ram+src,0x3c0);
        for (unsigned j=0;j<27;++j) {
            unsigned off=dest+0x10+24*j;
            std::memset(g_ram+off+12,0,4);
            for (unsigned k=0;k<std::min(4u,read(off+8));++k)
                g_ram[off+16+2*k]=device+i;
        }
        return dest;
    }
};
GridControls grid;

// Each machine runs the original per-player results and overall payouts.
// The two local ports can take different numbers of fields to get through
// these screens. Stop at the next complete grid before exchanging input.
void cupPads(online::Race& game,PadSample* pads) {
    if (!grid.cupClock) return;
    if (++grid.cupClock>7200) { game.end(online::Race::timeout); return; }
    const auto ro=grid.read(0x50d8f0);
    if (grid.read(ro+0x190)==0) grid.unloaded=true;
    if (grid.unloaded) return;
    const unsigned leg=online::setup.leg;
    if (game.roundsPosted.load()<leg) {
        auto& event=game.cup[leg-1];
        if (online::cupPlaces(game.count,[](unsigned p){return grid.read(p);},&event)) {
            event.places=grid.ranks;
            event.lapMask=grid.lapMask;
            using namespace std::chrono_literals;
            const auto deadline=std::chrono::steady_clock::now()+120s;
            auto wait=[&](auto ready) {
                while (!ready()) {
                    if (game.reason || halted()) return false;
                    if (std::chrono::steady_clock::now()>=deadline) {
                        game.end(online::Race::timeout);
                        return false;
                    }
                    std::this_thread::sleep_for(1ms);
                }
                return true;
            };
            if (!online::synchronizeCup(game,leg,event,wait,[](unsigned address,unsigned amount) {
                    std::memcpy(g_ram+address,&amount,sizeof amount);
                })) {
                game.end(online::Race::mismatch);
                return;
            }
            game.roundsPosted.store(leg);
            if (leg==game.cup.size() && game.host) {
                game.publishFinish(event.ranks(game.count));
                finishRace(game);
            }
        }
    }
    if (leg==game.cup.size() && game.roundsPosted.load()==leg) return;
    if (grid.cupClock%90<6) pads[0].buttons=pads[1].buttons=1u<<14;
}
} // anonymous namespace

// SLUS-21191 keeps a race and arena autopilot inside each human driver's
// controller for the post-finish drive. Dispatch its two update calls to
// the appropriate built-in controller without replacing any owned objects.
unsigned gridAutopilot(unsigned component) {
    if (!grid.autopilot || !grid.tick || !online::game || component<0x600000 || component>0x1fffd00)
        return component;
    const unsigned type=grid.read(component);
    if (type!=0x56e810 && type!=0x56ea10) return component;
    const unsigned racer=grid.read(component+8);
    const unsigned i=grid.index(racer);
    if (!(grid.autopilot&(1u<<i))) return component;
    const bool battle=online::game->mode==online::Mode::battle;
    if (type==0x56ea10) {
        // A gunner needs a separate targeting state. Keep it in the same
        // private EE scratch area as the virtual controllers. Battle stores
        // its shared difficulty profile on the CPU entrants.
        const unsigned dest=GridControls::base+GridControls::stride*online::capacity+0x80*i;
        if (!(grid.gunners&(1u<<i))) {
            unsigned difficulty=0;
            const unsigned ro=grid.read(0x50d8f0);
            for (unsigned j=0;j<grid.fieldSize && !difficulty;++j) {
                const unsigned r=grid.read(ro+0x10+4*((i+j)%grid.fieldSize));
                if (r<0x600000 || r>0x1fffe00 || grid.read(r)!=0x53ad10) continue;
                const unsigned settings=grid.read(r+(battle?0x100:0xfc));
                if (settings<0x600000 || settings>0x1fffe00) continue;
                const unsigned v=grid.read(settings+(battle?0x104:0x108));
                if (v>=0x600000 && v<=0x1fffe00 && grid.read(v)==0x539448) difficulty=v;
            }
            if (!difficulty) return component;
            // Same initial state as the native CPU gunner, with no target.
            unsigned init[19]={0x5397b0,1,racer,1};
            init[18]=difficulty;
            std::memcpy(g_ram+dest,init,sizeof init);
            grid.gunners|=1u<<i;
        }
        return dest;
    }
    const unsigned ai=component+(battle?0x1ec:0xa0);
    if (grid.read(ai)!=(battle?0x5395d8:0x5396d8) || grid.read(ai+8)!=racer) return component;
    return ai;
}

// The same hit can disable a car at slightly different times in different
// cameras. Carry the host's decision through the next pose, so guests
// consume it on the same simulation step. Only seat numbers go on the wire.
unsigned gridTransition(unsigned action,unsigned event) {
    if (!grid.tick) return 0;
    const auto i=grid.index(grid.read(grid.read(action+0xd8)+0x38));
    if (i>=online::capacity) return 0;
    if (grid.replay) {
        const auto value=grid.events[i]&15;
        return value?value:15; // no transition on this step
    }
    if (event>=9 && event<=12) grid.events[i]=(grid.events[i]&16)|event;
    return 0;
}

unsigned gridWrecked(unsigned car) {
    if (grid.tick) {
        auto i=grid.index(grid.read(car+0x414));
        if (i<online::capacity) return grid.wrecked[i];
    }
    return ld32(car+0x40c);
}

unsigned gridPaused(unsigned action) {
    if (grid.tick) {
        auto i=grid.index(grid.read(grid.read(action+0xd8)+0x38));
        auto j=grid.index(grid.read(grid.read(action+0xdc)+0x38));
        if (i<online::capacity)
            return grid.wrecked[i] || (j<online::capacity && grid.wrecked[j]);
    }
    return ld32(action+0x10);
}

unsigned gridGate(unsigned racer) {
    if (!grid.tick) return 0;
    const auto i=grid.index(racer);
    if (i>=grid.count) return 0;
    if (grid.replay) return (grid.events[i]&16)?1:2;
    const auto car=grid.read(racer+0x1c);
    if (!grid.read(car+0x26c) && !grid.read(car+0x40c)) grid.events[i]|=16;
    return 0;
}

// A camera-dependent wreck can otherwise leave the guest's AI without
// a search action when the host assigns a partner a few ticks later.
unsigned gridCpuClash(unsigned racer,unsigned request) {
    if (!grid.tick || !grid.cpuRequests) return 0;
    const auto i=grid.index(racer);
    if (i<grid.count || i>=grid.fieldSize) return 0;
    if (grid.replay) return (grid.events[i]&16)?1:2;
    if (request) grid.events[i]|=16;
    return 0;
}

void gridClaim(unsigned action,unsigned target) {
    if (!grid.tick || grid.replay) return;
    auto i=grid.index(grid.read(grid.read(action+0xd8)+0x38));
    auto j=grid.index(grid.read(target+0x38));
    if (i<online::capacity && j<online::capacity && i!=j)
        grid.events[i]=(grid.events[i]&16)|(j+1);
}

unsigned gridTarget(unsigned action) {
    // Let the game handle a canceled search normally.
    if (!grid.replay || grid.read(action+0xe0)) return 0;
    const auto owner=grid.read(action+0xd8);
    const auto i=grid.index(grid.read(owner+0x38));
    if (i>=online::capacity) return 0;
    const auto j=(grid.events[i]&15)-1u;
    if (j>=online::capacity || j==i) return 1;
    const auto racer=grid.read(grid.read(0x50d8f0)+0x10+j*4);
    const auto target=grid.read(racer+0xf4);
    if (grid.index(racer)!=j || target<0x600000 || target>0x1ffff00 ||
        grid.read(target+0x38)!=racer || grid.read(target+0x48)>1 ||
        grid.read(owner+0x3c)!=action || grid.read(action+0xdc)) return 1;
    return target;
}

// Only opt in the human driving, clash, turret and role-swap logic.
// Do not give the remote drivers additional cameras or local menus.
bool gridLocal(unsigned caller) {
    if (!grid.active) return false;
    switch (caller-8) {
        case 0x160170: case 0x1603c0: case 0x160428:
        case 0x1606d4: case 0x1606fc: case 0x1609ac: case 0x1609d4:
        case 0x165dc8: case 0x165f84:
        case 0x2d0a60: case 0x2d0b10: case 0x2d0b58:
        case 0x2d1960: case 0x2d2004: case 0x2d20a0:
        case 0x18f500: case 0x18f53c: case 0x2a4f48: case 0x2a4f88:
        case 0x2cac7c: return true;
        default: return false;
    }
}
unsigned gridController(unsigned player,unsigned controller,unsigned caller) {
    if (!grid.active || !player || player>0x1ffff00) return controller;
    switch (caller-8) {
        case 0x2d0648: case 0x2d0a70: case 0x2d197c: case 0x2d1db8: case 0x2d2534:
        case 0x18d254: case 0x18f554: case 0x2a4fa0: case 0x2a4fd8: case 0x2cac8c:
            return grid.control(player,controller);
        default: return controller;
    }
}

bool gridInput(unsigned port,unsigned action,unsigned& result) {
    const unsigned i=port-GridControls::device;
    if (!grid.active || i>=grid.count) return false;
    const auto pad=grid.pads[i];
    constexpr int button[]={3,12,14,13,15,-1,-1,4,6,7,5,0,8,9,1,-1,-1,7,5,4,6,11,10,2,11,10};
    float value=0;
    if (action==5 || action==6 || action==15 || action==16) {
        const unsigned shift=action>=15?32+8*(action-15):48+8*(action-5);
        const int raw=int((pad>>shift)&255)-128;
        const float amount=std::max(0.f,(std::abs(raw)/(raw<0?128.f:127.f)-.3f)/.7f);
        value=raw<0?-amount:amount;
    } else if (action<std::size(button) && button[action]>=0 && (pad&(1ull<<button[action]))) {
        value=(action==12 || action==13)?float((pad>>(action==12?16:24))&255)/255.f:1.f;
    }
    result=std::bit_cast<unsigned>(value);
    return true;
}

void gridTick(unsigned list,unsigned caller) {
    if (!online::game || caller!=0x1d2670 || list>=0x1fffffc) return;
    auto& game=*online::game;
    if (!grid.active) {
        if (!online::setup.committed || !grid.install(game)) return;
        std::fprintf(stderr,"[grid] installed %u seat %u field %u\n",grid.count,game.seat,unsigned(g_frames));
    }
    if (!grid.read(list)) { gridStep=0; return; }
    gridStep=33333;
    if (grid.cupClock) {
        if (!grid.unloaded || online::setup.leg==3 || !grid.check()) return;
        ++online::setup.leg;
        grid.gunners=0;
        grid.lapMask={};
        grid.tick=grid.previous=grid.ranks=grid.completeTicks=grid.cupClock=online::setup.finished=0;
        grid.unloaded=grid.replay=false;
        grid.events={};
        std::fill_n(grid.wrecked,online::capacity,false);
        std::fprintf(stderr,"[grid] Grand Prix leg %u\n",online::setup.leg);
    }
    // Different views can take different numbers of updates to load.
    // Wait for a complete native grid before advancing the race clock.
    if (!grid.tick && !grid.check()) return;
    if (!grid.tick && game.mode==online::Mode::race) grid.rememberDrivers(game);
    if (grid.checkFinish(game)) return;
    const auto n=game.local.count.load();
    auto& pose=game.poses[n%online::Stream::size];
    if (game.host) {
        pose.present=false;
        pose.clashes=grid.events;
        // The first pose has no preceding step. Advertise support in
        // an unused CPU button so older hosts keep native AI behavior.
        if (!grid.tick && grid.count<grid.fieldSize) pose.clashes[grid.count]|=16;
        grid.transform(pose,true);
    }
    const bool cupBreak=game.host && game.mode==online::Mode::grandPrix && !grid.previous && grid.completeTicks>=60;
    const bool loading=grid.tick<=game.inputDelay()+1;
    if (!exchange(game,grid.pads,grid.previous,true,cupBreak,loading)) return;
    // The first delayed inputs still belong to the browser. Keep the
    // loading board (and the host's cancel button) until every connected
    // machine has actually submitted a sample from the new grid.
    const auto delay=game.inputDelay();
    if (grid.tick==delay) game.stage=online::Race::playing;
    if (game.betweenTracks(n)) {
        grid.cupClock=1;
        grid.pads={};
        grid.replay=false;
        online::setup.finished=game.activeCount();
        return;
    }
    // The tail of the settings menu is not race input.
    if (grid.tick<delay) grid.pads.fill(0x80808080ffff0000ull);
    if (grid.tick==delay && grid.pads[0]>=online::Race::choice+online::Race::lanDelay &&
        grid.pads[0]<online::Race::choice+online::Race::relayDelay)
        grid.pads[0]=0x80808080ffff0000ull;
    // Every machine hands over on the same numbered input, even when a
    // disconnect arrives with different amounts of input still buffered.
    if (game.departed.load()!=grid.autopilot && game.mode!=online::Mode::stunt) {
        const auto applied=n>delay?n-delay:0;
        for (unsigned i=1;i<game.count;++i)
            if (!game.active(i) && applied>=game.stream(i).count.load()) grid.autopilot|=1u<<i;
    }
    input::turretMouse.replay(grid.pads);
    if (!game.host && pose.present && !grid.transform(pose,false)) {
        game.end(online::Race::mismatch);
        halt("Race grid changed");
        return;
    }
    const auto& next=game.poses[(n+1)%online::Stream::size];
    grid.replay=!game.host && next.present;
    grid.events=grid.replay?next.clashes:online::GridPose::Clashes{};
    grid.syncWrecks(pose);
    if (!grid.tick) grid.cpuRequests=grid.count<grid.fieldSize && pose.present &&
                                      (pose.clashes[grid.count]&16);
    ++grid.tick;
    static const bool traceGrid=std::getenv("PS2_GRID_TRACE")!=nullptr;
    if (traceGrid && !game.host) {
        const auto ro=grid.read(0x50d8f0);
        unsigned cars[online::capacity]{};
        if (!pose.present) std::fprintf(stderr,"[sync] tick %u missing host pose\n",grid.tick);
        for (unsigned i=0;pose.present && i<grid.fieldSize;++i) {
            cars[i]=grid.read(grid.read(ro+0x10+4*i)+0x1c);
            for (unsigned j=0;j<i;++j) {
                const bool local=cars[i]==cars[j];
                const bool shared=!std::memcmp(pose.values.data()+i*online::GridPose::stride,
                                               pose.values.data()+j*online::GridPose::stride,
                                               online::GridPose::stride*sizeof(unsigned));
                if (local!=shared)
                    std::fprintf(stderr,"[sync] tick %u pair %u %u host %d guest %d events %u %u\n",
                                 grid.tick,j,i,shared,local,pose.clashes[j],pose.clashes[i]);
            }
        }
    }
    grid.previous=grid.tick%30?0:grid.check();
    if (!(grid.tick%30)) std::fprintf(stderr,"[grid] %u tick %u check %08x\n",unsigned(g_frames),grid.tick,grid.previous);
}
namespace {
