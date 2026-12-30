// Select the agreed mode on the native Multiplayer Setup board before
// releasing the host's controller at the synchronized browser.
void setupRace(std::uint64_t frame, PadSample* pads) {
    constexpr unsigned cross=1u<<14, start=1u<<3, down=1u<<6, catalogFrame=3700;
    const auto mode=online::game->mode;
    if (frame==catalogFrame && (!online::validMode(mode) || !online::openRaceCatalog(g_ram))) {
        online::game->end(online::Race::failed);
        halt("Unexpected multiplayer catalog");
        return;
    }
    struct Step { unsigned at, button=cross, fields=6; };
    static constexpr Step steps[]={
        {2190,start,5},{2510,start},{2730},{3010},{3220},{3490},
        {3720,down},{3790},{4050},{4260}
    };
    for (auto s:steps) if (frame>=s.at && frame<s.at+s.fields) pads[0].buttons=s.button;
    constexpr unsigned right=1u<<5;
    if ((mode==online::Mode::grandPrix || mode==online::Mode::stunt) &&
        ((frame>=4140 && frame<4146) || (frame>=4176 && frame<4182))) pads[0].buttons=right;
    if ((mode==online::Mode::battle || mode==online::Mode::stunt) &&
        frame>=4212 && frame<4218) pads[0].buttons=down;
}

std::uint64_t encodePad(const PadSample& pad) {
    std::uint64_t data=pad.buttons | (std::uint64_t(pad.l2)<<16) | (std::uint64_t(pad.r2)<<24);
    for (int i=0;i<4;i++) data|=std::uint64_t(pad.axes[i])<<(32+i*8);
    return data;
}

void decodePad(PadSample& pad,std::uint64_t data) {
    pad.buttons=std::uint16_t(data);
    pad.l2=std::uint8_t(data>>16);
    pad.r2=std::uint8_t(data>>24);
    for (int i=0;i<4;i++) pad.axes[i]=std::uint8_t(data>>(32+i*8));
}

// The menu uses the video clock. Once the grid is installed use the
// native race update clock, independently of display refresh or camera.
bool gridLive=false;
std::uint64_t physicalPad=0;
// The race child has exclusive write access to its local input stream.
bool finishRace(online::Race& game) {
    const auto ranks=game.standings.load();
    if (!ranks) return false;
    using namespace std::chrono_literals;
    if (!game.host) game.publishFinish(ranks);
    const auto until=std::chrono::steady_clock::now()+15s;
    while (!game.reason && !halted()) {
        if (game.confirmed()) game.end();
        else if (std::chrono::steady_clock::now()>=until) game.end(online::Race::timeout);
        else std::this_thread::sleep_for(1ms);
    }
    halt("Race complete");
    return true;
}

bool exchange(online::Race& game,online::Pads& pads,unsigned check=0,bool syncPose=false,
              bool cupBreak=false,bool loading=false) {
    using namespace std::chrono_literals;
    using Clock=std::chrono::steady_clock;
    const auto n=game.local.count.load();
    if (finishRace(game)) return false;
    game.local.push(cupBreak?online::Race::cupBreak:online::Input{physicalPad,check});
    const auto target=n>online::Race::delay?n-online::Race::delay:0;
    const auto deadline=Clock::now()+(n==0?600s:loading?120s:15s);
    auto waitingForPose=[&] {
        return syncPose && !game.host && game.stream(0).count.load()<=n+1 && !game.betweenTracks(n);
    };
    while (!game.reason && !halted() && !game.standings.load() && (waitingForPose() || !game.gather(target,pads))) {
        if (Clock::now()>deadline) game.end(online::Race::timeout);
        else std::this_thread::sleep_for(1ms);
    }
    if (finishRace(game)) return false;
    if (game.reason) halt("Race ended");
    return !game.reason && !halted();
}

void cupPads(online::Race& game,PadSample* pads);
void racePads(online::Race& game, PadSample* pads) {
    const auto frame=unsigned(g_frames);
    game.frame=frame;
    physicalPad=encodePad(pads[0]);
    pads[0]=pads[1]=PadSample{};
    pads[0].connected=pads[1].connected=true;
    if (game.reason) { halt("Race ended"); return; }
    if (frame<online::barrier) { setupRace(frame,pads); return; }
    if (gridLive) {
        if (!finishRace(game) && game.mode==online::Mode::grandPrix) cupPads(game,pads);
        return;
    }
    static online::Pads menu{};
    if (!(frame&1) && !exchange(game,menu)) return;
    decodePad(pads[0],menu[0]);
    if (!online::setup.apply(pads,input::current.load()==input::Mode::splitRace)) {
        game.end();
        halt("Returned to lobby");
    }
}
