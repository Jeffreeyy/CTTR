#pragma once
#include "../player/host/race.hpp"
#include <cstring>

namespace cttr::online {
// SLUS-21191 stores its multiplayer catalog separately from story
// progression. Only touch this table in the disposable race process.
// Check the US table and the name pointers before changing any entries.
inline bool openRaceCatalog(unsigned char* ram) {
    constexpr unsigned base=0x511ce8, stride=20;
    auto entry=[&](unsigned i){return ram+base+i*stride;};
    auto named=[&](unsigned i,unsigned at,const char* expected) {
        unsigned name;
        std::memcpy(&name,entry(i),4);
        return name==at && !std::strcmp(reinterpret_cast<const char*>(ram+at),expected);
    };
    if (!named(0,0x555558,"adventure1") || !named(24,0x555658,"speed_fast") ||
        !named(27,0x555688,"crashtripod") || !named(50,0x5557b8,"vcsteamer")) return false;
    // Entries 0..23 include the five cups and the arenas as well as circuits.
    for (unsigned i=0;i<51;++i) entry(i)[4]=0;
    return true;
}

// The EE thread owns both menu draws and pad delivery. Observe live native
// widgets so navigation and joining never rely on a player's reaction time.
struct RaceSetup {
    enum Page { track, options, joining, drivers, racing };
    Page page=track;
    unsigned confirmation=0;
    unsigned joinClock=0;
    unsigned joinHint[2]{};
    bool released[2]{};
    bool committed=false;
    std::u16string finishHint;
    unsigned finished=0;
    unsigned leg=1;

    void enter(Page next) {
        // Hide the native two-pad setup as soon as its first widget is
        // observed, before presenting that field. Only a verified grid
        // can release the loading board.
        if (game && (next==joining || next==drivers)) game->stage=Race::loading;
        if (page==next) return;
        page=next;
        joinClock=confirmation=0;
        joinHint[0]=joinHint[1]=0;
        released[0]=released[1]=false;
    }

    // Everyone advances through the same native screens. Only the host
    // supplies the settings, independent of the local choice of camera.
    const char16_t* observe(unsigned widget,unsigned id,std::u16string_view text) {
        // A synchronized match consumes pad samples at the grid. The
        // earlier native skip action would advance only one machine.
        if (text==u"\xb9 Start Now" || text==u"\xb9 START NOW" ||
            text==u"Start Now" || text==u"START NOW") return u" ";
        if (committed && (text==u"CONTINUE" || text==u"Continue" ||
                          text.ends_with(u" CONTINUE") || text.ends_with(u" Continue"))) {
            if (!game) return nullptr;
            if (game->mode==Mode::stunt || game->mode==Mode::battle) return u"FINAL STANDINGS...";
            if (finished==game->activeCount())
                return game->mode==Mode::grandPrix && leg<3?u"NEXT TRACK...":u"FINAL STANDINGS...";
            finishHint=u"FINISHED  0 / 0";
            finishHint[10]=char16_t('0'+finished);
            finishHint[14]=char16_t('0'+game->activeCount());
            return finishHint.c_str();
        }
        if (widget==0xeb9630 && text==u"Grand Prix") {
            enter(track);
            return u"Host - Cup";
        }
        if (widget==0xebc0d0 && text==u"Level Selection") {
            enter(track);
            return game && game->mode!=Mode::race?u"Host - Arena":u"Host - Track";
        }
        if (widget==0xed5e80 && text==u"Level Options") {
            enter(options);
            if (game && game->mode==Mode::battle) return u"Host - Battle";
            if (game && game->mode==Mode::stunt) return u"Host - Time";
            return u"Host - Laps";
        }
        if (id==0x8dca9fbf && text==u"Difficulty Selection") {
            enter(options);
            return u"Host - Difficulty";
        }
        if (id==0x9a18a53e && text==u"Vehicle Speed") {
            enter(options);
            return u"Host - Speed";
        }
        if (widget==0xeb2ea0 && text==u"Number Of Players") {
            enter(joining);
            return u" ";
        }
        if ((widget==0xeb1b20 || widget==0xeb2540) &&
            (text==u"PRESS \xb9 TO JOIN" || text==u"\xb9 USE NAME" || text==u"\xb9 READY")) {
            enter(joining);
            joinHint[widget==0xeb2540]=6;
            return u" ";
        }
        if (widget==0xebd610 && text==u"Character Select") {
            enter(drivers);
            return u" ";
        }
        if (id==0x2999f329 && text==u"Proceed to game?") {
            if (!confirmation) confirmation=1;
            return u" ";
        }
        if (page==drivers && confirmation) {
            if (text==u"No" || text==u"NO" || text==u"Yes" || text==u"YES") return u" ";
        }
        if (id==0xe8ed8787 && text==u"PLAYER") return page==drivers?u" ":u"HOST";
        if (id==0xe8ed8786 && text==u"2P") return page==drivers?u" ":u"GUEST";
        return nullptr;
    }

    template<class Pad> void apply(Pad* pads,bool onTrack) {
        if (onTrack) enter(racing);
        if (page==racing) return;
        constexpr unsigned cross=1u<<14,triangle=1u<<12;
        for (int i=0;i<2;++i) {
            auto& pad=pads[i];
            if (!(pad.buttons&(cross|triangle))) released[i]=true;
            if (page==joining || page==drivers || i==1) {
                pad=Pad{};
                pad.connected=true;
                // Advance only a visible join/name/ready prompt. Release
                // between presses and stop individually as each pad joins.
                if (page==joining && joinHint[i] && (joinClock+40-i*10)%40<6)
                    pad.buttons=cross;
                // The lobby owns all eight selections. Advance past the
                // two temporary controller entries, then accept the grid.
                if (page==drivers) {
                    if (!confirmation && (joinClock+32-i*10)%40<6) pad.buttons=cross;
                    if (!i && confirmation>=28 && confirmation<34) pad.buttons=0x20;
                    if (!i && confirmation>=60 && (confirmation-60)%40<6) pad.buttons=cross;
                    if (confirmation>=82) committed=true;
                }
            } else {
                if (!released[i]) pad.buttons&=~(cross|triangle);
                // Back on the first shared screen opens the host controls.
                // Never let an unconfirmed press terminate the match.
                if (page==track && (pad.buttons&triangle)) {
                    if (game && game->host) game->controlsOpen=true;
                    pad.buttons&=~triangle;
                }
            }
            if (joinHint[i]) --joinHint[i];
        }
        if (page==joining || page==drivers) ++joinClock;
        if (confirmation) ++confirmation;
    }
};
inline RaceSetup setup;
}
