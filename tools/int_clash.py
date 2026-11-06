"""Tile-allocator audit: run routes with the backports on and report the clash counter of every one.

usage: int_clash.py OUT EXE [--routes ROUTE ...] [--mode MODE] [--jobs N] [--rom ROM] [--mm4 ROM] [--slowdown N]

Default routes: every tests/routes/bp/*.route (the 28 slide / charge routes of the 8 stages and 6 Wily stages and the boss
rooms, plus the integration routes: poses, margin, item gallery int_items.route).
Per route (OUT/<mode>/<route>/): bp.jsonl (--mm2bp-log).  The last record's tiles.{clash,take,give,replaced,overflow}
are printed; the exit status is 1 when any route has clash > 0 or overflow > 0.

  clash     frames where a sprite that is not ours drew a tile id the allocator held (must be 0: ids are chosen from
            the ids no sprite of the page uses, OAM and widescreen list)
  replaced  frames where the game itself wrote a tile into an id we held (an upload of its own; ours is put back and
            the game's tile kept as the original to restore: informational)
  overflow  keys that found no free id, or notes that did not fit (must be 0)

MODE is `off` (4:3) or a --widescreen value such as 32:9 (add ,classic for 4:3 spawns).
"""
import argparse, glob, json, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(HERE))
import qa_route, threading

LOCK = threading.Lock()


def default_routes():
    return sorted(glob.glob(str(ROOT / 'tests/routes/bp/*.route')))


def run_one(a, route):
    name = Path(route).stem
    out = Path(a.out) / a.mode.replace(':', '-').replace(',', '_') / name
    out.mkdir(parents=True, exist_ok=True)
    with LOCK:
        qa_route.STATES.clear()
        last, lines = qa_route.expand(route)
    (out / 'input.txt').write_text('\n'.join(lines) + '\n')
    cmd = [a.exe, a.rom, '--frames', str(last + 120), '--input', str(out / 'input.txt'), '--no-save', '--mm4-rom', a.mm4,
           '--slide', 'on', '--charge', 'on', '--mm2bp-log', str(out / 'bp.jsonl')]
    if a.mode != 'off':
        cmd += ['--widescreen', a.mode.split(',')[0]]
        if ',' in a.mode:
            cmd += ['--widescreen-spawns', a.mode.split(',')[1]]
    if a.slowdown:
        cmd += ['--mm2-slowdown', str(a.slowdown)]
    cmd += a.extra
    env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy')
    with open(out / 'run.log', 'wb') as f:
        rc = subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT, env=env,
                            creationflags=(subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS) if os.name == 'nt' else 0).returncode
    last_line = None
    slide = shots = 0
    with open(out / 'bp.jsonl') as f:
        for line in f:
            last_line = line
            if '"active":1' in line:
                slide += 1
    t = json.loads(last_line)['tiles'] if last_line else {}
    return name, rc, t, slide


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('out'); ap.add_argument('exe')
    ap.add_argument('--routes', nargs='*')
    ap.add_argument('--mode', default='off')
    ap.add_argument('--jobs', type=int, default=1)
    ap.add_argument('--rom', default=str(ROOT / 'Mega Man 2 (USA).nes'))
    ap.add_argument('--mm4', default=r'F:\Projects\nesrecomp\_donor\Mega Man 4 (USA).nes')
    ap.add_argument('--slowdown', type=int, default=0)
    ap.add_argument('--extra', action='append', default=[], help='extra game argument (repeatable)')
    a = ap.parse_args()
    routes = a.routes or default_routes()
    bad = 0
    print(f'{"route":28} rc  clash take  give  replaced overflow slide_frames')
    with ThreadPoolExecutor(a.jobs) as ex:
        for name, rc, t, slide in ex.map(lambda r: run_one(a, r), routes):
            clash, ovf = t.get('clash', -1), t.get('overflow', -1)
            bad += rc != 0 or clash != 0 or ovf != 0
            print(f'{name:28} {rc:<3} {clash:<5} {t.get("take", -1):<5} {t.get("give", -1):<5} {t.get("replaced", -1):<8} {ovf:<8} {slide}', flush=True)
    print(f'{len(routes)} routes, {bad} failing')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
