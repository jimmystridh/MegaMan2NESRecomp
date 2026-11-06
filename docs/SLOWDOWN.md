# Mega Man 2: slowdown reduction

Opt-in mod `mega-man-2-usa.enhancement.slowdown` (feature `slowdown`, group Gameplay). Developer option
`--mm2-slowdown on|off|N`. Source: `src/mm2_slowdown.c`, `mods/slowdown_plugin.c`.

## What slows down, and what the mod does

Mega Man 2's frame work (objects, collisions, sprite pass, scrolling) is done in its main loop; the NMI only sends the
result. `home/nmi.asm` runs its update (OAM DMA, scroll, palette, tile uploads, `znmi_frame`++) only when the main loop is
waiting (`znmi_wait` = `$1D` = 0, cleared by `_nmi_wait_*`); otherwise it skips the update and the game logic stalls for
that frame. That is the console's slowdown.

* **Lag frame** (the metric used everywhere here): a frame that ends with `$1D` nonzero, i.e. the NMI about to arrive finds
  the main loop still busy. Counted in `--mm2-lag-log` (`lag` column; `render` = BG or sprites enabled, so loading
  screens with rendering off are separated out).
* **Game frame cost**: CPU cycles from an NMI that ran its update to the main loop's next write of 0 to `$1D`
  (`--mm2-lag-cost`, uses the cycle trace). A frame lags when this exceeds the frame (29,780 cycles, 113.67 per scanline).

The engine's CPU-budget enhancement (`cyc_set_extra_scanlines`, `runner/cyc/PROJECTS.md`; MMC1 and MMC3 boards) adds blank
scanlines after scanline 240, before the NMI, with the APU paused for those lines. The main loop gets that CPU time
before the NMI is due; picture, 60 Hz pace and sound are those of stock timing (the first 305 frames of a boot,
title music included, are sample-identical to stock; see Validation).

## Amount

`MM2_SLOWDOWN_LINES` = **262** (the engine's maximum). Measured with the widescreen mod at 32:9 and widened spawns (the
worst case: more live objects), slide and charge on, over the 14 stage/Wily routes (`tests/routes/stage_*`, `wily_*`),
and on the owner's 4.5 minute session replay (`qa/owner/replay`, 16,149 frames, free-running from each segment's checkpoint with its recorded inputs, the owner's mods on): stock 222 lag frames (1.38 %; segments 5 and 9 lag 10.7 % and 24 %), 262 lines 2 (0.01 %, both in the first segment's stage-select/boot transition).

| | lag frames (rendering on) |
|---|---|
| stock timing (0 lines), 14 routes, 109,207 frames | 1,115 (1.02 %); Wood Man's stage 334 (5.7 %), Bubble Man's 274 (4.6 %), Wily 2 171 (2.2 %) |
| 128 lines (Mega Man 3's amount), same routes | 40 (0.04 %); all but 6 in Wood Man's stage |
| **262 lines (shipped)**, same routes | **2 (0.002 %)**: one in Wood Man's stage at a screen transition (frame 2152, 74,501 cycles: a loading frame), one in Bubble Man's stage |

The busiest scene found, Wood Man's stage with widened spawns, needs up to 48,473 cycles per game frame (165 lines), so 128
is not enough there and 262 leaves 11,000 cycles of headroom.

## Default and netplay

* Default **off** in the manifest (`default_enabled = false`), like every Mega Man 2 mod: a stock install and every
  headless harness run keep the console's timing, and the mods-off hashes equal the stock build's (`tools/bp_modoff.ps1`).
  The owner's play set enables it together with the widescreen mod (a widened view puts more objects live, which is what makes
  the lag worse); flipping the default is one manifest line.
* It changes the guest's timing, so every peer would have to run the same amount for a match to agree
  (`recomp-template/NETPLAY.md#host-optimization-capabilities`: a guest-affecting path is ineligible unless all peers settle
  it before frame 0). It is not negotiated: while on, the session is **local only** (`nes_mod_set_local_only`). Save states
  carry the selection (engine state v2); loading one re-applies the selection of the running session.

## Tools

* `--mm2-slowdown on|off|N`, `--mm2-lag-log FILE` (per frame CSV: frame, lag, render, stage, status, skipped NMIs,
  game-frame cost max/avg/count), `--mm2-lag-cost`. TCP `mm2_slowdown` (`{"enabled": true}`) returns the counters.

## Validation (build fix/bp-owner1)

* Lag: per-route CSVs from `--mm2-lag-log` (a frame is lag when the NMI will skip its update); tables above.
* Mods off == stock: 14 stage/Wily routes, per-frame hashes of the build with every mod off equal those of the build
  before this change (14/14 identical).
* Native vs `--interp-only` with slide, charge, widescreen 32:9 and 262 extra lines on: 6/6 routes identical per-frame hashes.
* State sweep (6 states per route, 300 frames each, with all mods and 262 lines): 18/18 continuations identical.
* Audio: the first 305 frames of a boot (title music) are sample-identical to stock with 262 lines (the APU is paused in the
  extra lines); later frames differ because the lag frames of stock shift the game's timeline, not the pitch (equal length).
