#pragma once
#include "../player/host/race.hpp"

namespace cttr::online {
// The US Grand Prix results panel maintains three arrays in seat order.
// The position payout excludes the KO bonus. Both contribute to totals.
// Wait for the full event payout to be posted before ranking the totals.
template<class Read>
unsigned cupPlaces(unsigned players,Read read,CupRound* event=nullptr) {
    if (players<2 || players>capacity || read(0x611860)!=0x54cce8 || read(0x611868)!=0x60da70) return 0;
    CupRound result;
    for (unsigned i=0;i<capacity;++i) {
        result.awards[i]=read(0x611890+4*i);
        result.bonuses[i]=read(0x6118b0+4*i);
        result.totals[i]=read(0x611870+4*i);
        if (!result.awards[i] || result.awards[i]>result.totals[i] ||
            result.bonuses[i]>result.totals[i]-result.awards[i]) return 0;
    }
    if (event) *event=result;
    return result.ranks(players);
}

// Impact timing can credit a KO to a different driver on another camera.
// Commit one host table before continuing the native results screens.
// Guests echo the actual amounts. No pointers or lap state are transmitted.
template<class Wait,class Write>
bool synchronizeCup(Race& game,unsigned leg,CupRound& round,Wait wait,Write write) {
    if (game.mode!=Mode::grandPrix || !leg || leg>game.cup.size() ||
        game.roundsPosted.load()!=leg-1) return false;
    const unsigned start=game.local.count.load();
    if (!start || !game.betweenTracks(start-1)) return false;
    const auto finish=start+Race::cupParts;
    if (game.host) {
        // Even a slower guest must have submitted the boundary input
        // before receiving a burst of four numbered samples.
        if (!wait([&]{return game.available()>=start;})) return false;
    } else {
        if (!wait([&]{return game.stream(0).count.load()>=finish;})) return false;
    }
    CupRound agreed=round;
    for (unsigned i=0;i<capacity;++i) {
        if (!game.host) {
            const auto part=game.stream(0).at(start+i/2);
            if (part.check!=Race::payoutTag+leg*Race::cupParts+i/2) return false;
            const auto pair=unsigned(part.pad>>(32*(i%2)));
            agreed.awards[i]=pair&0xffff;
            agreed.bonuses[i]=pair>>16;
        }
        const auto previous=leg==1?0:game.cup[leg-2].totals[i];
        if (!agreed.awards[i] || agreed.awards[i]>0xffff || agreed.bonuses[i]>0xffff) return false;
        agreed.totals[i]=previous+agreed.awards[i]+agreed.bonuses[i];
        if (game.host && round.totals[i]!=agreed.totals[i]) return false;
    }
    if (!game.host) {
        // Only accept the placement payouts for this race and difficulty.
        auto expected=round.awards,actual=agreed.awards;
        std::sort(expected.begin(),expected.end());
        std::sort(actual.begin(),actual.end());
        if (actual!=expected) return false;
        for (unsigned i=0;i<capacity;++i) {
            write(0x611890+4*i,agreed.awards[i]);
            write(0x6118b0+4*i,agreed.bonuses[i]);
            write(0x611870+4*i,agreed.totals[i]);
        }
        round=agreed;
    }
    for (unsigned part=0;part<Race::cupParts;++part) {
        if (game.host) game.poses[(start+part)%Stream::size].present=false;
        game.local.push(Race::payoutPart(agreed,leg,part));
    }
    if (!wait([&]{return game.available()>=finish || (!game.host && game.standings.load());})) return false;
    Pads ignored{};
    for (unsigned n=start;n<finish && n<game.available();++n)
        if (!game.gather(n,ignored)) return false;
    return true;
}

// SLUS-21191 uses the active ModeManager control's terminal state for
// both arenas. This is set after the KO goal or stunt timer has resolved.
// Score ties keep the same place. Battle counts each team only once.
template<class Read>
unsigned arenaPlaces(Mode mode,unsigned players,Read read) {
    if ((mode!=Mode::battle && mode!=Mode::stunt) || players<2 || players>capacity) return 0;
    const auto object=[&](unsigned p,unsigned type) {
        return p>=0x600000 && p<=0x1fffe00 && !(p&3) && read(p)==type;
    };
    const bool battle=mode==Mode::battle;
    const auto control=read(read(0x511cdc)+0x18);
    if (!object(control,battle?0x53b580:0x567fb8) || read(control+0xc)!=6) return 0;
    const auto grid=read(0x50d8f0);
    const auto size=battle?capacity:players;
    if (!grid || grid>0x1fffe00 || read(grid+0x190)!=size) return 0;
    unsigned scores[capacity]{},team[capacity]{};
    if (battle) {
        // The native team table contains four driver indices followed by
        // four gunner indices. Role swaps do not change a team's total.
        const auto config=read(control+0x120);
        if (!object(config,0x53b838)) return 0;
        unsigned assigned=0;
        for (unsigned i=0;i<capacity;++i) {
            const auto seat=(read(config+0x34+(i&4))>>(8*(i%4)))&255;
            if (seat>=capacity || (assigned&(1u<<seat))) return 0;
            assigned|=1u<<seat;
            team[seat]=i%4;
        }
    }
    for (unsigned i=0;i<size;++i) {
        const auto racer=read(grid+0x10+4*i);
        if (!object(racer,0x53ad10)) return 0;
        const auto data=read(racer+(battle?0xf0:0x30));
        if (!object(data,battle?0x53bb58:0x5685e8) || read(data+8)!=racer) return 0;
        if (!battle) team[i]=i;
        scores[team[i]]+=read(data+(battle?0x10:0xd8));
    }
    unsigned places=0;
    for (unsigned i=0;i<players;++i) {
        unsigned rank=1;
        for (unsigned j=0;j<(battle?4:players);++j) rank+=scores[j]>scores[team[i]];
        places|=rank<<(4*i);
    }
    return places;
}
}
