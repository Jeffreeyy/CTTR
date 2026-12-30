#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include "garage.hpp"

namespace cttr::ui {
// The first five preferences keep their original CTTR1 numbers.
enum class Device { keyboard, mouse, xbox, playstation, positions, nintendo, xbox360,
    ps3, ps5, switch2, gamecube, wii, wiiU, remote, deck, steam, steam2, frame,
    joyLeft, joyRight, playdate, quest };
struct Family { Device device; const char* name; };
inline constexpr Family families[]={
    {Device::positions,"Auto"}, {Device::xbox,"Xbox"}, {Device::playstation,"PS4"},
    {Device::positions,"Position"}, {Device::nintendo,"Switch"}, {Device::switch2,"Switch 2"},
    {Device::joyLeft,"Joy-Con L"}, {Device::joyRight,"Joy-Con R"}, {Device::gamecube,"GameCube"},
    {Device::wii,"Wii Classic"}, {Device::wiiU,"Wii U"}, {Device::remote,"Wii Remote"},
    {Device::deck,"Steam Deck"}, {Device::steam,"Steam Controller"}, {Device::steam2,"Steam Controller 2"},
    {Device::frame,"Steam Frame"}, {Device::playdate,"Playdate"},
    {Device::xbox360,"Xbox 360"}, {Device::ps3,"PS2 / PS3"}, {Device::ps5,"PS5"},
    {Device::quest,"Meta Quest"}
};
inline constexpr int familyCount=int(std::size(families));
inline bool pc(Device d) { return d==Device::keyboard || d==Device::mouse; }
}

namespace cttr::glyph {
using ui::Device;
// Same order as the gamepad bits. Stick movement is distinct from a click.
enum Button { select, l3, r3, start, up, right, down, left, l2, r2, l1, r1,
              triangle, circle, cross, square, leftStick, rightStick, dpad, guide, count };
// Extra icons can mean different things. Only a choice of bindings gets
// an OR separator. A movement diagram is one prompt, as is a sequence.
enum class Group { plain, alternatives, sequence, directions, steering, box, flags };
struct Icon {
    std::string label;
    Device device=Device::keyboard;
    int button=-1;
    std::string art;
    std::vector<Icon> extra;
    Group group=Group::plain;
    garage::Preview preview;
    garage::Panel panel;
    bool operator==(const Icon&) const = default;
};
using Layout=std::array<Icon,count>;
inline unsigned extraColumns(const Icon& icon) {
    if (icon.group==Group::directions) return 0;
    return std::min(3u,unsigned(icon.extra.size()));
}

inline Icon key(std::string name) {
    constexpr std::string_view mouse[]={"Left Mouse","Right Mouse","Middle Mouse","Mouse X1","Mouse X2","Wheel Up","Wheel Down","Wheel","Mouse"};
    constexpr const char* clicks[]={"left","right","scroll","side_back","side_forward","scroll_up","scroll_down","scroll_vertical","move"};
    for (int i=0;i<int(std::size(mouse));i++)
        if (name==mouse[i]) return {name,Device::mouse,i,"mouse_"+std::string(clicks[i])};
    if (name.empty() || name=="none" || name=="Unbound") return {"Unbound",Device::keyboard,-1,"flair_disabled"};
    if (name=="Return") name="Enter";
    if (name=="Backspace") name="Bksp";
    if (name=="Left Shift") name="Shift";
    if (name=="Left Ctrl" || name=="Left Control") name="Ctrl";
    if (name=="Left Alt") name="Alt";
    if (name.starts_with("Right ")) name="R"+name.substr(6);
    if (name.starts_with("Keypad ")) name="Num"+name.substr(7);
    static constexpr struct {std::string_view key,art;} aliases[]={
        {"Esc","escape"},{"Bksp","backspace_icon"},{"Enter","return"},{"NumEnter","numpad_enter"},
        {"Num+","numpad_plus"},{"Up","arrow_up"},{"Down","arrow_down"},{"Left","arrow_left"},
        {"Right","arrow_right"},{"Arrows","arrows"},{"Space","space"},{"Tab","tab_icon"},
        {"CapsLock","capslock_icon"},{"ScrollLock","scroll_lock"},{"PageUp","page_up"},{"PageDown","page_down"},
        {"Left GUI","win"},{"Numlock","numlock"},{"NumLockClear","numlock"},
        {"'","apostrophe"},{"[","bracket_open"},{"]","bracket_close"},{",","comma"},{".","period"},
        {"/","slash_forward"},{"\\","slash_back"},{";","semicolon"},{"=","equals"},{"-","minus"},
        {"~","tilde"},{"!","exclamation"},{"*","asterisk"},{"+","plus"},{"?","question"},
        {"<","bracket_less"},{">","bracket_greater"},{"^","caret"},{"\"","quote"},{":","colon"},{"_","underscore"}
    };
    std::string art=name;
    for (char& ch:art) if (ch>='A' && ch<='Z') ch+=32;
    for (auto [label,file]:aliases) if (name==label) { art=file; break; }
    return {name,Device::keyboard,-1,"keyboard_"+art};
}

inline Icon directions(std::array<Icon,4> keys) {
    // The combined arrow-key image has blank caps. Use each binding's
    // labeled key, just as we do for WASD and custom layouts.
    Icon result=keys.front();
    result.extra.assign(keys.begin()+1,keys.end());
    result.group=Group::directions;
    return result;
}

// SDL2's Nintendo HID drivers report printed letters by default. An
// Xbox-compatible adapter (or SDL's positional mode) reports positions.
inline Icon pad(Device d,int b,bool labels=false) {
    if (b<0 || b>=count) return key("Unbound");
    if (ui::pc(d)) d=Device::positions;
    const bool ps=d==Device::playstation || d==Device::ps3 || d==Device::ps5;
    const bool joy=d==Device::joyLeft || d==Device::joyRight;
    const bool sw=d==Device::nintendo || d==Device::switch2 || joy || d==Device::wii || d==Device::wiiU;
    const bool remote=d==Device::remote, cube=d==Device::gamecube, quest=d==Device::quest;
    const bool deck=d==Device::deck || d==Device::steam2 || d==Device::frame;
    const bool steam=d==Device::steam, generic=d==Device::positions, date=d==Device::playdate;
    std::string prefix=ps?"playstation":d==Device::wiiU?"wiiu":d==Device::wii || remote?"wii":
        d==Device::switch2?"switch2":sw?"switch":cube?"gamecube":date?"playdate":d==Device::frame?"frame":
        deck?"steamdeck":steam?"steam":quest?"quest":"xbox";
    auto icon=[&](std::string label,std::string art) {return Icon{label,d,b,art};};
    auto button=[&](std::string label,std::string suffix) {return icon(label,prefix+"_button_"+suffix);};
    if (b>=triangle && b<=square) {
        const int i=b-triangle;
        const char* const shapes[]={"Triangle","Circle","Cross","Square"};
        const char* const shapeArt[]={"triangle","circle","cross","square"};
        const char* const positions[]={"Top","Right","Bottom","Left"};
        const char* const direction[]={"up","right","down","left"};
        if (ps) return button(shapes[i],shapeArt[i]);
        if (generic) return icon(positions[i],std::string("switch_buttons_")+direction[i]);
        // A single horizontal Joy-Con is rotated by SDL before it applies
        // the A/B and X/Y position swap. Use the actual printed arrows.
        if (d==Device::joyLeft) {
            const int arrow=labels?i:3-i;
            return icon(direction[arrow],std::string("switch_")+direction[arrow]);
        }
        const char* letters="YBAX";
        if (remote) letters="2BA1";
        else if (d==Device::joyRight) letters=labels?"BAXY":"YXAB";
        else if (sw && !labels) letters="XABY";
        else if (cube && !labels) letters="YXAB";
        if (date && (b==triangle || b==square)) return key("Unbound");
        const char c=letters[i];
        return button({c},{char(c>='A'?c+32:c)});
    }
    const bool r=b==r1 || b==r2 || b==r3 || b==rightStick;
    const std::string side=r?"r":"l", cap=r?"R":"L";
    if ((b>=up && b<=left) || b==dpad) {
        static constexpr const char* dirs[]={"up","right","down","left"};
        static constexpr const char* names[]={"Up","Right","Down","Left"};
        if (joy || quest) return b==dpad?pad(d,leftStick,labels):key("Unbound");
        if (b==dpad) return icon("D-pad",prefix+"_dpad");
        return icon(names[b-up],prefix+"_dpad_"+dirs[b-up]);
    }
    if (b==leftStick || b==rightStick || b==l3 || b==r3) {
        const bool press=b==l3 || b==r3;
        const auto label=press?cap+"3":cap+"S";
        if (date) return b==leftStick?pad(d,dpad,labels):key("Unbound");
        if ((joy || remote) && r) return key("Unbound");
        if (cube || remote) return press?key("Unbound"):icon(r?"C":"LS",r?"gamecube_stick_c":prefix+"_stick");
        if (steam) return icon(label,r?(press?"steam_pad_center":"steam_pad"):(press?"steam_stick_l_press":"steam_stick"));
        if (press && d==Device::wii) return key("Unbound");
        if (press && d==Device::wiiU) prefix="switch";
        if (d==Device::joyRight) return icon(press?"R3":"RS",press?"switch_stick_r_press":"switch_stick_r");
        return icon(label,prefix+"_stick_"+side+(press?"_press":""));
    }
    if (b>=l2 && b<=r1) {
        const bool trigger=b==l2 || b==r2;
        const char* n=trigger?"2":"1";
        if (ps) return icon(cap+n,prefix+"_trigger_"+side+n);
        if (quest) return icon(cap+(trigger?" Trigger":" Grip"),
            std::string(trigger?"quest_trigger_":"quest_grip_")+(r?"right":"left"));
        if (cube) return trigger?icon(cap,"gamecube_trigger_"+side):r?button("Z","z"):key("Unbound");
        if (remote) return r?key("Unbound"):trigger?button("Z","z"):button("C","c");
        if (date || (joy && trigger)) return key("Unbound");
        if (joy) return button("S"+cap,"s"+side);
        if (sw) return button((trigger?"Z":"")+cap,(trigger?"z":"")+side);
        if (deck) return icon(cap+n,(d==Device::steam2?"controller":prefix)+"_button_"+side+n);
        return icon(cap+(trigger?"T":"B"),prefix+"_"+side+(trigger?"t":"b"));
    }
    if (b==guide) {
        if (quest) return button("Meta","meta");
        if (d==Device::joyLeft) return icon("Capture","");
        if (sw || remote) return button("Home","home");
        if (d==Device::deck || steam) return icon("Steam","steamdeck_button_guide");
        if (d==Device::steam2 || d==Device::frame) return icon("Steam",d==Device::frame?"frame_icon":"controller_icon");
        if (cube || date) return key("Esc"); // no Guide button to cancel capture
        if (ps || generic) return icon(ps?"PS":"Guide","");
        return icon("Guide","xbox_guide");
    }
    const bool menu=b==start;
    if (quest) return menu?button("Menu","menu"):key("Unbound");
    if (d==Device::ps3) return icon(menu?"Start":"Select",menu?"playstation3_button_start":"playstation3_button_select");
    if (d==Device::ps5) return icon(menu?"Options":"Create",menu?"playstation5_button_options":"playstation5_button_create");
    if (ps) return icon(menu?"Options":"Share",menu?"playstation4_button_options":"playstation4_button_share");
    if (cube || date) return !menu?key("Unbound"):date?button("Menu","menu"):button("Start","start");
    if (joy && !menu) return key("Unbound");
    if (sw || remote) return menu && d!=Device::joyLeft?button("+","plus"):button("-","minus");
    if (steam) return menu?button("Start","start_icon"):button("Back","back_icon");
    if (d==Device::steam2) prefix="controller";
    if (deck) return menu?button("Options","options"):button("View","view");
    if (generic || d==Device::xbox360) return menu?button("Start","start"):button("Back","back");
    return menu?button("Menu","menu"):button("View","view");
}
}
