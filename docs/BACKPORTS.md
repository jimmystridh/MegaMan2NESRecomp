# Mega Man 2: Mega Man 4 backports (slide, charged Mega Buster)

Two opt-in mods for the Mega Man 2 (USA) cycle-backend port, in one package
(`mega-man-2-usa.backport.mm4`, features `slide` and `charge`, both off by
default, both Experimental). Mega Man 4's mechanics, sprites and sounds come
from the **player's own Mega Man 4 (USA) ROM**; nothing from it is in this
repository, in a release, or in a cache on disk.

These two feature switches apply to both Mega Man and Proto Man, in solo
character exchange and co-op. Enabling Proto Man does not enable either
backport automatically. There are no separate character overrides.

## The donor ROM

Same contract as the Mega Man X mods (`snesrecomp/MegamanXRecomp/docs/mod-source-roms.md`).

| | |
|---|---|
| Image | Mega Man 4 (USA), MMC3, 512 KiB PRG, CHR-RAM; payload CRC32 `2BC67AA8` (file CRC32 `ADBD4E48`), SHA-1 `673a888c468abe33fb0b3f063c6837dd21d5d32b` |
| Selection | Mods screen: each feature has an `[[external_rom]]` picker (`format = "nes"`, normalized SHA-1 and size verified by the mod runtime); enabling a feature without a valid ROM is refused |
| Re-check | `src/mm2_bp_donor.c` re-reads the file at activation: iNES header, 512 KiB, payload CRC32; a clear message goes to the log if it is missing or wrong |
| Storage | the PRG stays in memory for the run. No cache file exists. Tile pixels, sprite parts, palette tables and the sound driver are read from it when the feature turns on |
| Developer options | `--mm4-rom FILE` (before) `--slide on` / `--charge on`, `--mm2bp-log FILE`, `--mm2bp-chr-dump FRAME:FILE`, `--mm2bp-scan FRAME:FILE` |

The mod is refused (feature stays off, message printed) when the data does
not match what the implementation expects (sanity checks on counts, tile
numbers and constants).

## How it is built

Engine mechanisms only (`runner/cyc/README.md`, "Game mods"): hook sites in
`game.toml` (ids `mm2.bp.*`, tools/bp_hook_sites.py writes the blocks and
keys them with the CRC32 of 8 ROM bytes), pokes at those sites, ROM read
overrides for the slide's physics, CHR-RAM uploads between frames, isolated
guest calls for terrain probes, and `audio_mix` for the sounds. While a
feature is off its hooks are disabled and nothing else runs: stock hashes are
identical (tools/bp_modoff.ps1).

| Site | Address | Used for |
|---|---|---|
| dispatch | `$84F9` `_run_megaman` status dispatch | charge counting/firing, slide start and steering (pre-handler) |
| after-run | `$8187`, `$823C`, `$C822` | slide countdown / end, shot steering (post-handler) |
| object-begin | `$CE69` `_object_common` | Mega Man's slide pose and the charged shots are drawn by writing OAM |
| sprites-done | `$CCE5` | the slide dust |
| contact | `$E58A` `_object_hit` | slide hurt box |
| hit-enemy-dmg/-destroy/-after | `$E666/$E669/$E66C` | charged damage, pass-through |
| hit-boss-dmg/-destroy/-final | `$A611/$A612/$A61E` (bank `$0B`) | same, bosses |

New engine capabilities (generic, with tests; engine branch feat/mm2-standup):
`cyc_mod_remove_prg_read_override` (`content_test`) so state-scoped ROM overrides
disappear when the state ends, and `shared = true` on `[[external_rom]]`
(`external_rom_gate_selftest`) so two features of one package use a single
picked file (the Mega Man X mods' shared-ROM behaviour for NES packages).

## Slide (Down + A)

Mega Man 4 reference: state 0 `3C:8130`, slide init `3C:8156`, slide frame
`3C:8353`, stand-up `3C:83C3`.

| | Mega Man 4 | Here |
|---|---|---|
| Start | Down held, A newly pressed, on the ground; blocked when a wall is within 15 px (point x+-15, y+4) | same; MM2 ground statuses 3/4/5/7/8, not on a ladder, not scrolling |
| Direction | held L/R, else facing | same |
| Speed / length | 2.5 px/frame, 26 frames (65 px), measured | same (read from the ROM: timer `3C:8185`, speed forced through MM2's own run-speed table entry) |
| Slide Y | standing Y + 2 | the sprite is drawn 2 lower; the physics centre is unchanged and the ground probe sits on the same line |
| Terrain probes | feet y+10 at x-14/0/+14, sides x+-15 at y+0/+9, head y+0 | feet at x+-14, sides x+-15 at y+2/+6/+11 (MM2's three side probes), set by ROM read overrides that exist only while a slide runs |
| Wall | ends the slide (after the stand-up test) | same |
| Ledge | ends the slide, falls; 1-tile gaps are crossed (feet probe +-14) | same |
| Low ceiling | stand-up blocked if the head probe (y-14, x-14/0/+14) is solid: the slide continues and can reverse | same with MM2's standing head line (y-12), probes by the game's own `_appearing_block_collision` in an isolated call, plus MM2's standable objects (enemy-slot platforms `$160/$170`, Item-1/2/3 platforms `$5A0/$5A3`) overlapping the standing head room |
| A while sliding | with Down: nothing; without Down: jump-out if the head is clear (probe type exactly 0, so not underwater / under a ladder) | same; the jump is MM2's own jump |
| Opposite direction | turns, one step, then the stand-up test (ends it in open space) | same |
| B | no buster during a slide | same; a charge in progress keeps counting and fires when the slide ends |
| Hit while sliding (validated with a real boss contact: `qa/bp/sheets/hurt_real_sheet.png`, script from `tools/bp_hurt_search.py`) | slide hit box, no knockback, hurt anim `$11` (sprites `$0D` body / `$0E` sparks, 3 frames each) for 27 frames, then the slide's timer is 0 and it stands up | same: MM2's hit routine applies damage, 111 frames of invincibility and the spark; the knockback it sets is cancelled and MM2's handler is skipped for the 27 hurt frames, drawing MM4's two poses (read from the ROM) |
| Door / screen change while sliding | no special case | the slide ends (the game scrolls Mega Man itself) |
| Hurt box | slide anim: 8 px shorter, centre 2 lower | same, by adjusting the compare at `_object_hit` |
| Dust | object type 1, 3 tiles for 8/9/9 frames, 26-frame life, fixed in the world, flipped with the pre-slide facing | same |
| Sound | none | none |
| Ice | momentum not applied during a slide | slip speed is cleared when the slide ends |
| Conveyors / wind | MM4's current hook applies | MM2's own conveyor/wind code runs unchanged |
| Ladder top | Down + A slides (no climb-down) | same: `$35` = 1 (top) allows it and Up/Down are masked from the game's ladder code while the slide runs |
| On a ladder, teleport, hurt, boss intro | cannot slide | cannot slide (statuses outside 3/4/5/7/8, `$35` > 1) |

Graphics: the pose is MM4's 11-tile sprite `$1B`, the dust's tiles `$6C/$78/$79`, the hurt poses' 15 tiles. Their CHR RAM
tile ids are chosen per frame by the shared tile allocator (next section), never from fixed slots.

## Charged Mega Buster (hold B)

Reference: prelude `3C:804A`, fire routine `3C:8CCC`, flash tables `3C:926D`.

| | Mega Man 4 | Here |
|---|---|---|
| Counting | counter 1 on the press; +1 per frame while B is held, buster only, states ground/air/slide/ladder; frozen when hurt/dead/teleporting; cleared on death | same (MM2 statuses 3-10; status 0 and a weapon change clear it) |
| Half shot | release at counter `$20`-`$5B` (32+ frames) | same |
| Full shot | release at `$5C`+ (92+ frames); counter loops `$5C`-`$63` | same |
| Flash | Mega Man's sprite palette 0 per the three 16-entry tables indexed `((c>>3)&$FC)|((c>>1)&3)`, from counter `$20`; "unchanged" colours stay Mega Man 2's | same (colours 1-3 at `$0367-$0369`) |
| Sounds (channel ownership) | an effect owns its channel, the music on it is silent for the effect's duration | the effect's channels (`$CF`: pulse 2 for `$21/$22/$27`, triangle + noise for `$3D`) are muted in the host APU's audio stream, audio only (new engine call `cyc_mod_set_apu_audio_mute`), from the frame after the driver takes the channel until the frame after it releases it; MM2's own register writes continue, so the music is heard again the frame the effect ends. Outside effect windows the output is sample-identical to stock (A/B WAV, 145 frames max difference 0) |
| Sounds | `$22` at counter `$32`, `$27` each loop wrap, `$21` half fire, `$3D` full fire | the donor's own sound driver runs on a 6502 core in `mm2_bp_audio.c` (verified bit-identical to a reference run for `$21 $22 $27 $3D`) and its APU writes are synthesised and mixed over the game's audio |
| Lemon | unchanged | unchanged (MM2's own lemon and sound) |
| Half shot object | MM4 lemon speed `$04.33`, 16x16 ball (sprite `$32`), lemon damage, hit box = a point | same speed and art, MM2 collision class 1 (a lemon's) |
| Full shot object | forms 6 frames in place (sprites `$31`-`$35`), 12, 12, 8, 8 px/frame, then 5 px/frame (`$23`), 4/2-frame palette flicker (sprites `$36/$37`) | same; speeds and frames read from `3A:88C3` and the animation/sprite/offset tables in bank `$0D` |
| Spawn | X+16 right / X-15 left, Y-1 | same |
| One full shot at a time | blocks every new shot while it flies | same (B press is masked; it still starts a charge) |
| Charged during a slide | released during a slide, fires after | same |
| Pause / menu | counter frozen (and 36 frames more after the fade-in); all shots deleted when the pause closes | MM2's `_home_open_menu` refuses to open while any weapon object exists (slots 2-15), so a charged shot can never be in flight at a pause (same rule as a lemon); counter, flash and a held B freeze across the menu and resume on close (no post-close freeze: MM2's menu has no fade-in to wait for) |

### Damage mapping

MM4: damage = target's buster damage `d` (lemon 1, half 1, **full 3d**); a
full shot is destroyed unless the target's HP < 3d (then it goes on); an
immune target deflects. MM2 has the same structure: per enemy type
(`$E998`) and per boss (`$A942`) buster damage tables, a shot destroyed by
`LSR aobject_flag,X`, and Atomic Fire's own "x3 at full charge"
(`@max: dmg*3`). The mapping is therefore direct and table-driven for **every
MM2 enemy and boss**: the half shot does the table's value (exactly a lemon),
the full shot 3x the table's value, and a table value of 0 stays immune
(deflect). Difficulty scaling (`calc_difficulty`) applies after the 3x as for
Atomic Fire. A full shot is kept (the `LSR` is undone) when the target's HP
is below the final damage, i.e. exactly when the hit kills it; bosses are
treated the same.

## Sound audit (charge)

Mega Man 4: request in game frame N reaches the driver in the NMI after N (frame 0: channel reset only), first
tone one NMI later. Here a request made during frame N is held until the frame-end call (`mm2_audio_frame_end`)
and the driver is ticked on the 60 Hz sample grid from then, so the first tone is one tick after the request,
as on the console. Verified against the reference register streams (0 mismatches over 76/14/14/17 ticks for
`$22/$21/$27/$3D`): charge start `$22` at counter `$32` (press + 49 frames, 72 tone frames), `$27` at every wrap
of the `$5C`-`$63` loop (every 8 frames, replacing `$22` at its 50th frame exactly as priority 7 = 7 does),
`$21` on a half release, `$3D` (triangle + noise) on a full release. MM2's own lemon and hit sounds are untouched.
MM4's driver silences the music channels under a sound; the overlay does the same through the host APU's audio-only channel mute (WAV A/B around a full charge over Metal Man's stage music: 77 frames differ from stock, all inside the `$22` ... `$3D` window; 0 outside; with the mute disabled (`--mm2bp-audio nomute`) the owned channel's music is doubled over the effect).

## Known gaps

* MM2 rules kept on purpose (not slide/charge mechanics): the 111 frames of invincibility after any hit (MM4: 60)
  and the boss's own immunity frames/flash (a full shot against a flashing boss follows MM2's boss flow).
* Online play: the mods require local play (`nes_mod_set_local_only`).
* Stock Mega Man 2 stages: no floor-to-ceiling gap under 24 px was found in the horizontal scrolling runs, so the
  "stay low" rule is exercised only by constructed cases (a fake solid object above the slider, with the camera
  following, `qa/bp/sheets/solid_sheet.png`; tile probes in a map region read as horizontal).

## Integration with the widescreen mod (branch feat/mods-integration)

* **Host callbacks.** `cyc_host_extras()` is defined once, in `src/mm2_host.c`, which composes each mod's
  `CycHostExtras` fragment (`mm2_ws_extras()` from `mm2_ws.c`, `mm2_bp_extras()` from `mm2_bp_core.c`): power_on,
  frame_begin/end, options, TCP, state_loaded and audio_mix are called for every fragment in order.
  `MM2_HAS_WIDESCREEN` is defined by CMake.
* **Sprites.** The slide/hurt pose, its dust and the charged shots are written straight into OAM at the
  `_object_common` entry (`$CE69`, handled return) and `_draw_sprites_done` (`$CCE5`), so widescreen's per-part hooks
  never see them. Each part is reported to the wide list with its true camera-relative X
  (`mm2_sprites_add_native`, `src/mm2_ws_sprites.c`; `BP_WIDE_PART` in the backports) and the OAM slot it took
  (-1 when it is outside the native 256 columns and so not in OAM), so it is a native part for the compositor:
  a charged shot flies into the margin, a pose at the picture's edge spills into it.
* **CHR timing.** The backports rewrite CHR RAM tiles at their `frame_end`; the wide picture of that frame reads CHR
  when it is composed (otherwise at present, after every `frame_end`). `m_frame_end` composes the wide picture
  first on the frames whose tiles change (`mm2_ws_precompose`), so the tiles under a frame are the ones it used.
* **Slide fix found by the integration.** The slide pose took Mega Man's camera-relative X from the low bytes
  (`x - scroll`), which wraps negative whenever the camera's X byte is above his (about half of all positions); the
  pose vanished on those frames. It now uses the 16-bit positions (`bp_rel_x`), as the charged shots always did.
* **Tile allocator (every backport graphic).** The charged shot's tiles first sat in fixed CHR slots that Mega Man's own
  jump pose also uses; the slide pose, dust and hurt poses sat in other fixed slots (`3A..5C`, `2F-31`, `01-10`) believed
  to be Mega Man's alone, but the large E-tank item (and other items and enemies, by stage) draws with those ids too:
  sliding with an E-tank on screen drew the E-tank scrambled, and on the frame Mega Man stood up from a slide (the dust
  is still on screen for that one frame, so all 29 slide slots, including the hurt tiles `01-10` the standing pose
  uses, were still borrowed) a blue square appeared at the back of his head. Now **every** backport graphic goes through
  `src/mm2_bp_tiles.c`: a feature draws its OAM entries and wide parts with a placeholder tile id and notes each
  (`mm2_tp_note`: key, OAM slot, wide part; keys `MM2_TK_CHARGE/SLIDE/DUST/HURT`); at the frame's end, when the sprite
  pass finished and the OAM page is final, every id used by a sprite that is not ours is off limits (the OAM page, and
  the widescreen list's parts, which in the margins have no OAM slot), each key drawn gets an id outside that set (the one
  it has while it stays free, else the first free id from `FF` down), the entries and wide parts are retiled
  (`mm2_sprites_set_part_tile`) and CHR RAM follows (a key's id is saved before it takes it, given back when it moves or
  stops being drawn, restored only while it still holds our pixels). A frame without a finished sprite pass (a lag frame)
  changes nothing. `mm2_tp_pending` tells the host a CHR change is coming so the wide picture is composed first
  (`mm2_ws_precompose`); the widescreen mod provides `mm2_sprites_part_count/part_tile` (read-only) for that. The state
  record is `BP04` (slide, charge, allocator including mutable pixel definitions); older snapshots are rejected.
  `tiles.clash` in `--mm2bp-log` counts frames where a sprite that is not ours drew an id the
  allocator holds (0 on every route: `tools/int_clash.py`); `tiles.replaced` counts the game's own uploads into a held id;
  `MM2BP_CLASH_LOG=1` prints clashes. `tests/routes/bp/int_items.route` holds each item object above the slider.
* **Lag frames.** A frame in which the game ran no sprite pass (the NMI came first) sends the previous OAM page
  again; the slide and charge tiles used to be given back at that frame's end, so the page drew with the game's own
  tiles (a one-frame garbled shot, seen as a blob at frame ~1838 of `charge_heat`). The allocator now changes nothing in
  a frame without a finished sprite pass (`mm2_bp_pass_done`, the `$CCE5` site), so the page keeps its tiles.
* **Pose census.** `tools/int_poses.py` runs the 28 backport routes in the combinations (widescreen only, backports
  only, all three at 32:9, all three Fit) and compares, per Mega Man pose (status plus slide / hurt / flash / shot),
  the game's own count of Mega Man's OAM entries (`$06` delta around his object, `mm.native` in the backports log)
  with the wide list's parts for him (`mm.emit`/`mm.total` in the widescreen log), the OAM slots whose entry differs
  from the part that claims them (`mism`) and the charge tile clash counter. `tests/routes/bp/int_poses.route` holds a
  synthetic gallery (every status poked for 14 frames, plain / charging / shot in flight).
* **Mid-session toggles.** `--mm2bp-toggle FRAME:slide|charge|widescreen:on|off` switches a mod at a frame's end.
* **Build.** `CMakeLists.txt`: `MM2_HOST_EXTRAS` lists both mods' sources and both plugins; `game.toml`: the
  widescreen blocks are untouched and the backports' blocks sit between `# BEGIN mm4 backports hook sites` and
  `# END ...` (`tools/hook_sites.py --check` and `tools/bp_hook_sites.py --check` both pass; ids are distinct, both
  mods declare `$CE69`); `mods/preloaded/packages` carries both packages.

## Testing

* `tools/bp_hook_sites.py --check` keys against the ROM; `tools/bp_damage_table.py` prints the per-enemy/boss damage mapping from your MM2 ROM.
* `tools/bp_modoff.ps1`: every stage and Wily route, stock build vs mods-off build: identical hashes.
* `tools/bp_routes.py` generates `tests/routes/bp/{slide,charge}_<stage>.route` (stage start area script, checkpoint teleport, boss-room script, hand-off save states); `tools/bp_qa.ps1` runs them with the features on, native and `--interp-only` (parity).
* `tools/bp_probe.py` prints a per-frame table from a save state; `tools/test_mm4_audio.c` checks the sound driver port against reference register streams.
* `--mm2bp-scan` dumps the stage's terrain classes (low tunnels, ladders, water, ice, conveyors) for choosing test positions.

## Validation (see the report in the bead for the numbers)

Route suites: `tools/bp_suite.ps1` (8 stages x slide/charge), `tools/bp_suite_wily.ps1`
(Wily 1-6), `tools/bp_modoff.ps1` (mod-off identity), `tools/bp_sheets.ps1`
(contact sheets), `tools/bp_eyeball.py` (owner save states). Stock MM2 has no
gap between floor and ceiling shorter than 24 px that a standing Mega Man cannot
enter in the stages scanned (`--mm2bp-scan`, `tools/bp_spots.py`), so the
"stay low under a ceiling" rule is implemented and probed but not reachable in
stock level geometry.

## Tile allocator validation (fix/bp-owner1)

* Owner session replay (16,149 frames, `qa/owner/replay`), old vs new build, every frame screenshotted: 436 frames differ, all
  of them frames where the old build drew a scrambled item/shot or the stand-up blue square (it persisted 26 frames when
  Mega Man walked on after a slide); frames at the segment starts (BP01 states) are identical after adopting their tiles.
* `tools/int_clash.py` on every `tests/routes/bp/*.route` (36 routes, widescreen 32:9, 4:3, and 32:9 with the slowdown
  reduction): clash 0, overflow 0, replaced 0 everywhere; `int_items.route` holds each item object above the slider
  (E-tank `7A`, 1up, large/small capsules) through slides and a charged shot.
* Pose census (`tools/int_poses.py`, slide_heat + charge_heat, all combinations): 8,288 frames, 0 violations.
* Native vs interpreter, state sweep (all three mods): identical; mods off == stock on the 14 stage/Wily routes.
* Slowdown reduction: `docs/SLOWDOWN.md`.
