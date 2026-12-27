"""Compile CTTR's recorded and disc VU programs into native C++ control flow."""

from dataclasses import dataclass, field
from pathlib import Path
import sys

if __package__:
    from .vector_ops import Pair, lower, signed, upper
else:
    from vector_ops import Pair, lower, signed, upper


SHARDS = 16
PREAMBLE = """// Generated locally by CTTR. Do not distribute.
#include "vector.hpp"
namespace cttr::vectors {
"""


class UnsupportedProgram(Exception):
    """Keep new recordings with unsupported operations on the runtime fallback."""


def choose(values):
    if len(set(values)) == 1:
        return str(values[0])
    items = ','.join(map(str, values))
    return f'std::array<unsigned,{len(values)}>{{{items}}}[state]'


@dataclass
class Program:
    unit: int
    key: str
    entry: int
    valid: int
    start: int
    local_return: int
    pairs: dict = field(default_factory=dict)
    edges: dict = field(default_factory=dict)

    @property
    def name(self):
        return f'vector{self.unit}_{self.key}'

    def edge(self, src, dest):
        states = self.edges.get((src, dest))
        return f'state = {choose(states)};' if states else ''

    def instruction(self, p):
        try:
            before, after = upper(p.hi, self.unit)
            action = lower(p, self.unit)
        except ValueError as error:
            raise UnsupportedProgram(f'at {p.pc:04x} {error}') from error
        parts = [f'pipe.t += 1+{choose(p.stalls)};']
        if p.quotient == 0:
            parts.append('pipe.sync_q(r);')
        elif p.quotient == 1:
            parts.append('pipe.flush_q(r);')
        parts.append(before)
        if self.conditional:
            if p.delayed:
                parts.append(f'reads.write({p.delayed},r.vi[{p.delayed}]);')
            else:
                parts.append('reads.reg = 0;')
        parts.append(action)
        if self.kicks and not p.kick:
            parts.append('packet.step(daz.csr);')
        parts.append(after)
        if p.op == 0x15:
            bits = ((p.lo >> 10 & 2048) | (p.lo & 2047)) & 0xfc0
            parts.append(f'r.status = (r.status & 63) | {bits}; pipe.force_mac(r.mac,r.status);')
        return '    { ' + ' '.join(filter(None, parts)) + ' }'

    def body(self):
        mask = 16383 if self.unit else 4095
        self.kicks = any(p.kick for p in self.pairs.values())
        self.conditional = any(p.branch and p.op >= 40 for p in self.pairs.values())
        lines = ['    FlagPipe pipe;', '    pipe.start(r);', '    unsigned rounds = 0;']
        if self.kicks:
            lines.append('    Packet packet;')
        if self.conditional:
            lines.append('    BranchReads reads;')
        if self.edges:
            lines.append(f'    unsigned state = {self.start};')
        if self.unit:
            lines.append(f'    const unsigned shift = entry-{self.entry}u;')
        else:
            lines.append('    constexpr unsigned shift = 0;')
        lines.append(f'    goto L{self.entry};')

        # Walk normal entries separately from inline delay slots. A slot can
        # itself be the ordinary target of another branch.
        blocks = {}
        work = [self.entry]
        while work:
            pc = work.pop()
            if pc in blocks:
                continue
            p = self.pairs[pc]
            block = blocks[pc] = [f'L{pc}: {{']
            nxt = (pc + 8) & mask
            dest = (pc + 8 + 8 * signed(p.lo, 11)) & mask
            indirect = p.op in (36, 37)
            if indirect and self.local_return >= 0:
                dest = self.local_return
                indirect = False
            conditional = p.branch and p.op >= 40
            s, t = p.lo >> 11 & 15, p.lo >> 16 & 15
            if indirect:
                block.append(f'    const auto target = (r.vi[{s}]*8u)&{mask};')
            elif conditional:
                left = f'reads.get(r,{s})'
                if p.op in (40, 41):
                    expr = f'{left} {"==" if p.op == 40 else "!="} reads.get(r,{t})'
                else:
                    expr = f'int16_t({left}) {("<",">","<=",">=")[p.op-44]} 0'
                block.append(f'    const bool taken = {expr};')
            block.append(self.instruction(p))
            src = pc
            if p.ends or p.branch:
                slot = self.pairs[nxt]
                if slot.branch or (slot.ends and p.branch):
                    raise UnsupportedProgram(f'unhandled delayed control transfer at {pc:04x}')
                block.append(self.edge(pc, nxt))
                block.append(self.instruction(slot))
                src, nxt = nxt, (pc + 16) & mask

            def transfer(address):
                work.append(address)
                guard = ''
                if address <= pc:
                    guard = (f'if (limit(rounds,{self.unit},({self.entry}u+shift)&{mask})) '
                             'return Done; ')
                return f'{self.edge(src, address)} {guard}goto L{address};'

            if p.ends or indirect:
                if self.kicks:
                    block.append('    packet.finish(daz.csr);')
                block.append('    pipe.flush_q(r);')
                if p.ends:
                    end = f'({nxt}u+shift)&{mask}'
                    if p.branch:
                        target = 'target' if indirect else f'({dest}u+shift)&{mask}'
                        end = f'taken ? {target} : {end}' if conditional else target
                    block.append(f'    r.tpc = {end};')
                    block.append('    return Done;')
                else:
                    block.append('    return target;')
            elif conditional:
                block.append(f'    if (taken) {{ {transfer(dest)} }}')
                block.append('    ' + transfer(nxt))
            else:
                block.append('    ' + transfer(dest if p.branch else nxt))
            block.append('}')
        for pc in sorted(blocks):
            lines.extend(blocks[pc])
        return '\n'.join(filter(None, lines))

    def compile(self):
        signature = f'uint32_t {self.name}(Vu0Regs &r, uint8_t *mem, const uint8_t *code, uint32_t entry)'
        if not self.unit:
            return signature + ' {\n' + self.body() + '\n}\n'
        # Restore the host rounding mode before handing an indirect exit back
        # to the VU dispatch loop, including when it lands in another native body.
        return f"""PS2_VU_BODY uint32_t {self.name}_run(Vu0Regs &r, uint8_t *mem, const uint8_t *code, uint32_t entry, VuDaz &daz) {{
{self.body()}
}}
{signature} {{
    VuDaz daz;
    return {self.name}_run(r,mem,code,entry,daz);
}}
"""


def catalog(path):
    programs = []
    with path.open() as stream:
        for line in stream:
            fields = line.split()
            if fields[0] == 'P':
                p = Program(int(fields[1]), fields[2], *map(int, fields[3:]))
                programs.append(p)
            elif fields[0] == 'T':
                src, dest, *states = map(int, fields[1:])
                p.edges[src, dest] = states
            else:
                addr, lo, hi, q, kick, delayed, *stalls = map(int, fields)
                p.pairs[addr] = Pair(addr, lo, hi, q, kick, delayed, stalls)
    return programs


def save(path, text):
    data = text.encode('ascii')
    if not path.exists() or path.read_bytes() != data:
        path.write_bytes(data)


def generate(plan, folder):
    programs = catalog(plan)
    shards = [[PREAMBLE] for _ in range(SHARDS)]
    names, table = [], []
    counts = [0, 0]
    for p in programs:
        unresolved = not p.unit and p.local_return < 0 and any(i.op in (36, 37) for i in p.pairs.values())
        try:
            if not p.valid:
                raise UnsupportedProgram('unresolved pipeline timing')
            if unresolved:
                raise UnsupportedProgram('unresolved VU0 jump')
            source = p.compile()
        except UnsupportedProgram as error:
            print(f'CTTR VU{p.unit} {p.key} entry {p.entry:04x} uses the vector interpreter ({error})')
            continue
        shards[int(p.key, 16) % SHARDS].append(source)
        names.append(f'uint32_t {p.name}(Vu0Regs &, uint8_t *, const uint8_t *, uint32_t);')
        table.append(f'    {{0x{p.key}ull, {p.name}, {p.unit}}},')
        counts[p.unit] += 1
    if not counts[1]:
        raise ValueError('Missing CTTR VU1 programs')
    folder.mkdir(parents=True, exist_ok=True)
    for i, shard in enumerate(shards):
        save(folder/f'vectors_{i}.cpp', '\n'.join(shard + ['}\n']))
    save(folder/'vector_table.cpp', '\n'.join([
        PREAMBLE, *names, 'static const Program programs[] = {', *table, '};', '}',
        'void register_generated_vu() {',
        '    using namespace cttr::vectors;',
        '    install(programs);',
        '}', '']))
    print(f'CTTR compiled {counts[1]} VU1 and {counts[0]} VU0 programs')


if __name__ == '__main__':
    generate(Path(sys.argv[1]), Path(sys.argv[2]))
