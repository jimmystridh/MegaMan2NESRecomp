"""Save-state continuation test: a state loaded in a fresh process must continue exactly like the
uninterrupted run (runner/cyc/README.md, Save states).

usage: ws_state_test.py ROUTE FRAME TOTAL OUTDIR [--exe EXE] [mod options...]
Run A plays the route for TOTAL frames, saving a state after FRAME.  Run B loads that state in a new
process and plays on to TOTAL.  Every --hash-out line after FRAME must be identical.
"""
import subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import qa_route

ROOT = Path(__file__).resolve().parent.parent

def hashes(p):
    rows = {}
    for line in Path(p).read_text().splitlines():
        a, _, b = line.partition(' ')
        if a.isdigit():
            rows[int(a)] = b
    return rows

def main():
    route, frame, total, out = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), Path(sys.argv[4])
    rest = sys.argv[5:]
    exe = str(ROOT / 'build_ws' / 'MegaMan2Recomp.exe')
    if '--exe' in rest:
        i = rest.index('--exe'); exe = rest[i + 1]; del rest[i:i + 2]
    out.mkdir(parents=True, exist_ok=True)
    qa_route.STATES.clear()
    _, lines = qa_route.expand(route)
    (out / 'input.txt').write_text('\n'.join(lines) + '\n')
    rom = str(ROOT / 'Mega Man 2 (USA).nes')
    base = [exe, rom, '--input', str(out / 'input.txt'), '--no-save'] + rest
    state = out / 'state.cycstate'
    with open(out / 'a.log', 'w') as f:
        subprocess.run(base + ['--frames', str(total), '--hash-out', str(out / 'a.hash'), '--save-state', f'{frame}:{state}'],
                       stdout=f, stderr=subprocess.STDOUT, check=True)
    with open(out / 'b.log', 'w') as f:
        subprocess.run(base + ['--frames', str(total), '--hash-out', str(out / 'b.hash'), '--load-state', str(state)],
                       stdout=f, stderr=subprocess.STDOUT, check=True)
    a, b = hashes(out / 'a.hash'), hashes(out / 'b.hash')
    common = [k for k in sorted(b) if k in a]
    diff = [k for k in common if a[k] != b[k]]
    print(f'compared {len(common)} frames after {frame}: {len(diff)} differ' + (f', first {diff[0]}' if diff else ''))
    return 1 if diff or not common else 0

if __name__ == '__main__':
    sys.exit(main())
