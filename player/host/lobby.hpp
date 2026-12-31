#pragma once
#include "race.hpp"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace cttr::online {
inline bool validCode(std::string_view code) {
    return code.size()==8 && code.find_first_not_of("0123456789")==code.npos;
}
inline std::string grouped(std::string code) {
    if (code.size()==8) code.insert(4," ");
    return code;
}

// Keep leading zeroes. A blank digit is never implicitly submitted as zero.
struct Entry {
    std::string digits="--------";
    int cursor=0;
    std::string hint;
    void move(int step) {
        cursor=std::clamp(cursor+step,0,7);
        hint.clear();
    }
    void type(int digit) {
        digits[cursor]=char('0'+digit);
        move(1);
    }
    void cycle(int step) {
        auto& ch=digits[cursor];
        ch=ch=='-' ? (step>0?'0':'9') : char('0'+(ch-'0'+step+10)%10);
        hint.clear();
    }
    void erase() {
        if (digits[cursor]=='-') move(-1);
        digits[cursor]='-';
        hint.clear();
    }
    bool paste(std::string_view text) {
        std::string code;
        for (char c:text) {
            if (c==' ' || c=='-' || c=='\r' || c=='\n' || c=='\t') continue;
            if (code.size()==8 || c<'0' || c>'9') return false;
            code+=c;
        }
        if (!validCode(code)) return false;
        digits=code;
        cursor=7;
        hint.clear();
        return true;
    }
    std::string display() const {
        auto text=grouped(digits);
        const int at=cursor+(cursor>=4);
        text.insert(at+1,")");
        text.insert(at,"(");
        return text;
    }
};

enum class Phase { offline, connecting, room };
struct Status {
    Phase phase=Phase::offline;
    std::string code,error,match,nickname;
    unsigned slot=capacity;
    bool host=false;
    Mode mode=Mode::race;
    unsigned modeRevision=0;
    std::array<Member,capacity> members{};
    unsigned size() const {
        return unsigned(std::count_if(members.begin(),members.end(),[](auto& p){return bool(p);}));
    }
    unsigned seat() const {
        unsigned n=0;
        for (unsigned i=0;i<slot && i<capacity;++i) n+=bool(members[i]);
        return n;
    }
    bool ready() const { return slot<capacity && members[slot].ready; }
    bool allReady() const {
        return size()>1 && std::all_of(members.begin(),members.end(),[](auto& p){ return !p || p.ready; });
    }
    bool canStart() const { return host && phase==Phase::room && allReady() && match.empty(); }
    bool canChooseMode() const { return host && slot==0 && phase==Phase::room && match.empty(); }
    bool changeMode(Mode next) {
        if (!canChooseMode() || !validMode(next) || mode==next) return false;
        mode=next;
        ++modeRevision;
        reset();
        return true;
    }
    void reset() { match.clear();for (auto& m:members) m.ready=false; }
    bool operator==(const Status&) const = default;
    std::string snapshot(unsigned to) const {
        std::string result="GRID "+code+" "+char('0'+to);
        result+=" "+std::to_string(unsigned(mode))+":"+std::to_string(modeRevision);
        for (auto& m:members) {
            result+=' ';
            if (!m) { result+='-'; continue; }
            result+=char('0'+m.ready);
            result+=char('0'+m.driver);
            result+=char('0'+m.car);
            result+=m.name;
        }
        return result;
    }
};

inline bool update(Status& state,std::string_view message,Race* race=nullptr) {
    if (message.size()<31 || !message.starts_with("GRID ") || !validCode(message.substr(5,8)) ||
        message[13]!=' ' || message[15]!=' ' || message[14]<'0' || message[14]>'7' ||
        (!state.code.empty() && state.code!=message.substr(5,8))) return false;
    const unsigned slot=message[14]-'0';
    if ((slot==0)!=state.host || (state.slot<capacity && slot!=state.slot)) return false;
    Status next=state;
    next.phase=Phase::room;
    next.slot=slot;
    next.code=message.substr(5,8);
    message.remove_prefix(16);
    const auto space=message.find(' ');
    if (space==message.npos || space<3 || message[0]<'0' || message[0]>'3' || message[1]!=':') return false;
    next.mode=Mode(message[0]-'0');
    const auto rev=std::from_chars(message.data()+2,message.data()+space,next.modeRevision);
    if (rev.ec!=std::errc{} || rev.ptr!=message.data()+space || next.modeRevision<state.modeRevision ||
        (state.slot<capacity && next.modeRevision==state.modeRevision && next.mode!=state.mode) ||
        (!state.match.empty() && next.modeRevision!=state.modeRevision)) return false;
    message.remove_prefix(space+1);
    for (unsigned i=0;i<capacity;++i) {
        const auto end=message.find(' ');
        if ((end==message.npos)!=(i==capacity-1)) return false;
        auto token=message.substr(0,end);
        if (end!=message.npos) message.remove_prefix(end+1);
        auto& m=next.members[i];
        if (token=="-") { m={}; continue; }
        std::string country;
        if (token.size()>=7 && token[token.size()-3]==':') {
            const auto code=token.substr(token.size()-2);
            if (code!="XX" && code.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ")==code.npos) country=code;
            token.remove_suffix(3);
        }
        if (token.size()<4 || (token[0]!='0' && token[0]!='1') ||
            token[1]<'0' || token[1]>'7' || token[2]<'0' || token[2]>'2' || !validName(token.substr(3))) return false;
        m={std::string(token.substr(3)),unsigned(token[1]-'0'),unsigned(token[2]-'0'),token[0]=='1',country};
        for (unsigned j=0;j<i;++j) if (next.members[j].name==m.name) return false;
    }
    if (!next.members[0] || !next.members[slot]) return false;
    if (!state.match.empty() && state.members!=next.members) {
        // A running room may only shrink. WebSockets guarantee that a
        // departure arrives after the last input for that assigned seat.
        if (!race) return false;
        for (unsigned i=0;i<capacity;++i)
            if (next.members[i] && next.members[i]!=state.members[i]) return false;
        for (unsigned i=1;i<race->count;++i)
            if (std::none_of(next.members.begin(),next.members.end(),
                [&](const Member& m){return m.name==race->racers[i].name;})) race->drop(i);
    }
    state=std::move(next);
    return true;
}

#ifdef _WIN32
std::shared_ptr<Race> prepareRace(const Status&);
#endif
class Client {
public:
    ~Client();
    void connect(std::string endpoint,std::string code={},std::string nickname={});
    void pick(unsigned driver,unsigned car);
    void chooseMode(Mode mode);
    void leave();
    void toggle();
    void start();
    void stopRace();
    std::shared_ptr<Race> race();
    Status status();
    bool changed() const { return dirty_.load(std::memory_order_relaxed); }
private:
    std::atomic<bool> dirty_{false};
    std::mutex mutex_;
    std::condition_variable changed_;
    Status state_;
    std::string endpoint_;
    unsigned generation_=0,toggleRevision_=0;
    bool stop_=false, toggle_=false, start_=false;
    int pick_=-1;
    int mode_=-1;
    std::shared_ptr<Race> race_;
    void resetRace();
    std::thread worker_;
    void run();
    std::string session(unsigned generation,const std::string& endpoint,const Status& joining);
#ifdef _WIN32
    std::string lan(unsigned generation,Status room,bool loopback);
#endif
};
}
