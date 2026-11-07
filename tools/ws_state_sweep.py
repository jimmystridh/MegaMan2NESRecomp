"""Save-state continuation sweep: many states per route, both spawn modes (and mod off).

usage: ws_state_sweep.py OUTDIR [--exe EXE] [--states N] [--window W] [--modes off,nf,32:9,32:9/classic,32:9/orig]
                         [--jobs J] [--extra=ARG ...] ROUTE [ROUTE...]

For each route and mode, run A plays the route once and saves N states spread over its length (20%..95%,
shifted by a few frames per route so the boundaries land in different parts of the frame loop).  For each state
run B loads it in a fresh process and plays W more frames.  Every --hash-out line after the state frame must
equal run A's.  Exit status 1 on any difference.
"""
import argparse, subprocess, sys, threading
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import qa_route

ROOT = Path(__file__).resolve().parent.parent
EXPAND_LOCK = threading.Lock()


def hashes(p):
    rows = {}
    for line in Path(p).read_text().splitlines():
        a, _, b = line.partition(' ')
        if a.isdigit():
            rows[int(a)] = b
    return rows


def mode_args(mode):
    if mode == 'off':
        return []
    if mode == 'nf':                       # No sprite flicker alone, stock width
        return ['--no-flicker', 'on']
    parts = mode.split('/')
    a = ['--widescreen', parts[0]]
    for extra in parts[1:]:
        a += ['--no-flicker', 'off'] if extra == 'orig' else ['--widescreen-spawns', extra]
    return a


def sweep_one(args, route, mode):
    name = Path(route).stem + '_' + mode.replace(':', '-').replace('/', '_')
    out = Path(args.outdir) / name
    out.mkdir(parents=True, exist_ok=True)
    with EXPAND_LOCK:
        qa_route.STATES.clear()
        last, lines = qa_route.expand(route)
    (out / 'input.txt').write_text('\n'.join(lines) + '\n')
    total = last + 120
    shift = sum(map(ord, name)) % 7
    frames = sorted({int(total * (0.2 + 0.75 * i / max(1, args.states - 1))) + shift for i in range(args.states)})
    if args.at_frame:
        frames = sorted(set(args.at_frame))
        if any(f < 1 or f >= total for f in frames):
            raise ValueError('Requested save frame is outside the route')
    rom = args.rom
    base = [args.exe, rom, '--input', str(out / 'input.txt'), '--no-save'] + mode_args(mode) + args.extra
    cmd = base + ['--frames', str(total), '--hash-out', str(out / 'a.hash')]
    for f in frames:
        cmd += ['--save-state', f'{f}:{out / f"s{f}.cycstate"}']
    with open(out / 'a.log', 'w') as lg:
        subprocess.run(cmd, stdout=lg, stderr=subprocess.STDOUT, check=True)
    a = hashes(out / 'a.hash')
    res = []
    for f in frames:
        st = out / f's{f}.cycstate'
        if not st.exists():
            res.append((f, 'no state'))
            continue
        hb = out / f'b{f}.hash'
        with open(out / f'b{f}.log', 'w') as lg:
            subprocess.run(base + ['--frames', str(min(total, f + args.window)), '--hash-out', str(hb), '--load-state', str(st)],
                           stdout=lg, stderr=subprocess.STDOUT, check=True)
        b = hashes(hb)
        common = [k for k in sorted(b) if k > f and k in a]
        diff = [k for k in common if a[k] != b[k]]
        res.append((f, 'ok' if common and not diff else (f'first diff {diff[0]}' if diff else 'nothing compared')))
        st.unlink()                       # states are big; the verdict is what matters
        if not diff:
            hb.unlink()
    return name, res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('outdir'); ap.add_argument('routes', nargs='+')
    ap.add_argument('--exe', default=str(ROOT / 'build_ws' / 'MegaMan2Recomp.exe'))
    ap.add_argument('--rom', default=str(ROOT / 'Mega Man 2 (USA).nes'))
    ap.add_argument('--states', type=int, default=6)
    ap.add_argument('--at-frame', type=int, action='append', default=[], help='explicit save frame (repeatable)')
    ap.add_argument('--window', type=int, default=300)
    ap.add_argument('--modes', default='off,32:9,32:9/classic')
    ap.add_argument('--jobs', type=int, default=5)
    ap.add_argument('--extra', action='append', default=[], help='extra game argument (repeatable), e.g. --extra=--slide --extra=on')
    args = ap.parse_args()
    jobs = [(r, m) for r in args.routes for m in args.modes.split(',')]
    bad = total = 0
    with ThreadPoolExecutor(args.jobs) as ex:
        for name, res in ex.map(lambda j: sweep_one(args, *j), jobs):
            fails = [(f, v) for f, v in res if v != 'ok']
            total += len(res)
            bad += len(fails)
            print(f'{name:40s} {len(res) - len(fails)}/{len(res)} ok' + ''.join(f'  FAIL@{f}: {v}' for f, v in fails), flush=True)
    print(f'state sweep: {total - bad}/{total} ok')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
