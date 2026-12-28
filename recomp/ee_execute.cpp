// Execute one non-branch EE instruction. Scalar writes leave the high
// doubleword intact. Loads and coprocessor reads still run for register zero.
#include "ee_decode.hpp"
#include "ee_mmi.hpp"
#include "guest.hpp"
#ifdef CTTR_INTERPRETED_DISC
#include "../native/camera.hpp"
#endif

namespace cttr::ee {
namespace {
using namespace cttr::machine;
using enum Op;

uint64_t value(const Cpu &c, unsigned index) {
    return index ? c.r[index].d[0] : 0;
}

void integer(Cpu &c, Instruction i, uint32_t pc) {
    const auto a = value(c, i.rs()), b = value(c, i.rt());
    const uint32_t x = a, y = b;
    const auto imm = uint64_t(i.offset());
    const auto op = i.op;
    const unsigned out = (i.word >> 26) ? i.rt() : i.rd();
    auto write = [&](uint64_t result) { if (out) c.r[out].d[0] = result; };
    auto narrow = [&](uint32_t result) { if (out) set32(c.r[out], result); };

    switch (op) {
    case Addi: case Addiu: narrow(x + i.offset()); break;
    case Daddi: case Daddiu: write(a + imm); break;
    case Add: case Addu: narrow(x + y); break;
    case Sub: case Subu: narrow(x - y); break;
    case Dadd: case Daddu: write(a + b); break;
    case Dsub: case Dsubu: write(a - b); break;
    case Lui: narrow(i.imm() << 16); break;
    case Andi: write(a & i.imm()); break;
    case Ori: write(a | i.imm()); break;
    case Xori: write(a ^ i.imm()); break;
    case And: write(a & b); break;
    case Or: write(a | b); break;
    case Xor: write(a ^ b); break;
    case Nor: write(~(a | b)); break;
    case Slt: write(int64_t(a) < int64_t(b)); break;
    case Sltu: write(a < b); break;
    case Slti: write(int64_t(a) < i.offset()); break;
    case Sltiu: write(a < imm); break;
    case Movz: case Movn: if ((b == 0) == (op == Movz)) write(a); break;
    case Sll: case Sllv: narrow(y << (op == Sll ? i.shift() : x & 31)); break;
    case Srl: case Srlv: narrow(y >> (op == Srl ? i.shift() : x & 31)); break;
    case Sra: case Srav: narrow(int32_t(y) >> (op == Sra ? i.shift() : x & 31)); break;
    case Dsll: case Dsll32: case Dsllv:
        write(b << (op == Dsllv ? x & 63 : i.shift() + 32 * (op == Dsll32))); break;
    case Dsrl: case Dsrl32: case Dsrlv:
        write(b >> (op == Dsrlv ? x & 63 : i.shift() + 32 * (op == Dsrl32))); break;
    case Dsra: case Dsra32: case Dsrav:
        write(int64_t(b) >> (op == Dsrav ? x & 63 : i.shift() + 32 * (op == Dsra32))); break;
    case Mfsa: write(c.sa); break;
    case Mtsa: c.sa = x & 15; break;
    case Mtsab: c.sa = (x ^ i.imm()) & 15; break;
    case Mtsah: c.sa = ((x ^ i.imm()) & 7) * 2; break;
    case Tge: case Tgeu: case Tlt: case Tltu: case Teq: case Tne:
    case Tgei: case Tgeiu: case Tlti: case Tltiu: case Teqi: case Tnei: {
        const bool immediate = (i.word >> 26) != 0;
        const auto rhs = immediate ? imm : b;
        // Register and immediate forms share the same low selector bits.
        const unsigned test = (immediate ? i.rt() : i.word) & 7;
        const bool less = (test & 1) ? a < rhs : int64_t(a) < int64_t(rhs);
        const bool fire = test == 4 ? a == rhs : test == 6 ? a != rhs : (test & 2) ? less : !less;
        if (fire) trap(c, pc);
        break;
    }
    case Break: breakpoint(c, pc); break;
    case Cache: case Sync: case Pref: break;
    default: __builtin_unreachable();
    }
}

void multiply(Cpu &c, Instruction i) {
    const uint32_t a = value(c, i.rs()), b = value(c, i.rt());
    const unsigned pipe = (i.word >> 26) == 28 && (i.word & 63) >= 16;
    auto result = [&](uint64_t bits) { if (i.rd()) c.r[i.rd()].d[0] = bits; };
    switch (i.op) {
    case Mfhi: case Mfhi1: return result(c.hi.d[pipe]);
    case Mflo: case Mflo1: return result(c.lo.d[pipe]);
    case Mthi: case Mthi1: c.hi.d[pipe] = value(c, i.rs()); return;
    case Mtlo: case Mtlo1: c.lo.d[pipe] = value(c, i.rs()); return;
    case Div: case Div1: return mmi::div(c, pipe, a, b);
    case Divu: case Divu1: return mmi::divu(c, pipe, a, b);
    case Mult: case Mult1: mmi::mult(c, pipe, a, b); break;
    case Multu: case Multu1: mmi::multu(c, pipe, a, b); break;
    case Madd: case Madd1: mmi::madd(c, pipe, a, b); break;
    case Maddu: case Maddu1: mmi::maddu(c, pipe, a, b); break;
    default: __builtin_unreachable();
    }
    result(c.lo.d[pipe]);
}

void memory(Cpu &c, Instruction i) {
    const auto address = uint32_t(value(c, i.rs())) + uint32_t(i.offset());
    const unsigned t = i.rt();
    Reg128 discard{};
    auto &dst = t ? c.r[t] : discard;
    const auto &src = c.r[t];
    switch (i.op) {
    case Lb:  dst.sd[0] = int8_t(read_memory<uint8_t>(address)); break;
    case Lh:  dst.sd[0] = int16_t(read_memory<uint16_t>(address)); break;
    case Lw:  set32(dst, read_memory<uint32_t>(address)); break;
    case Lbu: dst.d[0] = read_memory<uint8_t>(address); break;
    case Lhu: dst.d[0] = read_memory<uint16_t>(address); break;
    case Lwu: dst.d[0] = read_memory<uint32_t>(address); break;
    case Ld:  dst.d[0] = read_memory<uint64_t>(address); break;
    case Lq:  ld128(address & ~15u, dst); break;
    case Sb: st8(address, uint8_t(value(c, t))); break;
    case Sh: st16(address, uint16_t(value(c, t))); break;
    case Sw: st32(address, uint32_t(value(c, t))); break;
    case Sd: st64(address, value(c, t)); break;
    case Sq: st128(address & ~15u, src); break;
    case Ldl: if (t) ldl(dst, address); break;
    case Ldr: if (t) ldr(dst, address); break;
    case Lwl: if (t) lwl(dst, address); break;
    case Lwr: if (t) lwr(dst, address); break;
    case Sdl: sdl(src, address); break;
    case Sdr: sdr(src, address); break;
    case Swl: swl(src, address); break;
    case Swr: swr(src, address); break;
    case Lwc1: c.f[t] = read_memory<uint32_t>(address); break;
    case Swc1: st32(address, c.f[t]); break;
    case Lqc2: ld128(address & ~15u, t ? c.vu0.vf[t] : discard); break;
    case Sqc2: st128(address & ~15u, c.vu0.vf[t]); break;
    default: __builtin_unreachable();
    }
}

void packed(Cpu &c, Instruction i) {
    // Several multiply forms update HI/LO even with a discarded GPR result.
    Reg128 discard{};
    auto &dst = i.rd() ? c.r[i.rd()] : discard;
    const auto &a = c.r[i.rs()], &b = c.r[i.rt()];
    switch (i.op) {
    case Plzcw: mmi::plzcw(dst, a); break;
    case Pmfhl: mmi::pmfhl(c, dst, i.shift()); break;
    case Pmthl: mmi::pmthl(c, a); break;
    case Pmfhi: dst = c.hi; break;
    case Pmflo: dst = c.lo; break;
    case Pmthi: c.hi = a; break;
    case Pmtlo: c.lo = a; break;
    case Qfsrv: mmi::qfsrv(dst, a, b, c.sa); break;
    case Pmaddw: case Pmsubw: mmi::pmaddw(c, dst, a, b, i.op == Pmsubw); break;
    case Pmadduw: mmi::pmadduw(c, dst, a, b); break;
    case Pmultw: mmi::pmultw(c, dst, a, b); break;
    case Pmultuw: mmi::pmultuw(c, dst, a, b); break;
    case Pmulth: case Pmaddh: case Pmsubh:
        mmi::pmulth(c, dst, a, b, i.op == Pmulth ? mmi::Product::Replace :
                                  i.op == Pmaddh ? mmi::Product::Add : mmi::Product::Subtract);
        break;
    case Phmadh: case Phmsbh: mmi::phmadh(c, dst, a, b, i.op == Phmsbh); break;
    case Pdivw: mmi::pdivw(c, a, b); break;
    case Pdivuw: mmi::pdivuw(c, a, b); break;
    case Pdivbw: mmi::pdivbw(c, a, b); break;
    case Psllh: mmi::psllh(dst, b, i.shift()); break;
    case Psrlh: mmi::psrlh(dst, b, i.shift()); break;
    case Psrah: mmi::psrah(dst, b, i.shift()); break;
    case Psllw: mmi::psllw(dst, b, i.shift()); break;
    case Psrlw: mmi::psrlw(dst, b, i.shift()); break;
    case Psraw: mmi::psraw(dst, b, i.shift()); break;
    case Paddw: mmi::paddw(dst, a, b); break;
    case Psubw: mmi::psubw(dst, a, b); break;
    case Pcgtw: mmi::pcgtw(dst, a, b); break;
    case Pmaxw: mmi::pmaxw(dst, a, b); break;
    case Paddh: mmi::paddh(dst, a, b); break;
    case Psubh: mmi::psubh(dst, a, b); break;
    case Pcgth: mmi::pcgth(dst, a, b); break;
    case Pmaxh: mmi::pmaxh(dst, a, b); break;
    case Paddb: mmi::paddb(dst, a, b); break;
    case Psubb: mmi::psubb(dst, a, b); break;
    case Pcgtb: mmi::pcgtb(dst, a, b); break;
    case Paddsw: mmi::paddsw(dst, a, b); break;
    case Psubsw: mmi::psubsw(dst, a, b); break;
    case Pextlw: mmi::pextlw(dst, a, b); break;
    case Ppacw: mmi::ppacw(dst, a, b); break;
    case Paddsh: mmi::paddsh(dst, a, b); break;
    case Psubsh: mmi::psubsh(dst, a, b); break;
    case Pextlh: mmi::pextlh(dst, a, b); break;
    case Ppach: mmi::ppach(dst, a, b); break;
    case Paddsb: mmi::paddsb(dst, a, b); break;
    case Psubsb: mmi::psubsb(dst, a, b); break;
    case Pextlb: mmi::pextlb(dst, a, b); break;
    case Ppacb: mmi::ppacb(dst, a, b); break;
    case Pext5: mmi::pext5(dst, b); break;
    case Ppac5: mmi::ppac5(dst, b); break;
    case Pabsw: mmi::pabsw(dst, b); break;
    case Pceqw: mmi::pceqw(dst, a, b); break;
    case Pminw: mmi::pminw(dst, a, b); break;
    case Padsbh: mmi::padsbh(dst, a, b); break;
    case Pabsh: mmi::pabsh(dst, b); break;
    case Pceqh: mmi::pceqh(dst, a, b); break;
    case Pminh: mmi::pminh(dst, a, b); break;
    case Pceqb: mmi::pceqb(dst, a, b); break;
    case Padduw: mmi::padduw(dst, a, b); break;
    case Psubuw: mmi::psubuw(dst, a, b); break;
    case Pextuw: mmi::pextuw(dst, a, b); break;
    case Padduh: mmi::padduh(dst, a, b); break;
    case Psubuh: mmi::psubuh(dst, a, b); break;
    case Pextuh: mmi::pextuh(dst, a, b); break;
    case Paddub: mmi::paddub(dst, a, b); break;
    case Psubub: mmi::psubub(dst, a, b); break;
    case Pextub: mmi::pextub(dst, a, b); break;
    case Psllvw: mmi::psllvw(dst, a, b); break;
    case Psrlvw: mmi::psrlvw(dst, a, b); break;
    case Pinth: mmi::pinth(dst, a, b); break;
    case Pcpyld: mmi::pcpyld(dst, a, b); break;
    case Pand: mmi::pand(dst, a, b); break;
    case Pxor: mmi::pxor(dst, a, b); break;
    case Pexeh: mmi::pexeh(dst, b); break;
    case Prevh: mmi::prevh(dst, b); break;
    case Pexew: mmi::pexew(dst, b); break;
    case Prot3w: mmi::prot3w(dst, b); break;
    case Psravw: mmi::psravw(dst, a, b); break;
    case Pinteh: mmi::pinteh(dst, a, b); break;
    case Pcpyud: mmi::pcpyud(dst, a, b); break;
    case Por: mmi::por(dst, a, b); break;
    case Pnor: mmi::pnor(dst, a, b); break;
    case Pexch: mmi::pexch(dst, b); break;
    case Pcpyh: mmi::pcpyh(dst, b); break;
    case Pexcw: mmi::pexcw(dst, b); break;
    default: __builtin_unreachable();
    }
}

bool coprocessor(Cpu &c, Instruction i, uint32_t pc) {
    const unsigned t = i.rt(), reg = i.rd();
    const auto src = uint32_t(value(c, t));
    auto receive = [&](uint32_t x) { if (t) set32(c.r[t], x); };
    switch (i.op) {
    case Mfc0: receive(reg == 25 ? mfperf(c, i.word & 63) : mfc0(c, reg, i.word & 7)); break;
    case Mtc0:
        if (reg == 25) mtperf(c, i.word & 63, src);
        else mtc0(c, reg, src);
        break;
    case Ei: case Di: set_interrupts(c, i.op == Ei); break;
    case Mfc1: receive(c.f[reg]); break;
    case Mtc1: c.f[reg] = src; break;
    case Cfc1: receive(cfc1(c, reg)); break;
    case Ctc1: ctc1(c, reg, src); break;
    case Cfc2: receive(reg < 16 ? c.vu0.vi[reg] : cfc2(c, reg)); break;
    case Ctc2: ctc2(c, reg, src); break;
    case Qmfc2: case Qmtc2:
        if (i.word & 1) vu0_wait(c);
        if (i.op == Qmfc2) {
            if (t) c.r[t] = c.vu0.vf[reg];
        } else if (reg) c.vu0.vf[reg] = c.r[t];
        break;
    default:
        // The player has no TLB implementation.
        stop(c, pc, name(i.op));
        return false;
    }
    return true;
}

void floating(Cpu &c, Instruction i) {
    const auto a = c.f[i.rd()], b = c.f[i.rt()];
    auto &dst = c.f[i.shift()], &flags = c.fcr31;
    switch (i.op) {
    case AbsS: dst = a & fp::kAbs; break;
    case NegS: dst = a ^ fp::kSign; break;
    case MovS: dst = a; break;
    case MaxS: dst = fp::max(a, b); break;
    case MinS: dst = fp::min(a, b); break;
    case AddS: dst = fp::ee::add(flags, a, b); break;
    case SubS: dst = fp::ee::sub(flags, a, b); break;
    case MulS: dst = fp::ee::mul(flags, a, b); break;
    case DivS: dst = fp::ee::div(flags, a, b); break;
    case SqrtS: dst = fp::ee::sqrt(flags, b); break;
    case RsqrtS: dst = fp::ee::rsqrt(flags, a, b); break;
    case AddaS: c.facc = fp::ee::add(flags, a, b); break;
    case SubaS: c.facc = fp::ee::sub(flags, a, b); break;
    case MulaS: c.facc = fp::ee::mul(flags, a, b); break;
    case MaddS: case MaddaS:
        (i.op == MaddS ? dst : c.facc) = fp::ee::madd(flags, c.facc, a, b); break;
    case MsubS: case MsubaS:
        (i.op == MsubS ? dst : c.facc) = fp::ee::msub(flags, c.facc, a, b); break;
    case CvtWS: dst = fp::cvt_w_s(a); break;
    case CvtSW: dst = fp::cvt_s_w(a); break;
    case CF: fpu_compare(c, false); break;
    case CEq: fpu_compare(c, fp::key(a) == fp::key(b)); break;
    case CLt: fpu_compare(c, fp::key(a) < fp::key(b)); break;
    case CLe: fpu_compare(c, fp::key(a) <= fp::key(b)); break;
    default: __builtin_unreachable();
    }
}

void vector(Cpu &c, Instruction i) {
    auto &v = c.vu0;
    const unsigned mask = i.rs() & 15, s = i.rd(), t = i.rt(), d = i.shift();
    const unsigned is = s & 15, it = t & 15, id = d & 15;
    const uint32_t x = v.vf[s].w[mask & 3], y = v.vf[t].w[mask >> 2];
    const uint32_t broadcast = v.vf[t].w[i.word & 3];
    constexpr unsigned scale[]{0, 4, 12, 15};
    switch (i.op) {
    case Vcallms: vcallms(c, (i.word >> 6 & 32767) * 8); break;
    case Vcallmsr: vcallms(c, v.cmsar0 * 8); break;
    case Viadd: vu::set_vi(v, id, v.vi[is] + v.vi[it]); break;
    case Visub: vu::set_vi(v, id, v.vi[is] - v.vi[it]); break;
    case Viand: vu::set_vi(v, id, v.vi[is] & v.vi[it]); break;
    case Vior: vu::set_vi(v, id, v.vi[is] | v.vi[it]); break;
    case Viaddi: vu::set_vi(v, it, v.vi[is] + int(d ^ 16) - 16); break;
    case Vmtir: vu::set_vi(v, it, x); break;
    case Vmfir: vu::mfir(v, mask, t, is); break;
    case Vmove: vu::move(v, mask, t, s); break;
    case Vmr32: vu::mr32(v, mask, t, s); break;
    case Vabs: vu::abs(v, mask, t, s); break;
    case Vclip: vu::clip(v, s, t); break;
    case Vdiv: vu::div(v, x, y); break;
    case Vsqrt: vu::sqrt(v, y); break;
    case Vrsqrt: vu::rsqrt(v, x, y); break;
    case Vwaitq: case Vnop: break;
    case Vopmsub: vu::cross(v, d, s, t); break;
    case Vopmula: vu::cross(v, vu::accumulator, s, t); break;
    case Vitof0: case Vitof4: case Vitof12: case Vitof15:
        vu::itof(v, mask, t, s, scale[i.word & 3]); break;
    case Vftoi0: case Vftoi4: case Vftoi12: case Vftoi15:
        vu::ftoi(v, mask, t, s, scale[i.word & 3]); break;
    case Vrinit: v.r = x & 0x7fffff; break;
    case Vrxor: v.r = (v.r ^ x) & 0x7fffff; break;
    case Vrget: case Vrnext:
        if (i.op == Vrnext) v.r = vu::rand_next(v.r);
        vu::apply(v, mask, t, [&](int) { return fp::kOne | v.r; });
        break;
    case Vilwr: case Viswr: {
        auto *p = g_vu0_mem + vu0_addr(v.vi[is]);
        for (int lane = 0; lane < 4; ++lane) {
            if (!vu::lane(mask, lane)) continue;
            if (i.op == Vilwr) {
                vu::set_vi(v, it, load<uint16_t>(p + 4 * lane));
                break;
            }
            store(p + 4 * lane, uint32_t(v.vi[it]));
        }
        break;
    }
    case Vlqd: case Vsqd: case Vlqi: case Vsqi: {
        const bool read = i.op == Vlqd || i.op == Vlqi;
        const bool before = i.op == Vlqd || i.op == Vsqd;
        const auto base = read ? is : it;
        if (before) vu::set_vi(v, base, v.vi[base] - 1);
        if (read) lqc2_vu(c, mask, t, v.vi[base]);
        else sqc2_vu(c, mask, s, v.vi[base]);
        if (!before) vu::set_vi(v, base, v.vi[base] + 1);
        break;
    }
    case Vadd: vu::calculate<vu::add>(v, mask, d, s, v.vf[t]); break;
    case Vaddq: vu::calculate<vu::add>(v, mask, d, s, v.q); break;
    case Vaddi: vu::calculate<vu::add>(v, mask, d, s, v.i); break;
    case Vaddbc: vu::calculate<vu::add>(v, mask, d, s, broadcast); break;
    case Vsub: vu::calculate<vu::sub>(v, mask, d, s, v.vf[t]); break;
    case Vsubq: vu::calculate<vu::sub>(v, mask, d, s, v.q); break;
    case Vsubi: vu::calculate<vu::sub>(v, mask, d, s, v.i); break;
    case Vsubbc: vu::calculate<vu::sub>(v, mask, d, s, broadcast); break;
    case Vmul: vu::calculate<vu::mul>(v, mask, d, s, v.vf[t]); break;
    case Vmulq: vu::calculate<vu::mul>(v, mask, d, s, v.q); break;
    case Vmuli: vu::calculate<vu::mul>(v, mask, d, s, v.i); break;
    case Vmulbc: vu::calculate<vu::mul>(v, mask, d, s, broadcast); break;
    case Vmadd: vu::calculate<vu::madd>(v, mask, d, s, v.vf[t]); break;
    case Vmaddq: vu::calculate<vu::madd>(v, mask, d, s, v.q); break;
    case Vmaddi: vu::calculate<vu::madd>(v, mask, d, s, v.i); break;
    case Vmaddbc: vu::calculate<vu::madd>(v, mask, d, s, broadcast); break;
    case Vmsub: vu::calculate<vu::msub>(v, mask, d, s, v.vf[t]); break;
    case Vmsubq: vu::calculate<vu::msub>(v, mask, d, s, v.q); break;
    case Vmsubi: vu::calculate<vu::msub>(v, mask, d, s, v.i); break;
    case Vmsubbc: vu::calculate<vu::msub>(v, mask, d, s, broadcast); break;
    case Vmax: vu::calculate<vu::max>(v, mask, d, s, v.vf[t]); break;
    case Vmaxi: vu::calculate<vu::max>(v, mask, d, s, v.i); break;
    case Vmaxbc: vu::calculate<vu::max>(v, mask, d, s, broadcast); break;
    case Vmini: vu::calculate<vu::mini>(v, mask, d, s, v.vf[t]); break;
    case Vminii: vu::calculate<vu::mini>(v, mask, d, s, v.i); break;
    case Vminibc: vu::calculate<vu::mini>(v, mask, d, s, broadcast); break;
    case Vadda: vu::calculate<vu::add>(v, mask, vu::accumulator, s, v.vf[t]); break;
    case Vaddaq: vu::calculate<vu::add>(v, mask, vu::accumulator, s, v.q); break;
    case Vaddai: vu::calculate<vu::add>(v, mask, vu::accumulator, s, v.i); break;
    case Vaddabc: vu::calculate<vu::add>(v, mask, vu::accumulator, s, broadcast); break;
    case Vsuba: vu::calculate<vu::sub>(v, mask, vu::accumulator, s, v.vf[t]); break;
    case Vsubaq: vu::calculate<vu::sub>(v, mask, vu::accumulator, s, v.q); break;
    case Vsubai: vu::calculate<vu::sub>(v, mask, vu::accumulator, s, v.i); break;
    case Vsubabc: vu::calculate<vu::sub>(v, mask, vu::accumulator, s, broadcast); break;
    case Vmula: vu::calculate<vu::mul>(v, mask, vu::accumulator, s, v.vf[t]); break;
    case Vmulaq: vu::calculate<vu::mul>(v, mask, vu::accumulator, s, v.q); break;
    case Vmulai: vu::calculate<vu::mul>(v, mask, vu::accumulator, s, v.i); break;
    case Vmulabc: vu::calculate<vu::mul>(v, mask, vu::accumulator, s, broadcast); break;
    case Vmadda: vu::calculate<vu::madd>(v, mask, vu::accumulator, s, v.vf[t]); break;
    case Vmaddaq: vu::calculate<vu::madd>(v, mask, vu::accumulator, s, v.q); break;
    case Vmaddai: vu::calculate<vu::madd>(v, mask, vu::accumulator, s, v.i); break;
    case Vmaddabc: vu::calculate<vu::madd>(v, mask, vu::accumulator, s, broadcast); break;
    case Vmsuba: vu::calculate<vu::msub>(v, mask, vu::accumulator, s, v.vf[t]); break;
    case Vmsubaq: vu::calculate<vu::msub>(v, mask, vu::accumulator, s, v.q); break;
    case Vmsubai: vu::calculate<vu::msub>(v, mask, vu::accumulator, s, v.i); break;
    case Vmsubabc: vu::calculate<vu::msub>(v, mask, vu::accumulator, s, broadcast); break;
    default: __builtin_unreachable();
    }
}
}  // namespace

bool execute(cttr::machine::Cpu &cpu, Instruction instruction, uint32_t pc) {
#ifdef CTTR_INTERPRETED_DISC
    auto& c = cpu;
    using namespace cttr::machine;
#include "disc_hooks.inc"
#endif
    switch (instruction.kind) {
    case Kind::Integer: integer(cpu, instruction, pc); break;
    case Kind::Multiply: multiply(cpu, instruction); break;
    case Kind::Memory: memory(cpu, instruction); break;
    case Kind::Packed: packed(cpu, instruction); break;
    case Kind::Floating: floating(cpu, instruction); break;
    case Kind::Vector: vector(cpu, instruction); break;
    case Kind::Coprocessor: return coprocessor(cpu, instruction, pc);
    default: cttr::machine::stop(cpu, pc, name(instruction.op)); return false;
    }
    return true;
}
}  // namespace cttr::ee
