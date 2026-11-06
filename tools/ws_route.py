"""Run QA routes through the widescreen mod and collect evidence.

usage: ws_route.py OUTROOT MODE ROUTE [ROUTE...] [--exe EXE] [--shot-every N] [--jobs N]

MODE: off (mods off: nothing is passed; a headless run reads no mod catalog without --mods-root, so the
           defaults of the Mods screen (No sprite flicker, Reduce Slowdown) do not apply: the stock baseline),
      nf (No sprite flicker alone at the stock width: --no-flicker on),
      nfoff (stock width, --no-flicker off: identical presentation to off),
      wide (32:9 widened spawns), classic (32:9 4:3 spawns), w256 (mod on at stock width),
      fit (Fit at --present-size 1920x1080) or any `--widescreen` value plus
      `,classic`/`,widened`/`,orig` (feature off)/`,free` e.g. `21:9,classic`.
Per route: OUTROOT/MODE/<route>/{input.txt,hash,log.jsonl,run.log,p_*.png}.
Routes are cyc-host input schedules (see qa_route.py for the +N / INCLUDE syntax).
"""
import argparse, subprocess, sys, json, threading
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import qa_route

ROOT = Path(__file__).resolve().parent.parent
EXPAND_LOCK = threading.Lock()

def mode_args(mode):
    if mode == 'off':
        return []
    if mode == 'nf':
        return ['--no-flicker', 'on']
    if mode == 'nfoff':
        return ['--no-flicker', 'off']
    if mode == 'w256':
        return ['--widescreen', '16:9', '--present-size', '256x240']
    parts = mode.split(',')
    a = ['--widescreen', parts[0]]
    if parts[0] == 'fit':
        a += ['--present-size', '1920x1080']
    for extra in parts[1:]:
        if extra == 'orig':          # the widescreen without No sprite flicker (the game's own sprite page)
            a += ['--no-flicker', 'off']
        elif extra == 'free':
            a += ['--no-flicker', 'on']
        else:
            a += ['--widescreen-spawns', extra]
    return a

def run_one(args, route):
    name = Path(route).stem
    out = Path(args.outroot) / args.mode.replace(':', '-').replace(',', '_') / name
    out.mkdir(parents=True, exist_ok=True)
    with EXPAND_LOCK:                      # qa_route keeps the SAVESTATE list in a module global
        qa_route.STATES.clear()
        last, lines = qa_route.expand(route)
        states = list(qa_route.STATES)
    frames = args.frames or last + 120
    (out / 'input.txt').write_text('\n'.join(lines) + '\n')
    cmd = [args.exe, args.rom, '--frames', str(frames), '--input', str(out / 'input.txt'), '--no-save',
           '--hash-out', str(out / 'hash')]
    for f, n in states:
        cmd += ['--save-state', f'{f}:{out / (n + ".cycstate")}']
    ma = mode_args(args.mode)
    cmd += args.extra
    if args.census:
        cmd += ['--widescreen-census', str(out / 'census.json')]
    if args.mode != 'off':
        cmd += ma + ['--present-out', str(out / 'p.png'), '--present-every', str(args.shot_every),
                     '--widescreen-log', str(out / 'log.jsonl')]
    with open(out / 'run.log', 'w') as f:
        rc = subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT).returncode
    return name, rc, out

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('outroot'); ap.add_argument('mode'); ap.add_argument('routes', nargs='+')
    ap.add_argument('--exe', default=str(ROOT / 'build_ws' / 'MegaMan2Recomp.exe'))
    ap.add_argument('--rom', default=str(ROOT / 'Mega Man 2 (USA).nes'))
    ap.add_argument('--shot-every', type=int, default=120)
    ap.add_argument('--frames', type=int)
    ap.add_argument('--jobs', type=int, default=4)
    ap.add_argument('--extra', action='append', default=[], help='extra argument for the game exe (repeatable), e.g. --extra=--slide --extra=on')
    ap.add_argument('--census', action='store_true', help='write census.json (alive frames per enemy type), also for mode off')
    a = ap.parse_args()
    with ThreadPoolExecutor(a.jobs) as ex:
        for name, rc, out in ex.map(lambda r: run_one(a, r), a.routes):
            print(name, 'rc', rc, out, flush=True)

if __name__ == '__main__':
    main()
