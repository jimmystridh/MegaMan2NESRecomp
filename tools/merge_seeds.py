"""Merge --miss-log files into the seed file: counts add, lines stay sorted.

usage: merge_seeds.py SEEDS MISS [MISS...]   (comment lines of MISS files are dropped)
"""
import sys
from pathlib import Path


def read(p):
    out = {}
    for line in Path(p).read_text().splitlines():
        if line.startswith('4k:'):
            key, _, n = line.partition(' ')
            out[key] = out.get(key, 0) + int(n or 1)
    return out


def main():
    seeds = Path(sys.argv[1])
    header = [l for l in seeds.read_text().splitlines() if l.startswith('#')] if seeds.exists() else []
    merged = read(seeds) if seeds.exists() else {}
    before = len(merged)
    for m in sys.argv[2:]:
        for k, n in read(m).items():
            merged[k] = merged.get(k, 0) + n
    key = lambda k: (int(k[3:5], 16), int(k[6:10], 16))
    seeds.write_text('\n'.join(header + [f'{k} {merged[k]}' for k in sorted(merged, key=key)]) + '\n', newline='\n')
    print(f'{seeds}: {before} -> {len(merged)} instruction starts')


if __name__ == '__main__':
    main()
