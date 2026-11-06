"""Charged shots against every boss, with the widescreen picture: one contact sheet per boss room.

usage: int_boss_sheets.py ROUTES_DIR OUT [--window N] [--every K]
ROUTES_DIR holds <route>/<name>_boss_door.cycstate (written by `ws_route.py ... --extra=--slide ...` with the
three mods on, 32:9) and <route>/input.txt.  Each state is loaded and played for N frames with the charge log and a
presented frame every K; the frames with a charged shot in flight are sampled into OUT/<route>.png (the picture is
the full 32:9 view, scaled), and OUT/summary.txt records the shot, hit and boss-HP counts.
"""
import argparse, json, subprocess, os
from pathlib import Path
from PIL import Image, ImageDraw
import sys
sys.path.insert(0, str(Path(__file__).resolve().parent))
import qa_route

ROOT = Path(__file__).resolve().parent.parent


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('routes'); ap.add_argument('out')
    ap.add_argument('--window', type=int, default=500); ap.add_argument('--every', type=int, default=2)
    ap.add_argument('--exe', default=str(ROOT / 'build_int/MegaMan2Recomp.exe'))
    ap.add_argument('--rom', default=str(ROOT / 'Mega Man 2 (USA).nes'))
    ap.add_argument('--mm4', default=r'F:\Projects\nesrecomp\_donor\Mega Man 4 (USA).nes')
    ap.add_argument('--tiles', type=int, default=8)
    a = ap.parse_args()
    out = Path(a.out); out.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, SDL_VIDEODRIVER='dummy')
    sm = open(out / 'summary.txt', 'w')
    for d in sorted(Path(a.routes).glob('*/')):
        st = list(d.glob('*boss_door.cycstate'))
        if not st:
            continue
        qa_route.STATES.clear()
        qa_route.expand(ROOT / 'tests/routes/bp' / (d.name + '.route'))
        first = dict((n, f) for f, n in qa_route.STATES)[st[0].stem]
        run = out / d.name
        run.mkdir(exist_ok=True)
        for f in run.glob('p_*.png'):
            f.unlink()
        cmd = [a.exe, a.rom, '--no-save', '--load-state', str(st[0]), '--input', str(d / 'input.txt'), '--frames', str(first + a.window),
               '--mm4-rom', a.mm4, '--slide', 'on', '--charge', 'on', '--widescreen', '32:9',
               '--present-out', str(run / 'p.png'), '--present-every', str(a.every), '--mm2bp-log', str(run / 'bp.jsonl')]
        subprocess.run(cmd, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        rows = [json.loads(l) for l in open(run / 'bp.jsonl')]
        shots = [i for i, r in enumerate(rows) if any(r['charge']['shots'])]
        bhp0 = rows[0]['bhp'] if rows else 0
        bhp1 = min((r['bhp'] for r in rows), default=0)
        sm.write(f'{d.name}: state frame {first}, frames {len(rows)}, shot frames {len(shots)}, boss hp {bhp0} -> {bhp1}, '
                 f'full {rows[-1]["charge"]["full"] if rows else 0}, half {rows[-1]["charge"]["half"] if rows else 0}, clash {rows[-1]["charge"]["clash"] if rows else 0}\n')
        sm.flush()
        if not shots:
            continue
        pick = [shots[int(i * (len(shots) - 1) / max(1, a.tiles - 1))] for i in range(min(a.tiles, len(shots)))]
        ims = []
        for i in pick:
            fn = first + i
            # presented frames are numbered by absolute frame: nearest multiple
            for cand in (fn - fn % a.every, fn - fn % a.every + a.every):
                p = run / ('p_%05d.png' % cand)
                if p.exists():
                    im = Image.open(p).convert('RGB')
                    ImageDraw.Draw(im).text((2, 2), f'{d.name} {cand}', fill=(255, 255, 0))
                    ims.append(im)
                    break
        if not ims:
            continue
        w, h = ims[0].size
        cols = 2
        sheet = Image.new('RGB', (w * cols, h * ((len(ims) + cols - 1) // cols)))
        for k, im in enumerate(ims):
            sheet.paste(im, ((k % cols) * w, (k // cols) * h))
        sheet.save(out / f'{d.name}.png')
        for f in run.glob('p_*.png'):
            f.unlink()
    sm.close()


if __name__ == '__main__':
    main()
