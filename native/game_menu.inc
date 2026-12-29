// The pause scene supplies seven centered text objects and a heading.
// Leave unused objects empty and keep Back at the bottom of every list.
cttr::pause::Sheet Menu::game_page(const Values& v,cttr::glyph::Layout* icons) {
    namespace g=cttr::glyph;
    using cttr::pause::Sheet;
    Sheet sheet;
    if (!is_open()) return sheet;
    sheet.contrast=cttr::ui::contrast!=0;
    slots_.fill(-1);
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
            if (row.adjust) label+=" - "+row.value;
            line(i-top_,i,std::move(label));
        }
    }
    if (bindings) line(5,entries,defaults_armed_?"Restore defaults?":"Restore defaults");
    if (page_==Page::display && entries<6 && cttr::view().width) sheet.text[5]=subtitle_;
    if (!on_shortcuts()) {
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
