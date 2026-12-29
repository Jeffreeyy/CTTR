#pragma once
#include "orbit.hpp"
#include "input_glyph.hpp"
#include "prompts.hpp"
#include <sstream>
#include <string>
#include <vector>

// SDL window thread only. Profiles contain the normal host keymap format.
namespace cttr::input {
struct Profiles {
    std::string folder;
    Mode mode=Mode::menus;
    bool released=false,paused=false;
    Mouse motion;
    bool enabled() const { return !folder.empty(); }
    bool racing() const { return driving(mode); }
    bool mouseAllowed() const { return !paused && (!enabled() || (mode!=Mode::menus && !released)); }
    std::string path() const { return folder+(racing()?"/race.ini":"/onfoot.ini"); }
    bool raw=true,aim=true;
    bool direct(const keymap::Config& keys) const {
        return enabled() && mode==Mode::foot && raw && keys.mouse_stick==2 && orbit.active.load();
    }
    bool turret() const {return enabled() && racing() && aim;}
    int options() const { return enabled()?(racing()?6:7):0; }
    struct Camera { int native=1,fov=0,dist=100,autoCenter=0,gunner=1; };
    static Camera camera(const std::string& text) {
        Camera c;
        const auto pos=text.find("# cttr-camera ");
        if(pos!=text.npos) {
            std::istringstream input(text.substr(pos+14,60));
            input>>c.native>>c.fov>>c.dist>>c.autoCenter>>c.gunner;
        }
        return c;
    }
    void configure(const std::string& text) {
        const auto [native,fov,dist,autoCenter,gunner]=camera(text);
        raw=native!=0; aim=gunner!=0;
        orbit.fov=std::clamp(fov,-15,25);
        orbit.distance=std::clamp(dist,75,150);
        orbit.follow=autoCenter!=0;
    }
    int rows() const { return enabled()?options()+keymap::Roll:keymap::kChangeableCount; }

    std::string defaults() const {
        if (!enabled()) return keymap::default_file_text();
        std::string text=R"(# CTTR player one. Change bindings in F1 or edit this file and refocus.
# F3 releases or captures the pointer. The game reverses both camera axes
# on foot, so mouse_invert = both gives standard mouse directions there.
dpad_up = Up
dpad_down = Down
dpad_left = Left
dpad_right = Right
left_left = A
left_right = D
start = Esc
roll = none
rage = none
help = none
menu = none
mouse_speed = 2.4
mouse_deadzone = 28
)";
        return text+(racing()?R"(# Driving and battle
left_up = I
left_down = K
right_up = T
right_down = G
right_left = J
right_right = L
cross = W, Enter, Keypad Enter
square = S
circle = Left Mouse, Backspace
triangle = Space, Right Mouse
l1 = Q
r1 = E
l2 = Left Shift
r2 = F
l3 = X
r3 = C
select = R
mouse_stick = off
mouse_invert = off
)":R"(# On foot and front end
left_up = W
left_down = S
right_up = K
right_down = I
right_left = L
right_right = J
cross = Space, Enter, Keypad Enter
square = Left Mouse, F
circle = Left Ctrl, Mouse X1, Backspace
triangle = E
l1 = Q
r1 = Right Mouse, Left Shift
l2 = Z
r2 = X
l3 = Tab
r3 = Middle Mouse, R
select = V
mouse_stick = right
mouse_invert = both
)");
    }

    keymap::Config bindings() const {
        auto cfg=keymap::defaults();
        if (enabled()) {
            std::vector<std::string> errors;
            keymap::parse(defaults(),cfg,errors);
        }
        return cfg;
    }
    const char* label(int action) const {
        if (!enabled()) return keymap::action_label(action);
        static constexpr const char* foot[]={
            "Menu up","Menu down","Menu left","Menu right","Move forward","Move back","Move left","Move right",
            "Look down","Look up","Look right","Look left","Jump / confirm","Body slam","Spin","Interact",
            "First person","Zoom","L2","R2","Show HUD","Reset camera","Pause / start","Select / skip"
        };
        static constexpr const char* race[]={
            "Menu up","Menu down","Menu left","Menu right","Turret up","Turret down","Steer left","Steer right",
            "Right stick up","Right stick down","Right stick left","Right stick right",
            "Gas / confirm","Fire","Brake / reverse","Clash","Zoom","Swap roles","Alt brake","Turret fire",
            "Taunt","R3","Pause / start","Reset car"
        };
        static_assert(std::size(foot)==keymap::Roll && std::size(race)==keymap::Roll);
        return (racing()?race:foot)[action];
    }
    int rowAction(int row) const {
        // Put the actions shown in tutorials first, followed by movement,
        // the other buttons, camera and menu directions.
        static constexpr int order[]={keymap::Cross,keymap::Circle,keymap::Square,keymap::Triangle,
            keymap::LeftUp,keymap::LeftDown,keymap::LeftLeft,keymap::LeftRight,
            keymap::L1,keymap::R1,keymap::L2,keymap::R2,keymap::L3,keymap::R3,keymap::Start,keymap::Select,
            keymap::RightUp,keymap::RightDown,keymap::RightLeft,keymap::RightRight,
            keymap::DpadUp,keymap::DpadDown,keymap::DpadLeft,keymap::DpadRight};
        static_assert(std::size(order)==keymap::Roll);
        return enabled()?order[row]:row;
    }

    // The INI uses raw stick direction. Show the resulting camera direction in F1.
    int inversion(const keymap::Config& keys) const {
        return keys.mouse_invert^(racing()?0:3);
    }
    template<class Rows>
    void menu(Rows& rows,const keymap::Config& keys) const {
        for (int i=0;i<rowsCount();++i) {
            const int a=rowAction(i);
            rows.push_back({label(a),keymap::keys_text(keys,a)});
            for(int k:keys.inputs[a]) rows.back().icons.push_back(glyph::key(keymap::input_name(k)));
            if (rows.back().icons.empty()) rows.back().icons.push_back(glyph::key("Unbound"));
        }
        if (enabled()) {
            rows.push_back({racing()?"Race mouse":"On-foot mouse",!racing() && raw && keys.mouse_stick==2?"Direct":keys.mouse_stick==1?"Left stick":keys.mouse_stick==2?"Right stick":"Off"});
            rows.push_back({"Sensitivity",std::to_string(int(std::lround(keys.mouse_speed*100/2.4)))+"%"});
            rows.push_back({"Reverse X",inversion(keys)&1?"Yes":"No"});
            rows.push_back({"Reverse Y",inversion(keys)&2?"Yes":"No"});
            rows.push_back({"FOV offset",std::to_string(orbit.fov.load())+" deg"});
            if(racing()) rows.push_back({"Gunner mouse aim",aim?"Yes":"No"});
            else {
                rows.push_back({"Camera distance",std::to_string(orbit.distance.load())+"%"});
                rows.push_back({"Auto recenter",orbit.follow.load()?"Yes":"No"});
            }
        }
    }
    int rowsCount() const {return rows()-options();}
    void adjust(keymap::Config& keys,int option,int step) {
        if (option==0) {
            const int count=racing()?3:4;
            int value=(!racing() && raw && keys.mouse_stick==2)?3:keys.mouse_stick;
            value=(value+count+step)%count;
            raw=value==3;
            keys.mouse_stick=std::min(2,value);
        }
        if(option==4) orbit.fov=std::clamp(orbit.fov.load()+step,-15,25);
        if(option==5 && racing()) aim=!aim;
        if(option==5 && !racing()) orbit.distance=std::clamp(orbit.distance.load()+step*5,75,150);
        if(option==6) orbit.follow=!orbit.follow.load();
        if (option==1) keys.mouse_speed=std::clamp(keys.mouse_speed+.12*step,.12,9.6);
        if (option==2) keys.mouse_invert^=1;
        if (option==3) keys.mouse_invert^=2;
        released=false;
        motion.reset();
    }
    std::string writeSettings(const std::string& text,const keymap::Config& keys) {
        static constexpr const char* stick[]={"off","left","right"};
        static constexpr const char* invert[]={"off","x","y","both"};
        const std::string settings="mouse_stick = "+std::string(stick[keys.mouse_stick])+
            "\nmouse_speed = "+std::to_string(keys.mouse_speed)+
            "\nmouse_invert = "+invert[keys.mouse_invert]+
            "\nmouse_deadzone = "+std::to_string(keys.mouse_deadzone*100)+"\n";
        std::string out;
        for (size_t i=0;i<text.size();) {
            size_t end=text.find('\n',i);
            if (end==text.npos) end=text.size();
            std::string line=text.substr(i,end-i), key;
            i=end+1;
            for (unsigned char ch:line.substr(0,line.find('='))) {
                if (ch=='#'||ch==';') break;
                if (std::isalnum(ch)) key+=char(std::tolower(ch));
            }
            if (line.starts_with("# cttr-camera ")) continue;
            if (key!="mousestick" && key!="mousespeed" && key!="mouseinvert" && key!="mousedeadzone") out+=line+"\n";
        }
        return out+settings+"# cttr-camera "+std::to_string(raw)+" "+std::to_string(orbit.fov.load())+
            " "+std::to_string(orbit.distance.load())+" "+std::to_string(orbit.follow.load())+
            " "+std::to_string(aim)+"\n";
    }
};
}
