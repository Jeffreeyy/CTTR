#pragma once

#include <cstdint>

namespace cttr::machine { struct Cpu; }

namespace cttr::ee {
enum class Op : uint16_t {
    Invalid,
#define EE_OP(group, selector, name, kind) name,
#include "ee_opcodes.inc"
#undef EE_OP
    Count
};

enum class Kind : uint8_t {
    Invalid, Integer, Multiply, Packed, Floating, Vector, Memory, Coprocessor,
    Branch, Likely, Jump, Exception
};

struct Instruction {
    uint32_t word;
    Op op;
    Kind kind;

    unsigned rs() const { return word >> 21 & 31; }
    unsigned rt() const { return word >> 16 & 31; }
    unsigned rd() const { return word >> 11 & 31; }
    unsigned shift() const { return word >> 6 & 31; }
    uint32_t imm() const { return word & 65535; }
    int32_t offset() const { return int16_t(word); }
    bool delayed() const { return kind == Kind::Jump || kind == Kind::Branch || kind == Kind::Likely; }
    bool indirect() const { return op == Op::Jr || op == Op::Jalr; }
    bool links() const {
        return op == Op::Jal || op == Op::Jalr || op == Op::Bltzal || op == Op::Bgezal ||
               op == Op::Bltzall || op == Op::Bgezall;
    }
    uint32_t target(uint32_t pc) const {
        if (op == Op::J || op == Op::Jal)
            return ((pc + 4) & 0xf0000000) | ((word & 0x03ffffff) << 2);
        return pc + 4 + uint32_t(offset()) * 4;
    }
};

Instruction decode(uint32_t word);
const char *name(Op op);
bool execute(cttr::machine::Cpu &cpu, Instruction instruction, uint32_t pc);
}  // namespace cttr::ee
