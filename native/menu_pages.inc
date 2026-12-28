// Included inside quickmenu. Only the window thread changes rows.
void Menu::populate(const Values& v) {
    using namespace cttr::ui;
    using C=Command;
    rows_.clear();
    const auto add=[&](C c,std::string name,std::string value="",bool adjust=false) {
        rows_.push_back({c,name,value,adjust});
    };
    const auto toggle=[&](C c,const char* label,bool on){ add(c,label,on?"On":"Off",true); };
    const auto percent=[&](C c,const char* label,int n){ add(c,label,std::to_string(n)+"%",true); };
    if (page_==Page::main) {
        title_="PAUSED";
        subtitle_=slot.empty() ? "Local play" : "Profile "+slot;
        add(C::resume,"Resume","F1");
        add(C::save,"Quick save","F5");
        add(C::load,"Quick load","F8");
        add(C::display,"Graphics & display",">");
        add(C::sound,"Audio & accessibility",">");
        add(C::pad,"Controllers",">");
        add(C::change_keys,"Keyboard & mouse",">");
        add(C::keys,"Binding reference");
        add(C::quit,quit_armed_?"Confirm quit to desktop":"Quit to desktop",quit_armed_?"Again":"");
        return;
    }
    if (page_==Page::display) {
        title_="DISPLAY";
        const auto& view=cttr::view();
        subtitle_=view.width ? std::to_string(view.width)+" x "+std::to_string(view.height) : "Video";
        toggle(C::fullscreen,"Fullscreen",v.fullscreen);
        if (!view.width) {
            add(C::scale,"Internal scale",std::to_string(v.scale_now)+"x",true);
            if (!v.widescreen_built) toggle(C::widescreen,"Widescreen",v.widescreen);
        }
        if (native && !picture_entries_) {
            percent(C::hud,"HUD size",int(cttr::live::hudScale(view.hud)*100+.5f));
            if (postAvailable) {
                toggle(C::fxaa,"Edge smoothing",postMask()&1);
                toggle(C::subpixel,"Subpixel AA",postMask()&2);
                toggle(C::detail,"Sharpen",postMask()&4);
                toggle(C::grade,"Color grading",postMask()&8);
            }
            const int hz=cttr::display::refreshHz;
            if (cttr::display::vsync && hz>0) add(C::vsync,"VSync","On ("+std::to_string(hz)+" Hz)",true);
            else toggle(C::vsync,"VSync",cttr::display::vsync.load());
            if (geometry) add(C::uncapped,"Frame rate",cttr::display::uncapped?"Uncapped":"60 FPS",true);
        }
        if (picture_entries_) {
            add(C::look,"Picture",v.look,true);
            if (!v.sharp_locked) add(C::sharp_2d,"Text filter",v.sharp_next==0?"Soft":v.sharp_next==1?"Sharp":"Sharpest",true);
            static constexpr int crop[]={0,3,5,7,10};
            percent(C::overscan,"Overscan crop",crop[std::clamp(v.overscan,0,4)]);
        }
        if (renderer_entry_) add(C::renderer,"Renderer",picture_entries_?"Classic":"Hardware",true);
    } else if (page_==Page::sound) {
        title_="OPTIONS";
        subtitle_="Audio & access";
        percent(C::volume,"Master volume",cttr::live::volume.load());
        toggle(C::focus,"Pause on focus loss",pauseAway);
        toggle(C::contrast,"High contrast menu",contrast);
        static const char* const styles[]={"Auto","Xbox","PlayStation","Position"};
        add(C::hints,"Controller icons",styles[prompts],true);
    } else {
        title_="GAMEPAD";
        subtitle_=profile?"Session only":"Local play";
        const auto& pad=cttr::controllers[player];
        add(C::player,"Player",std::to_string(player+1)+" / "+std::to_string(players),true);
        percent(C::ldead,"Left dead zone",pad.dead[0]);
        percent(C::rdead,"Right dead zone",pad.dead[1]);
        percent(C::lsens,"Left sensitivity",pad.sensitivity[0]);
        percent(C::rsens,"Right sensitivity",pad.sensitivity[1]);
        percent(C::trigger,"Trigger dead zone",pad.trigger<0?6:(pad.trigger*100+16383)/32767);
        toggle(C::invertL,"Invert left Y",pad.invert[0]);
        toggle(C::invertR,"Invert right Y",pad.invert[1]);
        percent(C::vibrate,"Vibration",pad.rumble);
    }
    add(C::goBack,"Back");
}

void Menu::adjust(Command c,int step) {
    using namespace cttr::ui;
    using C=Command;
    auto& pad=cttr::controllers[player];
    auto change=[step](int x,int lo,int hi,int delta=5){ return std::clamp(x+step*delta,lo,hi); };
    switch(c) {
    case C::player: player=(player+step+players)%players; return;
    case C::ldead: case C::rdead: {
        auto& value=pad.dead[c==C::rdead];
        value=change(value,0,80,1); break;
    }
    case C::lsens: case C::rsens: {
        auto& value=pad.sensitivity[c==C::rsens];
        value=change(value,25,200); break;
    }
    case C::trigger:
        pad.trigger=change(pad.trigger<0?6:(pad.trigger*100+16383)/32767,0,90,1)*32767/100; break;
    case C::invertL: case C::invertR: pad.invert[c==C::invertR]^=1; break;
    case C::vibrate: pad.rumble=change(pad.rumble,0,100); break;
    case C::vsync:
        savedSync=int(!cttr::display::vsync.load()); setVSync(savedSync!=0); break;
    case C::uncapped:
        savedUncap=int(!cttr::display::uncapped.load()); cttr::display::uncapped=savedUncap!=0; break;
    case C::volume: cttr::live::volume=change(cttr::live::volume,0,100); break;
    case C::contrast: contrast^=1; break;
    case C::focus: pauseAway^=1; break;
    case C::hints: prompts=(prompts+step+4)%4; break;
    case C::hud:
        cttr::live::hud=change(int(cttr::live::hudScale(cttr::view().hud)*100+.5f),50,100);
        if (hudLocked) return;
        savedHud=cttr::live::hud.load(); break;
    case C::fxaa: case C::subpixel: case C::detail: case C::grade:
        cttr::live::post=postMask()^(1<<(int(c)-int(C::fxaa))); savedBase=launchPost; savedPost=cttr::live::post.load(); break;
    default: return;
    }
    if (page_==Page::pad) {
        if (profile) return;
        saved[player]=pad;
    }
    dirty=true;
}
