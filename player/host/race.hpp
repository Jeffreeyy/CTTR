#pragma once
#include "grid.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>

namespace cttr::machine {
unsigned gridTransition(unsigned action,unsigned event);
unsigned gridWrecked(unsigned car);
unsigned gridPaused(unsigned action);
unsigned gridGate(unsigned racer);
unsigned gridCpuClash(unsigned racer,unsigned request);
unsigned gridTarget(unsigned action);
void gridClaim(unsigned action,unsigned target);
void gridTick(unsigned list,unsigned caller);
bool gridInput(unsigned port,unsigned action,unsigned& result);
unsigned gridController(unsigned player,unsigned controller,unsigned caller);
unsigned gridAutopilot(unsigned component);
bool gridLocal(unsigned caller);
extern unsigned gridStep;
}
namespace cttr::online {
// The race simulation is lockstep. Some impacts also depend on the
// visible effects. The host supplies the transform, velocity and spin of each native
// vehicle at the start of the corresponding simulation step.
// No pointers, padding, emulator data, or guest addresses cross the wire.
struct GridPose {
    // Two 4x3 matrices (rendered chassis and physics), linear velocity
    // and angular velocity. Encode the fixed size in unpadded base64url
    // so the complete LAN datagram stays below the network MTU.
    static constexpr unsigned stride=30, words=stride*capacity, digits=words*32/6+capacity;
    static_assert(words%3==0);
    static constexpr std::string_view alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::array<unsigned,words> values{};
    // Bit 5 records the current wreck state. The remaining bits
    // describe the preceding native simulation step.
    // Bit 4 permits a human press or carries a CPU clash request.
    // The low nibble identifies a 1-based
    // partner, completion of the approach (9) or a team action (10-12).
    using Clashes=std::array<unsigned char,capacity>;
    Clashes clashes{};
    bool present=false;
    bool valid() const {
        for (unsigned i=0;i<words;i+=3) {
            float squared=0;
            const auto part=i%stride;
            for (unsigned j=0;j<3;j++) {
                const auto f=std::bit_cast<float>(values[i+j]);
                if (!std::isfinite(f) || std::abs(f)>(part<24?32768.f:1024.f)) return false;
                squared+=f*f;
            }
            if (part<24 && part%12<9 && (squared<.85f || squared>1.15f)) return false;
        }
        return true;
    }
    void append(std::string& out) const {
        if (!present) return;
        out.reserve(out.size()+digits);
        std::uint64_t bits=0;
        unsigned n=0;
        for (auto v:values) {
            bits=(bits<<32)|v;
            n+=32;
            while (n>=6) {
                n-=6;
                out+=alphabet[(bits>>n)&63];
            }
        }
        for (auto event:clashes) out+=alphabet[event];
    }
    bool parse(std::string_view in) {
        present=false;
        if (in.empty()) return true;
        if (in.size()!=digits) return false;
        for (unsigned i=0;i<capacity;++i) {
            const auto v=alphabet.find(in[digits-capacity+i]);
            if (v==alphabet.npos || (v&15)>12 || (v&15)==i+1) return false;
            clashes[i]=static_cast<unsigned char>(v);
        }
        in.remove_suffix(capacity);
        std::uint64_t bits=0;
        unsigned n=0,index=0;
        for (auto c:in) {
            const auto v=alphabet.find(c);
            if (v==alphabet.npos) return false;
            bits=(bits<<6)|v;
            n+=6;
            if (n>=32) {
                n-=32;
                values[index++]=unsigned(bits>>n);
            }
        }
        present=valid();
        return present;
    }
};
struct Input {
    std::uint64_t pad=0;
    unsigned check=0;
};

// The game child records native lap crossings and the results panel.
// The parent reads a completed record only after roundsPosted advances.
struct CupRound {
    std::array<unsigned,capacity> awards{},bonuses{},totals{},lapMask{};
    unsigned places=0;
    unsigned ranks(unsigned players) const {
        unsigned result=0;
        for (unsigned i=0;i<players;++i) {
            unsigned place=1;
            for (auto score:totals) place+=score>totals[i];
            result|=place<<(4*i);
        }
        return result;
    }
};

// One producer and one consumer per direction. The lobby process relays
// pad samples and validated host poses. The child owns the machine.
struct Stream {
    static constexpr unsigned size=128;
    Input data[size]{};
    // Published with count, like the input. Each clock is local to one PC.
    unsigned stamp[size]{};
    static unsigned now() {
        using namespace std::chrono;
        return unsigned(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
    }
    std::atomic<unsigned> count{};
    Input at(unsigned n) const { return data[n%size]; }
    void push(Input input,unsigned ms=now()) {
        const auto i=count.load();
        data[i%size]=input;
        stamp[i%size]=ms;
        count.store(i+1);
    }
};
static_assert(std::atomic<unsigned>::is_always_lock_free);
struct Race {
    // At 30 samples/sec the guest's one-step lookahead for host clash
    // events leaves just one step of RTT budget on a two-step buffer.
    static constexpr unsigned lanDelay=2, relayDelay=4;
    unsigned delay=lanDelay;
    // Keep the receive window fixed. Only the simulation thread sets the
    // agreed playback delay, once before the grid begins to drive.
    unsigned playback=0;
    unsigned inputDelay() const { return playback?playback:delay; }
    enum { running, ended, timeout, mismatch, failed };
    std::atomic<unsigned> reason{};
    Stream local, remote, extra[capacity-2];
    GridPose poses[Stream::size]{};
    static constexpr unsigned packetSize=45, frameSize=packetSize+GridPose::digits;
    unsigned seat=0, count=2;
    Mode mode=Mode::race;
    Pick racers[capacity]{};
    // A seat is never reassigned during a match. The transport publishes
    // a departure after delivering that player's final numbered input.
    std::atomic<unsigned> departed{};
    void drop(unsigned i) {
        if (i && i<count && i!=seat) departed.fetch_or(1u<<i);
    }
    bool active(unsigned i) const { return i<count && !(departed.load()&(1u<<i)); }
    unsigned activeCount() const { return count-std::popcount(departed.load()); }
    // The final sample is ordered with the inputs and keyed by match ID.
    // It has no pose, a reserved check and a tagged payload. The host
    // publishes the full Race field or the participating seats for other
    // modes. Guests echo the exact result before the host releases
    // the room. LAN repeats these like any sample.
    static constexpr unsigned finishTag=0x46534c54;
    // An ordered host marker pauses the input clock during native cup
    // results and loading. It replaces a sample with no scheduled check.
    static constexpr Input cupBreak{0x4354545243555021ull,0x47504350};
    bool betweenTracks(unsigned n) {
        if (mode!=Mode::grandPrix || stream(0).count.load()<=n) return false;
        const auto hostInput=stream(0).at(n);
        return hostInput.pad==cupBreak.pad && hostInput.check==cupBreak.check;
    }
    // Each ordered result sample carries two pairs of 16-bit payouts.
    // Four samples fit the existing receive window, including UDP retries.
    static constexpr unsigned cupParts=capacity/2, payoutTag=0x47505000;
    static_assert(cupParts<=lanDelay+2);
    static Input payoutPart(const CupRound& round,unsigned leg,unsigned part) {
        const auto pair=[&](unsigned i) {
            return std::uint64_t(round.awards[i])|(std::uint64_t(round.bonuses[i])<<16);
        };
        return {pair(2*part)|(pair(2*part+1)<<32),payoutTag+leg*cupParts+part};
    }
    bool payoutSample(unsigned n) {
        if (mode!=Mode::grandPrix) return false;
        const auto code=stream(0).at(n).check-payoutTag;
        const auto offset=code%cupParts+1;
        return code>=cupParts && code<(1+cup.size())*cupParts &&
               n>=offset && betweenTracks(n-offset);
    }
    static constexpr std::uint64_t finishPrefix=0x4354545200000000ull;
    std::atomic<unsigned> standings{}, acknowledgements{};
    static unsigned place(unsigned ranks,unsigned i) { return (ranks>>(4*i))&15u; }
    static bool validPlaces(unsigned ranks,unsigned size,unsigned absent=0) {
        if (size<2 || size>capacity) return false;
        for (unsigned i=0;i<capacity;++i) {
            unsigned rank=place(ranks,i);
            // Computer drivers in small rooms can take the other places.
            if (i>=size ? rank!=0 : (!rank && !(absent&(1u<<i))) || rank>capacity) return false;
        }
        return true;
    }
    // Race uses the spare four-bit slots in the existing result packet.
    // Accept compact results from an older host. Never treat missing
    // drivers as part of the controller stream or acknowledgement mask.
    std::atomic<unsigned> cpuDrivers{}; // local grid, driver index + 1
    bool fullField(unsigned ranks) const {
        return mode==Mode::race && validPlaces(ranks,capacity);
    }
    bool validFinish(unsigned ranks) const {
        return validPlaces(ranks,count,departed.load()) || fullField(ranks);
    }
    void publishFinish(unsigned ranks) {
        standings.store(ranks);
        if (host) poses[local.count.load()%Stream::size].present=false;
        local.push({finishPrefix|ranks,finishTag});
    }
    bool confirmed() const {
        return host && standings.load() && (acknowledgements.load()|departed.load()|1u)==(1u<<count)-1;
    }
    Stream& stream(unsigned i) {
        if (i==seat) return local;
        const unsigned k=i-(i>seat);
        return k?extra[k-1]:remote;
    }
    unsigned available() {
        unsigned n=local.count.load();
        const unsigned absent=departed.load();
        for (unsigned i=0;i<count;++i)
            if (!(absent&(1u<<i))) n=std::min(n,stream(i).count.load());
        return n;
    }
    // During the browser only pad zero is used. Guests echo the index
    // of the latest host input and their local turnaround in milliseconds.
    // No extra packets, clock alignment or relay changes are required.
    static constexpr std::uint64_t echo=0xc71e000000000000ull;
    static constexpr std::uint64_t choice=0x43545452d1000000ull;
    std::uint64_t menuInput(std::uint64_t pad,unsigned ms) {
        if (host || delay!=relayDelay) return pad;
        auto& src=stream(0);
        const auto count=src.count.load();
        if (!count) return pad;
        const unsigned n=count-1;
        return echo|(std::uint64_t(n)<<16)|std::min(ms-src.stamp[n%Stream::size],65535u);
    }
    unsigned chooseDelay(unsigned n) {
        if (delay!=relayDelay) return delay;
        unsigned required=lanDelay;
        for (unsigned i=1;i<count;++i) {
            if (!active(i)) continue;
            auto& guest=stream(i);
            unsigned samples[64], used=0;
            const auto end=std::min(n,guest.count.load());
            for (unsigned k=end>64?end-64:0;k<end;++k) {
                const auto pad=guest.at(k).pad;
                const unsigned ack=unsigned(pad>>16);
                if (pad>>48!=echo>>48 || ack>=n || n-ack>Stream::size) continue;
                const unsigned elapsed=guest.stamp[k%Stream::size]-local.stamp[ack%Stream::size];
                const unsigned turnaround=pad&65535;
                if (elapsed>=turnaround) samples[used++]=elapsed-turnaround;
            }
            if (used<24) return relayDelay; // short setup or older guest
            std::sort(samples,samples+used);
            const unsigned p95=samples[used-1-used/20];
            required=std::max(required,p95<=30?2u:p95<=60?3u:relayDelay);
        }
        return required;
    }
    void startGrid(unsigned n) {
        playback=delay;
        if (delay!=relayDelay) return;
        const auto decision=stream(0).at(n).pad;
        if (decision>=choice+lanDelay && decision<choice+relayDelay)
            playback=unsigned(decision-choice);
        std::fprintf(stderr,"[grid] online input delay %u samples\n",playback);
    }
    bool gather(unsigned n,Pads& pads) {
        if (n>=available()) return false;
        const bool intermission=betweenTracks(n);
        const bool payout=payoutSample(n);
        const auto check=intermission?0:local.at(n).check;
        for (unsigned i=0;i<count;++i) {
            // Preserve any inputs already accepted before a disconnect.
            // A released pad has both sticks centered, not at full tilt.
            if (!active(i) && n>=stream(i).count.load()) {
                pads[i]=payout?0:0x8080808000000000ull;
                continue;
            }
            const auto v=stream(i).at(n);
            if (!i && intermission) { pads[i]=0; continue; }
            if (v.check!=check || (payout && v.pad!=local.at(n).pad)) { end(mismatch);return false; }
            pads[i]=payout?0:v.pad;
        }
        return true;
    }
    std::atomic<unsigned> frame{};
    std::array<CupRound,3> cup{};
    std::atomic<unsigned> roundsPosted{};
    unsigned parent=0;
    // Local to this PC. Never transmitted in the input stream. The original
    // player window owns the frame, taskbar entry, and fullscreen state.
    std::uintptr_t ownerWindow=0;
    std::atomic<std::uintptr_t> surfaceWindow{};
    enum Stage : unsigned { boot, browser, loading, playing };
    std::atomic<unsigned> stage{boot};
    std::atomic<bool> controlsOpen{}, surfaceVisible{}, toggleFullscreen{};
    bool host=false;
    char name[64]{};

    void end(unsigned why=ended) {
        unsigned expected=running;
        reason.compare_exchange_strong(expected,why);
    }

    std::string message(const std::string& id,unsigned n,unsigned source=capacity) {
        const auto item=(source==capacity?local:stream(source)).at(n);
        char buf[64];
        std::snprintf(buf,sizeof buf,"I %s %08x %016llx %08x",id.c_str(),n,
                      static_cast<unsigned long long>(item.pad),item.check);
        std::string packet(buf);
        if ((source==capacity?seat:source)==0) poses[n%Stream::size].append(packet);
        return packet;
    }

    bool receive(std::string_view packet,const std::string& id,unsigned source=capacity) {
        if (source==capacity) source=seat?0:1;
        if (!active(source) || source==seat) return false;
        auto& incoming=stream(source);
        if ((packet.size()!=packetSize && (source!=0 || packet.size()!=frameSize)) || !packet.starts_with("I ") || packet.substr(2,8)!=id ||
            packet[10]!=' ' || packet[19]!=' ' || packet[36]!=' ') return false;
        auto number=[](std::string_view s,auto& out) {
            auto result=std::from_chars(s.data(),s.data()+s.size(),out,16);
            return result.ec==std::errc{} && result.ptr==s.data()+s.size();
        };
        unsigned n;
        Input item;
        if (!number(packet.substr(11,8),n) || !number(packet.substr(20,16),item.pad) ||
            !number(packet.substr(37,8),item.check)) return false;
        // A stalled peer can never overwrite an input yet to be consumed.
        if (n!=incoming.count.load() || n>local.count.load()+delay+1) return false;
        if (!source && !poses[n%Stream::size].parse(packet.substr(packetSize))) return false;
        if (item.check==finishTag && (item.pad>>32)==(finishPrefix>>32) && packet.size()==packetSize) {
            unsigned ranks=unsigned(item.pad);
            if (!validFinish(ranks)) return false;
            if (!source) {
                if (standings.load()) return false;
                standings.store(ranks);
            } else if (host && standings.load()==ranks) {
                acknowledgements.fetch_or(1u<<source);
            }
            // The final sample is not input. Never pass it to the delayed
            // simulation or compare it as a checksum on a slower peer.
            return true;
        }
        incoming.push(item);
        return true;
    }

    bool pair(unsigned n,std::uint64_t& p1,std::uint64_t& p2) {
        if (n>=local.count || n>=remote.count) return false;
        auto a=local.at(n), b=remote.at(n);
        if (a.check!=b.check) { end(mismatch); return false; }
        p1=host?a.pad:b.pad;
        p2=host?b.pad:a.pad;
        return true;
    }
};
// The race child owns the native drivers and their virtual controllers.
// Parent processes retain their own lobby connections.
inline std::shared_ptr<Race> game;
// Keep a fixed lens while the native board runs on the shared menu clock.
inline constexpr float raceAspect=16.f/9;
// The first synchronized screen is the selected mode's level or cup browser.
inline constexpr unsigned barrier=4380;
inline bool preparing() {
    return game && (game->frame.load()<barrier || game->stage==Race::loading);
}

#ifdef _WIN32
std::shared_ptr<Race> createRace(bool host);
std::shared_ptr<Race> openRace(const std::string& name);
#endif
}
