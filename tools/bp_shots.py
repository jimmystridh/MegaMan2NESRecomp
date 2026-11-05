"""Run a pad segment from a save state with the backports on and build a contact sheet of the moments that matter.

  python tools/bp_shots.py --state qa/bp/slide_metal/metal_start.cycstate --segment tests/routes/bp/slide_start.route
         --feature slide --mm4 "Mega Man 4 (USA).nes" --out qa/bp/sheets/slide_metal_start --pick slide

--pick slide   frames with a slide pose or dust (from the --mm2bp-log), every STEP frames
--pick charge  frames with a charge flash or a charged shot, every STEP frames
Evidence only (developer tool); the PNG frames are deleted after the sheet is made unless --keep.
"""
import argparse, json, os, shutil, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
import qa_route  # noqa: E402
from PIL import Image, ImageDraw  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--exe', default=str(ROOT / 'build' / 'MegaMan2Recomp.exe'))
    ap.add_argument('--rom', default=str(ROOT / 'Mega Man 2 (USA).nes'))
    ap.add_argument('--state', required=True)
    ap.add_argument('--segment', required=True)
    ap.add_argument('--mm4', required=True)
    ap.add_argument('--feature', action='append', default=['slide', 'charge'])
    ap.add_argument('--out', required=True)
    ap.add_argument('--pick', choices=['slide', 'charge'], required=True)
    ap.add_argument('--step', type=int, default=4)
    ap.add_argument('--max', type=int, default=24)
    ap.add_argument('--keep', action='store_true')
    a = ap.parse_args()
    out = Path(a.out)
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    env = dict(os.environ, SDL_VIDEODRIVER='dummy')
    probe = subprocess.run([a.exe, a.rom, '--load-state', a.state, '--frames', '0', '--no-save', '--mm4-rom', a.mm4] +
                           sum([[f'--{f}', 'on'] for f in a.feature], []), capture_output=True, text=True, env=env)
    base = next((int(l.split()[-1]) for l in probe.stdout.splitlines() if 'continuing at frame' in l), None)
    if base is None:
        print('state refused:', probe.stdout[-300:], probe.stderr[-300:])
        return 2
    last, lines = qa_route.expand(a.segment, base)
    (out / 'input.txt').write_text('\n'.join(lines) + '\n')
    cmd = [a.exe, a.rom, '--no-save', '--load-state', a.state, '--frames', str(last + 90), '--input', str(out / 'input.txt'),
           '--mm4-rom', a.mm4] + sum([[f'--{f}', 'on'] for f in a.feature], []) + \
          ['--mm2bp-log', str(out / 'bp.log'), '--screenshot', str(out / 's.png'), '--shot-every', '2']
    r = subprocess.run(cmd, capture_output=True, text=True, env=env)
    if r.returncode:
        print(r.stdout[-500:], r.stderr[-500:])
        return r.returncode
    rows = [json.loads(l) for l in (out / 'bp.log').read_text().splitlines()]
    picks = []
    for j in rows:
        f = base + j['frame']
        if f % 2:
            continue
        sl, ch = j['slide'], j['charge']
        on = (sl['active'] or sl['dust']) if a.pick == 'slide' else (ch['flash'] or any(ch['shots']))
        if on:
            picks.append((f, j))
    sel = picks[::max(1, a.step // 2)]
    if len(sel) > a.max:
        sel = sel[::(len(sel) + a.max - 1) // a.max]
    if not sel:
        print('nothing to show')
        return 3
    W, H, cols = 176, 112, 4          # a 88 x 56 window around Mega Man at 2x
    sheet = Image.new('RGB', (cols * W, ((len(sel) + cols - 1) // cols) * (H + 12)), (30, 30, 30))
    d = ImageDraw.Draw(sheet)
    for i, (f, j) in enumerate(sel):
        p = out / ('s_%05d.png' % f)
        if not p.exists():
            continue
        im = Image.open(p).convert('RGB')
        sx = max(0, min(256 - 88, j['sx'] - 44))
        cy = max(0, min(240 - 56, j['y'] - 28))
        tile = im.crop((sx, cy, sx + 88, cy + 56)).resize((W, H), Image.NEAREST)
        sheet.paste(tile, ((i % cols) * W, (i // cols) * (H + 12) + 12))
        d.text(((i % cols) * W + 2, (i // cols) * (H + 12)), f'{f} st{j["status"]}', fill=(255, 255, 0))
    sheet.save(out / 'sheet.png')
    if not a.keep:
        for p in out.glob('s_*.png'):
            p.unlink()
    print(out / 'sheet.png', len(sel), 'frames')
    return 0


sys.exit(main())
