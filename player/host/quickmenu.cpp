#include "quickmenu.hpp"
#include "native/menu_state.hpp"

#include <algorithm>

namespace quickmenu {

#include "native/menu_pages.inc"
#include "native/game_menu.inc"

int Menu::count() const { return on_keys_page() ? int(key_lines_.size())+2 : int(rows_.size()); }

void Menu::enter(Page next) {
    parents_.emplace_back(page_,selected_);
    page_=next;
    key_lines_.clear();
    selected_=top_=0;
    quit_armed_=defaults_armed_=capturing_=false;
}

void Menu::show_results(const cttr::online::Race& race) {
    clear_results();
    const auto ranks=race.standings.load();
    if (!cttr::online::Race::validPlaces(ranks,race.count) || race.seat>=race.count) return;
    for (unsigned place=1;place<=cttr::online::capacity;++place) {
        for (unsigned i=0;i<race.count;++i) {
            if (cttr::online::Race::place(ranks,i)==place)
                results_.rows[results_.count++]={place,race.racers[i].name,i==race.seat};
        }
    }
    if (!is_open()) return;
    while (!on_lobby() && !parents_.empty()) back();
    if (!on_lobby()) enter(Page::online);
    selected_=top_=0;
}

bool Menu::back() {
    if (showing_results()) { clear_results(); selected_=top_=0; return true; }
    if (parents_.empty()) return false;
    page_=parents_.back().first;
    selected_=parents_.back().second;
    parents_.pop_back();
    top_=0;
    capturing_=defaults_armed_=false;
    return true;
}

void Menu::open(bool shortcuts) {
    open_=true;
    board_=false;
    parents_.clear();
    page_=shortcuts?Page::main:Page::settings;
    quit_armed_=capturing_=defaults_armed_=false;
    selected_=top_=0;
}

void Menu::move(int delta) {
    quit_armed_ = false;
    defaults_armed_ = false;
    const int n = count();
    if (!n) return;
    selected_ = (selected_ + delta % n + n) % n;
}

Command Menu::choose() {
    if (on_keys_page()) {
        if (selected_ < int(key_lines_.size())) {
            capturing_ = true;
            return Command::key_edit;
        }
        if (selected_ == int(key_lines_.size())) {
            if (!defaults_armed_) {
                defaults_armed_ = true;  // asks once
                return Command::none;
            }
            defaults_armed_ = false;
            return Command::key_defaults;
        }
        back();
        return Command::none;
    }
    if (rows_.empty()) return Command::none;
    const auto& row=rows_[selected_];
    const Command c=row.command;
    switch (c) {
    case Command::returnToLobby: clear_results(); selected_=top_=0; return Command::none;
    case Command::goBack: return back()?Command::none:Command::resume;
    case Command::settings: enter(Page::settings); break;
    case Command::multiplayer: enter(Page::online); break;
    case Command::nickname: enter(Page::name);return c;
    case Command::clearName: draftName.clear();selected_=0;break;
    case Command::saveName: back();return c;
    case Command::roomOptions: enter(Page::room);break;
    case Command::garage: enter(Page::garage);break;
    case Command::leaveRoom: if (page_==Page::room) back();return c;
    case Command::enterCode: enter(Page::code); code={}; break;
    case Command::clearCode: code={}; selected_=0; break;
    case Command::joinRoom:
        if (!cttr::online::validCode(code.digits)) {
            code.hint="Enter all 8 digits";
            break;
        }
        back();
        return c;
    case Command::graphics: enter(Page::graphics); break;
    case Command::display: enter(Page::display); break;
    case Command::sound: enter(Page::sound); break;
    case Command::accessibility: enter(Page::accessibility); break;
    case Command::input: enter(Page::input); break;
    case Command::pad: enter(Page::pad); break;
    case Command::change_keys: case Command::race_keys: enter(Page::keys); return c;
    case Command::pad_keys: enter(Page::buttons); return c;
    default:
        if (row.adjust) return side();
        if (c != Command::quit) return c;
        if (quit_armed_) return c;
        quit_armed_ = true;
    }
    return Command::none;
}

Command Menu::side() const {
    if (on_keys_page()) return Command::none;
    if (rows_.empty() || !rows_[selected_].adjust) return Command::none;
    const auto c=rows_[selected_].command;
    return c>=Command::player ? Command::adjust : c;
}

}  // namespace quickmenu
