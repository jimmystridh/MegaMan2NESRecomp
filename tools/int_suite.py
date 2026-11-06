"""The combined build's composition suite (all numbers go to OUT/summary.txt).

usage: int_suite.py OUT [--steps bp,ws,parity,census,sweep,poses] [--jobs N]
  --int EXE      the integrated build (default build_int)
  --bpref EXE    the backports branch build with the same fix  (backports alone must give identical hashes)
  --wsref EXE    the widescreen branch build                   (widescreen alone must give identical hashes)
  --stock EXE    the stock build (no mods)                     (4:3 spawns must leave the guest bit-identical to it)

Steps
  bp      backports alone (slide+charge, widescreen off): per-frame hashes of all 28 backport routes, int == bpref
  ws      widescreen alone, both spawn modes, 14 stage/Wily routes: int == wsref; classic == stock
  parity  slide+charge+widescreen: native vs --interp-only hashes, 28 routes x both spawn modes
  census  enemy/item census of the combined build against the stock build (tools/ws_census_check.py)
  sweep   save-state continuation (tools/ws_state_sweep.py) with all three mods, both spawn modes
  poses   Mega Man pose census (tools/int_poses.py)
"""
import argparse, glob, subprocess, sys
from pathlib import Path
from types import SimpleNamespace
from concurrent.futures import ThreadPoolExecutor

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(HERE))
import ws_route

PY = sys.executable
STAGE = ['stage_heat', 'stage_air', 'stage_wood', 'stage_bubble', 'stage_quick', 'stage_flash', 'stage_metal', 'stage_crash',
         'wily_1', 'wily_2', 'wily_3', 'wily_4', 'wily_5', 'wily_6']


def routes(kind):
    if kind == 'stage':
        return [str(ROOT / 'tests/routes' / f'{n}.route') for n in STAGE]
    return sorted(glob.glob(str(ROOT / f'tests/routes/bp/{kind}_*.route')))


def run_all(a, root, mode, rts, exe, extra, census=False, shots=100000):
    ns = SimpleNamespace(outroot=str(root), mode=mode, exe=exe, rom=a.rom, shot_every=shots, frames=None, extra=extra, census=census)
    with ThreadPoolExecutor(a.jobs) as ex:
        return list(ex.map(lambda r: ws_route.run_one(ns, r), rts))


def mdir(mode):
    return mode.replace(':', '-').replace(',', '_')


def compare(summary, label, a_root, b_root, mode, rts):
    same = bad = 0
    for r in rts:
        n = Path(r).stem
        pa, pb = Path(a_root) / mdir(mode) / n / 'hash', Path(b_root) / mdir(mode) / n / 'hash'
        if pa.exists() and pb.exists() and pa.read_bytes() == pb.read_bytes():
            same += 1
        else:
            bad += 1
            summary(f'  {label} {mode} {n}: DIFFERENT')
    summary(f'{label} [{mode}]: {same}/{same + bad} identical')
    return bad


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('out'); ap.add_argument('--steps', default='bp,ws,parity,census,sweep,poses')
    ap.add_argument('--jobs', type=int, default=4)
    ap.add_argument('--int', dest='int_', default=str(ROOT / 'build_int/MegaMan2Recomp.exe'))
    ap.add_argument('--bpref', default=str(ROOT.parent / '_wt-mm2-bpfix/build/MegaMan2Recomp.exe'))
    ap.add_argument('--wsref', default=str(ROOT.parent / '_wt-mm2-wsref/build/MegaMan2Recomp.exe'))
    ap.add_argument('--stock', default=str(ROOT / 'build_base/MegaMan2Recomp.exe'))
    ap.add_argument('--rom', default=str(ROOT / 'Mega Man 2 (USA).nes'))
    ap.add_argument('--mm4', default=r'F:\Projects\nesrecomp\_donor\Mega Man 4 (USA).nes')
    a = ap.parse_args()
    out = Path(a.out); out.mkdir(parents=True, exist_ok=True)
    sf = open(out / 'summary.txt', 'a')

    def summary(s):
        print(s, flush=True); sf.write(s + '\n'); sf.flush()

    import os
    os.environ['SDL_VIDEODRIVER'] = 'dummy'
    feat = [f'--extra=--mm4-rom', f'--extra={a.mm4}', '--extra=--slide', '--extra=on', '--extra=--charge', '--extra=on']
    feat = ['--mm4-rom', a.mm4, '--slide', 'on', '--charge', 'on']
    bprts = routes('slide') + routes('charge')
    stg = routes('stage')
    steps = a.steps.split(',')
    bad = 0
    if 'bp' in steps:
        run_all(a, out / 'bp_int', 'off', bprts, a.int_, feat)
        run_all(a, out / 'bp_ref', 'off', bprts, a.bpref, feat)
        bad += compare(summary, 'backports alone, int vs bpref', out / 'bp_int', out / 'bp_ref', 'off', bprts)
    if 'ws' in steps:
        for mode in ('32:9', '32:9,classic'):
            run_all(a, out / 'ws_int', mode, stg, a.int_, [])
            run_all(a, out / 'ws_ref', mode, stg, a.wsref, [])
            bad += compare(summary, 'widescreen alone, int vs wsref', out / 'ws_int', out / 'ws_ref', mode, stg)
        run_all(a, out / 'ws_stock', 'off', stg, a.stock, [])
        # the guest of 4:3 spawns is the stock game: its hashes include nothing of the host-side picture
        same = 0
        for r in stg:
            n = Path(r).stem
            pa, pb = out / 'ws_int' / '32-9_classic' / n / 'hash', out / 'ws_stock' / 'off' / n / 'hash'
            same += pa.exists() and pb.exists() and pa.read_bytes() == pb.read_bytes()
        summary(f'widescreen classic guest == stock: {same}/{len(stg)} identical')
        bad += len(stg) - same
    if 'parity' in steps:
        for mode in ('32:9', '32:9,classic'):
            run_all(a, out / 'par_native', mode, bprts, a.int_, feat)
            run_all(a, out / 'par_interp', mode, bprts, a.int_, feat + ['--interp-only'])
            bad += compare(summary, 'combined native vs --interp-only', out / 'par_native', out / 'par_interp', mode, bprts)
    if 'census' in steps:
        run_all(a, out / 'cen_stock', 'off', stg, a.stock, [], census=True)
        run_all(a, out / 'cen_int', '32:9', stg, a.int_, feat, census=True)
        r = subprocess.run([PY, str(HERE / 'ws_census_check.py'), str(out / 'cen_stock' / 'off'), str(out / 'cen_int' / '32-9')],
                           capture_output=True, text=True)
        summary('census (combined vs stock): ' + (r.stdout.strip().splitlines() or ['(no output)'])[-1] + f' rc={r.returncode}')
        bad += r.returncode != 0
    if 'sweep' in steps:
        cmd = [PY, str(HERE / 'ws_state_sweep.py'), str(out / 'sweep'), '--exe', a.int_, '--modes', '32:9,32:9/classic', '--jobs', str(a.jobs),
               '--extra=--mm4-rom', f'--extra={a.mm4}', '--extra=--slide', '--extra=on', '--extra=--charge', '--extra=on'] + routes('charge')
        r = subprocess.run(cmd, capture_output=True, text=True)
        summary('state sweep: ' + (r.stdout.strip().splitlines() or ['(no output)'])[-1] + f' rc={r.returncode}')
        for l in r.stdout.splitlines():
            if 'FAIL' in l: summary('  ' + l)
        bad += r.returncode != 0
    if 'poses' in steps:
        r = subprocess.run([PY, str(HERE / 'int_poses.py'), str(out / 'poses'), '--exe', a.int_, '--jobs', str(a.jobs)], capture_output=True, text=True)
        (out / 'poses.txt').write_text(r.stdout)
        tail = [l for l in r.stdout.splitlines() if l.startswith('TOTAL') or l.startswith('==')]
        summary('poses: ' + ' | '.join(tail))
    summary(f'suite done, {bad} failing comparisons')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
