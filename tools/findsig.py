"""Finds code of the Italian toy2_it.exe in another build (decomp/toy2_<dir>.exe) by its bytes, with absolute
addresses and relative call / jump targets as wildcards, and pairs the addresses each match uses.

Usage: python tools/findsig.py en <hex address> [instructions=24]
Prints every match in the other exe and, for the first one, each address of the Italian code next to the one the
other build has in its place (globals and call targets).
"""
import re
import struct
import sys
from pathlib import Path

import capstone

ROOT = Path(__file__).resolve().parent.parent


class Exe:
    def __init__(self, path):
        d = path.read_bytes()
        pe = struct.unpack_from('<I', d, 0x3C)[0]
        n = struct.unpack_from('<H', d, pe + 6)[0]
        opt = struct.unpack_from('<H', d, pe + 20)[0]
        self.base = struct.unpack_from('<I', d, pe + 24 + 28)[0]
        self.secs = [struct.unpack_from('<8sIIII', d, pe + 24 + opt + 40 * i) for i in range(n)]
        self.d = d
        name, vsize, vaddr, rsize, raw = self.secs[0]
        self.text_va, self.text = self.base + vaddr, d[raw:raw + rsize]

    def read(self, va, length):
        rva = va - self.base
        for _, vsize, vaddr, rsize, raw in self.secs:
            if vaddr <= rva < vaddr + max(vsize, rsize):
                off = rva - vaddr
                return self.d[raw + off: raw + min(rsize, off + length)]
        raise ValueError(f'{va:#x} not mapped')


def pattern(exe, va, count):
    """regex of `count` instructions at va, and the wildcards: (offset in the pattern, kind, italian value)"""
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = True
    out, holes, pos = b'', [], 0
    for i, ins in enumerate(md.disasm(exe.read(va, count * 16), va)):
        if i >= count:
            break
        b = bytes(ins.bytes)
        mask = [False] * len(b)
        rel = ins.group(capstone.x86.X86_GRP_CALL) or ins.group(capstone.x86.X86_GRP_JUMP)
        if rel and ins.operands and ins.operands[0].type == capstone.x86.X86_OP_IMM:
            size = 4 if len(b) >= 5 and b[0] in (0xE8, 0xE9, 0x0F) else 1
            for k in range(len(b) - size, len(b)):
                mask[k] = True
            if size == 4:
                holes.append((pos + len(b) - 4, 'rel', ins.operands[0].imm))
        else:
            for k in range(len(b) - 3):
                v = struct.unpack_from('<I', b, k)[0]
                if 0x400000 <= v < 0xE60000 and not any(mask[k:k + 4]):
                    for j in range(k, k + 4):
                        mask[j] = True
                    holes.append((pos + k, 'abs', v))
        for k, byte in enumerate(b):
            out += b'.' if mask[k] else re.escape(bytes([byte]))
        pos += len(b)
    return out, holes


def main():
    other = Exe(ROOT / 'decomp' / f'toy2_{sys.argv[1]}.exe')
    it = Exe(ROOT / 'decomp' / 'toy2_it.exe')
    va = int(sys.argv[2], 16)
    count = int(sys.argv[3]) if len(sys.argv) > 3 else 24
    pat, holes = pattern(it, va, count)
    found = [m.start() + other.text_va for m in re.finditer(pat, other.text, re.S)]
    print(f'{va:#x}: {len(found)} match(es): ' + ' '.join(f'{f:#x}' for f in found[:8]))
    if found:
        at = found[0]
        code = other.read(at, 512)
        for off, kind, v in holes:
            w = struct.unpack_from('<I', code, off)[0]
            if kind == 'rel':
                w = (at + off + 4 + w) & 0xFFFFFFFF
            print(f'  {kind} {v:#x} -> {w:#x}')


if __name__ == '__main__':
    main()
