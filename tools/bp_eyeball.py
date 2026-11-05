"""Package backports save states for a hands-on (windowed) check.

usage: bp_eyeball.py OUT_DIR MM4_ROM STATE.cycstate [STATE...]

Like make_eyeball.py, but the states were written with the slide and charge features on, so the check run and the
launcher .bat pass --mm4-rom MM4_ROM --slide on --charge on (the dev options that stand in for the Mods screen).
Nothing from the Mega Man 4 image is copied: the .bat only names the player's own file.
"""
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
EXE = ROOT / 'build' / 'MegaMan2Recomp.exe'
ROM = ROOT / 'Mega Man 2 (USA).nes'


def main():
    out = Path(sys.argv[1]).resolve()
    mm4 = Path(sys.argv[2]).resolve()
    out.mkdir(parents=True, exist_ok=True)
    opts = ['--mm4-rom', str(mm4), '--slide', 'on', '--charge', 'on']
    ok = True
    for s in map(Path, sys.argv[3:]):
        name = s.stem
        shot = out / f'{name}.png'
        probe = subprocess.run([str(EXE), str(ROM), '--load-state', str(s), '--frames', '0', '--no-save'] + opts,
                               capture_output=True, text=True, timeout=120)
        frame = next((int(l.split()[-1]) for l in probe.stdout.splitlines() if 'continuing at frame' in l), None)
        if frame is None:
            print(f'{name}: REFUSED\n{probe.stdout}{probe.stderr}')
            ok = False
            continue
        r = subprocess.run([str(EXE), str(ROM), '--load-state', str(s), '--frames', str(frame + 120), '--no-save',
                            '--screenshot', str(shot)] + opts, capture_output=True, text=True, timeout=300)
        if r.returncode != 0:
            print(f'{name}: run failed\n{r.stdout[-400:]}{r.stderr[-400:]}')
            ok = False
            continue
        shutil.copyfile(s, out / s.name)
        saves = EXE.parent / 'saves'
        (out / f'{name}.bat').write_text(
            '@echo off\r\n'
            f'if not exist "{saves}" mkdir "{saves}"\r\n'
            f'copy /y "%~dp0{s.name}" "{saves / (ROM.stem + ".cycstate")}" >nul\r\n'
            f'start "" "{EXE}" "{ROM}" --mm4-rom "{mm4}" --slide on --charge on\r\n'
            f'echo Loaded {name}. In the game press F7 and choose Load.\r\n')
        print(f'{name}: ok (frame {frame}), {shot}')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
