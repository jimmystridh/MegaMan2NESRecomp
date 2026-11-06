"""Widescreen + backports evidence: run a pad segment from a save state with all three mods on and make a contact sheet
of the presented (wide) pictures at the moments that matter.

  python tools/int_shots.py --state S --segment tests/routes/bp/charge_start.route --mm4 ROM --out DIR --pick charge
         [--widescreen 32:9] [--exe build_int\MegaMan2Recomp.exe] [--size 1708x480] [--step 6] [--max 12]
"""
import argparse, json, os, shutil, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
import qa_route  # noqa: E402
from PIL import Image, ImageDraw  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--exe', default=str(ROOT / 'build_int' / 'MegaMan2Recomp.exe'))
    ap.add_argument('--rom', default=str(ROOT / 'Mega Man 2 (USA).nes'))
    ap.add_argument('--state', required=True)
    ap.add_argument('--segment', required=True)
    ap.add_argument('--mm4', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--pick', choices=['slide', 'charge', 'all'], default='all')
    ap.add_argument('--widescreen', default='32:9')
    ap.add_argument('--size', default='1708x480')
    ap.add_argument('--step', type=int, default=6)
    ap.add_argument('--max', type=int, default=12)
    ap.add_argument('--from-frame', type=int, default=0)
    ap.add_argument('--to-frame', type=int, default=10 ** 9)
    ap.add_argument('--cols', type=int, default=2)
    ap.add_argument('--scale', type=float, default=0.5)
    a = ap.parse_args()
    out = Path(a.out)
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    env = dict(os.environ, SDL_VIDEODRIVER='dummy')
    feat = ['--mm4-rom', a.mm4, '--slide', 'on', '--charge', 'on', '--widescreen', a.widescreen]
    probe = subprocess.run([a.exe, a.rom, '--load-state', a.state, '--frames', '0', '--no-save'] + feat, capture_output=True, text=True, env=env)
    base = next((int(l.split()[-1]) for l in probe.stdout.splitlines() if 'continuing at frame' in l), None)
    if base is None:
        print('state refused:', probe.stdout[-300:], probe.stderr[-300:])
        return 2
    last, lines = qa_route.expand(a.segment, base)
    (out / 'input.txt').write_text('\n'.join(lines) + '\n')
    cmd = [a.exe, a.rom, '--no-save', '--load-state', a.state, '--frames', str(last + 90), '--input', str(out / 'input.txt')] + feat + \
          ['--mm2bp-log', str(out / 'bp.log'), '--present-out', str(out / 'p.png'), '--present-every', '2', '--present-size', a.size]
    r = subprocess.run(cmd, capture_output=True, text=True, env=env)
    if r.returncode:
        print(r.stdout[-500:], r.stderr[-500:])
        return r.returncode
    rows = [json.loads(l) for l in (out / 'bp.log').read_text().splitlines() if l.startswith('{')]
    picks = []
    for j in rows:
        f = base + j['frame']
        if f % 2 or not a.from_frame <= j['frame'] <= a.to_frame:
            continue
        sl, ch = j['slide'], j['charge']
        s_on = sl['active'] or sl['dust']
        c_on = ch['flash'] or any(ch['shots'])
        if (a.pick == 'slide' and s_on) or (a.pick == 'charge' and c_on) or (a.pick == 'all' and (s_on or c_on)):
            picks.append(f)
    sel = picks[::max(1, a.step // 2)]
    if len(sel) > a.max:
        sel = sel[::(len(sel) + a.max - 1) // a.max]
    files = []
    for f in sel:
        for cand in (out / ('p_%05d.png' % f), out / ('p_%06d.png' % f)):
            if cand.exists():
                files.append((f, cand))
                break
    if not files:
        print('no frames; presented files:', sorted(p.name for p in out.glob('p*.png'))[:3])
        return 3
    im0 = Image.open(files[0][1]).convert('RGB')
    w, h = im0.size
    sc = a.scale
    tw, th = int(w * sc), int(h * sc)
    cols = a.cols
    sheet = Image.new('RGB', (cols * tw, ((len(files) + cols - 1) // cols) * (th + 12)), (30, 30, 30))
    d = ImageDraw.Draw(sheet)
    for i, (f, p) in enumerate(files):
        im = Image.open(p).convert('RGB').resize((tw, th), Image.NEAREST)
        sheet.paste(im, ((i % cols) * tw, (i // cols) * (th + 12) + 12))
        d.text(((i % cols) * tw + 2, (i // cols) * (th + 12)), str(f), fill=(255, 255, 0))
    sheet.save(out / 'sheet.png')
    print(out / 'sheet.png', len(files), 'frames', f'{w}x{h}')
    return 0


sys.exit(main())
