"""Find a pad script that walks Mega Man to a world X by random search (developer tool).

  python tools/bp_walk.py --state S --state-frame 1539 --mm4 ROM --target 0x3A0 --seeds 24 --frames 1500

Runs N random segment scripts in parallel from a save state (QA invincibility holds on) and reports the best; the
winning script is written to --out as a route segment.  Used to put Mega Man at a stage location with the camera,
nametables and scroll state exactly as real play leaves them.
"""
import argparse, json, os, random, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CHOICES = [('RIGHT', 12, 40), ('RIGHT+A', 6, 26), ('RIGHT+A+B', 6, 20), ('LEFT', 4, 12), ('A', 4, 12), ('-', 2, 8), ('LEFT+A', 4, 12)]


def script(seed, frames):
    rnd = random.Random(seed)
    lines, f = [], 1
    while f < frames:
        name, lo, hi = rnd.choice(CHOICES[:4] if rnd.random() < 0.8 else CHOICES)
        lines.append((f, name))
        f += rnd.randint(lo, hi)
    return lines


def run(a, seed):
    d = Path(tempfile.mkdtemp(prefix=f'bpwalk{seed}_', dir=os.environ.get('CLAUDE_CODE_TMPDIR')))
    pads = script(seed, a.frames)
    inp = d / 'input.txt'
    inp.write_text('0 HOLD 06C0 1C\n0 HOLD_MIN 004B 10\n' + '\n'.join(f'{a.state_frame + f} {b}' for f, b in pads) + '\n')
    log = d / 'log.txt'
    cmd = [a.exe, a.rom, '--no-save', '--load-state', a.state, '--frames', str(a.state_frame + a.frames), '--input', str(inp),
           '--mm4-rom', a.mm4, '--slide', 'on', '--charge', 'on', '--mm2bp-log', str(log)]
    subprocess.run(cmd, capture_output=True, env=dict(os.environ, SDL_VIDEODRIVER='dummy'))
    best, hit = 0, None
    for line in log.read_text().splitlines():
        j = json.loads(line)
        w = j['scr'] * 256 + j['x']
        if j['status'] in (3, 4, 5) and w > best:
            best = w
        if hit is None and w >= a.target and j['status'] == 3:
            hit = j['frame']
    return seed, best, hit, pads


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--exe', default=str(ROOT / 'build_dev' / 'MegaMan2Recomp.exe'))
    ap.add_argument('--rom', default=str(ROOT / 'Mega Man 2 (USA).nes'))
    ap.add_argument('--state', required=True)
    ap.add_argument('--state-frame', type=int, required=True)
    ap.add_argument('--mm4', required=True)
    ap.add_argument('--target', type=lambda s: int(s, 0), required=True)
    ap.add_argument('--seeds', type=int, default=24)
    ap.add_argument('--first-seed', type=int, default=1)
    ap.add_argument('--frames', type=int, default=1500)
    ap.add_argument('--jobs', type=int, default=8)
    ap.add_argument('--out', default='')
    a = ap.parse_args()
    with ThreadPoolExecutor(a.jobs) as ex:
        res = list(ex.map(lambda s: run(a, s), range(a.first_seed, a.first_seed + a.seeds)))
    res.sort(key=lambda r: -r[1])
    for s, best, hit, _ in res[:6]:
        print(f'seed {s}: best world x {best:#06x} first standing at target: frame {hit}')
    s, best, hit, pads = res[0]
    if a.out:
        end = hit if hit else a.frames
        Path(a.out).write_text(f'# seed {s}: reaches {best:#06x}\n' + '\n'.join(f'{f} {b}' for f, b in pads if f < end) + '\n')
        print('wrote', a.out, 'target frame', hit)


main()
