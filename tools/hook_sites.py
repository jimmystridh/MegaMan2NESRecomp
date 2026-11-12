"""The widescreen mod's hook sites (game.toml [[mod_function_hook]]).

A site is an instruction boundary in the fixed bank ($C000-$FFFF) or in
bank $0E ($8000-$BFFF, switched in for the whole of gameplay); its content key
(length 8 + CRC32 of those 8 ROM bytes) means the hook fires only where that
code is mapped.  The addresses come from the lsmmega/mm2 disassembly, built to
labels (the fixed bank and bank $0E assemble to the retail bytes); a ROM whose
bytes differ simply never fires the hook.

  python tools/hook_sites.py            print the game.toml blocks
  python tools/hook_sites.py --check    verify game.toml against the ROM
"""
import argparse
import re
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ROM = ROOT / 'Mega Man 2 (USA).nes'

# (id, address, routine / what the site is for)
SITES = [
    ('mm2.widescreen.sprites-init', 0xCC6C, '_init_sprites: a new OAM page is built (reset the wide sprite list)'),
    ('mm2.widescreen.sprites', 0xCC77, '_sprites: a gameplay frame draws its objects (scene gate)'),
    ('mm2.widescreen.object-begin', 0xCE69, '_object_common: object slot X is drawn, X = slot'),
    ('mm2.widescreen.part', 0xCECE, '_object_common: A = the part offset, X = OAM index (tile, y, attribute stored)'),
    ('mm2.widescreen.part-emit', 0xCEE2, '_object_common: the part is emitted into OAM slot X/4'),
    ('mm2.widescreen.part-join', 0xCEED, '_object_common: after a part (emitted or hidden): restore what the part hook changed'),
    ('mm2.widescreen.hud-bar', 0xCFA8, '_draw_bar_tile: seven HUD sprites from OAM index X'),
    ('mm2.widescreen.draw-max', 0xCEF7, '_draw_max: the 64th OAM slot was written, the sprite loop stops (flicker: the objects after it are not drawn)'),
    ('mm2.widescreen.sprites-done', 0xCCE5, '_draw_sprites_done: the game has built its OAM page ($06 = next free index)'),
    ('mm2.widescreen.oam-dma', 0xD019, 'nmi: STA OAM_DMA, the OAM page is final (latch the wide list)'),
    ('mm2.widescreen.find-objects', 0xD670, '_find_objects: spawn window computed in $08-$0B (widen it)'),
    ('mm2.coop.find-objects', 0xD658, 'co-op authored activation before the stage-bank switch'),
    ('mm2.coop.fish-palette', 0x998D, 'retain regional large-fish background palette updates'),
    ('mm2.coop.block-screen', 0xCBBD, 'appearing-block match must belong to the query world page'),
    ('mm2.coop.enemies-loop', 0x925B, 'native actor processing epoch'),
    ('mm2.coop.world-clean', 0x9220, 'native transition cleanup also clears overflow children'),
    ('mm2.coop.world-allocate', 0xDA43, 'preserve anonymous Copipi when the native pool fills'),
    ('mm2.coop.world-count', 0x96CF, 'count overflow Copipi in native generator limits'),
    ('mm2.game.metal-springer-floor', 0xB01B, 'correct the last two Metal Man Springer placements before movement'),
    ('mm2.widescreen.init-checkpoint', 0xC4CD, '_init_checkpoint: a stage start or respawn redraws the screens (forget the remembered terrain)'),
    # a hook runs BEFORE its instruction: these two are the LDY/LDA after `STA $2F`, so $2E/$2F are final
    ('mm2.widescreen.enemy-a', 0x9283, '_run_enemies_ai: after STA $2F, slot X is about to dispatch ($2E/$2F computed from the camera)'),
    ('mm2.widescreen.enemy-b', 0x92BA, '_run_enemies_ai (time stopper loop): after STA $2F, slot X is about to dispatch'),
    ('mm2.widescreen.enemy-next-a', 0x9299, '_run_enemies_ai: the handler returned, next slot'),
    ('mm2.widescreen.enemy-next-b', 0x92E7, '_run_enemies_ai (time stopper loop): the handler returned, next slot'),
    ('mm2.widescreen.enemy-dispatch-a', 0x9296, '_run_enemies_ai: jmp ($0008) into the handler (a frozen preview gets an RTS)'),
    ('mm2.widescreen.enemy-dispatch-b', 0x92D5, '_run_enemies_ai (time stopper loop): jmp ($0008)'),
    ('mm2.widescreen.enemy-dispatch-c', 0x92E4, '_run_enemies_ai (time stopper loop): jmp ($0008)'),
    ('mm2.widescreen.zone-remove', 0x9652, 'zone marker: "remove every object of type $00" (protect objects the original window creates later)'),
    ('mm2.widescreen.zone-remove-end', 0x9666, 'zone marker: the removal loop is done (restore the protected types)'),
    ('mm2.widescreen.stand-a', 0x8D23, '_check_stand_object: a platform (slot $10+X) is about to be compared with Mega Man'),
    ('mm2.widescreen.stand-b', 0x8D2B, '_check_stand_object: the platform X is read; restore the camera'),
    ('mm2.widescreen.stand-c', 0x8D8A, '_check_stand_object: an Item-1/2/3 platform (weapon slot 2+X) is about to be compared with Mega Man'),
    ('mm2.widescreen.stand-d', 0x8D92, '_check_stand_object: the Item platform X is read; restore the camera'),
    ('mm2.widescreen.scene-on', 0x80AB, '_continue_stage_regular: a stage starts (the scene is a stage until a scene below is entered)'),
    ('mm2.widescreen.scene-stage-select', 0x8000, 'bank $0D jump table: stage select', 0x0D),
    ('mm2.widescreen.scene-menu', 0x8003, 'bank $0D jump table: pause menu', 0x0D),
    ('mm2.widescreen.scene-castle', 0x8006, 'bank $0D jump table: Wily castle', 0x0D),
    ('mm2.widescreen.scene-intro', 0x8009, 'bank $0D jump table: title/intro', 0x0D),
    ('mm2.widescreen.scene-game-over', 0x800C, 'bank $0D jump table: game over', 0x0D),
    ('mm2.widescreen.scene-ending', 0x800F, 'bank $0D jump table: ending', 0x0D),
    ('mm2.widescreen.scene-get-weapon', 0x8012, 'bank $0D jump table: weapon get', 0x0D),
    ('mm2.widescreen.scene-staff-roll', 0x8603, 'bank $09 jump table: staff roll', 0x09),
    ('mm2.widescreen.scene-credit-init', 0x8606, 'bank $09 jump table: credits init', 0x09),
    ('mm2.widescreen.scene-credit', 0x8609, 'bank $09 jump table: credits', 0x09),
    ('mm2.widescreen.mover-l', 0xEF43, '_run_check_object_vertical_bool_oob_move: the moving-left on-screen test begins (SEC, LDA x,X, SBC $1F)'),
    ('mm2.widescreen.mover-l-end', 0xEF52, '_run_check_object_vertical_bool_oob_move: past the left test BNE (restore the camera)'),
    ('mm2.widescreen.mover-r', 0xEF75, '_run_check_object_vertical_bool_oob_move: the moving-right on-screen test begins'),
    ('mm2.widescreen.mover-r-end', 0xEF84, '_run_check_object_vertical_bool_oob_move: past the right test BNE (restore the camera)'),
    ('mm2.widescreen.slot-full', 0xDA4D, '_check_object: no free enemy slot (an entry is lost)'),
    ('mm2.widescreen.weapon-a', 0xDCDD, '_run_weapons_trajectory: a plain weapon (slot X) is about to move'),
    ('mm2.widescreen.weapon-b', 0xDCF7, '_run_weapons_trajectory: a weapon with a trajectory handler (slot X) is about to dispatch'),
    ('mm2.widescreen.weapon-next', 0xDCE9, '_run_weapons_trajectory: the weapon returned, next slot'),
]


def prg_offset(addr, bank=None):
    if addr >= 0xC000:
        return 0x10 + 0x0F * 0x4000 + (addr - 0xC000)
    return 0x10 + (0x0E if bank is None else bank) * 0x4000 + (addr - 0x8000)


def key(rom, addr, bank=None):
    o = prg_offset(addr, bank)
    b = rom[o:o + 8]
    return b, zlib.crc32(b) & 0xFFFFFFFF


def block(rom, ident, addr, what, bank=None):
    _, crc = key(rom, addr, bank)
    return (f'[[mod_function_hook]]\nid = "{ident}"   # {what}\naddr = 0x{addr:04X}\nlength = 8\n'
            f'crc32 = 0x{crc:08X}\n')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--rom', default=str(ROM))
    a = ap.parse_args()
    rom = Path(a.rom).read_bytes()
    if not a.check:
        print('\n'.join(block(rom, *s) for s in SITES))
        return 0
    toml = (ROOT / 'game.toml').read_text()
    bad = 0
    for ident, addr, what, *bank in SITES:
        bank = bank[0] if bank else None
        m = re.search(r'id = "%s".*?addr = 0x([0-9A-Fa-f]+).*?crc32 = 0x([0-9A-Fa-f]+)' % re.escape(ident), toml, re.S)
        _, crc = key(rom, addr, bank)
        if not m or int(m.group(1), 16) != addr or int(m.group(2), 16) != crc:
            print(f'MISMATCH {ident}: game.toml {m.groups() if m else None}, ROM {addr:04X} {crc:08X}')
            bad += 1
    print('hook sites ok' if not bad else f'{bad} mismatched')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
