#include "lobby.hpp"
#include <chrono>
#include <memory>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#endif

namespace cttr::online {
using namespace std::chrono_literals;

Client::~Client() {
    {
        std::lock_guard lock(mutex_);
        resetRace();
        stop_=true;
        ++generation_;
    }
    changed_.notify_all();
    if (worker_.joinable()) worker_.join();
}

void Client::connect(std::string endpoint,std::string code,std::string nickname) {
    std::lock_guard lock(mutex_);
    ++generation_;
    resetRace();
    dirty_=true;
    state_={};
    state_.nickname=validName(nickname)?nickname:"";
    if (!code.empty() && !validCode(code)) state_.error="Check the room code";
    else if (endpoint.empty()) state_.error="Lobby server not configured";
    else {
        endpoint_=std::move(endpoint);
        state_.phase=Phase::connecting;
        state_.host=code.empty();
        state_.code=std::move(code);
        if (!worker_.joinable()) worker_=std::thread(&Client::run,this);
    }
    changed_.notify_all();
}

void Client::leave() {
    std::lock_guard lock(mutex_);
    ++generation_;
    resetRace();
    state_={};
    dirty_=true;
    changed_.notify_all();
}

void Client::resetRace() {
    mode_=pick_=-1;
    start_=toggle_=false;
    if (race_) race_->end();
    race_.reset();
    state_.match.clear();
}

void Client::start() {
    std::lock_guard lock(mutex_);
    if (!state_.canStart() || mode_>=0) return;
    start_=true;
    changed_.notify_all();
}

void Client::chooseMode(Mode mode) {
    std::lock_guard lock(mutex_);
    if (!state_.canChooseMode() || !validMode(mode) || race_ || start_) return;
    mode_=int(mode);
    changed_.notify_all();
}

void Client::stopRace() {
    std::lock_guard lock(mutex_);
    if (race_ && state_.host) race_->end();
    changed_.notify_all();
}

std::shared_ptr<Race> Client::race() {
    std::lock_guard lock(mutex_);
    return race_;
}

void Client::pick(unsigned driver,unsigned car) {
    std::lock_guard lock(mutex_);
    if (state_.phase!=Phase::room || state_.ready() || race_ || driver>=8 || car>=3) return;
    pick_=driver*3+car;
    changed_.notify_all();
}

void Client::toggle() {
    std::lock_guard lock(mutex_);
    if (state_.phase!=Phase::room || race_) return;
    toggleRevision_=state_.modeRevision;
    toggle_=true;
    changed_.notify_all();
}

Status Client::status() {
    std::lock_guard lock(mutex_);
    dirty_=false;
    return state_;
}

void Client::run() {
    std::unique_lock lock(mutex_);
    for (;;) {
        changed_.wait(lock,[&]{ return stop_ || state_.phase==Phase::connecting; });
        if (stop_) return;
        const auto generation=generation_;
        const auto entering=state_;
        const auto endpoint=endpoint_;
        lock.unlock();
        const auto error=session(generation,endpoint,entering);
        lock.lock();
        if (generation_==generation) {
            resetRace();
            state_={};
            state_.error=error;
            dirty_=true;
        }
    }
}

#ifdef _WIN32
namespace {
std::shared_ptr<Race> mapRace(HANDLE mapping) {
    if (!mapping) return {};
    auto view=static_cast<Race*>(MapViewOfFile(mapping,FILE_MAP_ALL_ACCESS,0,0,sizeof(Race)));
    if (!view) { CloseHandle(mapping); return {}; }
    return {view,[mapping](Race* p){ UnmapViewOfFile(p); CloseHandle(mapping); }};
}
}
std::shared_ptr<Race> createRace(bool host) {
    unsigned id[4];
    if (BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(id),sizeof id,BCRYPT_USE_SYSTEM_PREFERRED_RNG)) return {};
    char name[64];
    std::snprintf(name,sizeof name,"CTTR-session-%08x%08x%08x%08x",id[0],id[1],id[2],id[3]);
    auto mapping=CreateFileMappingA(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Race),name);
    if (!mapping) return {};
    if (GetLastError()==ERROR_ALREADY_EXISTS) { CloseHandle(mapping); return {}; }
    auto race=mapRace(mapping);
    if (race) {
        new (race.get()) Race{};
        race->host=host;
        race->seat=host?0:1;
        race->parent=GetCurrentProcessId();
        std::snprintf(race->name,sizeof race->name,"%s",name);
    }
    return race;
}

std::shared_ptr<Race> prepareRace(const Status& room) {
    if (!room.allReady() || room.slot>=capacity || !room.members[room.slot] || !validMode(room.mode)) return {};
    auto race=createRace(room.host);
    if (!race) return {};
    race->seat=room.seat();
    race->mode=room.mode;
    race->count=0;
    for (auto& m:room.members) if (m) {
        auto& pick=race->racers[race->count++];
        pick.driver=m.driver;
        pick.car=m.car;
        std::snprintf(pick.name,sizeof pick.name,"%s",m.name.c_str());
    }
    return race;
}

std::shared_ptr<Race> openRace(const std::string& name) {
    if (name.size()!=45 || !name.starts_with("CTTR-session-") ||
        name.find_first_not_of("0123456789abcdef",13)!=name.npos) return {};
    return mapRace(OpenFileMappingA(FILE_MAP_ALL_ACCESS,FALSE,name.c_str()));
}

namespace {
using Handle=std::unique_ptr<void,decltype(&WinHttpCloseHandle)>;
Handle owned(HINTERNET handle) { return Handle(handle,WinHttpCloseHandle); }
}

// The window thread only reads snapshots and queues commands. Keep one
// outstanding receive while the worker handles sends, cancellation and timeouts.
std::string Client::session(unsigned generation,const std::string& endpoint,const Status& joining) {
    using Clock=std::chrono::steady_clock;
    if (endpoint=="lan" || endpoint=="loopback") return lan(generation,joining,endpoint=="loopback");
    const bool local=endpoint=="ws://127.0.0.1:8787";
    const auto host=local?std::string("127.0.0.1"):endpoint.starts_with("wss://")?endpoint.substr(6):"";
    if (host.empty() || host.size()>253 ||
        host.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.")!=host.npos)
        return "Invalid lobby server";
    const std::wstring name(host.begin(),host.end());
    const auto http=owned(WinHttpOpen(L"CTTR-Lobby/3",WINHTTP_ACCESS_TYPE_NO_PROXY,nullptr,nullptr,0));
    if (!http || !WinHttpSetTimeouts(http.get(),4000,5000,5000,8000)) return "Networking unavailable";
    const auto server=owned(WinHttpConnect(http.get(),name.c_str(),local?8787:443,0));
    if (!server) return "Cannot open lobby server";
    const auto request=owned(WinHttpOpenRequest(server.get(),L"GET",joining.host?L"/v3/host":L"/v3/join",
        nullptr,nullptr,nullptr,local?0:WINHTTP_FLAG_SECURE));
    DWORD redirects=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if (!request ||
        !WinHttpSetOption(request.get(),WINHTTP_OPTION_REDIRECT_POLICY,&redirects,sizeof(redirects)) ||
        !WinHttpSetOption(request.get(),WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET,nullptr,0))
        return "Cannot open lobby server";
    std::wstring headers=L"X-CTTR-Netplay: 4\r\nX-CTTR-Flags: 1\r\n";
    if (validName(joining.nickname)) headers+=L"X-CTTR-Name: "+std::wstring(joining.nickname.begin(),joining.nickname.end())+L"\r\n";
    if (!joining.host) headers+=L"X-CTTR-Code: "+std::wstring(joining.code.begin(),joining.code.end())+L"\r\n";
    DWORD status=0,size=sizeof(status);
    if (!WinHttpSendRequest(request.get(),headers.c_str(),DWORD(headers.size()),nullptr,0,0,0) ||
        !WinHttpReceiveResponse(request.get(),nullptr) ||
        !WinHttpQueryHeaders(request.get(),WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
                             nullptr,&status,&size,nullptr)) return "Cannot reach lobby server";
    if (status==404 && !joining.host) return "Room not found";
    if (status==409 && !joining.host) return "Room is full";
    if (status==423) return "Match already started";
    if (status==422) return "Nickname already in room";
    if (status==426) return "Use the same player version";
    if (status==429 || status==503) return "Server busy - try later";
    if (status!=101) return "Lobby server unavailable";
    const auto ws=owned(WinHttpWebSocketCompleteUpgrade(request.get(),0));
    if (!ws) return "Connection failed";
    DWORD timeout=1000;
    WinHttpSetOption(ws.get(),WINHTTP_OPTION_WEB_SOCKET_CLOSE_TIMEOUT,&timeout,sizeof(timeout));

    bool finished=false, stopping=false, pendingStop=false, solo=false;
    unsigned sent=0;
    std::string error="Connection lost";
    auto deadline=Clock::now()+10s;
    auto ping=Clock::now()+15s;
    std::thread reader([&] {
        char buffer[Race::frameSize+1];
        DWORD used=0;
        for (;;) {
            DWORD n=0;
            WINHTTP_WEB_SOCKET_BUFFER_TYPE type{};
            if (WinHttpWebSocketReceive(ws.get(),buffer+used,sizeof(buffer)-used,&n,&type)!=NO_ERROR ||
                type==WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) break;
            used+=n;
            if (type==WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE && used<sizeof(buffer)) continue;
            std::lock_guard lock(mutex_);
            if (generation!=generation_ || finished) break;
            const std::string_view message(buffer,used);
            if (type!=WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) break;
            if (message.starts_with("PLAY ") && message.size()==13 && state_.match.empty() &&
                message.find_first_not_of("0123456789abcdef",5)==message.npos && state_.allReady()) {
                state_.match=message.substr(5);
                race_=prepareRace(state_);
                if (!race_) { error="Cannot create race"; break; }
                race_->delay=Race::relayDelay;
                sent=0;
                stopping=false;
                ping=Clock::now()+3s;
                toggle_=false;
                changed_.notify_all();
            } else if ((message.size()==Race::packetSize+1 || message.size()==Race::frameSize+1) && message[0]>='0' && message[0]<='7') {
                if (!race_ || !race_->receive(message.substr(1),state_.match,message[0]-'0')) { error="Invalid race input"; break; }
                deadline=Clock::now()+45s;
                used=0;
                continue;
            } else if (race_ && message=="STOP "+state_.match) {
                if (state_.host && !race_->reason) {
                    // Legacy v3 relays send STOP followed by an unready
                    // roster on a broken connection. Keep a lone host
                    // playing locally without sending stale match inputs.
                    pendingStop=stopping=true;
                } else {
                    resetRace();
                    state_.reset();
                }
            } else if ((pendingStop || solo) && message.starts_with("GRID ")) {
                Status room=state_;
                room.match.clear();
                if (!update(room,message)) { error="Invalid room"; break; }
                if (pendingStop) {
                    pendingStop=false;
                    solo=room.size()==1;
                    if (solo) {
                        for (unsigned i=1;i<race_->count;++i) race_->drop(i);
                    } else resetRace();
                }
                if (solo) room.match=state_.match;
                state_=std::move(room);
            } else if (!update(state_,message,race_.get())) {
                error=message=="CLOSED"?"Host closed the room":"Unexpected lobby response";
                break;
            }
            state_.error.clear();
            deadline=Clock::now()+45s;
            dirty_=true;
            used=0;
        }
        std::lock_guard lock(mutex_);
        finished=true;
        changed_.notify_all();
    });
    std::unique_lock lock(mutex_);
    while (!finished && generation==generation_) {
        const auto wake=std::min(ping,deadline);
        if (race_) changed_.wait_until(lock,std::min(wake,Clock::now()+2ms));
        else changed_.wait_until(lock,wake,[&]{ return finished || generation!=generation_ || pick_>=0 || mode_>=0 || toggle_ || start_ || race_; });
        if (finished || generation!=generation_) break;
        const auto now=Clock::now();
        if (now>=deadline) { error="Lobby timed out"; break; }
        std::string command;
        if (solo && race_->reason) {
            solo=false;
            resetRace();
            dirty_=true;
            continue;
        } else if (race_ && race_->reason && !stopping) {
            if (!state_.host) { error="Left the match"; break; }
            stopping=true;
            command="STOP "+state_.match;
        } else if (now>=ping) {
            command="PING";
            ping=now+(race_ && !solo?3s:15s);
        } else if (race_ && !stopping && sent<race_->local.count.load()) {
            if (race_->local.count.load()-sent>Stream::size/2) { error="Race connection slow"; break; }
            command=race_->message(state_.match,sent++);
        } else if (mode_>=0) {
            const auto mode=Mode(mode_);
            mode_=-1;
            // A previous choice may still be in flight. Let the server
            // compare against its current mode, in command order.
            if (!state_.canChooseMode()) continue;
            command="MODE "+std::to_string(unsigned(mode));
        } else if (pick_>=0) {
            command=std::string("PICK ")+char('0'+pick_/3)+char('0'+pick_%3);
            pick_=-1;
        } else if (start_) {
            start_=false;
            if (!state_.canStart()) continue;
            command="START";
        } else if (toggle_) {
            toggle_=false;
            if (toggleRevision_!=state_.modeRevision) continue;
            command=std::string(state_.ready()?"READY 0 ":"READY 1 ")+std::to_string(toggleRevision_);
        } else continue;
        lock.unlock();
        const auto result=WinHttpWebSocketSend(ws.get(),WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
                                                command.data(),DWORD(command.size()));
        lock.lock();
        if (result!=NO_ERROR) break;
    }
    finished=true;
    lock.unlock();
    WinHttpWebSocketClose(ws.get(),1000,nullptr,0); // cancels the read before freeing the socket
    reader.join();
    return error;
}
#else
std::string Client::session(unsigned,const std::string&,const Status&) {
    return "Windows only";
}
#endif
}
