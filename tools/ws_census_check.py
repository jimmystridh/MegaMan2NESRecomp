"""Compare per-type alive frames of a stock run and a mod run (ws_route.py --census).

usage: ws_census_check.py STOCK_DIR MOD_DIR [--min-stock N] [--ratio R]
Each dir holds <route>/census.json.  For every route, every enemy/item type alive for at least N
frames in the stock run must be alive for at least R times as many frames with the mod on.  Runs
diverge (the mod spawns early, the player's shots land differently), so R is loose; a hook that
culls a type outright (the $2F/$9281 ordering bug: types never survived a frame) shows as 0.
Exit status 1 on any violation.
"""
import argparse, json, sys
from pathlib import Path

# Types a run's own outcomes create (explosions $06, boss objects $56-$75, the drops $76-$7F: capsules, E-tank, 1UP) are not spawn-table
# entries and follow the kills, which differ between runs; they are not compared.
OUTCOME = {0x06} | set(range(0x56, 0x80))      # $56-$75: boss attacks and effects follow the fight's RNG and timing


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('stock'); ap.add_argument('mod')
    ap.add_argument('--min-stock', type=int, default=200); ap.add_argument('--ratio', type=float, default=0.4)
    a = ap.parse_args()
    bad = 0
    for sd in sorted(Path(a.stock).iterdir()):
        md = Path(a.mod) / sd.name
        if not (sd / 'census.json').exists() or not (md / 'census.json').exists():
            continue
        s = json.loads((sd / 'census.json').read_text()); m = json.loads((md / 'census.json').read_text())
        frames = min(s['frames'], m['frames'])
        for t, (alive, spawned) in sorted(s['alive'].items(), key=lambda kv: int(kv[0])):
            if alive < a.min_stock or int(t) in OUTCOME:
                continue
            ma = m['alive'].get(t, [0, 0])[0]
            ok = ma >= alive * a.ratio
            if not ok:
                bad += 1
            print(f"{sd.name:16s} type 0x{int(t):02X} stock {alive:6d} mod {ma:6d} {'ok' if ok else 'FAIL'}")
    print('census check:', 'FAILED' if bad else 'ok')
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main())
