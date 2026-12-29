#include "saves.hpp"
#include "bus.hpp"
#include "iop/mcfs.hpp"
#include "platform/os.hpp"
#include "platform/state.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <string_view>

namespace cttr::machine::saves {
namespace {
namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;

// SLUS-21191 writes one fixed-size record per game. The header and CRC
// belong to the desktop file and are never passed to the game.
constexpr unsigned recordSize = 5681;
constexpr std::string_view magic = "CTTRsav1";
constexpr std::string_view prefix = "BASLUS-21191-C";
constexpr unsigned headerSize = magic.size()+4;
std::array<Bytes,5> slots;
fs::path folder;

std::uint32_t checksum(View data) {
    std::uint32_t crc = 0xffffffff;
    for (auto byte : data) {
        crc ^= byte;
        for (int i=0; i<8; ++i) crc = (crc>>1) ^ ((crc&1) ? 0xedb88320u : 0u);
    }
    return ~crc;
}

fs::path file(unsigned slot) {
    return folder / ("slot-" + std::to_string(slot+1) + ".sav");
}

bool valid(View data) {
    return data.size()==recordSize && load<unsigned>(data.data()+8)==recordSize-24;
}

bool read(const fs::path& path, Bytes& data, std::size_t size) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    data.resize(size);
    return in.read(reinterpret_cast<char*>(data.data()), size) && in.peek()==EOF;
}

bool unpack(const fs::path& path, Bytes& data) {
    Bytes raw;
    if (!read(path, raw, headerSize+recordSize) || std::memcmp(raw.data(),magic.data(),magic.size())) return false;
    const auto body = View(raw).subspan(headerSize);
    if (!valid(body) || load<unsigned>(raw.data()+magic.size())!=checksum(body)) return false;
    data.assign(body.begin(),body.end());
    return true;
}

bool write(const fs::path& path, const Bytes& data) {
    Bytes raw(magic.begin(),magic.end());
    raw.resize(headerSize);
    store(raw.data()+magic.size(),checksum(data));
    raw.insert(raw.end(),data.begin(),data.end());
    std::string why;
    if (os::replace_file(os::utf8(path),raw.data(),raw.size(),&why)) return true;
    std::fprintf(stderr,"[save] %s\n",why.c_str());
    return false;
}

bool commit(unsigned slot, const Bytes& data) {
    auto& previous = slots[slot];
    if (previous==data) return true;
    const auto path = file(slot);
    if (!data.empty() && !valid(data)) return false;
    const auto backup = folder/"backups"/path.filename();
    if (!write(backup,previous.empty()?data:previous)) return false;
    if (data.empty()) {
        std::error_code ec;
        if (!fs::remove(path,ec)) return false;
    } else if (!write(path,data)) return false;
    previous=data;
    std::fprintf(stderr,"[save] %s slot %u\n",data.empty()?"Deleted":"Saved",slot+1);
    return true;
}

// One-way migration only. Never replace PC progress, modify the source,
// or bring a deleted slot back on a later launch.
bool migrate(const fs::path& source) {
    const auto marker = folder/".imported";
    std::error_code ec;
    if (fs::exists(marker) || !fs::is_regular_file(source,ec)) return true;
    Bytes raw;
    if (!read(source,raw,16384*528)) {
        std::fprintf(stderr,"[save] Skipping unreadable legacy file. Original preserved.\n");
        return true;
    }
    if (!std::all_of(raw.begin(),raw.end(),[](auto b){return b==0xff;})) {
        iop::mcfs::Card old(raw.data(),raw.size());
        std::vector<iop::mcfs::Entry> entries;
        std::string why;
        if (!old.list("/",entries,why)) {
            std::fprintf(stderr,"[save] Cannot import previous progress: %s\n",why.c_str());
            return true;
        }
        for (unsigned i=0; i<slots.size(); ++i) {
            const auto name = std::string(prefix)+std::to_string(i+1);
            if (!slots[i].empty() || std::none_of(entries.begin(),entries.end(),
                [&](const auto& entry){return entry.folder() && entry.name==name;})) continue;
            Bytes data;
            if (!old.read(name+"/"+name,data,why) || !valid(data)) {
                std::fprintf(stderr,"[save] Skipping damaged legacy slot %u. Original preserved.\n",i+1);
                continue;
            }
            if (!commit(i,data)) return false;
            std::fprintf(stderr,"[save] Imported previous progress into slot %u\n",i+1);
        }
    }
    return os::replace_file(os::utf8(marker),"1",1);
}

// Only the transfer in progress belongs to a quick state. The live files
// always remain independent of F5/F8. CTTR uses one descriptor at a time.
enum class Kind : unsigned { none, directory, game, metadata, temporary, artwork };
struct Transfer {
    unsigned slot = 0, cursor = 0;
    Kind kind = Kind::none;
    unsigned written = 0;
    bool temporary = false;
    Bytes data;
} tx;

int named(unsigned method, View args) {
    if (args.size()<21) return -5;
    const auto* name = reinterpret_cast<const char*>(args.data()+20);
    const std::string_view path(name,strnlen(name,args.size()-20));
    if (!path.starts_with(prefix) || path.size()<=prefix.size()) return -4;
    unsigned slot = path[prefix.size()]-'1';
    if (slot>=slots.size()) return -4;
    const auto base = path.substr(0,prefix.size()+1);
    const auto suffix = path.substr(base.size());
    Kind kind;
    if (suffix.empty()) kind=Kind::directory;
    else if (suffix[0]!='/' || suffix.size()==1) return -4;
    else if (suffix.substr(1)==base) kind=Kind::game;
    else if (suffix=="/icon.sys") kind=Kind::metadata;
    else if (suffix=="/~icon.sys") kind=Kind::temporary;
    else if (suffix=="/list.ico" || suffix=="/copy.ico" || suffix=="/delete.ico") kind=Kind::artwork;
    else return -4;
    const bool pending = tx.slot==slot && tx.temporary;
    const bool exists = kind==Kind::temporary ? pending : !slots[slot].empty();
    const auto flags = load<unsigned>(args.data()+8);
    switch (method) {
    case 13: // CTTR asks for the count of an exact name, never a listing.
        return exists || (kind==Kind::directory && pending);
    case 14: // Publishing ~icon.sys ends a new save.
        if (kind!=Kind::temporary || !pending || flags!=0x10) return -5;
        if (tx.written!=recordSize || !valid(tx.data) || !commit(slot,tx.data)) return -5;
        tx={};
        return 0;
    case 15:
        if (kind==Kind::directory && !commit(slot,{})) return -5;
        return 0;
    case 2: break;
    default: return -5;
    }
    if (kind==Kind::directory) {
        if (flags!=0x40) return -5;
        tx={};
        tx.slot=slot;
        return 0;
    }
    if (!exists && !(flags&0x200) && !pending) return -4;
    if (tx.slot!=slot) tx={};
    tx.slot=slot;
    tx.kind=kind;
    tx.cursor=0;
    tx.written=0;
    const bool creating=flags&0x200;
    if (kind==Kind::temporary) tx.temporary=true;
    if (kind==Kind::game && (!pending || creating)) tx.data=creating ? Bytes{} : slots[slot];
    return 0;
}

// The original file API requests three display names before opening a
// game. Supply just the names in RAM. No artwork is stored or required.
constexpr auto metadata = [] {
    std::array<std::uint8_t,964> bytes{};
    constexpr std::string_view names[] = {"list.ico","copy.ico","delete.ico"};
    for (unsigned i=0; i<3; ++i) std::copy(names[i].begin(),names[i].end(),bytes.begin()+260+i*64);
    return bytes;
}();

std::uint8_t* memory(unsigned address, unsigned size) {
    address &= kRamSize-1;
    return address && size<=kRamSize-address ? g_ram+address : nullptr;
}

int execute(unsigned method, View args) {
    if (method==254) return 0;
    if (method==21) return 1;
    if (method==2 || method==13 || method==14 || method==15) return named(method,args);
    if (args.size()<32) return -5;
    auto word = [&](int n){return load<unsigned>(args.data()+4*n);};
    if (method==1) {
        auto* info=memory(word(7),148);
        if (!info) return -5;
        store(info,2u);
        store(info+4,8000u);
        store(info+144,1u);
        return 0;
    }
    if (method==3 && tx.kind==Kind::none) return 0; // closing an old state descriptor
    if (tx.kind==Kind::none || tx.slot>=slots.size() || word(0)!=0) return -5;
    const auto size = tx.kind==Kind::game ? tx.data.size() : tx.kind==Kind::metadata ? metadata.size() : 0;
    switch (method) {
    case 3: // close
        if (tx.written && !tx.temporary) return -5;
        tx.kind=Kind::none;
        tx.written=0;
        if (!tx.temporary) tx.data.clear();
        return 0;
    case 4: { // seek
        if (word(5)>2) return -5;
        const std::int64_t start = word(5)==2 ? size : word(5)==1 ? tx.cursor : 0;
        const auto next = start+static_cast<std::int32_t>(word(4));
        if (next<0 || next>recordSize) return -5;
        return tx.cursor=unsigned(next);
    }
    case 5: { // read directly into the destination, including both unaligned ends
        auto* ends=memory(word(7),16);
        auto* out=memory(word(6),word(3));
        if (!ends || !out || tx.cursor>size) return -5;
        std::memset(ends,0,16);
        unsigned count=std::min<unsigned>(word(3),size-tx.cursor);
        if (count) std::memcpy(out,(tx.kind==Kind::game?tx.data.data():metadata.data())+tx.cursor,count);
        tx.cursor+=count;
        return count;
    }
    case 6: { // write
        const unsigned count=word(3);
        if (tx.kind!=Kind::game) return count<=32768 ? int(count) : -5;
        const auto* in=memory(word(6),count);
        if (!in || tx.cursor!=tx.written || count>recordSize-tx.cursor) return -5;
        tx.data.resize(std::max<std::size_t>(tx.data.size(),tx.cursor+count));
        std::memcpy(tx.data.data()+tx.cursor,in,count);
        tx.cursor+=count;
        tx.written=tx.cursor;
        return count;
    }
    case 10:
        // Existing saves keep their descriptor open. CTTR flushes each
        // block, with the last flush preceding the success dialog.
        if (!tx.temporary && tx.written==recordSize) {
            if (!commit(tx.slot,tx.data)) return -5;
            tx.written=0;
        }
        return 0;
    default: return -5;
    }
}
}

bool open(os::FileLock& owner, const std::string& profile, const std::string& directory, std::string& error) try {
    const auto target=directory.empty()?os::path(profile)/"saves":os::path(directory);
    fs::create_directories(target/"backups");
    bool busy=false;
    std::string why;
    if (!owner.take(os::utf8(target/".playing"),busy,why)) {
        error=busy?"This save folder is already in use. Close the other player.":"Cannot open the save folder. "+why;
        return false;
    }
    folder=target;
    tx={};
    slots={};
    for (unsigned i=0; i<slots.size(); ++i) {
        auto path=file(i);
        if (!fs::exists(path) || unpack(path,slots[i])) continue;
        if (!unpack(folder/"backups"/path.filename(),slots[i])) {
            error="Cannot read "+os::utf8(path)+". Restore a backup before playing.";
            return false;
        }
        auto damaged=path;
        damaged+=".damaged";
        for (unsigned n=1; fs::exists(damaged); ++n)
            damaged = os::path(os::utf8(path)+".damaged-"+std::to_string(n));
        fs::copy_file(path,damaged);
        if (!write(path,slots[i])) {
            error="Could not restore "+os::utf8(path);
            return false;
        }
        std::fprintf(stderr,"[save] Recovered slot %u from backup\n",i+1);
    }
    if (directory.empty() && !migrate(os::path(profile)/"cttr.ps2")) {
        error="Could not import previous progress. The original is unchanged. Check "+os::utf8(os::path(profile));
        return false;
    }
    return true;
} catch (const std::exception& e) {
    error=std::string("Cannot open the save folder. ")+e.what();
    return false;
}

void request(unsigned method, View args, std::span<std::uint8_t> result) {
    if (result.size()<4) return;
    if (method==254 && result.size()>=12) {
        store(result.data()+4,0x210u);
        store(result.data()+8,0x222u);
    }
    const int status=execute(method,args);
    store(result.data(),status);
    if (status<0) {
        if (method==6 || method==10 || method==14) tx={};
        std::fprintf(stderr,"[save] Request %u failed (%d)\n",method,status);
    }
}

bool writing() { return tx.temporary || tx.written!=0; }

void transfer_state(state::Stream& s) {
    if (s.version()<14) {
        // Old states may have an open descriptor for autosave. Reconnect
        // only if both the active game name and its last probe agree.
        tx={};
        for (unsigned i=0; i<slots.size(); ++i) {
            if (slots[i].empty()) continue;
            const auto key=std::string(prefix)+std::to_string(i+1);
            const auto probe=key+"/~icon.sys";
            if (!std::memcmp(g_ram+0x7f9a74,key.c_str(),key.size()+1) &&
                !std::memcmp(g_ram+0x5dee44,probe.c_str(),probe.size()+1)) {
                tx.slot=i;
                tx.kind=Kind::game;
                tx.data=slots[i];
            }
        }
        return;
    }
    s.tag("save");
    s.pod(tx.slot);
    s.pod(tx.cursor);
    s.pod(tx.kind);
    s.pod(tx.written);
    s.pod(tx.temporary);
    unsigned count=s.count(tx.data.size());
    if (count>recordSize || tx.written>count || tx.cursor>recordSize || tx.slot>=slots.size() || tx.kind>Kind::artwork)
        throw std::runtime_error("Invalid save transfer");
    tx.data.resize(count);
    if (count) s.bytes(tx.data.data(),count);
}
}
