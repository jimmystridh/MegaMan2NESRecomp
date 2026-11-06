r"""Package route save states for a hands-on (windowed) check.

usage: make_eyeball.py [--exe EXE] [--game-args "--widescreen fit"] OUT_DIR STATE.cycstate [STATE...]

--exe selects the build the states were saved with (default build\); --game-args are put on
the .bat's command line (e.g. the widescreen mod's `--widescreen fit` developer override).

For each state: verifies it loads in the headless host (runs 120 frames from
it and keeps a screenshot), copies it into OUT_DIR, and writes OUT_DIR/<name>.bat,
which starts the game directly from that state without replacing a player's
save-state slot. Extra game arguments apply to both validation and launch.
States are tied to the exact build that wrote them; regenerate after a rebuild.
"""
import shutil
import os
import shlex
import json
import socket
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
EXE = ROOT / 'build' / 'MegaMan2Recomp.exe'
ROM = ROOT / 'Mega Man 2 (USA).nes'


def write_launcher(path, game_args):
    command = [sys.executable, '-I', '-B', str(Path(__file__).resolve()), '--launch-state', '--exe', str(EXE)]
    command += [v for a in game_args for v in ('--game-arg', a)] + [str(path)]
    path.with_suffix('.bat').write_text('@echo off\n' + subprocess.list2cmdline(command) + '\n')


def launch_state(exe, state, game_args):
    # --load-state is a headless option. A window loads through its TCP API.
    with socket.socket() as reservation:
        reservation.bind(('127.0.0.1', 0))
        port = reservation.getsockname()[1]
    env = dict(os.environ)
    if '--hidden' not in game_args:
        env.pop('SDL_VIDEODRIVER', None)
        env.pop('SDL_AUDIODRIVER', None)
    flags = (subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS) if os.name == 'nt' else 0
    with state.with_suffix('.launch.log').open('w') as log:
        process = subprocess.Popen([str(exe), str(ROM), '--no-save', '--tcp', str(port)] + game_args,
                                   cwd=exe.parent, env=env, creationflags=flags, stdout=log, stderr=subprocess.STDOUT)
        deadline = time.monotonic() + 20
        while True:
            try:
                connection = socket.create_connection(('127.0.0.1', port), timeout=1)
                break
            except OSError:
                if process.poll() is not None or time.monotonic() >= deadline:
                    if process.poll() is None: process.terminate()
                    raise RuntimeError(f'Preview did not start; see {log.name}')
                time.sleep(0.1)
        with connection, connection.makefile('rwb') as stream:
            stream.write((json.dumps({'cmd':'load_state','id':1,'path':str(state)})+'\n').encode())
            stream.flush()
            response = json.loads(stream.readline())
            if not response.get('ok'):
                process.terminate()
                raise RuntimeError(response)
            print('Preview running:', response, flush=True)
        return process.wait()


def main():
    global EXE
    argv = sys.argv[1:]
    launch = bool(argv and argv[0] == '--launch-state')
    if launch: argv = argv[1:]
    game_args = []
    while argv and argv[0] in ('--exe', '--game-args', '--game-arg'):
        if argv[0] == '--exe':
            EXE = Path(argv[1]).resolve()
        elif argv[0] == '--game-arg':
            game_args.append(argv[1])
        else:
            parts = shlex.split(argv[1], posix=os.name != 'nt')
            game_args += [p[1:-1] if os.name == 'nt' and len(p) >= 2 and p[0] == p[-1] == '"' else p for p in parts]
        argv = argv[2:]
    if launch:
        return launch_state(EXE, Path(argv[0]).resolve(), game_args)
    out = Path(argv[0]).resolve()
    out.mkdir(parents=True, exist_ok=True)
    ok = True
    env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy')
    flags = (subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS) if os.name == 'nt' else 0
    for s in map(Path, argv[1:]):
        name = s.stem
        shot = out / f'{name}.png'
        # --frames is absolute: learn the state's frame, then run 120 frames past it.
        probe = subprocess.run([str(EXE), str(ROM)] + game_args + ['--load-state', str(s), '--frames', '0', '--no-save'],
                               capture_output=True, text=True, timeout=120, env=env, creationflags=flags)
        frame = next((int(l.split()[-1]) for l in probe.stdout.splitlines() if 'continuing at frame' in l), None)
        if frame is None:
            print(f'{name}: REFUSED\n{probe.stdout}{probe.stderr}')
            ok = False
            continue
        r = subprocess.run([str(EXE), str(ROM)] + game_args + ['--load-state', str(s), '--frames', str(frame + 120), '--no-save',
                            '--present-out', str(shot)], capture_output=True, text=True, timeout=300, env=env, creationflags=flags)
        if r.returncode != 0:
            print(f'{name}: run failed\n{r.stdout[-400:]}{r.stderr[-400:]}')
            ok = False
            continue
        shutil.copyfile(s, out / s.name)
        write_launcher(out / s.name, game_args)
        print(f'{name}: ok (frame {frame}), {shot}')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
