#pragma once

// Commands and navigation for the pause menu and Multiplayer board.
#include "native/pause_page.hpp"
#include "native/input_glyph.hpp"
#include "lobby.hpp"
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace quickmenu {

enum class Command {
    none, resume, save, load, look, renderer, scale, sharp_2d, overscan, widescreen, fullscreen, quit,
    settings, graphics, accessibility, input, race_keys, pad_keys, preferences, mix,
    multiplayer, network, hostRoom, startRace, endRace, enterCode, joinRoom, pasteCode, clearCode, copyCode, ready, leaveRoom,
    nickname, saveName, garage, confirmPick, roomOptions, returnToLobby, modes, confirmMode, resumeRace,
    change_keys,
    key_edit,      // keys page: the highlighted line waits for a key (capturing() is true from now on)
    display, sound, pad, goBack, adjust, player, ldead, rdead, lsens, rsens, trigger, invertL, invertR, vibrate,
    volume, focus, contrast, hints, iconStyle, hud, fxaa, subpixel, detail, grade, vsync, uncapped,
    key_defaults   // keys page: put back the default keys (asked once, like Quit)
};

// What the entries show; the window fills it in before each drawing.
struct Values {
    std::string look;       // "Sharp + smooth edges"
    int scale_now = 1;      // the inner resolution the game runs at
    int sharp_next = 1;  // 2D art filter for the next launch
    bool sharp_locked = false;  // PS2_SHARP_2D is set
    int overscan = 0;           // overscan crop preset (0 off, 1 3%, 2 5%, 3 7%, 4 10%)
    bool widescreen = false;    // 16:9 picture (and the game's widescreen patch words, when the run has them)
    bool widescreen_built = false;  // the 16:9 picture is built into the game (its patch): the row cannot switch it
    bool fullscreen = false;
    // the keys page: one row per binding or camera option and a message line (what the last change did)
    struct KeyRow {
        std::string label, keys;
        std::vector<cttr::glyph::Icon> icons;
    };
    std::vector<KeyRow> key_rows;
    std::string key_note, layout;
    bool pc_profiles = false, game_audio = false;
    bool multiplayer = false;
    bool lan = false;
    bool configured = false;
    bool matchControls = false;
    cttr::online::Status lobby;
    cttr::garage::Selection preview;
    cttr::garage::Panel modePanel;
    std::string lobbyNote,nickname;
};

class Menu {
public:
    bool is_open() const { return open_; }
    void open(bool shortcuts=false);
    void open_lobby(bool board=false) { open(); board_=board; page_=Page::online; }
    void open_board() { open_lobby(true); }
    bool on_board() const { return open_ && board_; }
    cttr::pause::Sheet game_page(const Values&,cttr::glyph::Layout* icons=nullptr);
    void turn_page(int step);
    bool pick_row(int slot,int direction);
    bool on_shortcuts() const { return page_==Page::main; }
    bool entering_code() const { return page_==Page::code; }
    bool editing_digit() const { return entering_code() && selected_==0; }
    void focus_code() { if (entering_code()) selected_=0; }
    bool on_lobby() const { return page_==Page::online; }
    bool loading_match() const { return on_lobby() && racing_; }
    void reset_match_focus() { selected_=0; cancel_armed_=false; }
    void show_results(const cttr::online::Race& race);
    void clear_results() { results_={}; }
    bool showing_results() const { return on_lobby() && results_.count && !racing_; }
    void retry_code(const std::string& reason) {
        enter(Page::code);
        code.hint=reason;
    }
    cttr::online::Entry code;
    std::string draftName;
    // Same 13-column layout as Name Selection. The online protocol
    // accepts letters and digits, so the dash position clears the draft.
    struct NameGrid {
        static constexpr int columns=13, back=26,clear=27,done=38;
        int cell=0;
        void move(int dx,int dy) {
            cell=((cell/columns+dy+3)%3)*columns+(cell%columns+dx+columns)%columns;
        }
        bool point(float x,float y);
        std::string key(int i) const;
    } nameGrid;
    bool pick_name(int x,int y,int w,int h,float aspect);
    struct Choice {
        unsigned driver=0,car=0;
        bool cars=false,locked=false,illustrated=false;
    } choice;
    Command click_preview(int x,int y,int w,int h,float aspect);
    void type_name(char ch);
    bool entering_name() const { return page_==Page::name; }
    bool in_garage() const { return page_==Page::garage; }
    bool choosing_mode() const { return page_==Page::modes; }
    cttr::online::Mode draftMode=cttr::online::Mode::race;
    void move_mode(int dx,int dy);
    Command click_mode(int x,int y,int w,int h,float aspect);
    void open_bindings() { enter(Page::keys); }
    void close() { open_ = false; }
    void move(int delta);                      // up (-1) and down (+1), round at the ends
    Command choose();                          // Enter, Cross, a click: what the highlighted entry does (Quit asks once: the first time it only arms itself)
    void change(int step) { if (!rows_.empty() && !on_keys_page()) adjust(rows_.at(selected_).command,step); }
    int click_step() const { return click_step_; }
    Command side() const;                      // left and right: the entries that go through values (look, resolution), else none
    bool quit_armed() const { return quit_armed_; }
    bool on_keys_page() const { return page_ == Page::keys || page_ == Page::buttons; }
    bool on_buttons_page() const { return page_==Page::buttons; }
    // Only list settings supported by the active renderer.
    void set_picture_entries(bool usable) { picture_entries_ = usable; }
    void set_renderer_entry(bool usable) { renderer_entry_ = usable; }
    bool capturing() const { return capturing_; }        // a line waits for the next key or mouse button
    // A long list of alternatives can occupy several selectable lines.
    // Every line still edits the same binding, even across a page break.
    int key_row() const {
        return selected_<int(key_lines_.size())?key_lines_[selected_].row:selected_;
    }
    void stop_capture() { capturing_ = false; }
    bool back();                                         // return to the parent and restore its highlight
private:
    bool open_ = false, board_ = false;
    int selected_ = 0;
    bool picture_entries_ = true, renderer_entry_ = false;
    struct Row { Command command; std::string label,value; bool adjust; };
    std::vector<Row> rows_;
    std::string title_,subtitle_;
    int click_step_ = 1;
    void populate(const Values&);
    void adjust(Command,int);
    bool quit_armed_ = false;  // Quit was chosen once; the next Enter ends the game, anything else takes it back
    enum class Page { main, settings, graphics, display, sound, accessibility, input, pad, keys, buttons, online, code, name, garage, room, modes } page_=Page::main;
    struct Results {
        struct Row { unsigned place=0; std::string name; bool local=false; };
        std::array<Row,cttr::online::capacity> rows{};
        unsigned count=0;
    } results_;
    bool racing_=false, match_controls_=false, cancel_armed_=false;
    cttr::online::Phase lastPhase_=cttr::online::Phase::offline;
    std::vector<std::pair<Page,int>> parents_;
    std::array<int,7> slots_{};
    int page_size_=0,entry_count_=0;
    void enter(Page next);
    struct KeyLine { int row; size_t first; };
    std::vector<KeyLine> key_lines_;
    int top_ = 0;
    bool capturing_ = false;
    bool defaults_armed_ = false;  // "Put back the default keys" was chosen once
    int count() const;         // lines that can be highlighted on the current page
};

}  // namespace quickmenu
