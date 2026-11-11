# No Sprite Flicker

**No Sprite Flicker** is a Mega Man 2 feature of its own (Mods screen, group *Display*, **on by default**). It
works at the stock 4:3 width and with the adaptive widescreen (one implementation; the widescreen has no flicker
option any more). It is presentation only: the guest's RAM, CPU and hardware state are exactly the stock game's, so
per-frame machine hashes are identical with it on or off, and no netplay negotiation is needed.

Turn it off in the Mods screen (or `--no-flicker off`) for the console's own picture.

## Where the flicker comes from

* **The 64-slot page.** `_sprites` (home/sprites.asm) builds the OAM page object by object and stops at the 64th
  slot (`_draw_max`). To spread the loss over frames it alternates its order with the frame's parity (Mega Man's
  objects, the enemies, the bars on even frames; the bars, the enemies backwards, Mega Man's objects backwards on odd
  ones), so a crowded frame loses, alternately, the bars or Mega Man, and the enemies after the cut.
* **The PPU's eight sprites a line.** Hardware: the PPU draws the first eight sprites of a line and drops the rest.

With the feature on neither applies: every part of every stage frame is drawn.

## What is drawn

* **Stock width.** The compositor (`src/mm2_ws.c render_stock`) runs at width 256 (engine
  `cyc_render_set_stock_compositing`, `runner/cyc/cyc_render.h`) and paints the PPU's exact background
  (`cyc_render_capture_background`, before the sprite mux) plus every sprite part, each one 8x8 tile the way the PPU
  draws it: pattern table and sprites-enabled bit of its line, the left-8-column clip, flips, and
  behind-background priority against the background's own coverage (`cyc_frame_bg_opaque`). A part the game wrote is
  drawn at its OAM column (a part the game wraps to the other edge stays there, as on the hardware); a part the game
  hides stays hidden. Anything that is not a stage's sprite page (title, menus, stage select, cutscenes, the pause
  menu, the ending) keeps the machine's own picture: the compositor declines the frame.
* **The parts the page never reached.** The hook sites of the widescreen's sprite list (`mm2.widescreen.part*`,
  `object-begin`, `hud-bar`, `oam-dma`; see `docs/WIDESCREEN.md`) record every part the game writes. When the page
  stops at the 64th slot (`mm2.widescreen.draw-max`), at its end (`mm2.widescreen.sprites-done`) the game's own draw
  routines draw the objects it did not reach in an isolated call (`cyc_mod_isolate_begin`: a scratch machine restored
  bit for bit; the camera is placed so the object stands at X `$80`, so the OAM X is exact; frameset timers of
  unreached objects are kept host side so they keep animating). The guest's OAM and the 64-slot cut itself are
  unchanged. A time stopper's loops (`$AA`) keep the game's own page.
* **Priority.** The list is drawn in a fixed order instead of the parity's: health bars and overlays on top, then
  Mega Man and his weapons, then enemies and items, each object's parts in the game's order. Behind-background
  parts stay behind it (Air Man's stage marks every object part so; the host-drawn parts of an object the page did
  not reach carry the same bit).
* **Intentional blinking is the game's own and is kept.** Mega Man's invincibility blink and the boss's
  invincibility flash are decided inside the draw routines (`_is_megaman_object`: `znmi_frame & 2` with
  `zmegaman_invincibility_time`, `aboss_invincibility_time`), so a frame where the game hides the object lists no
  parts for it, and the host-drawn pass calls the same routines. Item blinks and boss-death flashing are likewise
  the objects' own palette and visibility changes. The feature never adds a part the game's routines did not produce.
* **With the widescreen** the same list is drawn at its true world position, margins included; see
  `docs/WIDESCREEN.md`. With the feature off the widescreen draws the game's own page ordered by OAM slot.

## Switching

| | |
| --- | --- |
| Mods screen / in-game Mods menu | **No Sprite Flicker** (`mega-man-2-usa.enhancement.noflicker`), default on |
| `--no-flicker on\|off` | developer override of the saved selection (also `--widescreen-flicker free\|original`) |
| `--widescreen X` | implies `--no-flicker on` unless `--no-flicker` is given (the old default of the widescreen) |
| `--mm2bp-toggle F:noflicker:on\|off` | switch at a frame's end in a running session |
| `--noflicker-audit` | probes: compare each stock-width picture with the native one (see below) |

Headless runs read no mod catalog unless given `--mods-root`, so none of the default-on features (this one, Reduce
Slowdown) apply to `tools/qa_route.py`, `tools/ws_route.py` or any other harness run: their baselines are the stock game
without further flags. `tools/ws_route.py` modes: `off` = nothing passed (the stock baseline), `nf` = stock width
with the feature on, `nfoff` = the feature explicitly off. A harness that passes `--mods-root DIR` must either
use a catalog with the default-on features switched off (state.toml) or pass `--no-flicker off` and
`--mm2-slowdown off` (see docs/SLOWDOWN.md) to keep a stock-identity check meaningful.

## Interactions

* **Save states.** Presentation only. The background capture's record is accepted whether or not the state was
  saved with the capture on (engine `cyc_mod.c`); until a frame completes after loading a state without one the
  frame is the native picture. The sprite record (`mm2.widescreen.frame`) requires the current build's layout.
* **Backports.** The backports' parts are listed through `mm2_sprites_add_native`, so they are drawn with the
  others. Their tile allocator keeps its CHR tiles off every part of the page (including the host-drawn ones), so with
  a backport on, the tile it picks can differ from a run without this feature when it would otherwise have
  collided with a part the page had cut: that is the one case where the guest's CHR RAM can differ with the feature
  on or off (the backports are experimental and off by default).

## Validation (2026-11-06, beads-2dw.30.12)

* **Guest identity.** 14 stage/Wily routes (`tests/routes`), per-frame machine hashes: mods-off equals the stock
  baselines (`qa/routes/*/native.hash`) 14/14; feature on at the stock width equals off 14/14; 32:9 widened spawns
  on vs off 14/14; 32:9 with 4:3 spawns on vs off 14/14 (and equal to stock 14/14). Save/load continuation (`tools/ws_state_sweep.py`, modes `nf`, `32:9`, `32:9/orig`; stage_air, stage_wood, wily_2, 4 states each):
  36/36. (Native vs `--interp-only` parity was not re-run for this change: the guest is untouched.)
* **Picture exactness.** `--noflicker-audit` over the 14 routes: 54,951 stock-width pictures composed; every one
  equals the PPU's picture when the parts the game wrote are drawn in its own OAM slot order, except 10 frames
  (0.018%) of at most 12 pixels in one line at stage starts (the game changes CHR banks while the screen is on; the
  compositor reads the final mapping) and the frames the page cut or a line had over eight sprites (5,585 of them, by design).
  The PPU quirk that a behind-background sprite still hides the sprites below it is reproduced (Wily 2's boss room
  uses it to hide the health bar on alternate pages).
* **Owner flicker states** (`qa/owner/flicker_*.slot01/02.cycstate`, identical files; frame 14528, slide + charge +
  widescreen session; 400 frames each, every frame presented and the native frame beside it): the game's page is cut on every
  frame; off, Mega Man is missing on every other frame, the health bar on the others, the E-tank alternates; on, all are
  drawn every frame at 256 and at 21:9 (evidence `F:/claude-tmp/nf/own/`). With `HOLD 004B 0F` (invincible) in the same
  state Mega Man blinks two frames on, two off, as the game does.

## Measured (beads-2dw.30.11, with `MM2_OAM_PROBE=FILE`, one CSV line per page built; routes `ws_owner_wood`/`ws_owner_heat`, 4300 frames)

The game's own page is cut on 2.1% of its pages in the stock Wood forest, 9.5% with widened spawns (6.5 objects
alive on average against 5.1) and again 2.1% with 4:3 spawns (the guest is the stock game's); Heat Man's blocks 0.1% /
0.2% (16.5 objects alive against 9.8). The owner's session (27 replay segments) cut 36.7% of its pages: two large
robots and Mega Man fill the 64 slots by themselves. The margin parts (objects beyond the picture, 12.8 on average in
the widened Wood run) take no OAM slot: the part hook forces the game's "hidden" path for them. Backport parts (slide
dust, charged shots) are added at `_draw_sprites_done`, after the page's own loop has ended, into whatever slots are
free: they cannot make the game cut its page earlier, and on a page that is already full they are only listed
(2278 listed-only against 15236 written in the owner's session).
