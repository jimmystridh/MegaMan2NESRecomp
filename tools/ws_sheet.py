"""Contact sheets of the presented pictures ws_route.py wrote.

usage: ws_sheet.py MODEDIR [--cols N] [--scale S] [--only wide]
Writes MODEDIR/<route>/sheet.png (frames labelled with the compositor's reason
when log.jsonl is there) and prints, per route, the reason histogram.
"""
import argparse, json, collections
from pathlib import Path
from PIL import Image, ImageDraw

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('modedir'); ap.add_argument('--cols', type=int, default=2)
    ap.add_argument('--scale', type=float, default=0.5); ap.add_argument('--only', default='')
    a = ap.parse_args()
    for d in sorted(Path(a.modedir).iterdir()):
        if not d.is_dir():
            continue
        reasons = {}
        hist = collections.Counter()
        log = d / 'log.jsonl'
        if log.exists():
            for i, l in enumerate(log.open()):
                try:
                    j = json.loads(l)
                except ValueError:
                    break
                reasons[i] = j['reason']; hist[j['reason']] += 1
        shots = sorted(d.glob('p_*.png'))
        keep = []
        for s in shots:
            fr = int(s.stem.split('_')[1])
            r = reasons.get(fr, '?')
            if a.only and r != a.only:
                continue
            keep.append((fr, r, s))
        print(d.name, dict(hist))
        if not keep:
            continue
        ims = []
        for fr, r, s in keep:
            im = Image.open(s).convert('RGB')
            im = im.resize((int(im.width * a.scale), int(im.height * a.scale)))
            c = Image.new('RGB', (im.width, im.height + 10), (30, 30, 30))
            c.paste(im, (0, 10)); ImageDraw.Draw(c).text((2, 0), f'{fr} {r}', fill=(255, 255, 0))
            ims.append(c)
        w, h = ims[0].size
        rows = (len(ims) + a.cols - 1) // a.cols
        sheet = Image.new('RGB', (w * a.cols, h * rows), (0, 0, 0))
        for i, im in enumerate(ims):
            sheet.paste(im, ((i % a.cols) * w, (i // a.cols) * h))
        sheet.save(d / 'sheet.png')

if __name__ == '__main__':
    main()
