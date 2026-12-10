import re
import sys

sys.path.insert(0, r'C:\Users\loli\Documents\Проект по умолчанию\scripts')
from qemu01 import Monitor, parse_xp


def words(mon, addr, n):
    text = mon.cmd(f'xp /{n}xw {addr:#x}')
    out = []
    for line in text.splitlines():
        m = re.match(r'^[0-9a-fA-F]+: (.*)$', line.strip())
        if m:
            for tok in m.group(1).split():
                if tok.startswith('0x'):
                    out.append(int(tok, 16))
    return out


mon = Monitor()
stack = words(mon, 0x7fff80, 96)
print('stack words:', len(stack))
seen = set()
for w in stack:
    if 0x1000 <= w < 0x1c000 and w not in seen:
        seen.add(w)
        raw = parse_xp(mon.cmd(f'xp /64xb {w:#x}'))
        s = ''.join(chr(b) if 32 <= b < 127 else '.' for b in raw)
        if sum(1 for b in raw if 32 <= b < 127) >= 4:
            print(f'{w:#08x}: {s}')
mon.close()
