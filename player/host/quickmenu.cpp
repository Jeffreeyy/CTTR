#include "quickmenu.hpp"
#include "native/menu_state.hpp"
#include "native/kenney/atlas.hpp"

#include <algorithm>

namespace quickmenu {

namespace {
constexpr float gridY=.376f,gridPitch=.051f;
// Selector positions are measured in the 512 x 512 artwork canvas. The
// pause frame is smaller and sits a little higher than the front end.
struct SelectorLayout {
    float width,center;
    explicit SelectorLayout(bool board):width(board?.71f:.49f),center(board?.375f:.397f) {}
    float x(float pixel) const { return (pixel-256)*width/512; }
    float y(float pixel) const { return center-x(pixel); }
};
float keyX(int i) {
    const int col=i%13;
    return i<26?(col-6)*.036f:col==0?-.21f:col==12?.21f:(col-6)*.031f;
}

// A single column texture holds four icons. This leaves the native
// Select, Navigate and Back glyphs alone, even for eight different flags.
void detailedRoster(cttr::pause::Sheet& sheet,cttr::glyph::Layout* icons,
                    const cttr::online::Status& room,bool picks,bool board) {
    namespace g=cttr::glyph;
    std::array<std::string,8> flags;
    bool any=false;
    for (int i=0;i<8;i++) {
        const auto& m=room.members[i];
        if (!icons || !m || m.country.empty()) continue;
        const auto asset="flag_"+m.country;
        if (g::findImage(asset)) { flags[i]=asset;any=true; }
    }
    // The front-end board can draw the two roster columns itself when
    // there are no flags. Pause has only one original widget per row.
    if (picks && (!icons || (!any && board))) return;
    for (int col=0;col<2;col++) {
        bool hasFlags=false;
        g::Icon strip;
        strip.group=g::Group::flags;
        const float left=col?.006f:-.244f;
        for (int row=0;row<4;row++) {
            const int i=col*4+row;
            const auto& m=room.members[i];
            strip.extra.emplace_back().art=flags[i];
            hasFlags|=!flags[i].empty();
            auto text=sheet.roster[i];
            if (!picks && m) {
                text=m.name;
                if (i==0 && text!="HOST") text+=" HOST";
                else if (i && i==sheet.seat) text+=" YOU";
                if (m.ready) text+=" OK";
            }
            float width=0;
            for (char ch:text) width+=ch=='W'||ch=='M'?1.5f:ch==' '||ch=='I'||ch=='1'?.6f:1.f;
            const float scale=std::min(.68f,(flags[i].empty()?8.6f:7.3f)/std::max(width,1.f));
            const auto color=i==sheet.seat?0xffffffffu:m.ready?0xff96eb83u:0xffc48abdu;
            const float pitch=picks?.05f:.038f;
            const float top=picks?.5234375f:.532f;
            sheet.details.push_back({text,left+(flags[i].empty()?0:.038f),top-pitch*row+(.68f-scale)*.015625f,scale,color,true});
        }
        if (!hasFlags) continue;
        (*icons)[col?g::rightStick:g::square]=std::move(strip);
        sheet.details.push_back({col?"\xb7":"\xbc",left+.015f,picks?.413f:.451f,picks?2.72f:2.07f,0xffffffffu});
    }
    sheet.seat=-1;
    for (int i=0;i<4;i++) sheet.text[i].clear();
}
}

std::string Menu::NameGrid::key(int i) const {
    if (i==back) return "BACK";
    if (i==clear) return "CLR";
    if (i==done) return "DONE";
    return std::string(1,i<26?char('A'+i):"1234567890"[i-28]);
}

bool Menu::NameGrid::point(float x,float y) {
    const int row=int(std::round((gridY+.013f-y)/gridPitch));
    if (row<0 || row>=3 || std::abs(x)>.24f) return false;
    cell=row*columns;
    for (int i=cell+1;i<(row+1)*columns;i++)
        if (std::abs(x-keyX(i))<std::abs(x-keyX(cell))) cell=i;
    return true;
}

bool Menu::pick_name(int x,int y,int w,int h,float aspect) {
    const float height=std::min(float(h),float(w)/std::max(aspect,4.f/3));
    return height>0 && nameGrid.point((x-w*.5f)*.75f/height,
        .375f+(h*.5f-y)*.75f/height+(on_board()?cttr::pause::boardOffset:0.f));
}

void Menu::move_mode(int dx,int dy) {
    if (choosing_mode()) draftMode=cttr::online::Mode(unsigned(draftMode)^(dx?1u:0u)^(dy?2u:0u));
}

Command Menu::click_mode(int x,int y,int w,int h,float aspect) {
    if (!is_open() || !choosing_mode()) return Command::none;
    const SelectorLayout layout(on_board());
    const float height=std::min(float(h),float(w)/std::max(aspect,4.f/3));
    if (height<=0) return Command::none;
    const float u=256+(x-w*.5f)*.75f/height*512/layout.width;
    const float v=256+((y-h*.5f)*.75f/height+layout.center-.375f)*512/layout.width;
    if (std::abs(u-(u<256?136:376))>111 || std::abs(v-(v<272?198:346))>66) return Command::none;
    draftMode=cttr::online::Mode((u>=256)+2*(v>=272));
    return choose();
}

Command Menu::click_preview(int x,int y,int w,int h,float aspect) {
    if (!is_open() || !in_garage()) return Command::none;
    const SelectorLayout layout(on_board());
    const float height=std::min(float(h),float(w)/std::max(aspect,4.f/3));
    if (height<=0) return Command::none;
    const float u=256+(x-w*.5f)*.75f/height*512/layout.width;
    const float v=256+((y-h*.5f)*.75f/height+layout.center-.375f)*512/layout.width;
    if (!choice.illustrated) {
        if (std::abs(u-256)<90) return choose();
        move(u<256?-1:1);
    } else if (u>=0 && u<512 && v>=120 && v<187 && !choice.locked) {
        const unsigned driver=unsigned(u/64);
        if (!choice.cars && choice.driver==driver) return choose();
        choice.driver=driver;
        choice.cars=false;
    } else if (u>=0 && u<256 && v>=187 && v<427) {
        if (choice.cars && v>248 && v<340 && (u<44 || u>212)) move(u<128?-1:1);
        else return choose();
    }
    return Command::none;
}

void Menu::type_name(char ch) {
    if (ch=='\b') { if (!draftName.empty()) draftName.pop_back(); }
    else if (!ch) draftName.clear();
    else if (draftName.size()<cttr::online::maxName && cttr::online::validName({&ch,1})) draftName+=ch;
    if (draftName.size()==cttr::online::maxName) nameGrid.cell=NameGrid::done;
}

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
    using namespace cttr::online;
    if (!race.validFinish(ranks) || race.seat>=race.count) return;
    const bool full=race.fullField(ranks);
    const auto driversBySeat=race.cpuDrivers.load();
    for (unsigned place=1;place<=capacity;++place) {
        for (unsigned i=0;i<(full?capacity:race.count);++i) {
            if ((!full && !race.active(i)) || Race::place(ranks,i)!=place) continue;
            std::string name;
            if (i<race.count) {
                if (!race.active(i)) name="AI - ";
                name+=race.racers[i].name;
            } else {
                const auto id=Race::place(driversBySeat,i);
                name="CPU ";
                if (id && id<=std::size(drivers)) name+=drivers[id-1];
                else name+=std::to_string(i+1);
            }
            results_.rows[results_.count++]={place,name,i==race.seat};
        }
    }
    if (!is_open()) return;
    while (!on_lobby() && !parents_.empty()) back();
    if (!on_lobby()) enter(Page::online);
    selected_=top_=0;
}

bool Menu::back() {
    if (loading_match()) { reset_match_focus(); return true; }
    if (in_garage() && choice.cars) { choice.cars=false; return true; }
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
    cancel_armed_=false;
    if (choosing_mode()) { move_mode(0,delta); return; }
    if (in_garage()) {
        if (choice.locked) return;
        if (choice.cars) choice.car=(int(choice.car)+delta+3)%3;
        else choice.driver=(int(choice.driver)+delta+8)%8;
        return;
    }
    if (entering_name()) { nameGrid.move(0,delta); return; }
    quit_armed_ = false;
    defaults_armed_ = false;
    const int n = count();
    if (!n) return;
    selected_ = (selected_ + delta % n + n) % n;
}

Command Menu::choose() {
    if (entering_name()) {
        const int key=nameGrid.cell;
        if (key==NameGrid::done) { back();return Command::saveName; }
        type_name(key==NameGrid::back?'\b':key==NameGrid::clear?0:nameGrid.key(key)[0]);
        return Command::none;
    }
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
    case Command::endRace:
        if (!cancel_armed_) { cancel_armed_=true; return Command::none; }
        reset_match_focus();
        return c;
    case Command::returnToLobby: clear_results(); selected_=top_=0; return Command::none;
    case Command::goBack: return back()?Command::none:Command::resume;
    case Command::settings: enter(Page::settings); break;
    case Command::multiplayer: enter(Page::online); break;
    case Command::nickname: enter(Page::name);nameGrid={};return c;
    case Command::roomOptions: enter(Page::room);break;
    case Command::modes: enter(Page::modes); break;
    case Command::confirmMode: back(); selected_=0; return c;
    case Command::garage: enter(Page::garage);break;
    case Command::confirmPick:
        if (!choice.cars) { choice.cars=true; break; }
        choice.cars=false;
        back();
        selected_=0; // Highlight Ready up, leaving confirmation to the player.
        return c;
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
