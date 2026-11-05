"""Print the charged buster's damage on every Mega Man 2 enemy and boss, from the player's own Mega Man 2 ROM.

  python tools/bp_damage_table.py ["Mega Man 2 (USA).nes"] [--names MM2_DISASM_DIR]

Mega Man 4: lemon 1x, half 1x, full 3x the target's buster damage (the full shot goes on through what it kills);
Mega Man 2's tables hold exactly that per-target buster damage ($E998 enemies, $A942 bosses), so the mapping is the
table value times 1 / 1 / 3 (a 0 stays immune: the shot deflects).  Difficulty scaling applies afterwards, as it
does to Atomic Fire's own 3x.  Nothing here is stored in the repository; it reads the ROM you give it.
"""
import re
import sys
from pathlib import Path

args = [a for a in sys.argv[1:] if not a.startswith('--')]
rom_path = Path(args[0] if args else Path(__file__).resolve().parent.parent / 'Mega Man 2 (USA).nes')
names_dir = None
if '--names' in sys.argv:
    names_dir = Path(sys.argv[sys.argv.index('--names') + 1])
rom = rom_path.read_bytes()


def fixed(addr):
    return rom[0x10 + 0x0F * 0x4000 + addr - 0xC000]


def bank_b(addr):
    return rom[0x10 + 0x0B * 0x4000 + addr - 0x8000]


names, boss_names = {}, {}
if names_dir:
    t = (names_dir / 'home' / 'weapons_enemies_damage_table.asm').read_text().splitlines()
    for i, l in enumerate(t):
        if l.startswith('@mega_buster_damage_table'):
            k = 0
            for m in t[i + 1:]:
                mm = re.match(r'\s*\.BYTE \$[0-9A-Fa-f]+ ?;?(\w*)', m)
                if not mm:
                    break
                names[k] = mm.group(1)
                k += 1
            break
    b = (names_dir / 'engine' / 'weapons_bosses_damage.asm').read_text().splitlines()
    for i, l in enumerate(b):
        if l.startswith('@mega_buster_damage_table'):
            k = 0
            for m in b[i + 1:]:
                mm = re.match(r'\s*\.BYTE \$[0-9A-Fa-f]+ ?;?(\w*)', m)
                if not mm:
                    break
                boss_names[k] = mm.group(1)
                k += 1
            break

print('enemies (table $E998, indexed by object id):')
print(' id  name                          lemon  half  full')
for i in range(0x80):
    d = fixed(0xE998 + i)
    if i in names or d:
        print(f' {i:02X}  {names.get(i, ""):<28} {d:>5} {d:>5} {min(255, d * 3):>5}' + ('   (immune: deflects)' if d == 0 else ''))
print('bosses (table $A942, indexed by boss):')
for i in range(14):
    d = bank_b(0xA942 + i)
    print(f' {i:02X}  {boss_names.get(i, ""):<28} {d:>5} {d:>5} {min(255, d * 3):>5}' + ('   (immune/refill)' if d == 0 or d >= 0x80 else ''))
