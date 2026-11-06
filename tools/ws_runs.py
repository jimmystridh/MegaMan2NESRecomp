"""List every stage's scroll runs from the ROM (the table at $B400 of each stage bank).

A run is the screens one horizontal scroll covers (entry & $1F extra screens); its direction flag
says how the next run is entered (scroll_right $20 = a door, down $40, up $80, 0 = end of the set).
A run of one screen is a shaft, a door corridor stub or a boss arena: the map has no screen beside
it, so the wide view has nothing to show there (centered, black around).
usage: python tools/ws_runs.py [ROM]
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
NAMES = ['Heat Man / Wily 1', 'Air Man / Wily 2', 'Wood Man / Wily 3', 'Bubble Man / Wily 4',
         'Quick Man / Wily 5', 'Flash Man / Wily 6', 'Metal Man', 'Crash Man']
DIR = {0: 'end', 0x20: 'door ->', 0x40: 'down', 0x80: 'up'}


def runs(table, first_screen, start_index):
    out, idx, screen = [], start_index, first_screen
    while idx < len(table) and table[idx] != 0xFF:
        e = table[idx]
        n = (e & 0x1F) + 1
        out.append((idx, screen, screen + n - 1, DIR.get(e & 0xE0, hex(e & 0xE0))))
        screen += n
        idx += 1
        if (e & 0xE0) == 0:
            break
    return out, idx


def main():
    rom = Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / 'Mega Man 2 (USA).nes').read_bytes()[16:]
    total_single = total = 0
    for bank in range(8):
        table = rom[bank * 0x4000 + 0x3400:bank * 0x4000 + 0x3400 + 64]
        robot, nxt = runs(table, 0, 0)
        print(f'bank {bank}: {NAMES[bank]}')
        sets = [('robot master', robot)]
        if bank < 6:
            wily, _ = runs(table, 24, nxt)
            sets.append(('wily', wily))
        for label, rs in sets:
            for n, (idx, a, b, d) in enumerate(rs):
                # screens joined by door links ($20 flags) are side by side in the map
                l, r = a, b
                k = n
                while k > 0 and rs[k - 1][3] == 'door ->':
                    k -= 1
                    l = rs[k][1]
                k = n
                while k < len(rs) - 1 and rs[k][3] == 'door ->':
                    k += 1
                    r = rs[k][2]
                kind = 'wide run' if b > a else ('boss arena' if d == 'end' else 'shaft/corridor')
                wide = r - l + 1
                total += 1
                total_single += wide == 1
                note = '' if wide > 1 else '  <- nothing beside it in the map: centered, black margins'
                print(f'  {label:12s} #{idx:2d} screens {a:2d}-{b:2d} next: {d:8s} {kind:15s} view chain {l:2d}-{r:2d}{note}')
    print(f'{total_single} of {total} runs have nothing beside them in the map')


if __name__ == '__main__':
    main()
