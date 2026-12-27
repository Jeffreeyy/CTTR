"""Translate CTTR vector instructions. A pair reads both halves before committing the upper result."""

from dataclasses import dataclass


@dataclass
class Pair:
    pc: int
    lo: int
    hi: int
    quotient: int
    kick: int
    delayed: int
    stalls: list[int]

    @property
    def op(self):
        return -1 if self.hi >> 31 else self.lo >> 25

    @property
    def ends(self):
        return bool(self.hi & 0x40000000)

    @property
    def branch(self):
        return self.op in (32, 33, 36, 37, 40, 41, 44, 45, 46, 47)


def signed(value, bits):
    sign = 1 << (bits - 1)
    return (value & (sign - 1)) - (value & sign)


def function(word):
    f = word & 63
    return f if f < 60 else 64 + (word >> 6 & 31) * 4 + (word & 3)


def fields(word):
    return word >> 6 & 31, word >> 11 & 31, word >> 16 & 31, word >> 21 & 15


def upper(word, unit):
    """Return statements before and after the lower half. VU0 uses exact scalar FP."""
    d, s, t, mask = fields(word)
    code = function(word)
    if code == 0x6f:
        return '', ''
    a, b = f'r.vf[{s}]', f'r.vf[{t}]'
    if code == 0x5f:
        return (f'auto clip = clip_value(r,{a},{b}.w[3]);',
                'r.clip = clip; pipe.set_clip(clip,pipe.t);')
    dest = 'r.acc' if code >= 64 else (f'r.vf[{d}]' if d else '')
    op = code & 63
    left, right = f'vload({a})', f'vload({b})'
    if 0x50 <= code <= 0x57 or code == 0x5d:
        dest = b if t else ''
        kind = 'abs' if code == 0x5d else 'itof' if code < 0x54 else 'ftoi'
        frac = (0, 4, 12, 15)[code & 3]
    elif op < 0x1c:
        kind = ('add', 'sub', 'madd', 'msub', 'max', 'min', 'mul')[op >> 2]
        right = f'vsplat({b}.w[{op & 3}])'
    elif op < 0x28:
        kind = ('mul', 'max', 'mul', 'min', 'add', 'madd', 'add', 'madd',
                'sub', 'msub', 'sub', 'msub')[op - 0x1c]
        right = 'vsplat(r.q)' if op in (0x1c, 0x20, 0x21, 0x24, 0x25) else 'vsplat(r.i)'
    elif op < 0x30:
        kind = ('add', 'madd', 'mul', 'max', 'sub', 'msub', 'cross', 'min')[op - 0x28]
        if kind == 'cross':
            mask = 14
            left, right = f'vswz<1,2,0,3>({left})', f'vswz<2,0,1,3>({right})'
            kind = 'mul' if code >= 64 else 'msub'
    else:
        raise ValueError(f'unknown upper {word:08x}')

    flags = kind in ('add', 'sub', 'mul', 'madd', 'msub')
    if kind == 'abs':
        expr = f'vabs({left})'
    elif kind in ('itof', 'ftoi'):
        expr = f'v{kind}({left},{frac})'
    elif unit:
        # Force the host arithmetic to run with the VU rounding mode, even for constants.
        acc = 'vload(r.acc),' if kind in ('madd', 'msub') else ''
        expr = f'v{kind}({acc}vopaque({left}),{right})'
    else:
        values = []
        for i in range(4):
            args = f'({left})[{i}],({right})[{i}]'
            if kind in ('madd', 'msub'):
                value = f'fp::{kind[1:]}(r.acc.w[{i}],fp::mul({args}))'
            else:
                value = f'fp::{kind}({args})'
            values.append(value if mask & (8 >> i) else '0u')
        expr = 'v4u{' + ','.join(values) + '}'
    commit = f'merge<{mask}>({dest},result);' if dest else ''
    if flags:
        commit += f' flags(r,result,{mask}); pipe.set_mac(r.mac,r.status);'
    return f'auto result = {expr};', commit


def lower(pair, unit):
    """Return the lower action. The caller handles control transfers and deferred FSSET."""
    word, op = pair.lo, pair.op
    d, s, t, mask = fields(word)
    fs, ft = f'r.vf[{s}]', f'r.vf[{t}]'
    vector_target = t
    d, s, t = d & 15, s & 15, t & 15
    a, b = f'r.vi[{s}]', f'r.vi[{t}]'
    offset = signed(word, 11)
    imm = (word >> 10 & 0x7800) | (word & 2047)
    status = imm & 0xfff
    clip = word & 0xffffff
    sub = function(word) if op == 64 else None
    ms, mt = mask & 3, mask >> 2

    def assign(expr, reg=t):
        return f'r.vi[{reg}] = uint16_t({expr});' if reg else ''

    def move(expr):
        return f'merge<{mask}>({ft},{expr});' if vector_target and mask else ''

    if op == -1:
        if unit:
            return f'std::memcpy(&r.i,code+(({pair.pc}u+shift)&16383),4);'
        return f'r.i = {word}u;'
    if op in (0, 1, 4, 5) or sub in (0x74, 0x75, 0x76, 0x77, 0x7e, 0x7f):
        index = t if op == 1 or sub in (0x75, 0x77) else s
        base = f'r.vi[{index}]'
        addr = f'qword<{1023 if unit else 255}>(mem,{base}+({offset if op != 64 else 0}))'
        if op == 0 or sub in (0x74, 0x76):
            action = move(f'vload_ptr({addr})')
        elif op == 1 or sub in (0x75, 0x77):
            action = f'store<{mask}>({addr},vload({fs}));'
        elif op == 4 or sub == 0x7e:
            action = assign(f'load_half({addr}+{(4-mask.bit_length())*4})') if mask else ''
        else:
            action = f'store<{mask}>({addr},vsplat({b}));'
        if index:
            if sub in (0x74, 0x75):
                action += f' ++{base};'
            if sub in (0x76, 0x77):
                action = f'--{base}; ' + action
        return action
    if op in (8, 9):
        return assign(f'{a}{"+" if op == 8 else "-"}{imm}')
    if op == 0x10:
        return assign(f'(pipe.clip() & 0xffffff) == {clip}', 1)
    if op == 0x11:
        return f'r.clip = {clip}; pipe.set_clip(r.clip,pipe.t-4);'
    if op == 0x12:
        return assign(f'(pipe.clip() & {clip}) != 0', 1)
    if op == 0x13:
        return assign(f'((pipe.clip() | {clip}) & 0xffffff) == 0xffffff', 1)
    if op == 0x14:
        return assign(f'(pipe.status() & 4095) == {status}')
    if op == 0x15:
        return ''
    if op in (0x16, 0x17):
        return assign(f'(pipe.status() & 4095) {"&" if op == 0x16 else "|"} {status}')
    if op in (0x18, 0x1a, 0x1b):
        symbol = {0x18: '==', 0x1a: '&', 0x1b: '|'}[op]
        return assign(f'(pipe.mac() & 65535) {symbol} {a}')
    if op == 0x1c:
        return assign('pipe.clip() & 4095')
    if pair.branch:
        if op in (33, 37):
            return assign(f'((({pair.pc}u+shift)&{16383 if unit else 4095})+16)/8')
        return ''
    if sub in (0x30, 0x31, 0x34, 0x35):
        symbol = {0x30: '+', 0x31: '-', 0x34: '&', 0x35: '|'}[sub]
        return assign(f'{a}{symbol}{b}', d)
    if sub == 0x32:
        return assign(f'{a}+({signed(word >> 6, 5)})')
    if sub == 0x70:
        return move(f'vload({fs})')
    if sub == 0x71:
        return move(f'vswz<1,2,3,0>(vload({fs}))')
    if sub in (0x78, 0x79, 0x7a):
        lhs, rhs = f'{fs}.w[{ms}]', f'{ft}.w[{mt}]'
        div = 'vdivz' if unit else 'vu::div'
        calc = {0x78: f'{div}(r,{lhs},{rhs})', 0x79: f'vu::sqrt(r,{rhs})',
                0x7a: f'vu::rsqrt(r,{lhs},{rhs})'}[sub]
        return f'auto old = pipe.begin_q(r); {calc}; pipe.end_q(r,old,{13 if sub == 0x7a else 7});'
    if sub == 0x7b:
        return 'pipe.flush_q(r);'
    if sub == 0x7c:
        return assign(f'{fs}.w[{ms}]')
    if sub == 0x7d:
        return move(f'vsplat(uint32_t(int16_t({a})))')
    if sub == 0x80:
        return 'r.r = vu::rand_next(r.r); ' + move('vsplat(r.r | fp::kOne)')
    if sub == 0xa4:
        return move('vsplat(r.p)')
    if sub == 0xa8:
        return assign('vu::top()' if unit else '0')
    if sub == 0xa9:
        return assign(f'vu::itop({unit})')
    if sub == 0xac and unit:
        return f'packet.start(daz.csr,{a},{pair.kick});'
    if sub == 0xbb:
        return ''  # WAITP latency is part of the issue plan.
    if sub in (0xb0, 0xb1, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb8, 0xb9, 0xba, 0xbc, 0xbd, 0xbe) and unit:
        return f'vefu(daz.csr,r,{sub-64},{word >> 11 & 31},{ms});'
    raise ValueError(f'unknown lower {word:08x}')
