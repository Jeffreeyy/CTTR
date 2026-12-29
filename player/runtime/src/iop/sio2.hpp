#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace cttr::machine::state {
class Stream;
}

namespace cttr::machine::iop::sio2 {

void state(cttr::machine::state::Stream &s);

// PS2_MULTITAP=1, from cttr::machine::read_switches() after switches.txt is in the environment: the first controller port has a
// multitap with four slots, and the four host pads fill them. With the switch off the two controller ports work as before.
void read_switches();
bool multitap_enabled();

void reset();
std::uint32_t read(std::uint32_t a);
void write(std::uint32_t a, std::uint32_t v);
void arm_dma(int channel, std::uint32_t madr, std::uint32_t block_words, std::uint32_t blocks);
void set_buttons(int pad, std::uint16_t pressed_mask);
void set_axis(int pad, int axis, std::uint8_t value);
void set_pressure(int pad, int button, std::uint8_t value);
void set_connected(int pad, bool connected);
std::uint16_t rumble(int pad);

}
