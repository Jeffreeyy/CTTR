// Both menus use seven centered rows and a heading. The pause scene has
// one widget per row, while the Multiplayer board repeats its second one.
cttr::pause::Sheet Menu::game_page(const Values& v,cttr::glyph::Layout* icons) {
    namespace g=cttr::glyph;
    using cttr::pause::Sheet;
    Sheet sheet;
    if (!is_open()) return sheet;
    sheet.contrast=cttr::ui::contrast!=0;
    slots_.fill(-1);
    if (entering_name()) {
        entry_count_=page_size_=1;
        constexpr unsigned gold=0xffffcc00u,white=0xffffffffu;
        sheet.section=int(page_);
        sheet.item=nameGrid.cell;
        sheet.selected=0;
        sheet.text[Sheet::title]="NAME SELECTION";
        if (icons) (*icons)[g::square].group=g::Group::box;
        for (int i=0;i<cttr::online::maxName;i++) {
            const float x=(i-3.5f)*.061f;
            if (icons) sheet.details.push_back({"\xbc",x,.465f,.74f,white});
            if (i<int(draftName.size())) sheet.details.push_back({draftName.substr(i,1),x,.465f,1.f,gold});
        }
        for (int i=0;i<=NameGrid::done;i++) {
            bool selected=i==nameGrid.cell;
            auto text=nameGrid.key(i);
            float scale=text.size()==1?.8f:text=="CLR"?.42f:.49f;
            if (selected) scale*=1.14f;
            sheet.details.push_back({text,keyX(i),gridY-gridPitch*(i/13)+(.85f-scale)*.015625f,scale,
                                     selected?gold:sheet.contrast?white:0xffc48abdu});
        }
        sheet.text[6]=draftName.empty()?"EMPTY - AUTOMATIC NAME":"";
        return sheet;
    }
    const bool bindings=on_keys_page();
    constexpr size_t perLine=3;
    if (bindings) {
        const int oldCount=int(key_lines_.size()), oldRow=key_row();
        key_lines_.clear();
        for (int i=0;i<int(v.key_rows.size());++i) {
            const auto n=std::max(size_t(1),v.key_rows[i].icons.size());
            for (size_t j=0;j<n;j+=perLine) key_lines_.push_back({i,j});
        }
        // Keep the focus on the edited action when a remap collapses
        // its continuation lines, or on Restore defaults after a reset.
        if (oldCount && oldCount!=int(key_lines_.size())) {
            if (selected_>=oldCount) selected_+=int(key_lines_.size())-oldCount;
            else {
                selected_=0;
                while (selected_<int(key_lines_.size()) && key_lines_[selected_].row<oldRow) ++selected_;
            }
        }
        title_=v.layout;
    } else populate(v);
    selected_=std::clamp(selected_,0,count()-1);
    sheet.section=static_cast<int>(page_);
    sheet.item=selected_;
    if (showing_results() && v.lobby.phase==cttr::online::Phase::room) {
        // Use the same tilting board and the two native roster columns.
        // On the in-game pause menu each pair shares one text widget.
        static constexpr const char* ordinal[]={"","1ST","2ND","3RD","4TH","5TH","6TH","7TH","8TH"};
        sheet.text[Sheet::title]=title_;
        const bool pair=results_.count>4;
        sheet.standings=true;
        const unsigned split=pair?4:results_.count;
        for (unsigned i=0;i<results_.count;++i) {
            const auto& row=results_.rows[i];
            const std::string place=ordinal[row.place];
            sheet.places[i]=row.place;
            sheet.roster[i]=place+"  "+row.name;
            sheet.text[i%split]+=(i>=split?"    ":"")+sheet.roster[i];
            if (row.local) {
                if (pair) sheet.seat=int(i);
                sheet.text[4]=row.name+" - YOU PLACED "+place;
            }
        }
        sheet.text[5]="ROOM "+cttr::online::grouped(v.lobby.code);
        sheet.text[6]="RETURN TO LOBBY";
        sheet.selected=6;
        slots_[6]=0;
        entry_count_=page_size_=1;
        return sheet;
    }
    const int entries=bindings?int(key_lines_.size()):count()-(on_shortcuts()?0:1);
    const int capacity=bindings?5:6;
    page_size_=capacity;
    entry_count_=entries;
    const int pages=std::max(1,(entries+capacity-1)/capacity);
    if (selected_<entries) top_=(selected_/capacity)*capacity;
    top_=std::clamp(top_,0,(pages-1)*capacity);
    auto& heading=sheet.text[Sheet::title];
    heading=title_;
    if (pages>1) heading+="  "+std::to_string(top_/capacity+1)+"/"+std::to_string(pages);
    auto line=[&](int slot,int index,std::string text) {
        slots_[slot]=index;
        if (index==selected_) sheet.selected=slot;
        sheet.text[slot]=std::move(text);
    };
    for (int i=top_;i<std::min(entries,top_+capacity);++i) {
        if (bindings) {
            const auto [index,first]=key_lines_[i];
            const auto& row=v.key_rows[index];
            const auto last=std::min(first+perLine,row.icons.size());
            const bool capture=i==selected_ && capturing_;
            const bool continuation=first && i!=top_ && !capture;
            std::string value;
            if (capture) {
                value=on_buttons_page()?"Press button":"Press key";
                if (v.key_note.starts_with("Use the controller")) heading="Check player";
                else if (!on_buttons_page() && !v.key_note.empty()) heading="Try another key";
            } else if (icons && !row.icons.empty()) {
                // Five independent, square button slots in the US font.
                // Keep the triangle used by the park marker untouched.
                constexpr unsigned char codes[]={0xb9,0xba,0xbc,0xb7,0xbd};
                constexpr int buttons[]={g::cross,g::circle,g::square,g::rightStick,g::leftStick};
                auto& slot=(*icons)[buttons[i-top_]];
                slot=row.icons[first];
                slot.extra.assign(row.icons.begin()+first+1,row.icons.begin()+last);
                if (!slot.extra.empty()) slot.group=g::Group::alternatives;
                const unsigned extra=g::extraColumns(slot);
                sheet.alternatives[i-top_]=extra;
                if (extra) value.append(3*extra+1,' ');
                value+=char(codes[i-top_]);
            } else {
                for (size_t j=first;j<last;j++) {
                    const auto& name=row.icons[j].label;
                    const std::string key=name=="Left Mouse"?"LMB":name=="Right Mouse"?"RMB":
                        name=="Middle Mouse"?"MMB":name=="Mouse X1"?"M4":name=="Mouse X2"?"M5":
                        name=="NumEnter"?"NumEnt":name;
                    if (!value.empty() && row.label.size()+value.size()+key.size()+7>31) {
                        value+="...";
                        break;
                    }
                    if (!value.empty()) value+=" or ";
                    value+=key;
                }
                if (value.empty()) value=row.keys.empty()?"Unbound":row.keys;
            }
            line(i-top_,i,continuation?"Or  "+value:
                 row.label+(icons && !row.icons.empty() && !capture?"  ":" - ")+value);
        } else {
            const auto& row=rows_[i];
            std::string label=row.label;
            if (row.command==Command::quit && quit_armed_) label="Quit game?";
            if (icons && (row.command==Command::save || row.command==Command::load)) {
                const bool save=row.command==Command::save;
                (*icons)[save?g::cross:g::circle]=g::key(row.value);
                label+=save?"  \xb9":"  \xba";
            }
            if (row.adjust && !row.value.empty()) label+=" - "+row.value;
            line(i-top_,i,std::move(label));
        }
    }
    if (bindings) line(5,entries,defaults_armed_?"Restore defaults?":"Restore defaults");
    if (entering_code()) {
        sheet.text[4]="Left / Right - Move";
        sheet.text[5]=code.hint.empty()?"Up / Down - Change digit":code.hint;
    }
    const bool showPicks=page_==Page::room;
    if (on_lobby() || showPicks) {
        const auto& room=v.lobby;
        if (room.phase==cttr::online::Phase::room) {
            if (room.match.empty()) {
                slots_.fill(-1);
                sheet.text.fill("");
                sheet.seat=int(room.slot);
                for (int i=0;i<8;i++) {
                    const auto& m=room.members[i];
                    const std::string label=std::to_string(i+1)+" "+(m?m.name+(m.ready?" OK":""):"-");
                    sheet.roster[i]=(i==0?"HOST ":std::to_string(i+1)+" ")+(m?m.name+(m.ready?" OK":"  -"):"OPEN");
                    if (i==sheet.seat) sheet.roster[i]=std::string(i?"YOU ":"HOST ")+m.name+(m.ready?" OK":"");
                    if (!i && m.name=="HOST") sheet.roster[i]=m.ready?"HOST OK":"HOST";
                    if (showPicks && m) {
                        auto& entry=sheet.roster[i];
                        entry=m.name+" - "+std::string(cttr::online::drivers[m.driver])+" "+std::to_string(m.car+1);
                        for (char& ch:entry) if (ch>='a' && ch<='z') ch=char(ch-'a'+'A');
                    }
                    sheet.ready[i]=m.ready;
                    if (i<4) sheet.text[i]=label;
                    else sheet.text[i-4]+="     "+label;
                }
                if (icons) detailedRoster(sheet,*icons,room,showPicks,on_board());
                heading=showPicks?"DRIVERS AND CARS":("ROOM "+cttr::online::grouped(room.code)+"   "+std::to_string(room.size())+"/8");
                if (!v.lobbyNote.empty()) heading=v.lobbyNote;
                for (int i=0;i<(showPicks?2:3);i++) line(i+4,i,rows_[i].label);
                if (showPicks) sheet.text[4]+=" - "+cttr::online::grouped(room.code);
            } else {
                sheet.text[1]="You - "+room.members[room.slot].name;
                sheet.text[2]="F10 cancels for everyone";
                sheet.text[5]=v.lobbyNote;
            }
        } else if (room.phase==cttr::online::Phase::offline) {
            sheet.text[4]=v.lan?"Same local network":v.configured?"Private room - 8 players":"Online unavailable";
            sheet.text[5]=room.error.empty()?"Host chooses track":room.error;
        }
    }
    if (page_==Page::display && entries<6 && cttr::view().width) sheet.text[5]=subtitle_;
    if (in_garage()) {
        if (v.preview && icons) {
            const auto& m=v.lobby.members[v.lobby.slot];
            heading=on_board()?"":"DRIVER AND CAR";
            slots_.fill(-1);
            for (int i=0;i<3;i++) sheet.text[i].clear();
            line(5,2,rows_[2].label);
            if (selected_<2) sheet.selected=selected_;
            const float y=on_board()?.433f:.403f;
            sheet.details.push_back({"\xbc",-.13f,y,on_board()?3.7f:2.92f,0xffffffffu});
            sheet.details.push_back({"\xb7",.132f,y,on_board()?3.95f:3.35f,0xffffffffu});
            for (int i=0;i<2;++i) {
                auto value=i?"CAR "+std::to_string(m.car+1)+" / 3":std::string(cttr::online::drivers[m.driver]);
                for (auto& ch:value) if (ch>='a' && ch<='z') ch-=32;
                const bool focus=i==selected_;
                if (focus && !m.ready) value="< "+value+" >";
                const float size=std::min(focus?.91f:.8f,8.5f/value.size());
                sheet.details.push_back({value,i?.133f:-.133f,.323f,size,
                    focus?0xffffcc00u:sheet.contrast?0xffffffffu:0xffc48abdu});
            }
            (*icons)[g::square].preview=v.preview.driver;
            (*icons)[g::rightStick].preview=v.preview.car;
        } else {
            sheet.text[4]=v.lobby.ready()?"Mark not ready to edit":"Left / Right to choose";
            sheet.text[5]="You - "+v.lobby.members[v.lobby.slot].name;
        }
    }
    if (!on_shortcuts() && !(on_lobby() && v.lobby.phase==cttr::online::Phase::room && v.lobby.match.empty())) {
        std::string action=capturing_?"Cancel":"Back";
        if (icons) {
            const auto device=cttr::ui::hints();
            auto& back=(*icons)[g::r1];
            if (!cttr::ui::pc(device)) back=cttr::ui::padIcon(device,capturing_ && on_buttons_page()?g::guide:g::circle,cttr::ui::activePad);
            else if (device==cttr::ui::Device::mouse && (!capturing_ || on_buttons_page())) back=g::key("Right Mouse");
            else back=g::key("Esc");
            action="\xb8  "+action;
        }
        line(6,count()-1,action);
    }
    for (auto& text:sheet.text) {
        // The US display font contains letters, digits and basic punctuation.
        for (auto& ch:text) {
            if (ch>='a' && ch<='z') ch=char(ch-'a'+'A');
            else if (static_cast<unsigned char>(ch)>126 &&
                     !(icons && static_cast<unsigned char>(ch)>=0xb7 && static_cast<unsigned char>(ch)<=0xbd)) ch='?';
        }
        if (text.size()>31) text=text.substr(0,28)+"...";
    }
    return sheet;
}

void Menu::turn_page(int step) {
    if (!is_open() || capturing_ || entry_count_<=page_size_) return;
    const int pages=(entry_count_+page_size_-1)/page_size_;
    const int next=(top_/page_size_+step+pages)%pages;
    const int row=selected_>=entry_count_?0:selected_-top_;
    selected_=std::min(next*page_size_+row,entry_count_-1);
    defaults_armed_=false;
}

bool Menu::pick_row(int slot,int direction) {
    if (!is_open() || capturing_ || slot<0 || slot>=int(slots_.size()) || slots_[slot]<0) return false;
    if (selected_!=slots_[slot]) quit_armed_=defaults_armed_=false;
    selected_=slots_[slot];
    click_step_=direction;
    return true;
}
