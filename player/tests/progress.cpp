// File service tests use synthetic game records. No disc required.
#include "bus.hpp"
#include "saves.hpp"
#include "platform/os.hpp"
#include "platform/state.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <fstream>

namespace cttr::machine { std::uint8_t g_ram[kRamSize]; }

namespace fs = std::filesystem;
using namespace cttr::machine;
constexpr unsigned size = 5681;
using Record = std::array<std::uint8_t,size>;

static int call(unsigned method, unsigned flags=0, const std::string& path={},
                unsigned length=0, unsigned offset=0, unsigned address=0x2000) {
    std::array<std::uint8_t,1044> args{};
    std::array<std::uint8_t,12> result{};
    store(args.data()+8,flags);
    store(args.data()+12,length);
    store(args.data()+16,offset);
    store(args.data()+24,address);
    store(args.data()+28,0x1000u);
    if (!path.empty()) std::memcpy(args.data()+20,path.c_str(),path.size()+1);
    saves::request(method,args,result);
    return load<int>(result.data());
}

static void block(const Record& data, unsigned start, unsigned count) {
    assert(call(4,0,{},0,start)==int(start));
    std::memcpy(g_ram+0x2000,data.data()+start,count);
    assert(call(6,0,{},count)==int(count));
    assert(call(10)==0);
}

static Record read_record(const fs::path& path) {
    std::ifstream in(path,std::ios::binary);
    Record result;
    in.seekg(12);
    assert(in.read(reinterpret_cast<char*>(result.data()),size));
    assert(in.peek()==EOF);
    return result;
}

int main() {
    const auto temp=fs::temp_directory_path()/("cttr-test-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(temp));
    os::FileLock owner,second;
    std::string error;
    const auto open=[&](auto& lock){return saves::open(lock,os::utf8(temp),{},error);};
    assert(open(owner));
    assert(!open(second));
    const std::string key="BASLUS-21191-C2", name=key+"/"+key;
    const auto file=temp/"saves"/"slot-2.sav";
    const auto backup=temp/"saves"/"backups"/"slot-2.sav";
    assert(call(13,0,key)==0 && call(2,3,name)<0);
    assert(call(2,0x203,key+"/../bad")<0 && call(2,0x40,"BASLUS-21191-C6")<0);
    assert(call(2,0x40,key)==0);
    assert(call(2,0x203,key+"/~icon.sys")==0 && call(3)==0);
    assert(call(2,0x203,name)==0);
    Record data{};
    store(data.data()+8,size-24);
    std::memcpy(g_ram+0x2000,data.data(),size);
    assert(call(6,0,{},size)==size && call(3)==0);
    assert(call(2,3,name)==0);
    data[48]=5;
    block(data,0,size);
    assert(saves::writing() && !fs::exists(file));
    assert(call(14,0x10,key+"/~icon.sys")==0);
    assert(!saves::writing() && read_record(file)==data && read_record(backup)==data);
    assert(open(owner));
    assert(call(13,0,key)==1 && call(2,3,name)==0);
    assert(call(5,0,{},size,0,kRamSize-1)<0);
    assert(call(5,0,{},size)==size && !std::memcmp(data.data(),g_ram+0x2000,size));
    Record newer=data;
    newer[48]=7;
    // Overwrites flush each chunk and can leave the descriptor open.
    block(newer,0,1024);
    assert(saves::writing() && read_record(file)==data);
    state::Writer checkpoint;
    checkpoint.set_version(14);
    saves::transfer_state(checkpoint);
    assert(open(owner) && read_record(file)==data);
    state::Reader resume(checkpoint.out.data(),checkpoint.out.size());
    resume.set_version(14);
    saves::transfer_state(resume);
    block(newer,1024,size-1024);
    assert(!saves::writing() && read_record(file)==newer && read_record(backup)==data);
    std::ofstream(file,std::ios::binary|std::ios::app).put('!');
    assert(open(owner) && read_record(file)==data);
    assert(fs::exists(file.string()+".damaged"));
    assert(call(15,0,key)==0 && !fs::exists(file) && read_record(backup)==data);
    assert(open(owner) && call(13,0,key)==0);
    for (const auto& entry:fs::recursive_directory_iterator(temp)) assert(entry.path().extension()!=".ps2");
    // An unreadable legacy file must never prevent access to PC saves.
    std::ofstream(temp/"cttr.ps2",std::ios::binary).put('!');
    assert(open(owner) && fs::file_size(temp/"cttr.ps2")==1);
    owner.release();
    fs::remove_all(temp);
}
