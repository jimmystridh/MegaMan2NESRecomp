"""Mega Man pose census across the mod combinations.

usage: int_poses.py OUTROOT [--routes GLOB...] [--jobs N] [--exe EXE] [--mm4 ROM] [--tally-only]

Runs each route (default: tests/routes/bp/{slide,charge}_*.route) in the combinations
    ws        widescreen 32:9, no backports           (ws log: parts the game wrote / listed for Mega Man)
    bp        backports, no widescreen                (bp log: the game's own count of Mega Man's OAM entries)
    both      all three, 32:9
    bothfit   all three, Fit at 1920x1080 (the same lists; the compositor differs)
and tallies per Mega Man pose (status, and the slide / hurt / charge-flash flags) how many frames
    native    Mega Man OAM entries the game counted ($06 delta around his object; bp log)
    emit      parts the wide list has marked as written to OAM            (ws log)
    total     parts the wide list holds for Mega Man (written + outside the native columns)
    mism      OAM slots whose entry differs from the part claiming it      (any object)
A frame is a violation when native != emit or emit > total or mism > 0 or the charge tile clash counter rose.
"""
import argparse, glob, json, subprocess, sys, threading
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import qa_route

ROOT = Path(__file__).resolve().parent.parent
LOCK = threading.Lock()
COMBOS = {
    'ws': ['--widescreen', '32:9'],
    'bp': None,
    'both': ['--widescreen', '32:9'],
    'bothfit': ['--widescreen', 'fit', '--present-size', '1920x1080'],
}
POSE = {0: 'teleport', 2: 'hit', 3: 'stand', 4: 'walk', 5: 'run', 6: 'jump', 7: 'land', 8: 'land2', 9: 'ladder', 10: 'ladder2'}

def run(a, combo, route):
    name = Path(route).stem
    out = Path(a.outroot) / combo / name
    out.mkdir(parents=True, exist_ok=True)
    if (out / 'done').exists():
        return combo, name, 0          # finished in an earlier invocation
    with LOCK:
        qa_route.STATES.clear()
        last, lines = qa_route.expand(route)
        states = list(qa_route.STATES)
    (out / 'input.txt').write_text('\n'.join(lines) + '\n')
    cmd = [a.exe, a.rom, '--frames', str(last + 120), '--input', str(out / 'input.txt'), '--no-save']
    for f, n in states:
        cmd += ['--save-state', f'{f}:{out / (n + ".cycstate")}']
    if combo != 'ws':
        cmd += ['--mm4-rom', a.mm4, '--slide', 'on', '--charge', 'on', '--mm2bp-log', str(out / 'bp.jsonl')]
    if COMBOS[combo]:
        cmd += COMBOS[combo] + ['--widescreen-log', str(out / 'ws.jsonl')]
    with open(out / 'run.log', 'w') as f:
        rc = subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT, env=a.env, creationflags=0x4000).returncode   # BELOW_NORMAL
    if rc == 0:
        (out / 'done').write_text('ok')
    return combo, name, rc

def load(p):
    rows = []
    if Path(p).exists():
        for l in open(p):
            try: rows.append(json.loads(l))
            except ValueError: pass
    return rows

def tally(a, combos):
    res = {}
    for combo in combos:
        t = defaultdict(lambda: dict(frames=0, viol=0, mism=0, native=defaultdict(int), absent=0, clash=0, ex=[]))
        for d in sorted((Path(a.outroot) / combo).glob('*')):
            bp = load(d / 'bp.jsonl'); ws = load(d / 'ws.jsonl')
            n = max(len(bp), len(ws))
            clash0 = 0
            for i in range(1, n):
                # the game builds a page in frame i-1 and the wide list latches it at the DMA seen at frame i's end
                b = bp[i - 1] if i - 1 < len(bp) else None
                w = ws[i] if i < len(ws) else None
                if w and ws[i - 1].get('latches') == w.get('latches'):
                    continue            # a lag frame: no DMA, no new latched page (the page shows one frame late)
                st = (b or {}).get('status', (w or {}).get('mm', {}).get('status', -1))
                flags = ''
                if b:
                    if b['slide'].get('active'): flags += '+slide'
                    if b['slide'].get('hurt'): flags += '+shurt'
                    if b['charge'].get('flash'): flags += '+flash'
                    if any(b['charge'].get('shots', [])): flags += '+shot'
                key = POSE.get(st, str(st)) + flags
                r = t[key]
                r['frames'] += 1
                bad = []
                if b and w:
                    mm = b.get('mm', {}); wm = w.get('mm', {})
                    nat = mm.get('native', -1); emit = wm.get('emit', mm.get('emit', 0)); tot = wm.get('total', mm.get('total', 0))
                    r['native'][nat] += 1
                    if nat < 0: r['absent'] += 1
                    elif nat != emit: bad.append(f'native {nat} != emit {emit}')
                    if emit > tot: bad.append('emit>total')
                elif b:
                    mm = b.get('mm', {}); r['native'][mm.get('native', -1)] += 1
                elif w:
                    wm = w.get('mm', {})
                    if wm.get('emit', 0) > wm.get('total', 0): bad.append('emit>total')
                    r['native'][wm.get('emit', 0)] += 1
                wm = (w or {}).get('mm', {}) or (b or {}).get('mm', {})
                if wm.get('mism', 0): r['mism'] += 1; bad.append(f"mism {wm['mism']}")
                if b:
                    bc = bp[i]['charge'].get('clash', 0)
                    if bc > clash0: r['clash'] += 1; bad.append('charge tile clash'); clash0 = bc
                if bad:
                    r['viol'] += 1
                    if len(r['ex']) < 3: r['ex'].append(f'{d.name}:{i}:{";".join(bad)}')
        res[combo] = t
    return res

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('outroot'); ap.add_argument('--routes', nargs='*')
    ap.add_argument('--jobs', type=int, default=3)
    ap.add_argument('--exe', default=str(ROOT / 'build_int' / 'MegaMan2Recomp.exe'))
    ap.add_argument('--rom', default=str(ROOT / 'Mega Man 2 (USA).nes'))
    ap.add_argument('--mm4', default=r'F:\Projects\nesrecomp\_donor\Mega Man 4 (USA).nes')
    ap.add_argument('--combos', nargs='*', default=list(COMBOS))
    ap.add_argument('--tally-only', action='store_true')
    a = ap.parse_args()
    import os
    a.env = dict(os.environ, SDL_VIDEODRIVER='dummy')
    routes = a.routes or sorted(glob.glob(str(ROOT / 'tests/routes/bp/slide_*.route')) + glob.glob(str(ROOT / 'tests/routes/bp/charge_*.route')))
    if not a.tally_only:
        jobs = [(c, r) for c in a.combos for r in routes]
        with ThreadPoolExecutor(a.jobs) as ex:
            for combo, name, rc in ex.map(lambda j: run(a, *j), jobs):
                print(combo, name, 'rc', rc, flush=True)
    res = tally(a, a.combos)
    for combo, t in res.items():
        print(f'== {combo}')
        print(f'{"pose":24s} {"frames":>7s} {"viol":>5s} {"mism":>5s} {"clash":>5s}  native-count histogram')
        tot = dict(frames=0, viol=0)
        for k in sorted(t, key=lambda k: -t[k]['frames']):
            r = t[k]
            hist = ' '.join(f'{n}:{c}' for n, c in sorted(r['native'].items()))
            print(f'{k:24s} {r["frames"]:7d} {r["viol"]:5d} {r["mism"]:5d} {r["clash"]:5d}  {hist}  {" | ".join(r["ex"])}')
            tot['frames'] += r['frames']; tot['viol'] += r['viol']
        print(f'TOTAL frames {tot["frames"]} violations {tot["viol"]}')

if __name__ == '__main__':
    main()
