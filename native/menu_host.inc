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
    const auto type=ui::hints();
    const auto& pad=cttr::controllers[ui::activePad];
    const bool mouse=type==ui::Device::mouse;
    const bool front=g_pc.paused || (g_pc.enabled() && g_pc.mode==cttr::input::Mode::menus);
    auto binding=[&](int action) {
        const auto& keys=g_keys.inputs[action];
        for (int k:keys) {
            if (front && menu_reserved(k)) continue;
            if (action==keymap::Circle && k==keymap::kMouseLeft && g_pc.turret() &&
                g_pc.mouseAllowed() && cttr::input::gunnerActive) continue;
            return g::key(keymap::input_name(k));
        }
        return g::key("-");
    };
    g::Layout layout;
    for (int i=0;i<16;++i)
        layout[i]=ui::pc(type)?binding(actions[i]):g::pad(type,pad.source(i));
    if (ui::pc(type)) {
        if (front) {
            if (needs_start_fallback()) layout[g::start]=g::key("Esc");
            layout[g::cross]=g::key(mouse?"Left Mouse":"Enter");
            layout[g::triangle]=g::key(mouse?"Right Mouse":"Bksp");
        }
        if (g_pc.turret() && g_pc.mouseAllowed() && cttr::input::gunnerActive)
            layout[g::r2]=g::key("Left Mouse");
        const auto group=[&](int first) {
            std::string letters;
            for (int offset:{0,2,1,3}) {
                const auto k=binding(first+offset);
                if (k.label.size()!=1) return g::Icon{"Arrows",ui::Device::keyboard,g::dpad};
                letters+=k.label;
            }
            return g::key(letters);
        };
        layout[g::dpad]=mouse && front?g::key("Wheel"):group(keymap::DpadUp);
        layout[g::leftStick]=group(keymap::LeftUp);
        layout[g::rightStick]=group(keymap::RightUp);
        if (!front && !g_pc.released) {
            if (g_keys.mouse_stick==1 || (g_pc.turret() && cttr::input::gunnerActive)) layout[g::leftStick]=g::key("Mouse");
            if (g_keys.mouse_stick==2) layout[g::rightStick]=g::key("Mouse");
        }
    } else {
        for (int i=g::leftStick;i<=g::dpad;i++) layout[i]=g::pad(type,i);
    }
    // The classic renderer uses the original text widgets for bindings.
    cttr::prompts::Labels fallback{};
    if (cttr::machine::gs::backend_on()) {
        // The binding page publishes its own visible button slots.
        if (!g_menu.is_open()) g::publish(layout);
    } else if (ui::pc(type) || type==ui::Device::xbox || type==ui::Device::nintendo) {
        fallback={layout[g::cross].label,layout[g::circle].label,
                  layout[g::triangle].label,layout[g::square].label};
    }
    cttr::prompts::publish(std::move(fallback));
    g_icons=std::move(layout);
    cttr::title::publish(g_icons[g::start].label);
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
    if (ui::device!=before || ui::activePad!=oldPort) {
        if (g_pad_log) std::fprintf(stderr,"[prompts] device=%d port=%d\n",int(ui::device),ui::activePad+1);
        refresh_prompts();
        if (g_menu.is_open()) publish_menu();
    }
}
