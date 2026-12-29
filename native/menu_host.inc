// Called only from the SDL window thread.
void load_preferences() {
    namespace ui=cttr::ui;
    const auto on=[](const char* key){ return cttr::machine::os::env(key)=="1"; };
    ui::native=on("CTTR_RENDER");
    ui::geometry=on("CTTR_GEOMETRY");
    ui::rateOverride=!cttr::machine::os::env("CTTR_UNCAPPED").empty();
    ui::profile=!cttr::machine::os::env("CTTR_CONTROLLERS").empty();
    ui::hudLocked=on("CTTR_HUD_EXPLICIT");
    ui::launchPost=int(on("CTTR_FXAA"))+2*on("CTTR_SUBPIXEL")+4*on("CTTR_DETAIL")+8*on("CTTR_GRADE");
    ui::postAvailable=ui::native;
    const auto path=cttr::machine::os::env("CTTR_PREFS");
    if (!path.empty()) if (auto* f=cttr::machine::os::open(path,"rb")) {
        char buffer[2048];
        const auto size=std::fread(buffer,1,sizeof(buffer),f);
        const bool ok=!std::ferror(f) && size<sizeof(buffer);
        std::fclose(f);
        std::istringstream input(std::string(buffer,size));
        if (!ok || !ui::restore(input))
            std::fprintf(stderr,"[menu] invalid preferences, using defaults\n");
        else std::fprintf(stderr,"[menu] restored preferences\n");
    }
    if(ui::native) {
        if(!cttr::machine::os::env("CTTR_VSYNC").empty()) ui::setVSync(on("CTTR_VSYNC"));
        if(ui::geometry && ui::rateOverride) cttr::display::uncapped=on("CTTR_UNCAPPED");
    }
}

void save_preferences() {
    namespace ui=cttr::ui;
    if (!ui::dirty) return;
    const auto path=cttr::machine::os::env("CTTR_PREFS");
    if (path.empty()) return;
    const auto data=ui::serialize();
    if (cttr::machine::os::replace_file(path,data.data(),data.size())) {
        ui::dirty=false;
        std::fprintf(stderr,"[menu] saved preferences\n");
    } else {
        std::fprintf(stderr,"[menu] could not save preferences to %s\n",path.c_str());
        set_notice("Preferences could not be saved");
    }
}

void refresh_prompts() {
    namespace g=cttr::glyph;
    namespace ui=cttr::ui;
    const int port=g_lobby?0:ui::activePad;
    const auto type=g_lobby?ui::style(g_primary):ui::hints();
    const auto& pad=cttr::controllers[port];
    const bool mouse=type==ui::Device::mouse;
    const bool front=g_pc.paused || (g_pc.enabled() && g_pc.mode==cttr::input::Mode::menus);
    const auto resolve=[&](const keymap::Config& keys,bool menu,bool released,bool gunner) {
        g::Layout layout;
        if (!ui::pc(type)) {
            for (int i=0;i<g::count;++i)
                layout[i]=ui::padIcon(type,i<16?pad.source(i):i,port);
            return layout;
        }
        auto binding=[&](int action) {
            for (int k:keys.inputs[action]) {
                if (menu && menu_reserved(k)) continue;
                if (gunner && action==keymap::Circle && k==keymap::kMouseLeft) continue;
                return g::key(keymap::input_name(k));
            }
            return g::key("Unbound");
        };
        for (int i=0;i<16;++i) layout[i]=binding(actions[i]);
        if (menu) {
            if (needs_start_fallback()) layout[g::start]=g::key("Esc");
            layout[g::cross]=g::key(mouse?"Left Mouse":"Enter");
            layout[g::triangle]=g::key(mouse?"Right Mouse":"Bksp");
        }
        if (gunner) layout[g::r2]=g::key("Left Mouse");
        const auto group=[&](int first) {
            return g::directions({binding(first),binding(first+2),binding(first+1),binding(first+3)});
        };
        layout[g::dpad]=mouse && menu?g::key("Wheel"):group(keymap::DpadUp);
        layout[g::leftStick]=group(keymap::LeftUp);
        layout[g::rightStick]=group(keymap::RightUp);
        if (!menu && !released) {
            if (keys.mouse_stick==1 || gunner) layout[g::leftStick]=g::key("Mouse");
            if (keys.mouse_stick==2) layout[g::rightStick]=g::key("Mouse");
        }
        return layout;
    };
    auto layout=resolve(g_keys,front,g_pc.released,g_pc.turret() && g_pc.mouseAllowed() && cttr::input::gunnerActive);
    // The title has no Start character. Borrow the R1 slot only while
    // its animated widget is actually being drawn.
    if (g_title) layout[g::r1]=layout[g::start];
    if (g_lobby) {
        const auto second=ui::style(ui::padDevice[1]);
        const auto& pad2=cttr::controllers[1];
        layout[g::rightStick]=ui::padIcon(second,pad2.source(g::cross),1);
        layout[g::leftStick]=ui::padIcon(second,pad2.source(g::square),1);
    }
    // The binding page publishes its own visible button slots.
    if (!g_menu.is_open()) {
        const bool race=g_pc.racing();
        const auto& footKeys=g_pc.enabled() && race?g_otherKeys:g_keys;
        const auto& raceKeys=g_pc.enabled() && !race?g_otherKeys:g_keys;
        g::Cards sheets{resolve(footKeys,false,false,false),resolve(raceKeys,false,false,false)};
        const bool aim=ui::pc(type) && g_pc.enabled() && (race?g_pc.aim:g_otherAim);
        sheets.aim=aim?g::key("Mouse"):sheets.race[g::leftStick];
        sheets.shoot=aim?g::key("Left Mouse"):sheets.race[g::cross];
        sheets.power=aim?resolve(raceKeys,false,false,true)[g::circle]:sheets.race[g::circle];
        // The driver only steers horizontally. Vertical keys belong to the turret.
        auto& steer=sheets.race[g::leftStick];
        if (steer.group==g::Group::directions && steer.extra.size()==3) {
            auto left=steer.extra[0];
            left.extra.push_back(steer.extra[2]);
            left.group=g::Group::steering;
            steer=std::move(left);
        }
        g::publish(layout,ui::outline,&sheets);
    }
    g_icons=std::move(layout);
    cttr::title::publish(g_icons[g::start].label,g_title);
    cttr::prompts::interactive=true;
}

void track_input(const SDL_Event& e) {
    namespace ui=cttr::ui;
    using ui::Device;
    const auto before=ui::device;
    const int oldPort=ui::activePad;
    if (e.type==SDL_KEYDOWN && !e.key.repeat) ui::device=Device::keyboard;
    if (e.type==SDL_MOUSEBUTTONDOWN || e.type==SDL_MOUSEWHEEL ||
        (e.type==SDL_MOUSEMOTION && (e.motion.xrel || e.motion.yrel) &&
         (!g_script.empty() || g_menu.is_open() || (!g_pc.released && (SDL_GetWindowFlags(g_window)&SDL_WINDOW_INPUT_FOCUS)))))
        ui::device=Device::mouse;
    if (e.type==SDL_CONTROLLERBUTTONDOWN || e.type==SDL_CONTROLLERAXISMOTION) {
        const auto id=e.type==SDL_CONTROLLERBUTTONDOWN ? e.cbutton.which : e.caxis.which;
        const int port=pad_port(id);
        if (port<0 || (e.type==SDL_CONTROLLERAXISMOTION && !g_activity[port].moved(e.caxis.axis,e.caxis.value))) return;
        ui::activePad=port;
        ui::device=ui::padDevice[port];
    }
    if (ui::pc(ui::device) || !ui::activePad) g_primary=ui::device;
    if (ui::device!=before || ui::activePad!=oldPort) {
        if (g_pad_log) std::fprintf(stderr,"[prompts] device=%d port=%d\n",int(ui::device),ui::activePad+1);
        refresh_prompts();
        if (g_menu.is_open()) publish_menu();
    }
}
