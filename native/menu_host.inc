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
    ui::postAvailable=ui::launchPost || on("CTTR_SHADOWS") || on("CTTR_ADVANCED");
    const auto slot=cttr::machine::os::env("CTTR_PROFILE");
    if (slot.size()==1 && slot[0]>='1' && slot[0]<='8') ui::slot=slot;
    const auto path=cttr::machine::os::env("CTTR_PREFS");
    if (!path.empty()) if (auto* f=cttr::machine::os::open(path,"rb")) {
        char buffer[1024];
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
        g_note_text="Preferences could not be saved";
        g_note_until=SDL_GetTicks()+4000;
    }
}

void refresh_start_hint() {
    using cttr::ui::Device;
    const auto type=cttr::ui::device;
    cttr::prompts::Labels namesPC{};
    if (g_pc.enabled() && (type==Device::keyboard || type==Device::mouse || !g_pads[0])) {
        int i=0;
        for(int action:{keymap::Cross,keymap::Circle,keymap::Triangle,keymap::Square}) {
            const auto& keys=g_keys.inputs[action];
            if (!keys.empty()) namesPC[i]=keymap::input_name(keys.front());
            ++i;
        }
    }
    if (g_pc.enabled() && (g_pc.paused || g_pc.mode==cttr::input::Mode::menus) && !namesPC[0].empty()) {
        namesPC[0]=type==Device::mouse?"Left Mouse":"Enter";
        namesPC[1]=type==Device::mouse?"Right Mouse":"Backspace";
    }
    cttr::prompts::publish(std::move(namesPC));
    if (type==Device::keyboard || type==Device::mouse || !g_pads[0]) {
        const auto& keys=g_keys.inputs[keymap::Start];
        cttr::title::publish(keys.empty() ? "" : keymap::input_name(keys.front()));
        return;
    }
    const bool ps=type==Device::playstation;
    const bool xbox=type==Device::xbox;
    const bool sw=type==Device::nintendo;
    const char* names[]={ps?"Share":sw?"-":"Back", "L3","R3",ps?"Options":xbox?"Menu":sw?"+":"Start",
                         "D-pad Up","D-pad Right","D-pad Down","D-pad Left",ps?"L2":"LT",ps?"R2":"RT",
                         ps?"L1":"LB",ps?"R1":"RB",ps?"Triangle":sw?"X":xbox?"Y":"Top",
                         ps?"Circle":sw?"A":xbox?"B":"Right",ps?"Cross":sw?"B":xbox?"A":"Bottom",
                         ps?"Square":sw?"Y":xbox?"X":"Left"};
    const auto& pad=cttr::controllers[0];
    for (int i=0;i<16;++i)
        if (pad.binding[i]==kStart) { cttr::title::publish(names[i]); return; }
    cttr::title::publish("");
}

void track_menu_input(const SDL_Event& e) {
    using cttr::ui::Device;
    auto& style=cttr::ui::device;
    const auto before=style;
    if (e.type==SDL_KEYDOWN) style=Device::keyboard;
    if (e.type==SDL_MOUSEBUTTONDOWN || e.type==SDL_MOUSEWHEEL ||
        (e.type==SDL_MOUSEMOTION && g_menu.is_open() && (e.motion.xrel || e.motion.yrel))) style=Device::mouse;
    if (e.type==SDL_CONTROLLERBUTTONDOWN ||
        (e.type==SDL_CONTROLLERAXISMOTION && e.caxis.axis==SDL_CONTROLLER_AXIS_LEFTY && std::abs(int(e.caxis.value))>20000)) {
        const auto id=e.type==SDL_CONTROLLERBUTTONDOWN ? e.cbutton.which : e.caxis.which;
        auto* pad=SDL_GameControllerFromInstanceID(id);
        if (!pad) return;
        switch (SDL_GameControllerGetType(pad)) {
        case SDL_CONTROLLER_TYPE_PS3: case SDL_CONTROLLER_TYPE_PS4: case SDL_CONTROLLER_TYPE_PS5:
            style=Device::playstation; break;
        case SDL_CONTROLLER_TYPE_XBOX360: case SDL_CONTROLLER_TYPE_XBOXONE:
            style=Device::xbox; break;
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO: style=Device::nintendo; break;
        default: style=Device::positions; break;
        }
    }
    if (style!=before) {
        refresh_start_hint();
        if (g_menu.is_open()) menu_paint();
    }
}
