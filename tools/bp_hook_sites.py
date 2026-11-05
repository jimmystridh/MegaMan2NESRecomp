"""The Mega Man 4 backports' hook sites (game.toml [[mod_function_hook]]).

A site is an instruction boundary in the fixed bank ($C000-$FFFF) or in bank
$0E ($8000-$BFFF, switched in for all of gameplay); its content key (length 8
+ CRC32 of those 8 ROM bytes) means the hook fires only where that code is
mapped.  Addresses come from the lsmmega/mm2 disassembly.  The blocks live
between the BEGIN/END markers in game.toml (the widescreen mod keeps its own
blocks elsewhere in the file, so the two merge as a union).

  python tools/bp_hook_sites.py            print the blocks
  python tools/bp_hook_sites.py --write    rewrite the marked region of game.toml
  python tools/bp_hook_sites.py --check    verify game.toml against the ROM
"""
import argparse
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ROM = ROOT / 'Mega Man 2 (USA).nes'
BEGIN = '# BEGIN mm4 backports hook sites (tools/bp_hook_sites.py)'
END = '# END mm4 backports hook sites'

# (id, address, what the site is for)
SITES = [
    ('mm2.bp.dispatch', 0x84F9, '_run_megaman: status dispatch (LDX zmegaman_status)'),
    ('mm2.bp.after-run', 0x823C, 'main loop: after JSR _run_megaman (JSR _run_weapons_trajectory)'),
    ('mm2.bp.object-begin', 0xCE69, '_object_common: an object is about to be drawn ($2B = its slot)'),
    ('mm2.bp.sprites-done', 0xCCE5, '_draw_sprites_done: OAM is built ($06 = next free index)'),
    ('mm2.bp.contact', 0xE58A, '_object_hit: CMP weapon_collision_ycoord,Y with A = |Mega Man y - enemy y|'),
]


def prg_offset(addr):
    if addr >= 0xC000:
        return 0x10 + 0x0F * 0x4000 + (addr - 0xC000)
    return 0x10 + 0x0E * 0x4000 + (addr - 0x8000)


def block(rom, ident, addr, what):
    o = prg_offset(addr)
    crc = zlib.crc32(rom[o:o + 8]) & 0xFFFFFFFF
    return (f'[[mod_function_hook]]\nid = "{ident}"   # {what}\naddr = 0x{addr:04X}\nlength = 8\n'
            f'crc32 = 0x{crc:08X}\n')


def blocks(rom):
    return BEGIN + '\n' + '\n'.join(block(rom, *s) for s in SITES) + END + '\n'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--write', action='store_true')
    ap.add_argument('--check', action='store_true')
    a = ap.parse_args()
    rom = ROM.read_bytes()
    text = blocks(rom)
    toml = ROOT / 'game.toml'
    cur = toml.read_text()
    if a.write or a.check:
        if BEGIN in cur:
            head, rest = cur.split(BEGIN, 1)
            tail = rest.split(END, 1)[1].lstrip('\n') if END in rest else ''
            new = head.rstrip('\n') + '\n\n' + text + ('\n' + tail if tail else '')
        else:
            new = cur.rstrip('\n') + '\n\n' + text
        if a.check:
            sys.exit(0 if new == cur else 1)
        toml.write_text(new)
        print(f'wrote {len(SITES)} sites')
    else:
        print(text)


main()
