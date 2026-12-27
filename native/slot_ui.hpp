#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace cttr {
// SLUS-21191 v1.00 startup UI. Only the game thread touches this data.
// Validate each text widget's class, name hash and text before acting.
struct SlotStartup {
    static constexpr unsigned check = 0xa93950, message = 0xa93f90, ok = 0xa947b0;
    bool seen = false, done = false, releasing = false;
    unsigned stable = 0, held = 0;
    std::uint64_t started = 0;
    template<std::size_t N, std::size_t M>
    static bool shorten(std::uint8_t* ram, unsigned at, const char16_t (&prefix)[N], const char16_t (&status)[M]) {
        static_assert(M < N);
        if (std::memcmp(ram+at,prefix,sizeof(prefix)-sizeof(char16_t))) return false;
        std::memcpy(ram+at,status,sizeof(status));
        return true;
    }

    static unsigned word(const std::uint8_t* ram, unsigned at) {
        std::uint32_t value;
        std::memcpy(&value, ram + at, 4);
        return value;
    }
    static bool widget(const std::uint8_t* ram, unsigned base, unsigned id, unsigned group) {
        return word(ram,base)==0x574de0 && word(ram,base+8)==id && word(ram,base+12)==group;
    }
    template<std::size_t N>
    static bool text(const std::uint8_t* ram, unsigned base, const char16_t (&literal)[N]) {
        unsigned p = word(ram,base+0x8c);
        return p >= 0xa80000 && p <= 0xa94000-sizeof(literal) &&
               std::memcmp(ram+p,literal,sizeof(literal))==0;
    }

    void update(std::uint8_t* ram, std::uint64_t frame, std::uint16_t& buttons, unsigned& apply) {
        // Release only the temporary sample. Never overwrite the host's held buttons.
        if (releasing) { apply |= 1; releasing = false; }
        if (done || frame > 3600 || (seen && (frame < started || frame-started > 300))) return;
        if (!widget(ram,check,0x1531e52a,0xa34bd6e1)) {
            if (seen) done = true;
            return;
        }
        if (!seen && word(ram,check+0x6c)==0x10110304 && word(ram,check+0x8c)==0xa87a00 &&
            shorten(ram,0xa87a00,u"Checking for a memory card",u"Loading profile...")) {
            shorten(ram,0xa892c4,u"Auto-loading most recent saved game. Do not remove memory card",
                    u"Loading latest save...");
            shorten(ram,0xa89cca,u"Loading data. Do not remove memory card",u"Loading save...");
            shorten(ram,0xa91edc,u"This game has an auto-save feature.  When you see the icon below, do not remove memory card",
                    u"Auto-save is on. Wait for this icon to disappear before quitting.");
            started = frame;
            seen = true;
            std::fprintf(stderr,"[slot] loading profile\n");
        }
        if (!seen) return;
        const bool success = word(ram,check+0x6c)==0x10100304 &&
            widget(ram,message,0x2999f329,0xf5780a2a) && word(ram,message+0x6c)==0x10110204 &&
            text(ram,message,u"Load Successful") && widget(ram,ok,0x47639577,0x8612187d) &&
            word(ram,ok+0x6c)==0x10110304 && text(ram,ok,u"OK");
        if (!success || buttons) {
            if (held) done = true;
            stable = 0;
            return;
        }
        if (++stable < 6) return;
        if (!held) std::fprintf(stderr,"[slot] acknowledged successful startup load\n");
        buttons |= 0x4000;
        apply |= 1;
        releasing = true;
        if (++held == 4) done = true;
    }
};
}
