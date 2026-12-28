#pragma once
// CTTR runs at the console refresh rate unless keys.ini, PS2_PACE or
// a recording requests a longer interval between new pictures.
#include <cstdint>
#include <string>
#include <utility>

namespace cttr::machine::pace {
enum class Sign { flip, copy };

struct Setting {
    int every = 0;  // refreshes per picture (1 = off), 0 when the text is not a setting
    Sign sign = Sign::flip;
};

// Reads a setting's value: "30", "30 flip", "30 copy", "20", "15", "60", "off".
inline Setting parse_setting(std::string text) {
    Setting out;
    std::string word;
    for (char c : text) word += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    while (!word.empty() && (word.back() == ' ' || word.back() == '\t' || word.back() == '\r')) word.pop_back();
    while (!word.empty() && (word.front() == ' ' || word.front() == '\t')) word.erase(word.begin());
    if (const std::size_t space = word.find_first_of(" \t"); space != std::string::npos) {
        std::string method = word.substr(space);
        while (!method.empty() && (method.front() == ' ' || method.front() == '\t')) method.erase(method.begin());
        if (method == "copy") out.sign = Sign::copy;
        else if (method != "flip") return {};
        word.resize(space);
    }
    if (word == "off" || word == "no" || word == "none" || word == "0" || word == "60" || word == "50") out.every = 1;
    else if (word == "30" || word == "25") out.every = 2;
    else if (word == "20") out.every = 3;
    else if (word == "15") out.every = 4;
    else return {};
    return out;
}

// The refreshes per picture of a setting (1 = off), or 0 when the text is not a setting.
inline int parse(std::string text) { return parse_setting(std::move(text)).every; }

// FRAME and DISPFB use the same nine-bit framebuffer index. Count a
// copy only when the corresponding PMODE read circuit is enabled.
inline bool into_shown(std::uint64_t frame, std::uint64_t pmode, std::uint64_t dispfb1, std::uint64_t dispfb2) {
    const std::uint64_t fbp = frame & 0x1FFu;
    return ((pmode & 1u) && (dispfb1 & 0x1FFu) == fbp) || ((pmode & 2u) && (dispfb2 & 0x1FFu) == fbp);
}

// Keep video playback independent of frame pacing.
inline constexpr std::uint64_t kFilmRefreshes = 4;

// The rule of the hold, fed with the refresh count (vertical blanks since power-on) at every new picture.
struct Hold {
    int every = 1;              // refreshes per picture the game is held to; 1 = off
    bool have_last = false;
    std::uint64_t last = 0;     // the refresh the last picture counts for: when it was shown, or when a hold ended
    std::uint64_t film_until = 0;  // no hold before this refresh: the decoder was busy at or after film_until - kFilmRefreshes

    // The video decoder was given work in refresh `frame` (noted once a refresh, from the kernel's vertical blank).
    void decoder(std::uint64_t frame) { film_until = frame + kFilmRefreshes; }

    // A new picture at refresh `frame`. Returns the refresh until which the game is held (it runs again at that vertical
    // blank), or 0 when it is not held. A second change in the same refresh (DISPFB1 and DISPFB2, or a write while a hold still
    // runs) belongs to the same picture.
    std::uint64_t picture(std::uint64_t frame) {
        if (have_last && frame <= last) return 0;
        if (every > 1 && have_last && frame >= film_until && frame < last + static_cast<std::uint64_t>(every)) {
            last += static_cast<std::uint64_t>(every);
            return last;
        }
        have_last = true;
        last = frame;
        return 0;
    }

    // A copy becomes visible on the following vertical blank.
    std::uint64_t copied(std::uint64_t frame) { return picture(frame + 1); }
};

// An asynchronous drawing transfer can finish while the CPU is idle.
// In that case select the most active thread over recent refreshes.
inline int hold_thread(bool in_handler, int current, bool current_runs, int busiest) {
    if (in_handler) return -1;
    if (current > 0 && current_runs) return current;
    return busiest > 0 ? busiest : -1;
}

// How much each thread ran lately: one mark per safe point (kernel service(), at most one time slice apart) of the running thread,
// halved at every vertical blank, so the thread that does the game's work stands out over a few refreshes. Kept only while a game
// is held by the copy sign; not saved in states (empty after a load, so the first hold then goes to the thread that runs next).
struct Busy {
    std::uint32_t marks[256] = {};
    void ran(int thread) { ++marks[static_cast<unsigned>(thread) & 255u]; }
    void refresh() {
        for (std::uint32_t &m : marks) m >>= 1;
    }
    int busiest() const {
        int best = 0;
        for (int i = 1; i < 256; ++i)
            if (marks[i] > marks[best]) best = i;
        return marks[best] ? best : 0;
    }
};

// Counters for the end-of-run line of every game (cheap: touched only when the shown buffer changes and once a refresh).
struct Count {
    std::uint64_t refreshes = 0;   // vertical blanks of this run
    std::uint64_t pictures = 0;    // refreshes in which the shown buffer changed
    std::uint64_t holds = 0;
    std::uint64_t gaps[4] = {};    // refreshes between two pictures: 1, 2, 3, 4 or more
    bool have_seen = false;
    std::uint64_t seen = 0;        // the refresh of the last picture counted

    void picture(std::uint64_t frame) {
        if (have_seen && frame == seen) return;
        if (have_seen && frame > seen) ++gaps[frame - seen >= 4 ? 3 : frame - seen - 1];
        have_seen = true;
        seen = frame;
        ++pictures;
    }
};

}  // namespace cttr::machine::pace
