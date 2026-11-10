"""Verify character hook addresses against the owner's stock USA ROM."""
import argparse
from pathlib import Path
import sys
import zlib

ROOT = Path(__file__).resolve().parent.parent
BEGIN = '# BEGIN Proto Man hook sites (tools/proto_hook_sites.py)'
END = '# END Proto Man hook sites'
SITES = [
    ('damage-enemy', 0xE5A1, 15, 'STA player HP after enemy damage subtraction'),
    ('damage-boss', 0xA571, 11, 'STA player HP after boss damage subtraction'),
    ('recoil', 0xD361, 15, 'after native horizontal hurt velocity is stored'),
    ('shot-limit', 0xDA72, 15, 'buster object allocation after the shoot press test'),
    ('muzzle', 0xDA8A, 15, 'after native buster creation, before firing animation'),
    ('shield', 0xE55A, 15, 'enemy contact routine entry: shield precedes body collision'),
    ('reflect-enemy',0xE645,15,'selected weapon dispatch: reflected shots use buster damage'),
    ('reflect-boss',0xA5F4,11,'boss weapon dispatch in bank 0B'),
    ('drop-created',0xF2B5,15,'native enemy drop completed, Y is its allocated slot minus 16'),
    ('object-created',0xD77C,15,'native object initialization clears reused drop ownership'),
]

def content(rom):
    blocks = []
    for name, address, bank, comment in SITES:
        offset = 16 + bank * 0x4000 + (address & 0x3fff)
        crc = zlib.crc32(rom[offset:offset+8]) & 0xffffffff
        blocks.append(f'[[mod_function_hook]]\nid = "mm2.proto.{name}" # {comment}\n'
                      f'addr = 0x{address:04X}\nlength = 8\ncrc32 = 0x{crc:08X}\n')
    return BEGIN + '\n' + '\n'.join(blocks) + END + '\n'

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--write', action='store_true')
    ap.add_argument('--rom',default=str(ROOT/'Mega Man 2 (USA).nes'))
    args = ap.parse_args()
    path = ROOT / 'game.toml'
    old = path.read_text()
    blocks = content(Path(args.rom).read_bytes())
    if BEGIN in old:
        head, rest = old.split(BEGIN, 1)
        tail = rest.split(END, 1)[1].lstrip('\n')
        new = head.rstrip() + '\n\n' + blocks + ('\n' + tail if tail else '')
    else:
        new = old.rstrip() + '\n\n' + blocks
    if args.check:
        return 0 if new == old else 1
    if args.write:
        path.write_text(new,newline='\n')
    else:
        print(blocks)
    return 0

if __name__ == '__main__':
    sys.exit(main())
