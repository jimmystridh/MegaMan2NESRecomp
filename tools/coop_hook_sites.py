"""Verify opt-in co-op lifecycle hooks against the supplied USA ROM."""
import argparse
from pathlib import Path
import sys
import zlib

ROOT=Path(__file__).resolve().parent.parent
BEGIN='# BEGIN co-op hook sites (tools/coop_hook_sites.py)'
END='# END co-op hook sites'
SITES=[('death',0xC10B,15,'native blocking death entry'),
       ('restart',0x80AB,14,'native stage retry initialization'),
       ('boss-contact',0xA52D,11,'shared boss contact against personal players'),
       ('weapon-enemy',0xE5EC,15,'personal weapons against the shared enemy'),
       ('weapon-boss',0xA59D,11,'personal weapons against the shared boss'),
       ('pickup',0x82D5,14,'nonblocking ordinary pickup amounts and caps'),
       ('scroll-start',0x8EDD,14,'native section transition toward the previous run'),
       ('scroll-end',0x8F39,14,'native section transition toward the next run'),
       ('boss-ai-begin',0xC5A9,15,'project a living combat target for the shared boss AI'),
       ('boss-ai-end',0xC5BA,15,'restore the controller owner before stage progression'),
       ('metal-shot-input',0x8B38,11,'Metal Man tests the fresh shot input before his native jump branch')]

def content(rom):
    assert zlib.crc32(rom[16:])==0x0FCFC04D,'Expected stock USA payload'
    blocks=[]
    for name,address,bank,comment in SITES:
        offset=16+bank*0x4000+(address&0x3FFF)
        crc=zlib.crc32(rom[offset:offset+8])&0xFFFFFFFF
        blocks.append(f'[[mod_function_hook]]\nid = "mm2.coop.{name}" # {comment}\n'
                      f'addr = 0x{address:04X}\nlength = 8\ncrc32 = 0x{crc:08X}\n')
    return BEGIN+'\n'+'\n'.join(blocks)+END+'\n'

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('--rom',default=str(ROOT/'Mega Man 2 (USA).nes'))
    ap.add_argument('--check',action='store_true')
    ap.add_argument('--write',action='store_true')
    args=ap.parse_args();path=ROOT/'game.toml';old=path.read_text();blocks=content(Path(args.rom).read_bytes())
    if BEGIN in old:
        head,rest=old.split(BEGIN,1);tail=rest.split(END,1)[1].lstrip('\n')
        new=head.rstrip()+'\n\n'+blocks+('\n'+tail if tail else '')
    else:new=old.rstrip()+'\n\n'+blocks
    if args.check:return 0 if new==old else 1
    if args.write:path.write_text(new,newline='\n')
    else:print(blocks)
    return 0

if __name__=='__main__':sys.exit(main())
