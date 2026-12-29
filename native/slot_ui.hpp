#pragma once
#include "registers.hpp"
#include <cstring>
#include <string_view>

namespace cttr::saves {
// SLUS-21191. A single local folder is always selected. Only take the
// normal select branch once the scan has assigned index zero and no dialog
// is open. Leave actual confirmation, error and overwrite input to the game.
inline unsigned word(const unsigned char* ram, unsigned at) {
    unsigned v;
    std::memcpy(&v,ram+at,4);
    return v;
}

inline bool selectFiles(machine::Cpu& cpu, const unsigned char* ram) {
    const unsigned screen=cpu.r[16].w[0];
    if (screen<0x700000 || screen>0x1fffe00 || word(ram,screen+0x184)!=0) return false;
    const unsigned dialog=word(ram,screen+0x20);
    if (dialog<0x700000 || dialog>0x1ffffe0) return false;
    unsigned panel=word(ram,dialog+12);
    if (!panel) panel=word(ram,dialog+16);
    if (panel && (panel<0x700000 || panel>0x1ffff80 || (word(ram,panel+0x6c)&0x10000))) return false;
    cpu.r[19].sd[0]=cpu.r[2].sd[0]; // original move s3,v0
    cpu.r[4].sd[0]=cpu.r[17].sd[0];
    cpu.pc=0x265940;
    return true;
}

inline bool leaveFiles(machine::Cpu& cpu, unsigned char* ram) {
    const unsigned caller=cpu.r[31].w[0], screen=cpu.r[4].w[0];
    if (screen<0x700000 || screen>0x1fffe00 || cpu.r[5].w[0]!=1) return false;
    // Back from the slot list, or OK after a scan found no saved games.
    // Reopening the hidden device picker here would restart the same scan.
    if (caller!=0x2665d8 && !(caller==0x2661d4 && word(ram,screen+0x9c)==0)) return false;
    const unsigned flags=word(ram,screen+0x60)|0x40;
    std::memcpy(ram+screen+0x60,&flags,4);
    cpu.pc=0x267f38; // same screen exit as Back on the original picker
    return true;
}

// The game loads different copies of the US text table at boot, in the
// front end and in the park. Substitute only for the current text draw.
inline std::u16string_view label(std::u16string_view text, unsigned id) {
    if (id == 0x4af8a934 || id == 0x5b37fb36) return u" "; // capacity and units
    if (text == u"MEMORY CARD slot 1" || text == u"Memory Card Slot A") return u"Save Files";
    if (text.starts_with(u"Checking for a memory card") || text == u"Checking Memory Card Slot A" ||
        text == u"Loading profile...") return u"Loading...";
    if (text.starts_with(u"This game has an auto-save feature")) return u"Autosave is on.";
    if (text.find(u"memory card") == text.npos && text.find(u"Memory Card") == text.npos &&
        text.find(u"MEMORY CARD") == text.npos && text.find(u"PlayStation") == text.npos) return {};
    if (text.starts_with(u"Saving") || text.starts_with(u"Do not remove")) return u"Saving...";
    if (text.starts_with(u"Loading") || text.starts_with(u"Auto-loading")) return u"Loading...";
    if (text.starts_with(u"Deleting")) return u"Deleting...";
    if (text.starts_with(u"No Crash")) return u"No saved games found.";
    if (text.find(u"corrupt") != text.npos && text.find(u"delet") != text.npos)
        return u"This save is damaged. Delete it?";
    if (text.find(u"disabled") != text.npos) return u"Autosave is off. Save manually to enable it.";
    if (text.starts_with(u"Insufficient")) return u"Not enough disk space to save.";
    if (text.starts_with(u"Load failed")) return u"Could not load this save.";
    if (text.starts_with(u"Save failed")) return u"Could not save. Check the save folder and try again.";
    return u"Save unavailable.";
}
}
