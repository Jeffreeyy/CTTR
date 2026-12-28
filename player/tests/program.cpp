#include "program.hpp"
#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <vector>

using namespace cttr::recomp;
void require(bool ok) {
    if (!ok) throw std::runtime_error("CTTR runtime test failed");
}

void loader_test() {
    std::vector<std::uint8_t> file(160);
    std::array<std::uint8_t,64> ram{},scratch{};
    const std::uint8_t ident[]={0x7f,'E','L','F',1,1,1};
    std::copy_n(ident,sizeof ident,file.begin());
    auto word=[&](size_t n,Address x) {
        for (int i=0;i<4;i++) file.at(n+i)=std::uint8_t(x>>(i*8));
    };
    word(16,0x80002); word(20,1); word(24,0x80000010); word(28,52);
    word(40,52|(32<<16)); word(44,3);
    auto segment=[&](int i,Address offset,Address addr,Address data,Address size) {
        int at=52+i*32;
        word(at,1); word(at+4,offset); word(at+8,addr);
        word(at+16,data); word(at+20,size); word(at+24,7);
    };
    segment(0,148,0x80000010,4,8);
    segment(1,0,0x20000008,0,24);
    segment(2,152,cttr::machine::kScratchpadBase+4,4,12);
    word(148,0x12345678);
    word(152,0x11111111);
    Address pc=42;
    ram.fill(0xcc); scratch.fill(0xab);
    auto before=ram;
    for (Address bad: {63u,0xffffffffu,cttr::machine::kScratchpadBase+60}) {
        segment(2,152,bad,4,12);
        require(!map_elf(file,ram,scratch,pc));
        require(ram==before && pc==42 && scratch[4]==0xab);
    }
    segment(2,152,cttr::machine::kScratchpadBase+4,4,12);
    for (size_t n=0;n<156;n++) require(!map_elf(Image(file).first(n),ram,scratch,pc));
    require(ram==before && pc==42);
    require(map_elf(file,ram,scratch,pc) && pc==0x80000010);
    require(ram[7]==0xcc && ram[8]==0 && ram[16]==0x78 && ram[19]==0x12 && ram[20]==0 && ram[32]==0xcc);
    require(scratch[4]==0x11 && scratch[9]==0 && scratch[16]==0xab);
}

void table_test() {
    constexpr Address page=Program::page;
    static Program p;
    std::array<std::uint16_t,page/4> entries{};
    std::array<Address,page/4+1> words{};
    entries[0]=1;
    auto fn=[](cttr::machine::Cpu&,Address,Address){};
    Page units[]={{page*3,fn,entries,std::span(words).first(4)}, {page,fn,entries,words}};
    std::vector<std::uint8_t> ram(4*page);
    require(p.install(units));
    require(!p.lookup(page));
    p.refresh(ram);
    require(p.lookup(page) && p.lookup(page*4-4) && !p.lookup(page*2) && !p.lookup(page+1));
    require(!p.lookup(0xffffffff) && !p.lookup(cttr::machine::kRamSize));
    units[1].base=page*3;
    require(!p.install(units) && p.lookup(page));
    units[1].base=page;
    units[1].entries=std::span(entries).first(3);
    require(!p.install(units) && p.lookup(page));
    // Code away from an entry, and the next page's branch delay slot.
    ram[page+1234]=1;
    p.refresh(ram);
    require(!p.lookup(page) && p.lookup(3*page));
    ram[page+1234]=0;
    ram[2*page]=1;
    p.refresh(ram);
    require(!p.lookup(page));
    p.enable(false);
    require(!p.lookup(page*3) && !p.active());
    p.enable(true);
    ram[2*page]=0;
    p.refresh(ram);
    require(p.lookup(page) && p.active());
    p.refresh(Image(ram).first(3*page+15));
    require(p.lookup(page) && !p.lookup(page*3));
    require(p.install({}) && !p.lookup(page));
}

int main() {
    loader_test();
    table_test();
    std::puts("CTTR ELF and dispatch tests passed");
}
