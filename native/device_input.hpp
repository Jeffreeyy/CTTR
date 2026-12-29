#pragma once
#include "input_glyph.hpp"
#include <cstdlib>

namespace cttr::ui {
// Adapters often expose the Xbox or virtual SDL type. Prefer an explicit
// model name over that compatibility type. Never infer a Deck from Steam's
// generic virtual pad, which can be backed by any controller.
inline Device identify(Device fallback,std::string name,unsigned vendor,unsigned product) {
    for (char& ch:name) if (ch>='A' && ch<='Z') ch+=32;
    const auto has=[&](std::string_view s){return name.find(s)!=name.npos;};
    if (vendor==0x28de) {
        switch (product) {
        case 0x1205: return Device::deck;
        case 0x1102: case 0x1105: case 0x1106: case 0x1142: return Device::steam;
        case 0x1201: case 0x1202: return Device::steam2;
        }
    }
    if (has("steam deck") || has("steamdeck")) return Device::deck;
    if (has("steam frame")) return Device::frame;
    if (has("steam controller 2") || has("steam controller v2")) return Device::steam2;
    if (has("steam controller")) return Device::steam;
    if (has("playdate")) return Device::playdate;
    if (has("meta quest") || has("oculus touch") || has("oculus quest")) return Device::quest;
    if (has("gamecube") || has("game cube") || (vendor==0x057e && product==0x0337)) return Device::gamecube;
    if (has("wii u") || has("wiiu") || has("rvl-cnt-01-uc")) return Device::wiiU;
    if (has("wii classic") || has("classic controller")) return Device::wii;
    if (has("wii remote") || has("wiimote") || has("nunchuk") || (vendor==0x057e && (product==0x306 || product==0x330))) return Device::remote;
    if (has("switch 2") || has("switch2") || has("joy-con 2")) return Device::switch2;
    if (has("joy-con") && (has("pair") || has("l+r") || has("l/r") ||
            (has("(l)") && has("(r)")))) return Device::nintendo;
    if (has("joy-con (l)")) return Device::joyLeft;
    if (has("joy-con (r)")) return Device::joyRight;
    if (has("switch pro") || has("joy-con")) return Device::nintendo;
    if (has("dualsense") || has("ps5")) return Device::ps5;
    if (has("dualshock 4") || has("ps4")) return Device::playstation;
    if (has("dualshock 3") || has("playstation 3") || has("ps3") || has("ps2")) return Device::ps3;
    if (has("xbox 360")) return Device::xbox360;
    if (has("xbox") || has("xinput")) return Device::xbox;
    return fallback;
}

// Ignore drift, resting triggers and the trip back to centre. A held stick
// must move deliberately before it can reclaim prompts after a mouse event.
struct AxisActivity {
    int last[6]{};
    bool moved(unsigned axis,int value) {
        if (axis>=6) return false;
        int& before=last[axis];
        const int magnitude=std::abs(value);
        const int threshold=axis<4?8000:3500;
        if (magnitude<threshold/2) {before=0;return false;}
        if (magnitude<threshold || std::abs(value-before)<2500) return false;
        const bool active=value*before<=0 || magnitude>std::abs(before);
        before=value;
        return active;
    }
};
}
