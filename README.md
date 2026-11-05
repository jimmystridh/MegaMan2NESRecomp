# Mega Man 2 (NES) — NESRecomp

Static recompilation of *Mega Man 2* (USA) on the NESRecomp cycle backend.
Supply your own ROM: `Mega Man 2 (USA).nes`, payload CRC32 `0FCFC04D`
(MMC1/SGROM). The ROM is never committed or bundled.

```bat
setup.bat
_build.cmd            rem Release build in build\ (set NESRECOMP_ROOT_OVERRIDE for an engine worktree)
build\MegaMan2Recomp.exe "Mega Man 2 (USA).nes"
```

## QA routes

`tests/routes/*.route` are headless input schedules with QA cheats
(`runner/cyc/README.md`, "QA cheats"). `tools/qa_route.py ROUTE` runs a
route natively and `--interp-only`, compares per-frame hashes, writes
screenshots and the instruction starts the interpreter ran (`miss.txt`);
`tools/merge_seeds.py cyc_seeds_usa.txt qa/routes/*/miss.txt` folds those into
the native coverage seeds.

Teleporting uses the game's own respawn: Mega Man's death picks the checkpoint
from his screen (`$0440`, `home/megaman_death.asm` in the
[lsmmega/mm2](https://github.com/lsmmega/mm2) disassembly), so a route pokes
the screen of the wanted checkpoint and drops him into a pit (`$04A0` ≥ `$E8`).
