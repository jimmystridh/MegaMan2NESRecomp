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
| Sprite flicker | **None** (default: every sprite part, every frame) / the game's own flicker |

Developer overrides (win over the saved Mods selection; headless runs accept them too):

```
MegaMan2Recomp.exe --widescreen fit|16:9|21:9|32:9|off
                   --widescreen-spawns widened|classic
                   --widescreen-hud edges|center
                   --widescreen-flicker free|original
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
* **Hook order.** A hook runs *before* its instruction, so a site that changes what an instruction is about to
  store or read must sit after the instruction that computes it. The enemy-loop sites are the `LDY`/`LDA`
  after `STA $2F` ($9283, $92BA), not the store ($9281, $92B8): a site on the store lost its pokes of `$2E`/`$2F`
  and every object in the margin was deleted the frame it spawned (and its spawn-table entry consumed). All
  sites were audited for this ordering; `tools/ws_census_check.py` (below) guards the class.
* **Culling and hit boxes (both modes).** Every on-screen decision of the object phases is made in the camera's
  8-bit frame (`$2E`/`$2F` = object minus camera before each enemy handler; the mover's `[8, $F8)` test; the 8-bit
  hit tests that wrap at 256). An object inside the widened view but near or beyond the native picture is
  handled in its own frame. (1) The mover's two on-screen test blocks run with the camera placed on the object
  (hook sites at their start and past their `BNE`), and only those: the rest of the handler sees the real camera,
  so what a handler spawns "at the screen edge" (the pipi generator's birds, the anko lamp's children) is placed at
  the real edge. (2) Beyond the native picture, where its 8-bit values wrap and `$2F` deletes it, `$2D`/`$2E`/`$2F`
  and the weapons' collision X (`$06E0`) are replaced by an object-centred frame (saturated to +-127: farther than
  any hit box); inside the picture they are left alone, because handlers use them as screen positions, and only
  the weapons' collision X are rewritten for margin weapons (a weapon out of reach gets a no-hit value). No
  deletion, no wrapped hit test (no phantom hit boxes, shots hurt enemies in the margin). An object outside the
  widened view keeps the real camera and is culled as before; one deep inside the picture (48-207) is never
  touched. The weapon loop (`_run_weapons_trajectory`) places the camera on each weapon for the whole handler.
  Boss rooms and shafts (single-screen runs) have no margin, so they run the original logic.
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
  while it scrolls out; the shaft, a one-screen run, has nothing).  The scroll never moves the picture
  sideways: from the second frame of the transition (`$37` bit 0) to its last the native picture's column and
  the bars' column are held, and the terrain limits are those of the room the camera is in.  The game bumps Mega Man's
  screen id (`INC/DEC aobject_screen`) before the scroll and the camera's (`zscreen_id`) after it, and the run
  registers (`$14`/`$15`) and scroll index (`$38`) only when it ends: Mega Man's column is the camera's during the
  transition (his id counts a stacked screen, not a screen to the right: taking it literally drew him a screen
  to the right and hid his OAM parts as phantoms for ~90 of the 125 frames of a fall; the guest's OAM now keeps them, so widened
  runs through a vertical transition differ from earlier builds from that frame on, 4:3 spawns and mod-off do not), and the run the camera is in
  during the second half comes from the scroll table (`mm2_world_vertical_arrived`).  After the transition the view
  anchors to the new run: extents that shrink (a fall into a shaft) are taken at once, so no terrain that is not
  beside the room is drawn; extents that grow (a shaft opening onto a wide room) are revealed at 8 px a frame; and the native
  picture's column follows its target at no more than 5 px a frame, so it slides to its new place instead of jumping.
* **4:3 spawns = the stock game.** In this mode none of the hook sites that change the game's logic is on (the
  widened window, the object frames, the mover/weapon/stand cameras, the zone-marker rule, the part hider): the
  guest's RAM, CPU and hardware state are exactly the unmodified game's (per-frame machine hashes equal mod-off on
  every QA route in full). The objects the original window has not created yet are *previews*, drawn host side
  (`src/mm2_ws_preview.c`): at each frame start the spawn-table entries beyond the window that no slot holds
  (items already taken excluded) are created and drawn by the game's own `_generate_enemies`/`_generate_items` and
  `_draw_enemies_with_animation` inside an isolated guest call (`cyc_mod_isolate_begin`: a machine whose cycles clock
  nothing, restored at the end), with the camera placed so the object stands at X `$80` and its OAM X is exact. A
  preview is therefore the game's own first frame of that object (invisible generators draw nothing), animates in
  place, is drawn under the real sprites, never over the native picture, and is gone in the frame the game creates
  the real object. Previews are limited to the wide view of the current run, like the terrain.
* **Zone markers.** Some spawn-table entries are scripted triggers, not creatures: the "remove" objects
  (`LDA #T; STA $00; JMP $9652`) delete every object of type T when they come alive; the pipi, mole, kukku, claw and
  m_445 *generators* (single-instance objects that spawn creatures at the screen edge until a marker ends their zone)
  rely on them. The wide window creates a generator and its end marker in the same frame, and the marker removed the
  generator at once (Wily 1: no pipi, no birds; Wily 2: no moles). Two rules restore the original order of events:
  a marker waits frozen until the original window would have created it, and when it
  removes objects it spares those the original window would create *after* it (a later table entry going right, an
  earlier one going left; hook sites `zone-remove`/`zone-remove-end` at `$9652`/`$9666`).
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
* **Scene, from the game's own state.** Whether the picture is a stage is decided by hook sites at the scene entries
  (the jump tables of banks $0D and $09: stage select, pause menu, castle, title, game over, ending, weapon get,
  credits turn it off; a stage's start and any `_sprites` call turn it on), never guessed from how well the map
  matches the nametables. The weapon get and the stage select are a centered native picture; water frames that skip
  `_sprites` stay wide.  The pause menu (`_open_menu`, entered through the bank $0D jump table at $8003) is a third
  scene value, `MM2_SCENE_MENU`: a stage frozen under the menu's window, so the picture stays wide.  The window is
  drawn into the nametables over the stage and the game hides every sprite, so the margins show the stage
  without sprites; the camera is the one the stage was paused at (the menu moves `$20`/`$1F` for its own drawing
  in Quick Man's beam rooms and the Wily boss rooms), the nametables are not remembered as terrain, and the scroll
  check is skipped.  Until the next `_sprites` call (the menu has closed) the scene stays `MENU`.
* **Simulation width.** Spawning, culling and the object frames use the widest window seen since the stage start or
  respawn and never shrink inside a room, so resizing a Fit window cannot despawn what a wider view created or
  consume entries that then never respawn; widening again creates the newly reachable entries. (Because the
  simulation depends on the window the mod is local play only; saves record the width.)
* **Save states** record the mod's frame latch and the sprite page being built (a frame boundary can fall between two
  parts of an object: the part hook's decision depends on the current object), the dormant-marker state of every slot,
  the object frame in flight, the zone-marker removal in flight and the simulation width (`mm2.widescreen.frame`,
  `mm2.widescreen.game`), so a loaded state continues exactly as the uninterrupted run (`tools/ws_state_test.py`
  for one state, `tools/ws_state_sweep.py` for many per route and mode). 4:3 previews are recomputed every frame. States from earlier builds load with that state re-derived.
* **Item-1/2/3 platforms** (weapon slots 2-4, the loop at $8D86) use the same standing fix as enemy platforms. A
  platform whose centre is beyond the picture can only be stood on within its stand width of Mega Man, which needs
  him at the screen edge, where the door/limit check (`CPY #$EC`) fires first, so this is not reachable in play; the
  hook is there so the case is never wrong.
* **Screens that stay native.** Anything that is not a stage's map
  (title, stage select, menus, password, get-weapon, cutscenes, the Wily castle
  map, ending), and boss arenas the game draws
  itself (Mecha Dragon, Guts Tank, Wily machine: nametable != map decode or an
  offset scroll) keep the centered native picture with black around it. The
  decision is made per frame from the nametables, so it follows the game.

* **Sprite flicker (option, default none).** `_sprites` (home/sprites.asm) builds the OAM page object by object and
  stops at the 64th slot (`_draw_max`); it alternates its order with the frame's parity (Mega Man's objects, the
  enemies, the bars on even frames; the bars, the enemies backwards, Mega Man's objects backwards on odd ones), so a
  crowded frame loses, alternately, the bars or Mega Man, and the enemies after the cut: that is the flicker of
  the health bars, Mega Man, items and enemies the owner saw.  (The PPU's 8-per-line limit is another, hardware, flicker;
  the wide compositor draws from its own parts list and has no such limit.)  With *None* the compositor
  draws every part: the parts the page never reached are drawn by the game's own draw routines in an isolated
  call at the page's end (`mm2.widescreen.sprites-done`, after `mm2.widescreen.draw-max` marked the cut; the same scratch-machine
  technique as the 4:3 previews: the guest is untouched, the camera is placed so the object stands at X $80 and the OAM X
  is exact, frameset timers of unreached objects are kept host side so they keep animating), and the list is
  ordered by object, not by parity: bars and overlays on top, then Mega Man, his weapons, enemies and items.  The guest's OAM
  and the 64-slot cut itself are unchanged (the guest hashes are the same with either choice); a time stopper's loops
  (`$AA`) keep the game's own page.  `MM2_OAM_PROBE=FILE` (environment) writes one CSV line per page built
  (parity, slots used, whether it was cut, objects alive), also with the mod off, to measure it.
  Measured (beads-2dw.30.11, with that probe; routes `ws_owner_wood`/`ws_owner_heat`, 4300 frames): the game's own
  page is cut on 2.1% of its pages in the stock Wood forest, 9.5% with widened spawns (6.5 objects alive on average against 5.1) and
  again 2.1% with 4:3 spawns (the guest is the stock game's); Heat Man's blocks 0.1% / 0.2% (16.5 objects alive against 9.8).  The
  owner's session (27 replay segments) cut 36.7% of its pages: two large robots and Mega Man fill the 64 slots by themselves.
  The margin parts (objects beyond the picture, 12.8 on average in the widened Wood run) take no OAM slot: the part hook
  forces the game's "hidden" path for them.  Backport parts (slide dust, charged shots, `mm2_sprites_add_native`) are added at
  `_draw_sprites_done`, after the page's own loop has ended, into whatever slots are free: they cannot make the game cut its page
  earlier, and on a page that is already full they are only listed (2278 listed-only against 15236 written in the owner's session).
  What does make the page fill more often with widened spawns is that more objects are alive near the picture.

## Hook sites (game.toml)

`tools/hook_sites.py` lists them with the routine each is in and checks
`game.toml` against the ROM (`--check`). Sites carry a content key (8 bytes'
CRC32), so they fire only where that code is mapped. All are in the fixed bank
or bank `$0E`.

## Validation

`tools/ws_route.py` runs the QA routes (`tests/routes`, plus the long
`ws_walk_*.route` set) with a mode, writes hashes, a per-frame JSON log and
presented pictures; `tools/ws_sheet.py` makes contact sheets.

Regression checks (all headless):

```
python tools/ws_route.py OUT off      ROUTES... --census --frames N   # stock census (works with the mod off)
python tools/ws_route.py OUT 32:9     ROUTES... --census --frames N   # widened spawns
python tools/ws_route.py OUT 32:9,classic ROUTES... --census --frames N   # 4:3 spawns
python tools/ws_census_check.py OUT/off OUT/32-9 [--min-stock 40]         # per-type alive frames, stock vs mod
python tools/hook_sites.py --check                                         # game.toml sites vs the ROM
python tools/ws_state_test.py ROUTE FRAME TOTAL DIR --widescreen 32:9      # save-state continuation
```

The census check catches a hook that culls or never creates a type (a type alive for N frames in the stock run must
be alive for at least 0.4 N with the mod on). It applies to widened spawns; with 4:3 spawns the guest is the stock
game, so `ws_route.py ... 32:9,classic` hashes must equal the mod-off hashes line for line (compare with
`--hash-out` files), and the sweep `tools/ws_state_sweep.py` checks save-state continuation for many states per
route, in mod-off, widened and 4:3 modes.

See the bead beads-2dw.30.2 and the commit messages for the measured results.
