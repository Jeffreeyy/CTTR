"""C++ expressions for the straight-line R5900 instructions in CTTR's .text."""
from pathlib import Path


def register(index, field='d'):
    if not index:
        return '0u' if field == 'w' else '0ull'
    return f'c.r[{index}].{field}[0]'


def emit(word, pc=0):
    """Return None for a control transfer or an unsupported encoding."""
    op, rs, rt, rd = word >> 26, word >> 21 & 31, word >> 16 & 31, word >> 11 & 31
    fn, shift = word & 63, word >> 6 & 31
    imm = word & 65535
    signed = (imm ^ 32768) - 32768
    a, b = register(rs), register(rt)
    lo, low = register(rs, 'w'), register(rt, 'w')
    addr = f'{lo} + {signed & 0xffffffff}u' if signed else lo
    d = f'c.r[{rt if op else rd}]'

    if op in (16, 17, 18):
        return coprocessor(op, rs, rt, rd, shift, fn, word)
    if op == 28:
        return multimedia(rs, rt, rd, shift, fn)
    if op in (47, 51) or (op == 0 and fn == 15):
        return ''  # Cache, prefetch and sync on the synchronous EE bus.
    if op in (40, 41, 43, 63):
        width = {40: 8, 41: 16, 43: 32, 63: 64}[op]
        return f'st{width}({addr},std::uint{width}_t({b}));'
    if op in (26, 27, 34, 38, 42, 44, 45, 46):
        name = {26:'ldl', 27:'ldr', 34:'lwl', 38:'lwr', 42:'swl', 44:'sdl', 45:'sdr', 46:'swr'}[op]
        return f'{name}({d},{addr});' if rt or op >= 42 else ''
    if op in (30, 31, 54, 62):
        reg = d if op in (30, 31) else f'c.vu0.vf[{rt}]'
        if op in (31, 62):
            return f'st128(({addr})&~15u,{reg});'
        if not rt:
            return f'{{Reg128 tmp; ld128(({addr})&~15u,tmp);}}'
        return f'ld128(({addr})&~15u,{reg});'
    if op == 49:
        return f'c.f[{rt}]=read_memory<std::uint32_t>({addr});'
    if op == 57:
        return f'st32({addr},c.f[{rt}]);'
    if op in (32, 33, 35, 36, 37, 39, 55):
        size = {32:8, 33:16, 35:32, 36:8, 37:16, 39:32, 55:64}[op]
        value = f'read_memory<std::uint{size}_t>({addr})'
        if op in (32, 33, 35):
            value = f'std::int{size}_t({value})'
        # A device read can have side effects even if the destination is zero.
        return f'{d}.d[0]={value};' if rt else f'(void){value};'
    if op in (8, 9, 10, 11, 12, 13, 14, 15, 24, 25):
        if not rt:
            return ''
        if op in (8, 9):
            return f'set32({d},{addr});'
        if op == 15:
            return f'set32({d},{imm << 16}u);'
        if op in (12, 13, 14):
            return f'{d}.d[0]={a}{"&|^"[op-12]}{imm}u;'
        if op in (24, 25):
            return f'{d}.d[0]={a}+{signed & 0xffffffffffffffff}ull;'
        test = f'std::int64_t({a}) < {signed}ll' if op == 10 else f'{a} < {signed & 0xffffffffffffffff}ull'
        return f'{d}.d[0]=({test});'
    if op == 1 and rt in (24, 25):
        return f'c.sa=(({lo}^{imm}u)&{15 if rt == 24 else 7}u)*{rt-23}u;'
    if op:
        return None
    if fn == 13:
        return f'breakpoint(c,{pc}u);'
    if fn == 41:
        return f'c.sa={lo}&15u;'
    if fn in (16, 17, 18, 19, 24, 25, 26, 27):
        return hilo(rs, rt, rd, fn, 0)
    if fn in (0, 2, 3, 4, 6, 7, 20, 22, 23, 56, 58, 59, 60, 62, 63):
        if not rd:
            return ''
        width = 32 if fn < 8 else 64
        amount = f'({lo}&{width-1}u)' if 4 <= fn < 24 else shift + (32 if fn >= 60 else 0)
        kind = 'int' if fn & 3 == 3 else 'uint'
        operator = '>>' if fn & 2 else '<<'
        value = f'std::{kind}{width}_t({b}) {operator} {amount}'
        return f'set32({d},{value});' if width == 32 else f'{d}.d[0]={value};'
    if fn in (10, 11):
        test = '==' if fn == 10 else '!='
        return f'if({b}{test}0){{{d}.d[0]={a};}}' if rd else ''
    if fn in (32, 33, 34, 35):
        return f'set32({d},{lo}{"+" if fn < 34 else "-"}{low});' if rd else ''
    if fn in (36, 37, 38, 39, 42, 43, 44, 45, 46, 47):
        if not rd:
            return ''
        if fn == 39:
            return f'{d}.d[0]=~({a}|{b});'
        if fn == 42:
            return f'{d}.d[0]=(std::int64_t({a}) < std::int64_t({b}));'
        sign = {36:'&', 37:'|', 38:'^', 43:'<', 44:'+', 45:'+', 46:'-', 47:'-'}[fn]
        return f'{d}.d[0]=({a}{sign}{b});'
    return None


def hilo(rs, rt, rd, fn, pipe):
    if fn in (16, 17, 18, 19):
        reg = f'c.{"hi" if fn < 18 else "lo"}.d[{pipe}]'
        if fn & 1:
            return f'{reg}={register(rs)};'
        return f'{register(rd)}={reg};' if rd else ''
    name = {0:'madd', 1:'maddu', 24:'mult', 25:'multu', 26:'div', 27:'divu'}[fn]
    code = f'cttr::mmi::{name}(c,{pipe},{register(rs,"w")},{register(rt,"w")});'
    if rd and fn < 26:
        code += f'{register(rd)}=c.lo.d[{pipe}];'
    return code


def packed_selectors():
    # Share the four secondary selector tables with the runtime decoder.
    groups = {'Packed0': 8, 'Packed1': 40, 'Packed2': 9, 'Packed3': 41}
    for line in Path(__file__).with_name('ee_opcodes.inc').read_text().splitlines():
        if line.startswith('EE_OP('):
            group, key, op, _ = (field.strip() for field in line[6:-1].split(','))
            if group in groups:
                yield (groups[group], int(key, 0)), op.lower()


PACKED = dict(packed_selectors())


def multimedia(rs, rt, rd, sub, fn):
    if fn in (0, 1, 16, 17, 18, 19, 24, 25, 26, 27, 32, 33):
        return hilo(rs, rt, rd, fn & 31, int(fn >= 16))
    d, a, b = f'c.r[{rd}]', f'c.r[{rs}]', f'c.r[{rt}]'
    if fn == 4:
        return f'cttr::mmi::plzcw({d},{a});' if rd else ''
    if fn == 48 and sub <= 4:
        return f'cttr::mmi::pmfhl(c,{d},{sub});' if rd else ''
    if fn == 49 and sub == 0:
        return f'cttr::mmi::pmthl(c,{a});'
    shifts = {52:'psllh', 54:'psrlh', 55:'psrah', 60:'psllw', 62:'psrlw', 63:'psraw'}
    if fn in shifts:
        return f'cttr::mmi::{shifts[fn]}({d},{b},{sub});' if rd else ''
    name = PACKED.get((fn, sub))
    if not name:
        return None
    if name in ('pmthi', 'pmtlo'):
        return f'c.{name[-2:]}={a};'
    if name in ('pdivw', 'pdivuw', 'pdivbw'):
        return f'cttr::mmi::{name}(c,{a},{b});'

    # Products write the accumulators even when the ordinary result is discarded.
    products = {
        'pmultw': ('pmultw',''), 'pmultuw': ('pmultuw',''), 'pmadduw': ('pmadduw',''),
        'pmaddw': ('pmaddw',',false'), 'pmsubw': ('pmaddw',',true'),
        'phmadh': ('phmadh',',false'), 'phmsbh': ('phmadh',',true'),
        'pmulth': ('pmulth',',cttr::mmi::Product::Replace'),
        'pmaddh': ('pmulth',',cttr::mmi::Product::Add'),
        'pmsubh': ('pmulth',',cttr::mmi::Product::Subtract'),
    }
    if name in products:
        helper, mode = products[name]
        dst = d if rd else 'discard'
        code = f'cttr::mmi::{helper}(c,{dst},{a},{b}{mode});'
        return code if rd else '{Reg128 discard{};' + code + '}'
    if not rd:
        return ''
    if name in ('pmfhi', 'pmflo'):
        return f'{d}=c.{name[-2:]};'
    if name == 'qfsrv':
        return f'cttr::mmi::qfsrv({d},{a},{b},c.sa);'
    if name in ('pabsw','pabsh','pext5','ppac5','pexeh','prevh','pexew','prot3w','pexch','pcpyh','pexcw'):
        return f'cttr::mmi::{name}({d},{b});'
    return f'cttr::mmi::{name}({d},{a},{b});'


def coprocessor(op, fmt, ft, fs, fd, fn, word):
    src = register(ft, 'w')
    if fmt in (0, 4) and op in (16, 17):
        if op == 16:
            if fs == 25:  # Requires a separate cycle charge.
                return None
            if fmt == 4:
                return f'mtc0(c,{fs},{src});'
            value = f'mfc0(c,{fs},{fn & 7})'
        else:
            if fmt == 4:
                return f'c.f[{fs}]={src};'
            value = f'c.f[{fs}]'
        return f'set32(c.r[{ft}],{value});' if ft else f'(void){value};'
    if op == 16 and fmt == 16 and fn in (56, 57):
        return f'set_interrupts(c,{57-fn});'
    if op == 18:
        return vector(fmt, ft, fs, fd, fn, word)
    if op != 17:
        return None
    if fmt == 6:
        return f'ctc1(c,{fs},{src});'
    a, b, d = f'c.f[{fs}]', f'c.f[{ft}]', f'c.f[{fd}]'
    if fmt == 20 and fn == 32:
        return f'{d}=fp::cvt_s_w({a});'
    if fmt != 16:
        return None
    if fn in (50, 52, 54):
        sign = {50:'==', 52:'<', 54:'<='}[fn]
        return f'fpu_compare(c,fp::key({a}){sign}fp::key({b}));'
    functions = {0:'add', 1:'sub', 2:'mul', 3:'div', 22:'rsqrt', 24:'add', 25:'sub',
                 26:'mul', 28:'madd', 29:'msub', 30:'madd', 31:'msub'}
    if fn in functions:
        dest = 'c.facc' if fn in (24, 25, 26, 30, 31) else d
        acc = 'c.facc,' if fn >= 28 else ''
        return f'{dest}=fp::ee::{functions[fn]}(c.fcr31,{acc}{a},{b});'
    value = {4:f'fp::ee::sqrt(c.fcr31,{b})', 5:f'{a}&fp::kAbs', 6:a, 7:f'{a}^fp::kSign',
             36:f'fp::cvt_w_s({a})', 40:f'fp::max({a},{b})', 41:f'fp::min({a},{b})'}.get(fn)
    return f'{d}={value};' if value else None


def vector(fmt, ft, fs, fd, fn, word):
    if fmt in (1, 5):
        wait = 'vu0_wait(c);' if word & 1 else ''
        if fmt == 1:
            return wait + (f'c.r[{ft}]=c.vu0.vf[{fs}];' if ft else '')
        return wait + (f'c.vu0.vf[{fs}]=c.r[{ft}];' if fs else '')
    if fmt == 2:
        value = f'c.vu0.vi[{fs}]' if fs < 16 else f'cfc2(c,{fs})'
        return f'set32(c.r[{ft}],{value});' if ft else f'(void){value};'
    if fmt == 6:
        return f'ctc2(c,{fs},{register(ft,"w")});'
    if fmt < 16:
        return None
    mask, lane = fmt & 15, fn & 3
    if fn == 56:
        return f'vcallms(c,{(word >> 6 & 32767)*8}u);'
    if fn in (40, 43, 44):
        name = {40:'add', 43:'max', 44:'sub'}[fn]
        return f'vu::calculate<vu::{name}>(c.vu0,{mask},{fd},{fs},c.vu0.vf[{ft}]);'
    if fn == 46:
        return f'vu::cross(c.vu0,{fd},{fs},{ft});'
    if fn == 49 and max(fd, fs, ft) < 16:
        return f'vu::set_vi(c.vu0,{fd},c.vu0.vi[{fs}]-c.vu0.vi[{ft}]);'
    if fn == 31:
        return f'vu::calculate<vu::mini>(c.vu0,{mask},{fd},{fs},c.vu0.i);'
    if fn < 28:
        name = ('add','sub','madd','msub','max','mini','mul')[fn//4]
        return f'vu::calculate<vu::{name}>(c.vu0,{mask},{fd},{fs},c.vu0.vf[{ft}].w[{lane}]);'
    if fn >= 60:
        if fd in (2, 6):
            name = 'madd' if fd == 2 else 'mul'
            return f'vu::calculate<vu::{name}>(c.vu0,{mask},vu::accumulator,{fs},c.vu0.vf[{ft}].w[{lane}]);'
        if (fn, fd) == (63, 11):
            return ''
        if (fn, fd) == (62, 11):
            return f'vu::cross(c.vu0,vu::accumulator,{fs},{ft});'
        if (fn, fd) == (60, 15) and ft < 16:
            return f'vu::set_vi(c.vu0,{ft},c.vu0.vf[{fs}].w[{fmt & 3}]);'
        if fd == 13 and fn in (60, 61):
            index = fs if fn == 60 else ft
            if index < 16:
                name = 'lqc2_vu' if fn == 60 else 'sqc2_vu'
                args = f'{mask},{ft if fn == 60 else fs},c.vu0.vi[{index}]'
                return f'{name}(c,{args});vu::set_vi(c.vu0,{index},c.vu0.vi[{index}]+1u);'
    return None
