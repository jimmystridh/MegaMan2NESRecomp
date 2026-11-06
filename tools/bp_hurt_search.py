"""Find a pad script where a REAL enemy contact hits Mega Man during a slide (health held, no invincibility cheat).

  python tools/bp_hurt_search.py --state qa/bp/slide_metal/metal_boss_door.cycstate --state-frame 2700 --mm4 ROM --seeds 16

Random slide/walk scripts run in parallel from the state; the first with slide.hurts > 0 is written to --out."""
import argparse, json, os, random, subprocess, tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def script(seed, frames):
    rnd = random.Random(seed)
    lines, f = [], 1
    lines.append((f, 'RIGHT'))
    f = 440
    while f < frames:
        r = rnd.random()
        if r < 0.55:
            d = rnd.choice(['RIGHT', 'LEFT'])
            lines += [(f, f'DOWN+{d}+A'), (f + 1, f'DOWN+{d}'), (f + rnd.randint(2, 3), d)]
            f += rnd.randint(26, 40)
        elif r < 0.8:
            d = rnd.choice(['RIGHT', 'LEFT'])
            lines.append((f, d))
            f += rnd.randint(6, 30)
        else:
            lines.append((f, f'{rnd.choice(["RIGHT", "LEFT"])}+A'))
            f += rnd.randint(10, 24)
    return lines


def run(a, seed):
    d = Path(tempfile.mkdtemp(prefix=f'bphurt{seed}_', dir=os.environ.get('CLAUDE_CODE_TMPDIR')))
    pads = script(seed, a.frames)
    inp = d / 'input.txt'
    inp.write_text('0 HOLD 06C0 1C\n' + '\n'.join(f'{a.state_frame + f} {b}' for f, b in pads) + '\n')
    log = d / 'log.txt'
    cmd = [a.exe, a.rom, '--no-save', '--load-state', a.state, '--frames', str(a.state_frame + a.frames), '--input', str(inp),
           '--mm4-rom', a.mm4, '--slide', 'on', '--charge', 'on', '--mm2bp-log', str(log)]
    subprocess.run(cmd, capture_output=True, env=dict(os.environ, SDL_VIDEODRIVER='dummy'))
    first = None
    for line in log.read_text().splitlines():
        if not line.startswith('{'):
            continue
        j = json.loads(line)
        if j['slide']['hurt'] and first is None:
            first = j['frame']
    return seed, first, pads


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--exe', default=str(ROOT / 'build' / 'MegaMan2Recomp.exe'))
    ap.add_argument('--rom', default=str(ROOT / 'Mega Man 2 (USA).nes'))
    ap.add_argument('--state', required=True)
    ap.add_argument('--state-frame', type=int, required=True)
    ap.add_argument('--mm4', required=True)
    ap.add_argument('--seeds', type=int, default=16)
    ap.add_argument('--frames', type=int, default=1400)
    ap.add_argument('--out', default='')
    a = ap.parse_args()
    with ThreadPoolExecutor(8) as ex:
        res = list(ex.map(lambda s: run(a, s), range(1, a.seeds + 1)))
    good = [r for r in res if r[1]]
    print('seeds with a slide hurt:', [(s, f) for s, f, _ in good])
    if good and a.out:
        s, f, pads = min(good, key=lambda r: r[1])
        Path(a.out).write_text(f'# seed {s}: first hurt-in-slide at relative frame {f}\n' + '\n'.join(f'{x} {b}' for x, b in pads) + '\n')
        print('wrote', a.out)


main()
