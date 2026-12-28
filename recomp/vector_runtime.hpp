#pragma once

#include "vector_programs.hpp"
#include <filesystem>
#include <functional>

namespace cttr::vectors {
using RecordingSink = std::function<void(const std::string &, const uint8_t *, size_t)>;
void record_to(std::filesystem::path zero, std::filesystem::path one, RecordingSink callback = {});
void invalidate(int unit);
bool interpret(int unit, uint32_t pc, bool precise);
// Execute directly from the live upload. Return whether the code reads
// MAC/status flags so the verification pass can compare the right fields.
bool execute_pairs(int unit, uint32_t pc, bool precise, bool changed);
bool observe(int unit, uint32_t pc);
Binding current();
void report();
void discard_packet_head(int unit);
}  // namespace cttr::vectors

namespace cttr::machine::vu {
extern uint32_t g_trace_vu1_pc;
// In verification mode record the address, length and contents of each
// graphics transfer. The interpreter's second pass must not draw again.
void comparison(std::vector<uint32_t> *packets, bool dry);
}  // namespace cttr::machine::vu
