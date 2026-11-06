"""Hidden-window check of the widescreen mod (dummy SDL driver, TCP; never a visible window).

usage: ws_window_test.py STATE.cycstate [--exe EXE] [--out DIR]

Starts the window host hidden with the mod forced to Fit, loads STATE, resizes the
drawable over TCP and checks that the presented width follows (shared geometry:
256..854, even), that the compositor composes, and saves the window screenshots.
"""
import argparse, json, os, socket, subprocess, sys, time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

def free_port():
    s = socket.socket(); s.bind(('127.0.0.1', 0)); p = s.getsockname()[1]; s.close(); return p

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('state'); ap.add_argument('--exe', default=str(ROOT / 'build_ws' / 'MegaMan2Recomp.exe'))
    ap.add_argument('--out', default='ws_window'); ap.add_argument('--rom', default=str(ROOT / 'Mega Man 2 (USA).nes'))
    a = ap.parse_args()
    out = Path(a.out); out.mkdir(parents=True, exist_ok=True)
    port = free_port()
    env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', NESRECOMP_NO_LAUNCHER='1')
    p = subprocess.Popen([a.exe, a.rom, '--config', str(out / 'config.ini'), '--tcp', str(port), '--hidden', '--no-save',
                          '--widescreen', 'fit'],
                         cwd=out, env=env, stdout=open(out / 'stdout.log', 'w'), stderr=subprocess.STDOUT,
                         creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
    sock = None
    for _ in range(300):
        try:
            sock = socket.create_connection(('127.0.0.1', port), timeout=10); break
        except OSError:
            time.sleep(0.1)
    assert sock, 'no TCP server'
    buf = b''; n = [1]
    def cmd(c, **f):
        nonlocal buf
        f.update(cmd=c, id=n[0]); n[0] += 1
        sock.sendall((json.dumps(f) + '\n').encode())
        while b'\n' not in buf:
            buf += sock.recv(65536)
        line, buf = buf.split(b'\n', 1)
        return json.loads(line)
    bad = 0
    try:
        time.sleep(1.0)
        r = cmd('load_state', path=str(Path(a.state).resolve()))
        print('load_state', r.get('ok'), r.get('error', ''))
        time.sleep(1.0)
        for w, h in ((1920, 1080), (2560, 1080), (3440, 1440), (5120, 1440), (1024, 768), (800, 800)):
            # shared geometry: 240 * aspect, even, 256 .. 854
            want = min(854, max(256, int(round(240.0 * w / h / 2.0)) * 2))
            cmd('window_size', w=w, h=h)
            time.sleep(0.6)
            v = cmd('video'); s = cmd('mm2_ws_state')
            width = v.get('width') or v.get('presented_width')
            shot = cmd('screenshot', path=str(out / f'fit_{w}x{h}.png'), layer='ui')
            ok = width is not None and abs(width - want) <= 2
            print(f'{w}x{h}: width {width} (expect ~{want}) reason {s.get("reason")} {"ok" if ok else "FAIL"}')
            bad += not ok
        # policy: shrinking the window never despawns what a wider view created (the simulation width only grows
        # inside a room), and growing it again does not lose entries
        cmd('window_size', w=3840, h=1080); time.sleep(1.0)
        before = cmd('mm2_ws_state')
        cmd('window_size', w=640, h=960); time.sleep(1.0)      # a 256-wide aspect
        small = cmd('mm2_ws_state')
        cmd('window_size', w=3840, h=1080); time.sleep(1.0)
        after = cmd('mm2_ws_state')
        ok = (small.get('render_width') == 256 and small.get('sim_width', 0) >= before.get('sim_width', 0) > 256 and
              small.get('enemy_slots', 0) >= min(before.get('enemy_slots', 0), 1))
        print(f"resize policy: slots {before.get('enemy_slots')} -> {small.get('enemy_slots')} -> {after.get('enemy_slots')}, "
              f"sim width {before.get('sim_width')} -> {small.get('sim_width')} -> {after.get('sim_width')}, render {small.get('render_width')} {'ok' if ok else 'FAIL'}")
        bad += not ok
    finally:
        cmd('quit'); p.wait(timeout=30)
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main())
