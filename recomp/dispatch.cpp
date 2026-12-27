#include "program.hpp"
#include "ee_runtime.hpp"
#include "vector_runtime.hpp"
#include "dispatch_cache.hpp"
#include <cstring>
#include "ps2/system.hpp"
#include <cstdio>
#include <cstdlib>

namespace cttr::recomp {
namespace {
struct Audit {
    bool enabled=false;
    unsigned long long native=0,interpreted=0;
} audit;
}

void register_pages(std::span<const Page> pages) {
    audit.enabled=std::getenv("CTTR_RECOMP_TRACE")!=nullptr;
    if (!game.install(pages)) {
        std::fprintf(stderr,"[cttr-recomp] incompatible generated code table\n");
        std::exit(1);
    }
    std::fprintf(stderr,"[cttr-recomp] registered %zu EE pages\n",pages.size());
}

// Direct calls keep the caller's observable PC. Indirect transfers set it
// before entering here. Both paths use the same validated page table.
void enter(ps2::Cpu& cpu, Address target, Address depth) {
    if (!ps2::interp_forced(target)) {
        if (const auto* page=game.lookup(target)) {
            const auto id=page->entries[(target-page->base)>>2];
            if (id) {
                if (audit.enabled) ++audit.native;
                [[clang::musttail]] return page->function(cpu,id,depth);
            }
        }
    }
    if (audit.enabled && ++audit.interpreted<=10)
        std::fprintf(stderr,"[cttr-recomp] interpreter at %08X\n",target);
    [[clang::musttail]] return cttr::ee::run(cpu,target,depth);
}

void report() {
    cttr::ee::report();
    cttr::vectors::report();
    if (audit.enabled)
        std::fprintf(stderr,"[cttr-recomp] local_entries=%llu interpreted_entries=%llu interpreted_cycles=%llu\n",
            audit.native,audit.interpreted,static_cast<unsigned long long>(cttr::ee::cycles()));
}
}

namespace ps2 {
using cttr::recomp::game;
using cttr::recomp::Address;

namespace {
Address first=0,limit=0,epoch=0;
}
void check_program_units() {
    ++epoch;
    game.refresh({g_ram,kRamSize});
}
void note_program_words() { check_program_units(); }
bool program_units_on() { return game.active(); }
void set_program_units(bool on) {
    game.enable(on);
    if (on) check_program_units();
}
bool same_image(Address from,Address to) {
    bool a=game.contains(from),b=game.contains(to);
    if (a || b) return a && b;
    return (from>to ? from-to : to-from)<0x400000;
}

void read_dispatch_switches() {
    first=limit=0;
    const char* text=std::getenv("PS2_INTERP_RANGE");
    if (!text) return;
    if(!std::strcmp(text,"all")) limit=~0u;
    else if(std::sscanf(text,"%x,%x",&first,&limit)!=2 || first>=limit) first=limit=0;
}
bool interp_forced_any(){return first!=limit;}
bool interp_forced(Address pc){return first<=pc && pc<limit;}
Address modules_epoch(){return epoch;}
void invalidate_window_instances() {
    check_program_units();
}
bool has_code(Address pc) {
    auto page=game.lookup(pc);
    return page && page->entries[(pc-page->base)>>2];
}
bool code_translated(Address pc){return !interp_forced(pc) && has_code(pc);}

void call(Cpu& cpu,Address target,Address depth) {
    cpu.pc=target;
    if(depth>=kMaxDepth) return;
    [[clang::musttail]] return dispatch(cpu,0u,depth);
}
void call_quiet(Cpu& cpu,Address target,Address depth) {
    if(depth>=kMaxDepth){cpu.pc=target;return;}
    [[clang::musttail]] return cttr::recomp::enter(cpu,target,depth);
}
void stop(Cpu& cpu,Address pc,const char* why) {
    std::fprintf(stderr,"[cttr-recomp] stop %08x %s\n",pc,why);
    cpu.pc=pc|kUnwind;
    halt(why);
}
void bad_entry(Cpu& cpu,Address base) {
    std::fprintf(stderr,"[cttr-recomp] invalid entry in unit %08x\n",base);
    stop(cpu,cpu.pc,"Invalid CTTR entry");
}
void probe(Cpu& cpu,Address pc){
    std::fprintf(stderr,"[cttr-recomp] probe %08x ra=%08x a0=%08x v0=%08x\n",pc,
                 cpu.r[31].w[0],cpu.r[4].w[0],cpu.r[2].w[0]);
}
void trap(Cpu& cpu,Address pc){std::fprintf(stderr,"[cttr-recomp] trap\n");probe(cpu,pc);}
void breakpoint(Cpu& cpu,Address pc){std::fprintf(stderr,"[cttr-recomp] break\n");probe(cpu,pc);}

// The generated ABI uses the low entry bits for deferred instructions.
// Missing entries and replacement code run in the interpreter without compiling a DLL.
void dispatch(Cpu& cpu, Address entry, Address depth) {
    const Address pc=cpu.pc;
    if(entry&2u) return cttr::ee::run_delay_slot(cpu,entry&~3u);
    if(entry&1u) [[clang::musttail]] return cttr::ee::run(cpu,entry,depth);
    if((pc&kUnwind) || pc==kIdle || pc==kHandlerReturn) return;
    [[clang::musttail]] return cttr::recomp::enter(cpu,pc,depth);
}
}
