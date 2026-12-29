#pragma once
#include "input_glyph.hpp"

namespace cttr::glyph {
// SLUS-21191 Extras > Controller. The text objects are separate from
// the diagram tiles. Share the slot order between both draw paths.
constexpr int aimTurret=count, fireTurret=count+1, gunnerPower=count+2;
struct GuideRow {
    unsigned widget, id;
    std::u16string_view label;
    int action, alternate=-1;
};
inline constexpr GuideRow guideRows[][8]={
    {
        {0xeb5980,0x41bd8cd9,u"MOVE",leftStick},
        {0xeb5560,0x8faa1a2b,u"ROTATE CAMERA",rightStick},
        {0xeb5a30,0x8721c2b7,u"FIRST PERSON",l1},
        {0xeb58d0,0xa753c2a4,u"PAUSE",start},
        {0xeb5820,0xb033fe10,u"INTERACT",triangle},
        {0xeb5770,0x0c71ae72,u"BELLY FLOP",circle},
        {0xeb56c0,0xc10f9942,u"JUMP",cross},
        {0xeb5610,0xbf3e3a06,u"SPIN ATTACK",square}
    },{
        {0xeb6230,0x75b59b68,u"STEER",leftStick},
        {0xeb6440,0xf9ce7e3e,u"ACCELERATE",cross,r2},
        {0xeb65a0,0x663783ea,u"BRAKE / REVERSE",square,l2},
        {0xeb6700,0x3f573135,u"PAUSE",start},
        {0xeb62e0,0x652b6e9c,u"CLASH",triangle},
        {0xeb6390,0xadd3c7e3,u"USE POWERUP",circle},
        {0xeb67b0,0x860242dc,u"SWAP ROLES",r1},
        {}
    },{
        {0xeb5b70,0xdc742f77,u"AIM TURRET",aimTurret},
        {0xeb5f90,0x9bb0050c,u"QUICK AIM",rightStick},
        {0xeb5ee0,0xdfc6a999,u"SWAP ROLES",r1},
        {0xeb5e30,0x4461511e,u"PAUSE",start},
        {0xeb5c20,0xa86f9508,u"UNCLASH",triangle},
        {0xeb5cd0,0xfa7b9558,u"USE POWERUP",gunnerPower},
        {0xeb6040,0x78367279,u"SHOOT",fireTurret,r2},
        {0xeb5d80,0xf3687dab,u"SWITCH WEAPONS",square}
    }
};
// These captions duplicate the alternate triggers now shown on one line.
inline constexpr GuideRow mergedRows[]={
    {0xeb64f0,0x26577347,u"",r2},
    {0xeb6650,0x8bdba993,u"",l2},
    {0xeb60f0,0x9fb368a8,u"",r2}
};
}
