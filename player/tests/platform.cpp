// Standalone checks for input settings and startup confirmation boundaries.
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

    using UI=cttr::SlotStartup;
    std::vector<std::uint8_t> ram(0xb00000);
    auto put=[&](unsigned at, unsigned v){ std::memcpy(&ram[at],&v,4); };
    auto widget=[&](unsigned base,unsigned id,unsigned group,unsigned flags,unsigned text){
        put(base,0x574de0); put(base+8,id); put(base+12,group);
        put(base+0x6c,flags); put(base+0x8c,text);
    };
    UI startup;
    std::uint16_t buttons=0;
    unsigned apply=0;
    widget(UI::check,0x1531e52a,0xa34bd6e1,0x10110304,0xa87a00);
    std::memcpy(&ram[0xa87a00],u"Checking for a memory card",sizeof(u"Checking for a memory card"));
    startup.update(ram.data(),1940,buttons,apply);
    assert(startup.seen && !buttons && !apply);
    put(UI::check+0x6c,0x10100304);
    widget(UI::message,0x2999f329,0xf5780a2a,0x10110204,0xa8e58c);
    widget(UI::ok,0x47639577,0x8612187d,0x10110304,0xa92ab8);
    auto no_press=[&](UI state,unsigned frame){
        for (unsigned i=0;i<16;++i) state.update(ram.data(),frame+i,buttons,apply);
        assert(!buttons && !apply);
    };
    std::memcpy(&ram[0xa8e58c],u"Overwrite?",sizeof(u"Overwrite?"));
    std::memcpy(&ram[0xa92ab8],u"OK",sizeof(u"OK"));
    no_press(startup,2000);
    std::memcpy(&ram[0xa8e58c],u"Load Successful",sizeof(u"Load Successful"));
    put(UI::ok+0x8c,0xffffffff);
    no_press(startup,2000);
    put(UI::ok+0x8c,0xa92ab8);
    no_press({},2000);
    no_press(startup,2500);
    for (unsigned i=0;i<16;++i) {
        buttons=0; apply=0;
        startup.update(ram.data(),2000+i,buttons,apply);
        assert(buttons==(i>=5 && i<=8 ? 0x4000 : 0));
        assert(apply==(i>=5 && i<=9));
    }
}
