#include "lobby.hpp"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <windows.h>
#include <bcrypt.h>
#include <chrono>

namespace cttr::online {
namespace {
using namespace std::chrono_literals;
using Clock=std::chrono::steady_clock;
constexpr unsigned short port=21191;
struct Datagram {
    SOCKET fd=INVALID_SOCKET;
    ~Datagram() {
        if (fd!=INVALID_SOCKET) closesocket(fd);
        WSACleanup();
    }
    void send(const sockaddr_in& destination,const std::string& data) const {
        sendto(fd,data.data(),int(data.size()),0,reinterpret_cast<const sockaddr*>(&destination),sizeof(destination));
    }
};
sockaddr_in address(unsigned long ip,unsigned short number) {
    sockaddr_in peer{};
    peer.sin_family=AF_INET;
    peer.sin_addr.s_addr=htonl(ip);
    peer.sin_port=htons(number);
    return peer;
}
bool same(const sockaddr_in& a,const sockaddr_in& b) {
    return a.sin_addr.s_addr==b.sin_addr.s_addr && a.sin_port==b.sin_port;
}
}

// Trusted LAN only. Discovery broadcasts just the prefix. The remaining
// digits, seat status and heartbeats travel directly between the participating PCs.
// Repeating the current state lets a later packet repair a dropped update.
std::string Client::lan(unsigned generation,Status room,bool loopback) {
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2,2),&data)) return "Networking unavailable";
    Datagram channel{socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP)};
    const auto fd=channel.fd;
    if (fd==INVALID_SOCKET) return "Cannot open LAN socket";
    const auto local=address(loopback?INADDR_LOOPBACK:INADDR_ANY,room.host?port:0);
    const int yes=1;
    const auto setting=room.host?SO_EXCLUSIVEADDRUSE:SO_BROADCAST;
    if (setsockopt(fd,SOL_SOCKET,setting,reinterpret_cast<const char*>(&yes),sizeof(yes)) ||
        bind(fd,reinterpret_cast<const sockaddr*>(&local),sizeof(local)))
        return room.host?"LAN host port in use":"Cannot join LAN";
    u_long nonblocking=1;
    if (ioctlsocket(fd,FIONBIO,&nonblocking)) return "LAN unavailable";
    if (room.host) {
        ULONG random=0;
        if (BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(&random),sizeof(random),
                            BCRYPT_USE_SYSTEM_PREFERRED_RNG)!=0) return "Cannot create code";
        room.code=std::to_string(100000000+random%100000000).substr(1);
        room.phase=Phase::room;
    }

    const auto prefix=room.code.substr(0,4);
    const auto find="CTTR4 FIND "+prefix, here="CTTR4 HERE "+prefix;
    const auto key="CTTR4 "+room.code+" ";
    struct Peer {
        sockaddr_in address{};
        Clock::time_point seen{};
        unsigned revision=0;
    };
    Peer peers[capacity]{};
    auto nextSend=Clock::time_point{},repeat=nextSend;
    const auto started=Clock::now();
    if (room.host) {
        room.slot=0;
        room.members[0]={room.nickname.empty()?"HOST":room.nickname};
    }
    std::shared_ptr<Race> link;
    std::string ended;
    unsigned sent[capacity]{},revision=0;
    Member wanted;
    // Keep the launch roster intact for assigning network seat numbers,
    // including peers who have yet to receive their first match snapshot.
    auto roster=[&] {
        Status current=room;
        if (link) {
            unsigned seat=0;
            for (auto& m:current.members) if (m && !link->active(seat++)) m={};
        }
        return current;
    };
    auto leaveSlot=[&](unsigned slot) {
        if (link) {
            unsigned seat=0;
            for (unsigned i=0;i<slot;++i) seat+=bool(room.members[i]);
            link->drop(seat);
        } else room.members[slot]={};
        peers[slot]={};
        nextSend={};
    };
    auto finish=[&] {
        if (!link) return;
        ended=room.match;
        room=roster();
        link->end();
        link.reset();
        room.reset();
        wanted.ready=false;
        nextSend={};
    };
    auto begin=[&](const std::string& id) {
        link=prepareRace(room);
        if (!link) return false;
        std::fill_n(sent,capacity,0);
        room.match=id;
        nextSend={};
        return true;
    };
    auto send=[&](unsigned i,const std::string& msg) {
        if (peers[i].address.sin_port) channel.send(peers[i].address,key+msg);
    };
    auto sendState=[&](unsigned i) {
        send(i,room.snapshot(i)+" "+(room.match.empty()?"-":room.match)+" "+std::to_string(peers[i].revision));
        if (link) for (unsigned s=1;s<link->count;++s) if (!link->active(s))
            send(i,"LEFT "+room.match+" "+char('0'+s)+" "+std::to_string(link->stream(s).count.load()));
    };
    auto number=[](std::string_view token,unsigned& n) {
        auto result=std::from_chars(token.data(),token.data()+token.size(),n);
        return result.ec==std::errc{} && result.ptr==token.data()+token.size();
    };
    while (true) {
        const auto now=Clock::now();
        if (room.host) {
            for (unsigned i=1;i<capacity;++i)
                if (peers[i].address.sin_port && now-peers[i].seen>7s) leaveSlot(i);
        } else if (room.slot==capacity ? now-started>5s : now-peers[0].seen>7s)
            return room.slot==capacity?"LAN room not found":"Lost LAN host";
        {
            std::lock_guard lock(mutex_);
            if (generation!=generation_) {
                if (room.host) {
                    for (unsigned i=1;i<capacity;++i) if (room.members[i]) send(i,"EXIT");
                } else if (room.slot<capacity) send(0,"EXIT");
                return {};
            }
            if (link && link->reason) {
                if (!room.host) {
                    send(0,"EXIT");
                    return "Left the match";
                }
                finish();
            }
            if (mode_>=0) {
                if (!link && room.changeMode(Mode(mode_))) {
                    toggle_=false;
                    nextSend={};
                }
                mode_=-1;
            }
            if (room.slot<capacity && !link && (pick_>=0 || toggle_)) {
                auto& m=room.host?room.members[0]:wanted;
                if (pick_>=0 && !m.ready) {
                    m.driver=unsigned(pick_/3);
                    m.car=unsigned(pick_%3);
                }
                if (toggle_ && toggleRevision_==room.modeRevision) m.ready=!m.ready;
                pick_=-1;
                toggle_=false;
                ++revision;
                nextSend={};
            }
            if (start_) {
                start_=false;
                if (room.canStart()) {
                    unsigned nonce;
                    if (BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(&nonce),sizeof nonce,
                                        BCRYPT_USE_SYSTEM_PREFERRED_RNG)) return "Cannot create race";
                    char id[9];
                    std::snprintf(id,sizeof id,"%08x",nonce);
                    if (!begin(id)) return "Cannot create race";
                }
            }
            race_=link;
            auto current=roster();
            if (current!=state_) { state_=std::move(current); dirty_=true; }
        }
        // Repeat the last eight samples of each controller. The host
        // forwards assigned seat numbers based on the source socket.
        if (link) {
            for (unsigned s=0;s<link->count;++s) {
                if (!room.host && s!=link->seat) continue;
                unsigned total=link->stream(s).count.load();
                if (!total || (total==sent[s] && now<repeat)) continue;
                if (!s) {
                    // Host poses use a separate datagram per step so the
                    // largest datagram still fits within one Ethernet frame.
                    const unsigned recent=sent[s]==total?8:2;
                    const auto first=std::min(sent[s],total>recent?total-recent:0);
                    for (unsigned n=first;n<total;++n) {
                        auto pose="PAD 0"+link->message(room.match,n,s);
                        for (unsigned j=1;j<capacity;++j) if (room.members[j]) send(j,pose);
                    }
                    sent[s]=total;
                    continue;
                }
                std::string msg="PAD ";
                msg+=char('0'+s);
                for (unsigned n=total>8?total-8:0;n<total;++n) msg+=link->message(room.match,n,s);
                if (room.host) {
                    unsigned ordinal=0;
                    for (unsigned j=1;j<capacity;++j) if (room.members[j] && ++ordinal!=s) send(j,msg);
                } else send(0,msg);
                sent[s]=total;
            }
            if (now>=repeat) repeat=now+35ms;
        }
        if (now>=nextSend) {
            if (room.host) {
                for (unsigned i=1;i<capacity;++i) if (room.members[i]) sendState(i);
            } else if (room.slot==capacity) {
                channel.send(address(INADDR_LOOPBACK,port),find);
                if (!loopback) channel.send(address(INADDR_BROADCAST,port),find);
            } else {
                send(0,std::string("SET ")+char('0'+wanted.ready)+char('0'+wanted.driver)+
                       char('0'+wanted.car)+" "+std::to_string(revision)+" "+std::to_string(room.modeRevision));
            }
            nextSend=now+(link?150ms:240ms);
        }
        fd_set read;
        FD_ZERO(&read);
        FD_SET(fd,&read);
        timeval timeout{0,link?2000L:15000L};
        const auto result=select(0,&read,nullptr,nullptr,&timeout);
        if (result==SOCKET_ERROR) return "LAN connection failed";
        if (!result) continue;
        char buffer[1400];
        sockaddr_in from{};
        int size=sizeof(from);
        const auto n=recvfrom(fd,buffer,sizeof(buffer),0,reinterpret_cast<sockaddr*>(&from),&size);
        if (n<=0) continue;
        const std::string_view packet(buffer,n);
        if (room.host && packet==find) { channel.send(from,here);continue; }
        if (!room.host && room.slot==capacity && from.sin_port==htons(port) && packet==here) {
            channel.send(from,key+"JOIN "+(room.nickname.empty()?"-":room.nickname));
            continue;
        }
        if (!packet.starts_with(key)) continue;
        const auto msg=packet.substr(key.size());
        unsigned slot=0,source=0;
        if (room.host) {
            for (unsigned i=1;i<capacity;++i) if (room.members[i]) {
                ++source;
                if (same(peers[i].address,from)) {slot=i;break;}
            }
            if (!slot && msg.starts_with("JOIN ")) {
                auto name=std::string(msg.substr(5));
                if (name!="-" && !validName(name)) continue;
                for (unsigned i=1;i<capacity;++i) if (!room.members[i]) {slot=i;break;}
                if (!slot || link) {channel.send(from,key+(link?"BUSY":"FULL"));continue;}
                auto taken=[&] {return std::any_of(room.members.begin(),room.members.end(),
                    [&](auto& m){return m.name==name;});};
                if (name=="-") for (unsigned k=2;k<11;k++) {
                    name="RACER"+std::to_string(k);
                    if (!taken()) break;
                }
                if (taken()) {channel.send(from,key+"NAME");continue;}
                peers[slot]={from,now};
                room.members[slot]={name,slot};
                nextSend={};
                continue;
            }
            if (!slot) continue;
        } else if (room.slot==capacity) {
            if (from.sin_port!=htons(port)) continue;
            if (msg=="FULL") return "Room is full";
            if (msg=="BUSY") return "Match already started";
            if (msg=="NAME") return "Nickname already in room";
            if (!msg.starts_with("GRID ")) continue;
        } else if (!same(peers[0].address,from)) continue;

        if (msg.starts_with("PAD ") && link && msg.size()>=50 && ((msg.size()-5)%45==0 || msg.size()==5+Race::frameSize)) {
            const unsigned origin=msg[4]-'0';
            if (origin>=link->count || (room.host && origin!=source)) continue;
            const auto bytes=msg.size()==5+Race::frameSize?Race::frameSize:Race::packetSize;
            for (size_t j=5;j<msg.size();j+=bytes)
                if (link->receive(msg.substr(j,bytes),room.match,origin)) peers[slot].seen=now;
        } else if (msg=="EXIT") {
            if (!room.host) return "Host closed the room";
            leaveSlot(slot);
        } else if (!room.host && link && msg.starts_with("LEFT ") && msg.size()>=17 &&
                   msg.substr(5,8)==room.match && msg[13]==' ' && msg[15]==' ') {
            // Until the last input is in order, keep requesting the same
            // stream. Both the departure and the final pads are repeated.
            unsigned end;
            const unsigned seat=msg[14]-'0';
            if (seat<link->count && number(msg.substr(16),end) && link->stream(seat).count.load()==end)
                link->drop(seat);
        } else if (room.host && msg.starts_with("SET ") && msg.size()>=9 && msg[7]==' ' &&
                   (msg[4]=='0'||msg[4]=='1') && msg[5]>='0' && msg[5]<='7' && msg[6]>='0' && msg[6]<='2') {
            unsigned rev,modeRevision;
            const auto split=msg.find(' ',8);
            if (split==msg.npos || !number(msg.substr(8,split-8),rev) ||
                !number(msg.substr(split+1),modeRevision) || modeRevision!=room.modeRevision) continue;
            peers[slot].seen=now;
            if (!link && rev>peers[slot].revision) {
                auto& m=room.members[slot];
                if (!m.ready || msg[4]=='0') {
                    m.driver=msg[5]-'0';m.car=msg[6]-'0';
                }
                m.ready=msg[4]=='1';
                peers[slot].revision=rev;
                nextSend={};
            }
        } else if (!room.host && msg.starts_with("GRID ")) {
            auto pos=msg.rfind(' '), cut=msg.rfind(' ',pos-1);
            unsigned rev;
            if (cut==msg.npos || !number(msg.substr(pos+1),rev)) continue;
            const auto id=msg.substr(cut+1,pos-cut-1);
            if (id!="-" && (id.size()!=8 || id.find_first_not_of("0123456789abcdef")!=id.npos)) continue;
            Status fresh=room;
            fresh.match.clear();
            if (!update(fresh,msg.substr(0,cut))) continue;
            peers[0]={from,now,rev};
            if (id!="-" && id==ended) continue;
            if (link && id!=room.match) {
                if (id!="-" || fresh.allReady()) continue;
                finish();
            }
            if (link && (fresh.members!=room.members || fresh.modeRevision!=room.modeRevision)) continue;
            if (fresh.modeRevision!=room.modeRevision) wanted.ready=false;
            if (rev==revision) wanted=fresh.members[fresh.slot];
            fresh.match=room.match;
            room=std::move(fresh);
            if (id!="-" && !link && room.allReady() && !begin(std::string(id))) return "Cannot create race";
        }
    }
}
}
