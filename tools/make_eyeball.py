"""Package route save states for a hands-on (windowed) check.

usage: make_eyeball.py OUT_DIR STATE.cycstate [STATE...]

For each state: verifies it loads in the headless host (runs 120 frames from
it and keeps a screenshot), copies it into OUT_DIR, and writes OUT_DIR/<name>.bat,
which installs it as the window's save-state slot (<exe dir>/saves/<ROM stem>.cycstate)
and starts the game. In the window, load it from the state menu (F7).
States are tied to the exact build that wrote them; regenerate after a rebuild.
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
    out.mkdir(parents=True, exist_ok=True)
    ok = True
    for s in map(Path, sys.argv[2:]):
        name = s.stem
        shot = out / f'{name}.png'
        # --frames is absolute: learn the state's frame, then run 120 frames past it.
        probe = subprocess.run([str(EXE), str(ROM), '--load-state', str(s), '--frames', '0', '--no-save'],
                               capture_output=True, text=True, timeout=120)
        frame = next((int(l.split()[-1]) for l in probe.stdout.splitlines() if 'continuing at frame' in l), None)
        if frame is None:
            print(f'{name}: REFUSED\n{probe.stdout}{probe.stderr}')
            ok = False
            continue
        r = subprocess.run([str(EXE), str(ROM), '--load-state', str(s), '--frames', str(frame + 120), '--no-save',
                            '--screenshot', str(shot)], capture_output=True, text=True, timeout=300)
        if r.returncode != 0:
            print(f'{name}: run failed\n{r.stdout[-400:]}{r.stderr[-400:]}')
            ok = False
            continue
        shutil.copyfile(s, out / s.name)
        (out / f'{name}.bat').write_text(
            '@echo off\r\n'
            f'set "EXE={EXE}"\r\n'
            f'if not exist "{EXE.parent / "saves"}" mkdir "{EXE.parent / "saves"}"\r\n'
            f'copy /y "%~dp0{s.name}" "{EXE.parent / "saves" / (ROM.stem + ".cycstate")}" >nul\r\n'
            f'start "" "%EXE%" "{ROM}"\r\n'
            f'echo Loaded {name} into the save-state slot. In the game press F7 and choose Load.\r\n')
        print(f'{name}: ok (frame {frame}), {shot}')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
