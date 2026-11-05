# Mega Man 2: Mega Man 4 backports (slide, charged Mega Buster)

Two opt-in mods for the Mega Man 2 (USA) cycle-backend port, in one package
(`mega-man-2-usa.backport.mm4`, features `slide` and `charge`, both off by
default, both Experimental). Mega Man 4's mechanics, sprites and sounds come
from the **player's own Mega Man 4 (USA) ROM**; nothing from it is in this
repository, in a release, or in a cache on disk.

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
| Low ceiling | stand-up blocked if the head probe (y-14, x-14/0/+14) is solid: the slide continues and can reverse | same with MM2's standing head line (y-12), probes by the game's own `_appearing_block_collision` in an isolated call; solid objects above are not checked (gap) |
| A while sliding | with Down: nothing; without Down: jump-out if the head is clear (probe type exactly 0, so not underwater / under a ladder) | same; the jump is MM2's own jump |
| Opposite direction | turns, one step, then the stand-up test (ends it in open space) | same |
| B | no buster during a slide | same; a charge in progress keeps counting and fires when the slide ends |
| Hit while sliding | stays crouched, no knockback | MM2's own hurt (knockback) ends the slide (documented deviation) |
| Hurt box | slide anim: 8 px shorter, centre 2 lower | same, by adjusting the compare at `_object_hit` |
| Dust | object type 1, 3 tiles for 8/9/9 frames, 26-frame life, fixed in the world, flipped with the pre-slide facing | same |
| Sound | none | none |
| Ice | momentum not applied during a slide | slip speed is cleared when the slide ends |
| Conveyors / wind | MM4's current hook applies | MM2's own conveyor/wind code runs unchanged |
| Ladder top | Down + A slides (no climb-down) | same: `$35` = 1 (top) allows it and Up/Down are masked from the game's ladder code while the slide runs |
| On a ladder, teleport, hurt, boss intro | cannot slide | cannot slide (statuses outside 3/4/5/7/8, `$35` > 1) |

Graphics: the pose is MM4's 11-tile sprite `$1B`, dust tiles `$6C/$78/$79`.
Tiles are written into MM2 CHR-RAM slots that only Mega Man's ladder-climb
poses (`3A 3B 3E 3F 4A 4B 4D 4E 4F 59 5C`) and the teleport beam (`2F 30 31`)
use, only while a slide pose or dust is in the OAM, and given back between
frames (a slot is restored only while it still holds the borrowed tile).

## Charged Mega Buster (hold B)

Reference: prelude `3C:804A`, fire routine `3C:8CCC`, flash tables `3C:926D`.

| | Mega Man 4 | Here |
|---|---|---|
| Counting | counter 1 on the press; +1 per frame while B is held, buster only, states ground/air/slide/ladder; frozen when hurt/dead/teleporting; cleared on death | same (MM2 statuses 3-10; status 0 and a weapon change clear it) |
| Half shot | release at counter `$20`-`$5B` (32+ frames) | same |
| Full shot | release at `$5C`+ (92+ frames); counter loops `$5C`-`$63` | same |
| Flash | Mega Man's sprite palette 0 per the three 16-entry tables indexed `((c>>3)&$FC)|((c>>1)&3)`, from counter `$20`; "unchanged" colours stay Mega Man 2's | same (colours 1-3 at `$0367-$0369`) |
| Sounds | `$22` at counter `$32`, `$27` each loop wrap, `$21` half fire, `$3D` full fire | the donor's own sound driver runs on a 6502 core in `mm2_bp_audio.c` (verified bit-identical to a reference run for `$21 $22 $27 $3D`) and its APU writes are synthesised and mixed over the game's audio |
| Lemon | unchanged | unchanged (MM2's own lemon and sound) |
| Half shot object | MM4 lemon speed `$04.33`, 16x16 ball (sprite `$32`), lemon damage, hit box = a point | same speed and art, MM2 collision class 1 (a lemon's) |
| Full shot object | forms 6 frames in place (sprites `$31`-`$35`), 12, 12, 8, 8 px/frame, then 5 px/frame (`$23`), 4/2-frame palette flicker (sprites `$36/$37`) | same; speeds and frames read from `3A:88C3` and the animation/sprite/offset tables in bank `$0D` |
| Spawn | X+16 right / X-15 left, Y-1 | same |
| One full shot at a time | blocks every new shot while it flies | same (B press is masked; it still starts a charge) |
| Charged during a slide | released during a slide, fires after | same |
| Pause | frozen; in-flight shots vanish on resume | frozen (MM2's own pause); shots stay (gap) |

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

## Known gaps

* Solid objects (Item-1/2/3 platforms, lifts) are not tested by the slide's
  stand-up check.
* Being hit during a slide uses MM2's hurt instead of MM4's crouched hurt.
* A full shot's pass-through against a flashing boss follows MM2's boss flow
  (the boss's own immunity frames), not MM4's order of checks.
* The audio overlay mixes with the game's own music/effects; MM4's driver
  silences music channels under a sound, this one does not.
* Online play: the mods require local play (`nes_mod_set_local_only`).
* Widescreen: the slide pose, dust and charged shots are written straight to
  OAM; the widescreen mod treats them as foreign sprites. See "Merge notes".

## Merge notes (feat/widescreen)

* `cyc_host_extras()` is defined once, in `src/mm2_host.c`, which merges each
  mod's `CycHostExtras` fragment. Widescreen's `mm2_ws.c` must expose its table
  as `mm2_ws_extras()` and drop its own `cyc_host_extras()`; define
  `MM2_HAS_WIDESCREEN`.
* CMake: `MM2_HOST_EXTRAS` is a list; add widescreen's sources to it.
* `game.toml`: the backports' blocks sit between `# BEGIN mm4 backports hook
  sites` and `# END ...`; both mods may declare a site at the same address
  (`$CE69`) under different ids.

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
