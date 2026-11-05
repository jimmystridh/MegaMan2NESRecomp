# Adaptive widescreen (experimental)

Enable **Adaptive Widescreen (Experimental)** in the launcher's **Mods** screen
or the in-game menu's **Mods** section. It is off by default; with it off the
program runs exactly as without it (identical per-frame machine hashes), and the
ROM image is never changed.

Options:

| Option | Values |
| --- | --- |
| Aspect | **Fit window** (adaptive, 16:15 .. 32:9), 16:9 (426), 21:9 (560), 32:9 (854) |
| Enemies and items | **Spawn across the wide view** (default) / **4:3 spawns** (original activation timing) |
| Health bars | **Screen edge** (default) / beside the playfield |

Developer overrides (win over the saved Mods selection; headless runs accept them too):

```
MegaMan2Recomp.exe --widescreen fit|16:9|21:9|32:9|off
                   --widescreen-spawns widened|classic
                   --widescreen-hud edges|center
                   --widescreen-log FILE      one JSON line per frame (probes)
MegaMan2Recomp.exe ROM --hash-out H --present-out P.png --present-every N --present-size 1920x1080 --widescreen fit
```

## What is widened

* **Terrain.** The 256x240 picture the game draws stays authoritative in its own
  window. Beyond it the compositor draws the stage's map the way the game
  streams it (stage bank `stage & 7`: 32x32 blocks at `$8000`, one attribute
  byte per block at `$8400`, the column-major map at `$8500`; verified equal to
  the nametables on the native window every frame). The terrain the native
  window has shown is remembered (a wall the Crash Bomber broke stays broken in
  the margin) until the next checkpoint load.
* **Sprites.** `_object_common` computes every part's X in 8 bits, so an
  object beyond the picture wraps to the other side and a part crossing the
  edge is dropped. Hook sites record every part of every object with its true
  16-bit world position; the list is latched with the OAM page at the NMI's OAM
  DMA, and the compositor draws from it. A part the game would write at a
  wrapped position is hidden in its OAM (the hook forces the game's own
  "hidden" path), so phantoms never spend the 64-slot budget.
* **Camera / sections.** The game scrolls through *runs* of screens
  (`$14`-`$15`: first and last screen of the horizontal run) separated by
  doors, shafts and boss rooms. The wide view anchors to the run's edges, so
  nothing beside a shaft, a boss room or the start of a stage is invented: a
  run narrower than the canvas is centered with black around it. Section
  changes (door scrolls) glide at 8 px/frame instead of snapping.
* **Spawning (default).** `_find_objects` brings an enemy or item to life when
  its (screen, X) enters `[camera, camera + 255]`, computed into `$08-$0B`. A
  hook there widens the window to the visible part of the current run, so
  enemies and items appear across the whole view and stay live. With **4:3
  spawns** the window is left alone: things appear at the original timing, at
  the native picture's edge.
* **Culling and hit boxes (both modes).** Every on-screen decision of the object
  phases is made in the camera's 8-bit frame (`$2E`/`$2F` = object minus camera
  before each enemy handler; the mover's `[8, $F8)` test; the 8-bit hit tests
  that wrap at 256). An object inside the widened view but near or beyond the
  native picture runs its handler in its own frame: the camera is placed so the
  object stands at `$80`, Mega Man's `$2D` and the weapons' collision X
  (`$06E0`) are expressed against it, `$2F` is 0. Everything the handler
  computes is the original computation of an object mid-screen: no deletion, no
  wrapped hit test (no phantom hit boxes, shots hurt enemies in the margin). An
  object outside the widened view keeps the real camera and is culled as
  before; one deep inside the picture is never touched. The same is done per
  weapon (`_run_weapons_trajectory`). Boss rooms and shafts (single-screen
  runs) have no margin, so they run the original logic.
* **Rooms joined by doors.** A run's table entry (`$B400` of the stage bank, the
  one `_load_stage_scrolling` reads) has a `$20` flag when its exit is a door into the
  next run: those screens sit side by side in the map. The wide view shows the whole
  chain (a boss corridor, the boss arena beyond its door, the corridor behind the arena),
  because the terrain is real on both sides; spawning stays limited to the current run.
  `python tools/ws_runs.py` lists every run, its chain and which have nothing beside them
  (`docs/WIDESCREEN_RUNS.txt`): 76 of 128 runs, the vertical shafts and the Wily arenas that
  no door joins, keep black margins because the map has no screen beside them.
* **Vertical transitions.** The two nametables hold the screen being left and the screen
  scrolled into; each line picks its screen from the scroll's vertical bit, and the margins
  draw each screen's own neighbours (a wide run above a shaft keeps its terrain beside it
  while it scrolls out; the shaft, a one-screen run, has nothing).
* **Previews (4:3 spawns).** The spawn window is widened as in the default mode, but an
  object that appears outside the native picture is *frozen*: it is drawn (animated in
  place) and untouched by its handler (the dispatch `jmp ($0008)` is pointed at an RTS), so it
  cannot move, hit or be hit, until it enters the native picture, which is exactly when the
  original window would have created it. It then runs from the state it was created in. A
  preview that leaves the wide window is deleted the way the original deletes it
  (`_set_object_is_oob`), and the spawn table retreats past it as in the original.
* **Slots.** The 16 enemy/item slots can run out. The wide spawn window is limited by the
  stage's spawn tables (`$B600`/`$B700` enemies, `$BA00`/`$BA40` items, read from the stage
  bank): the entries the original window consumes come first (the original consumes an entry
  even when no slot is free, its own loss), then the extra ones nearest the camera, leaving 4
  slots free; an extra entry that does not fit stays in the table until the camera reaches it.
  `slot_full_events`, `frames_16_of_16`, `reserve_frames` in the log measure it per route (see
  the bead for the numbers); the same count appears with the mod's limiter idle (Crash Man's
  checkpoint start), i.e. it is the original's own loss.
* **Standing on platforms.** `_check_stand_object` compares 8-bit camera-relative X; for a
  platform beyond the picture the camera is placed on Mega Man (or out of reach for one
  128 or more pixels away) for that one subtraction.
* **Screens that stay native.** Anything that is not a stage's map
  (title, stage select, menus, password, get-weapon, cutscenes, the Wily castle
  map, ending), vertical screen transitions, and boss arenas the game draws
  itself (Mecha Dragon, Guts Tank, Wily machine: nametable != map decode or an
  offset scroll) keep the centered native picture with black around it. The
  decision is made per frame from the nametables, so it follows the game.

## Hook sites (game.toml)

`tools/hook_sites.py` lists them with the routine each is in and checks
`game.toml` against the ROM (`--check`). Sites carry a content key (8 bytes'
CRC32), so they fire only where that code is mapped. All are in the fixed bank
or bank `$0E`.

## Validation

`tools/ws_route.py` runs the QA routes (`tests/routes`, plus the long
`ws_walk_*.route` set) with a mode, writes hashes, a per-frame JSON log and
presented pictures; `tools/ws_sheet.py` makes contact sheets.

See the bead beads-2dw.30.2 and the commit messages for the measured results.
