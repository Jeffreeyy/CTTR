// Standalone checks for input settings and save prompts.
#include "native/controllers.hpp"
#include "native/slot_ui.hpp"
#include <cassert>
#include <vector>

static bool parse(const char* body) {
    auto* f=std::tmpfile();
    assert(f);
    std::fputs(body,f);
    std::rewind(f);
    int line=0;
    bool ok=cttr::load_controllers(f,line);
    std::fclose(f);
    return ok;
}

int main() {
    auto* sample=std::fopen("native/controllers.ini","rb");
    assert(sample);
    int line=0;
    assert(cttr::load_controllers(sample,line));
    std::fclose(sample);
    assert(cttr::controllers[0].rumble==80);
    assert(parse("[1]\na=none\nleft_deadzone=10\nright_sensitivity=50\n[4]\nvibration=0\n"));
    assert(!parse("[1]\na=cross\nleft_deadzone=81\n"));
    assert(!parse("[5]\n"));
    assert(!parse("[1]\nright_sensitivity=0\n"));
    assert(!parse("[2]\nb=typo\n"));
    assert(!parse("[3]\nvibration=-1\n"));
    auto& pad=cttr::controllers[0];
    assert(pad.map(0x4000)==0 && cttr::controllers[3].rumble==0);
    int x=2000,y=2000;
    pad.adjust(0,x,y);
    assert(!x && !y);
    x=16384;
    pad.adjust(1,x,y);
    assert(x>=8192 && x<=8194 && !y);
    x=-32768;
    pad.adjust(1,x,y);
    assert(x==-32768 && !y);

    using cttr::saves::label;
    assert(label(u"Checking for a memory card (8MB)",0)==u"Loading...");
    assert(label(u"MEMORY CARD slot 1",0)==u"Save Files");
    assert(label(u"Saving data. Do not remove memory card",0)==u"Saving...");
    assert(label(u"Load failed! Check memory card",0)==u"Could not load this save.");
    assert(label(u"Overwrite?",0).empty() && label(u"OK",0).empty());

    cttr::machine::Cpu cpu{};
    std::vector<unsigned char> ram(0xb00000);
    constexpr unsigned screen=0x800000, dialog=0x810000, panel=0x820000;
    auto put=[&](unsigned at, unsigned value){ std::memcpy(ram.data()+at,&value,4); };
    cpu.r[16].w[0]=screen;
    put(screen+0x20,dialog);
    put(dialog+12,panel);
    put(panel+0x6c,0x10000);
    assert(!cttr::saves::selectFiles(cpu,ram.data()));
    put(panel+0x6c,0);
    put(screen+0x184,0xffffffff);
    assert(!cttr::saves::selectFiles(cpu,ram.data()));
    put(screen+0x184,0);
    assert(cttr::saves::selectFiles(cpu,ram.data()) && cpu.pc==0x265940);
    cpu.r[4].w[0]=screen;
    cpu.r[5].w[0]=1;
    assert(!cttr::saves::leaveFiles(cpu,ram.data()));
    cpu.r[31].w[0]=0x2661d4;
    put(screen+0x9c,1);
    assert(!cttr::saves::leaveFiles(cpu,ram.data()));
    put(screen+0x9c,0);
    assert(cttr::saves::leaveFiles(cpu,ram.data()) && cpu.pc==0x267f38);
    cpu.r[31].w[0]=0x2665d8;
    assert(cttr::saves::leaveFiles(cpu,ram.data()));
}
