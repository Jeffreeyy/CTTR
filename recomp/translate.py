"""Build the CTTR player's static EE program directly from the US disc."""
from pathlib import Path
import struct
import sys

if __package__:
    from .operations import emit, register
else:
    from operations import emit, register

BASE = 0x100000
PAGE = 0x4000
TEXT_SIZE = 0x404fc0
JR_RA = 0x03e00008
ERET = 0x42000018

# Check the original US encoding before applying each hook. {original}
# keeps the instruction, {unwind} exits before it for a scheduler interrupt,
# and {redirect} returns to dispatch with the PC set by the hook.
HOOKS = {
    0x12C7C8: (0x8C830020, 'cttr::vendor::resumeClosingScene(g_ram,c.r[4].w[0]);{original}'),
    0x1CA72C: (0x8E23011C, 'set32(c.r[3],cttr::onFootAnimationState(g_ram,c.r[17].w[0],ld32(c.r[17].w[0]+0x11c)));'),
    # Each remote player uses the native Controller map, including the
    # edge detectors for clash, swap and fire. Only its input source differs.
    # Replicate the host's clash button gate and successful proximity
    # search. The native action still owns the merge, swap and separation.
    # A local respawn may finish earlier in a different camera. Drive
    # the native clash pause/cancel and wreck checks from the shared step.
    0x1614B4: (0x8C5100F4, 'set32(c.r[17],gridStep?0:ld32(c.r[2].w[0]+0xf4));'),
    0x18CE88: (0x8E220010, 'set32(c.r[2],gridPaused(c.r[17].w[0]));'),
    **{pc: (0x8C62040C, 'set32(c.r[2],gridWrecked(c.r[3].w[0]));')
       for pc in (0x18D198,0x18D930,0x18ECF8,0x18EF28,0x18F2B0,0x18FE94,
                  0x192108,0x1921BC,0x192260,0x1922A0)},
    0x18F4D8: (0x8C50001C, 'if(auto gate=gridGate(c.r[2].w[0])){{set32(c.r[16],ld32(c.r[2].w[0]+28));set32(c.r[4],c.r[18].w[0]);set32(c.r[2],gate-1);c.pc=gate==1?0x18f534:0x18f4e4;{redirect}}}{original}'),
    0x18D15C: (0x8E6200E0, 'if(auto target=gridTarget(c.r[19].w[0])){{set32(c.r[2],target);c.pc=target==1?0x18d694:0x18d678;{redirect}}}{original}'),
    # 141028 handles the AI component. Record its request after the
    # host's eligibility checks. Guests use the same native button path
    # with s2 already pointing to the racer's clash controller.
    0x14108C: (0x8C50001C, 'if(auto gate=gridCpuClash(c.r[2].w[0],0)){{c.pc=gate==1?0x1410e8:0x141134;{redirect}}}{original}'),
    0x1410DC: (0x8E820014, 'if(ld32(c.r[20].w[0]+20))gridCpuClash(ld32(c.r[18].w[0]+56),1);{original}'),
    # Resolve the approach distance and team actions on the same tick.
    0x18D9D8: (0x269600F0, 'if(auto event=gridTransition(c.r[20].w[0],0)){{set32(c.r[22],c.r[20].w[0]+0xf0);c.pc=event==9?0x18da00:0x18daec;{redirect}}}{original}'),
    0x18DADC: (0x24030003, 'gridTransition(c.r[20].w[0],9);{original}'),
    0x18EF10: (0x8E0200E0, 'if(auto event=gridTransition(c.r[16].w[0],0)){{set32(c.r[2],1);set32(c.r[3],event-5);c.pc=event>=10&&event<=12?0x18ef58:0x18ef60;{redirect}}}{original}'),
    0x18EF5C: (0xAE030008, 'gridTransition(c.r[16].w[0],5+c.r[3].w[0]);{original}'),
    0x18D678: (0x0260282D, 'gridClaim(c.r[19].w[0],c.r[2].w[0]);{original}'),
    0x198B60: (0x27BDFFA0, 'if(gridInput(c.r[5].w[0],c.r[6].w[0],c.f[0])){{c.pc=c.r[31].w[0];{redirect}}}{original}'),
    0x1D3D60: (0x27BDFF60, 'if(cttr::waitForMenuField(c,g_ram)){unwind}gridTick(c.r[4].w[0],c.r[31].w[0]);{original}'),
    0x1D3D98: (0x00448023, 'set32(c.r[16],gridStep?(gridStep+500)/1000:c.r[2].w[0]-c.r[4].w[0]);'),
    0x1D3DC0: (0x8E350130, '{original}if(gridStep)set32(c.r[19],gridStep);'),
    # Both phases of a racer's controller update must switch together.
    **{pc: (0x27BDFFF0, 'if(gridStep)set32(c.r[4],gridAutopilot(c.r[4].w[0]));{original}')
       for pc in (0x1FF4D8,0x1FF510)},
    0x23E8DC: (0x8C82008C, 'set32(c.r[2],gridLocal(c.r[31].w[0])?1:ld32(c.r[4].w[0]+0x8c));'),
    0x23E994: (0x8C8200A4, 'set32(c.r[2],gridController(c.r[4].w[0],ld32(c.r[4].w[0]+0xa4),c.r[31].w[0]));'),
    # Continue as soon as the save scan finishes. Skip only its success
    # dialog, leaving the error and retry paths intact.
    0x1FB110: (0x2C4207D1, 'c.r[2].sd[0]=0;'),
    0x1FB274: (0x8E45009C, 'c.pc=0x1fb3cc;{redirect}'),
    0x1FB2F4: (0x2C4203E9, 'c.r[2].sd[0]=0;'),
    # First-save tutorial only. State 7 still runs the normal new-game
    # initialization and save once it sees that no dialog is open.
    0x1FECA0: (0x27BDFF80, 'if(c.r[31].w[0]==0x2664fc){{c.pc=0x2664fc;{redirect}}}{original}'),
    0x21B054: (0xC66D01DC, 'cttr::input::orbit.apply(g_ram,c.r[19].w[0],c.f[0]);{original}'),
    0x21C5F8: (0xC64D01D0, 'c.f[13]=cttr::input::orbit.damping(c.r[18].w[0],ld32(c.r[18].w[0]+0x1d0));'),
    0x21C604: (0xC64D01D0, 'c.f[13]=cttr::input::orbit.damping(c.r[18].w[0],ld32(c.r[18].w[0]+0x1d0));'),
    0x233CB4: (0x7BB10070, 'if(cttr::pause::beginMoveSound(c,g_ram)){redirect}{original}'),
    0x23DA68: (0x8C8600C0, 'cttr::restoreSceneHud(g_ram,c.r[4].w[0],c.r[5].w[0]);{original}'),
    # Back from the file list exits the screen. The intermediate device
    # picker stays hidden and follows its normal select path once ready.
    0x265358: (0x27BDFF80, 'if(cttr::saves::leaveFiles(c,g_ram)){redirect}{original}'),
    0x2653E8: (0x00501025, ''),  # keep the picker group invisible
    0x26591C: (0x0040982D, 'if(cttr::saves::selectFiles(c,g_ram)){redirect}{original}'),
    0x2C5D88: (0x4600B005, 'cttr::input::turretMouse.apply(g_ram,c.r[19].w[0],c.f[22],false);{original}'),
    0x2C63E8: (0xC60000DC, 'c.f[0]=cttr::input::turretMouse.pitchTest(g_ram,c.r[16].w[0],ld32(c.r[16].w[0]+0xdc));'),
    # Weapon type 1 uses a ground marker, not elevation. Its second
    # update reads the vertical stick again and subtracts a range delta.
    0x2C6540: (0xC6010034, 'if(c.r[2].w[0]!=1)cttr::input::turretMouse.apply(g_ram,c.r[16].w[0],c.f[20],true);{original}'),
    0x2CBF38: (0x460018C1, 'cttr::input::turretMouse.apply(g_ram,c.r[3].w[0],c.f[0],true,true);{original}'),
    # Static prop fade bands and the selected single/multiplayer software cutoff.
    0x24738C: (0xC64C5444, 'c.f[12]=cttr::raceDistance(ld32(c.r[18].w[0]+0x5444));'),
    0x259970: (0xDFBF0000, 'c.f[0]=cttr::raceDistance(c.f[0]);{original}'),
    # Pure3D shadow mesh setup, before generating the clipped winding mask.
    0x3657DC: (0xC620006C, 'c.f[0]=cttr::contactDepth(ld32(c.r[17].w[0]+0x6c),ld32(c.r[17].w[0]));'),
    0x365D90: (0xC640006C, 'c.f[0]=cttr::contactDepth(ld32(c.r[18].w[0]+0x6c),ld32(c.r[18].w[0]));'),
    0x2D919C: (0x3C013F80, 'c.r[1].sd[0]=cttr::camera(0x2D919Cu,c.r[18].w[0],c.f[21]);'),
    0x2D91C0: (0x3C013F80, 'c.r[1].sd[0]=cttr::camera(0x2D91C0u,c.r[18].w[0],c.f[21]);'),
    0x2D9AC8: (0x46000346, 'c.f[13]=cttr::cameraAspect(c.f[0]);'),
    0x2DABB0: (0x46000306, 'c.f[12]=cttr::input::orbit.lens(c.f[0]);'),
    0x2F1A00: (0x44040000, 'cttr::mirrorVisibility(c.f[1],c.f[0]);{original}'),
    0x2F25E0: (0xC60E0010, 'c.f[14]=ld32(c.r[16].w[0]+16);cttr::frontLens(g_ram,c.f[13],c.f[14],c.f[15]);'),
    # Keep the Multiplayer board, hiding its monitor sprites only inside the lobby.
    0x30BB90: (0x27BDFFD0, 'if(cttr::board::hideDiagram(g_ram,c.r[4].w[0])){{c.pc=c.r[31].w[0];{redirect}}}{original}'),
    # Before the native text widget checks its optional transform.
    0x30C4D4: (0x8E22006C, 'cttr::prompts::draw.begin(g_ram,c.r[17].w[0]);{original}'),
    0x30C6F0: (0x7BB00040, 'if(cttr::prompts::draw.rows.next(c,g_ram,cttr::prompts::draw.edit)){redirect}{original}'),
    0x30C704: (0xC7B50058, 'cttr::prompts::draw.end(g_ram);{original}'),
    0x458CE0: (0x2442FFFF, 'cttr::movie::playback(c.r[2].w[0],c.r[3].w[0]);{original}'),
}


def u32(data, offset):
    return struct.unpack_from('<I', data, offset)[0]


def executable(path):
    with path.open('rb') as disc:
        disc.seek(16*2048)
        volume = disc.read(2048)
        if volume[:6] != b'\x01CD001':
            raise ValueError('Expected an ISO9660 disc')
        disc.seek(u32(volume,158)*2048)
        root = disc.read(min(u32(volume,166),1 << 20))
        at = 0
        while at < len(root):
            size = root[at]
            if not size:
                at = (at//2048+1)*2048
                continue
            if size < 34 or at+size > len(root):
                raise ValueError('Bad root directory')
            if root[at+33:at+33+root[at+32]] == b'SLUS_211.91;1':
                disc.seek(u32(root,at+2)*2048)
                return disc.read(min(u32(root,at+10),16 << 20))
            at += size
    raise ValueError('Missing SLUS_211.91')


def read_program(elf):
    # This title has one RWX segment. Its .vutext and data are not EE code.
    if (len(elf) < 52 or elf[:7] != b'\x7fELF\x01\x01\x01' or
            u32(elf, 16) != 0x80002 or u32(elf, 24) != BASE + 8):
        raise ValueError('Unexpected CTTR executable')
    ph, sh = u32(elf, 28), u32(elf, 32)
    if ph+32 > len(elf) or sh+80 > len(elf) or u32(elf, 46) != (17 << 16 | 40):
        raise ValueError('Unexpected CTTR ELF tables')
    kind, offset, base, _, length, _, flags, _ = struct.unpack_from('<8I', elf, ph)
    section = struct.unpack_from('<5I', elf, sh+40+4)
    if (kind != 1 or base != BASE or not flags & 1 or length % 4 or
            offset+length > len(elf) or length < TEXT_SIZE or
            section != (1, 6, BASE, offset, TEXT_SIZE)):
        raise ValueError('Unexpected CTTR .text layout')
    return struct.unpack_from(f'<{length//4}I', elf, offset)


def signed(word):
    return ((word & 65535) ^ 32768) - 32768


def transfer(word, pc):
    """Return kind, destination, condition and annul-on-false for a delayed transfer."""
    op, rs, rt = word >> 26, word >> 21 & 31, word >> 16 & 31
    if op in (2, 3):
        return ('call' if op == 3 else 'jump', (word & 0x3ffffff)*4, None, False)
    if not op and word & 63 in (8, 9):
        return ('jalr' if word & 1 else 'jr', None, None, False)
    target = pc + 4 + 4*signed(word)
    if op in (4, 5, 6, 7, 20, 21, 22, 23):
        a = register(rs)
        if op & 2:
            test = f'std::int64_t({a}){">" if op & 1 else "<="}0'
        else:
            test = f'{a}{"!=" if op & 1 else "=="}{register(rt)}'
        return 'jump', target, test, op >= 20
    if op == 1 and rt < 4:
        return 'jump', target, f'std::int64_t({register(rs)}){">=" if rt & 1 else "<"}0', rt >= 2
    if op in (16, 17, 18) and rs == 8 and rt < 4:
        test = ('cpcond0(c)', '(c.fcr31&kFpuCondition)', 'vu0_busy(c)')[op-16]
        return 'jump', target, test if rt & 1 else '!'+test, rt >= 2
    return None


def labels(words, end):
    # Include absolute function pointers, split addresses and the starts of
    # functions following return padding, for callbacks and jump tables.
    entries = set(range(BASE, end, PAGE)) | {BASE+8, 0x30C4B8}  # next Multiplayer text row
    entries.update(w for w in words if BASE <= w < end and not w & 3)
    for i in range((end-BASE)//4):
        pc, w = BASE + 4*i, words[i]
        branch = transfer(w, pc)
        if branch:
            entries.add(pc+8)
            if branch[1] is not None:
                entries.add(branch[1])
            if w == JR_RA:
                j = i+2
                while BASE + j*4 < end and not words[j]:
                    j += 1
                entries.add(BASE+j*4)
        elif w & 0xfc00003f == 12 or w == ERET:
            entries.add(pc+4)
        elif w >> 26 == 15 and 0x10 <= (w & 65535) <= 0x51:
            r = w >> 16 & 31
            high = (w & 65535) << 16
            for other in words[i+1:i+9]:
                if other >> 21 & 31 == r and other >> 26 in (9, 13, 25):
                    entries.add(high + (other & 65535 if other >> 26 == 13 else signed(other)))
    return {pc for pc in entries if BASE <= pc < end and not pc & 3}


def plain(word, pc):
    code = emit(word, pc)
    if code is None:
        raise ValueError(f'Unsupported instruction at {pc:08X} ({word:08X})')
    if pc in HOOKS:
        expected, hook = HOOKS[pc]
        if word != expected:
            raise ValueError(f'Unexpected instruction at PC hook {pc:08X}')
        return hook.format(original=code, redirect='return;', unwind=f'{{c.pc={pc}u|kUnwind;return;}}')
    return code


def leave(target, base, limit):
    if base <= target < limit:
        return f'goto L{target};'
    return f'[[clang::musttail]] return enter(c,{target}u,depth);'


def resume(pc, base, limit):
    # A syscall or callee may publish new code with FlushCache, including
    # code on the page containing the continuation.
    if base <= pc < limit:
        return (f'if(!game.lookup({pc}u)) [[unlikely]] '
                f'{{[[clang::musttail]] return enter(c,{pc}u,depth);}}')
    return ''


def delayed(pc, word, branch, slot, base, limit):
    kind, target, test, likely = branch
    ret = pc + 8
    if kind == 'jump':
        jump = leave(target, base, limit)
        if target <= pc:
            jump = (f'if(c.budget<0 && preempt(c)){{c.pc={target}u|kUnwind;return;}}'
                    + resume(target, base, limit) + jump)
        if test is None:
            return slot + jump
        if likely:
            return f'if({test}){{{slot}{jump}}}'
        return f'const bool take=({test});{slot}if(take){{{jump}}}'
    # Capture the target before either the link or the delay slot changes it.
    code = ''
    if target is None:
        rs = word >> 21 & 31
        code = f'const Address dst={register(rs,"w")};'
        if kind == 'jr':
            tail = 'return;' if rs == 31 else '[[clang::musttail]] return dispatch(c,0u,depth);'
            return code + slot + 'c.pc=dst;' + tail
    link = 31 if kind == 'call' else word >> 11 & 31
    if link:
        code += f'set32(c.r[{link}],{ret}u);'
    code += slot
    if kind == 'call':
        code += f'if(depth>=kMaxDepth){{c.pc={target}u;return;}}enter(c,{target}u,depth+1u);'
    else:
        code += 'call(c,dst,depth+1u);'
    return code + f'if(c.pc!={ret}u) [[unlikely]] return;' + resume(ret, base, limit)


def page_source(words, entries, base, end, disc_backed=False):
    limit = min(base+PAGE, end)
    start = (base-BASE)//4
    ids = [0]*(PAGE//4)
    lines = ['#include "guest.hpp"', '#include "ee_mmi.hpp"', 'namespace cttr::recomp {', 'using namespace cttr::machine;',
             'static void run(Cpu& c,Address id,Address depth){', 'switch(id){']
    if any(base <= pc < limit+4 for pc in HOOKS):
        lines.insert(1, '#include "../native/camera.hpp"')
    count = 0
    for pc in range(base, limit, 4):
        if pc in entries:
            count += 1
            ids[(pc-base)//4] = count
            lines.append(f'case {count}:goto L{pc};')
    lines.append(f'default:bad_entry(c,{base}u);return;}}')
    pc, pending, guard_end = base, 0, limit
    while pc < limit:
        if pc in entries:
            if pending:
                lines.append(f'c.budget-={pending};')
                pending = 0
            lines.append(f'L{pc}:')
        i = (pc-BASE)//4
        w = words[i]
        branch = transfer(w, pc)
        if branch:
            if pc+8 > end:
                raise ValueError('Missing final delay slot')
            guard_end = max(guard_end, pc+8)
            slot = plain(words[i+1], pc+4)
            lines.append(f'c.budget-={pending+2};')
            lines.append('{' + delayed(pc, w, branch, slot, base, limit) + '}')
            pending = 0
            # A slot can also be the destination of a different transfer.
            # Only that separate entry executes it as an ordinary instruction.
            if pc+4 in entries:
                lines.append(leave(pc+8, base, limit))
                pc += 4
            else:
                pc += 8
            continue
        if w & 0xfc00003f == 12 or w == ERET:
            if pending:
                lines.append(f'c.budget-={pending};')
            pending = 0
            if w == ERET:
                lines.append('c.pc=eret(c);[[clang::musttail]] return dispatch(c,0u,depth);')
            else:
                lines.append(f'c.pc={pc+4}u;syscall(c,{pc}u);if(c.pc!={pc+4}u)return;--c.budget;')
                lines.append(resume(pc+4, base, limit))
        else:
            code = plain(w, pc)
            if code:
                lines.append(code)
            pending += 1
        pc += 4
    if pending:
        lines.append(f'c.budget-={pending};')
    lines.extend([leave(pc, base, limit), '}'])
    original = words[start:(guard_end-BASE)//4]
    if disc_backed:
        lines.insert(1, '#include "disc_input.hpp"')
        lines.append(f'static constexpr auto original=std::span<const Address>(cttr::disc_words).subspan({start},{len(original)});')
    else:
        lines.append('static constexpr Address original[]={' + ','.join(f'{x}u' for x in original) + '};')
    lines.append('static constexpr std::uint16_t ids[]={' + ','.join(map(str, ids)) + '};')
    lines.append(f'extern const Page page_{base}={{{base}u,run,ids,original}};')
    return '\n'.join(lines) + '\n}\n'


def save(path, text):
    content = text.encode('ascii')
    if not path.exists() or path.read_bytes() != content:
        path.write_bytes(content)


def translate(elf, folder, disc_backed=False):
    words = read_program(elf)
    end = BASE + TEXT_SIZE
    entries = labels(words, end)
    folder.mkdir(parents=True, exist_ok=True)
    table = ['#include "program.hpp"', 'using namespace cttr::recomp;', 'namespace cttr::recomp {']
    names = []
    for index, base in enumerate(range(BASE, end, PAGE)):
        save(folder/f'ee_{index}.cpp', page_source(words, entries, base, end, disc_backed))
        names.append(f'page_{base}')
        table.append(f'extern const Page page_{base};')
    table.extend(['}', 'void register_generated_code(){', 'static const Page pages[]={',
                  ',\n'.join(names), '};', 'register_pages(pages);', '}'])
    save(folder/'program_table.cpp', '\n'.join(table)+'\n')
    print(f'CTTR translated {TEXT_SIZE//4} EE words, {len(entries)} entries, {len(names)} pages')


if __name__ == '__main__':
    translate(executable(Path(sys.argv[1])), Path(sys.argv[2]))
