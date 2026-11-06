"""Run the game headless from a save state with a pad script and print a compact per-frame table of the
backports' state (the mod's --mm2bp-log).  Developer tool.

  python tools/bp_probe.py --state qa/.../x.cycstate --mm4 "Mega Man 4 (USA).nes" --feature slide
         --pad "10 DOWN+A" --pad "16 LEFT" --pad "18 -" --frames 60 [--from 0 --to 60] [--shots DIR]

Pad lines are frames relative to the state's frame (+ frame_offset), as `FRAME BUTTONS`.
"""
import argparse, json, os, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--exe', default=str(ROOT / 'build' / 'MegaMan2Recomp.exe'))
    ap.add_argument('--rom', default=str(ROOT / 'Mega Man 2 (USA).nes'))
    ap.add_argument('--state', required=True)
    ap.add_argument('--state-frame', type=int, required=True, help='the frame the state continues at')
    ap.add_argument('--mm4', default='')
    ap.add_argument('--feature', action='append', default=[])
    ap.add_argument('--pad', action='append', default=[])
    ap.add_argument('--frames', type=int, default=60, help='frames to run after the state')
    ap.add_argument('--from', dest='first', type=int, default=0)
    ap.add_argument('--to', dest='last', type=int, default=10 ** 9)
    ap.add_argument('--shots', default='')
    ap.add_argument('--every', type=int, default=2)
    ap.add_argument('--fields', default='status,x,y,slide.active,slide.timer')
    a = ap.parse_args()
    work = Path(tempfile.mkdtemp(prefix='bp_probe_', dir=os.environ.get('CLAUDE_CODE_TMPDIR', None)))
    inp = work / 'input.txt'
    inp.write_text('\n'.join(f'{a.state_frame + int(l.split()[0])} {l.split(None, 1)[1]}' for l in a.pad) + '\n')
    log = work / 'log.txt'
    cmd = [a.exe, a.rom, '--no-save', '--load-state', a.state, '--frames', str(a.state_frame + a.frames), '--input', str(inp),
           '--mm2bp-log', str(log)]
    if a.mm4:
        cmd += ['--mm4-rom', a.mm4]
    for f in a.feature:
        cmd += [f'--{f}', 'on']
    if a.shots:
        Path(a.shots).mkdir(parents=True, exist_ok=True)
        cmd += ['--screenshot', str(Path(a.shots) / 's.png'), '--shot-every', str(a.every)]
    env = dict(os.environ, SDL_VIDEODRIVER='dummy')
    r = subprocess.run(cmd, capture_output=True, text=True, env=env)
    if r.returncode:
        print(r.stdout[-800:], r.stderr[-800:]); sys.exit(r.returncode)
    fields = a.fields.split(',')
    print('f   ' + ' '.join(f'{f:>11}' for f in fields))
    for line in log.read_text().splitlines():
        if not line.startswith('{'):
            continue
        j = json.loads(line)
        if not (a.first <= j['frame'] <= a.last):
            continue
        vals = []
        for f in fields:
            v = j
            for k in f.split('.'):
                v = v.get(k, '-') if isinstance(v, dict) else '-'
            vals.append(v)
        print(f"{j['frame']:<3} " + ' '.join(f'{str(v):>11}' for v in vals))
    shutil_rm = work
    return 0


main()
