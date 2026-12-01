# Mega Man 2 (NES) — NESRecomp

Static recompilation of *Mega Man 2* (USA) on the NESRecomp cycle backend.
Supply your own ROM: `Mega Man 2 (USA).nes`, payload CRC32 `0FCFC04D`
(MMC1/SGROM). The ROM is never committed or bundled.

```bat
git submodule update --init --recursive
cmake -S . -B build -G Ninja -DNESRECOMP_ROM="Mega Man 2 (USA).nes"
cmake --build build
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

## Quick weapon switching

The default-on **Quick weapon switching** mod uses controller L/R (LB/RB) to
select the previous/next acquired weapon or item. It wraps around, skips locked
equipment and keeps empty weapons selectable. Holding a shoulder does not repeat.
Switching cancels the current charge and removes the previous weapon's projectiles
and item platforms. Start still opens the original inventory.

MM2's controller shortcut for the system menu is **both stick clicks together**;
Escape still works. Remap these controls in the launcher. Existing customized
bindings are preserved; old factory shoulder shortcuts migrate once. Keyboard
weapon switching starts unbound. See [weapon controls](docs/WEAPONS.md).

## Proto Man

The opt-in **Proto Man** package includes its credited sprite sheet.
Proto Man and co-op need no additional source files. The separate slide and
charge mods still require your own Mega Man 4 ROM for their graphics, tables
and sounds. **Character behavior** defaults to a reskin with Mega Man's normal
damage, knockback and three uncharged shots. The optional **Proto Man mode**
combines double incoming damage, an airborne front shield and two uncharged
shots in one choice. The shared slide and charged-buster mods control
those abilities for both characters and remain off by default. MM2's weapons, items,
boss immunities and progression remain available. The movement and charge
implementation reuses the MM4 backports rather than claiming frame-exact MM9
timing. The shield reflects supported small bullets back as friendly buster
shots, including when a special weapon is selected; bodies, large attacks
and terrain hazards remain dangerous.

Choose **Starting character** in Proto Man's settings. The default remains
Proto Man. Press Select during solo play to teleport between Mega Man and Proto Man, preserving
health, weapons and progression. Switching pauses player movement briefly and
cancels a pending charge. A slide under a low ceiling must clear before switching.
The chosen behavior follows Proto Man when switching characters. Slide and charge
use the same feature switches for Mega Man and Proto Man.

Sprite-sheet ripping and edits: **Mister Man**, via
[The Spriters Resource](https://www.spriters-resource.com/wii/mm9/asset/68438/).
Original character graphics: Capcom. Credits also accompany the bundled sheet
in the character package's `assets/CREDITS.txt`.

Developer overrides, after supplying the base game ROM:

```text
--protoman on
```

Add `--mm4-rom <MM4-ROM> --slide on --charge on` to enable both abilities for
either character. `--proto-sheet <PNG>` remains an optional developer override.

Use `--present-out` to capture the character's full-colour presented picture.
`--screenshot` retains the console's indexed hardware picture for diagnostics.
Current-build save/load is supported; older snapshots may be rejected.

Fresh launcher profiles enable adaptive Fit widescreen. Existing saved display
choices are preserved. Proto Man remains disabled until explicitly selected.

## Two players

Split view uses two native 256×240 panels in a 512×240 picture. Individual
player views retain a 256×240 pixel grid. The Display integer-scaling option
scales these grids in whole steps, keeping sprite columns even during scrolling.

Enemy weapon energy drops use the defeating player's palette. When Proto Man
causes an extra life to drop, it uses his portrait.

Enable the separate **Co-op** mod and choose player one's character there.
It automatically enables **Proto Man** as a dependency; no second toggle or
character-file prompt is required. Proto Man's starting-character option applies
to solo play, while Co-op owns its roster, view and online controls. Existing
settings from the former Two players option migrate to the new Co-op entry.
The other player uses the complementary character. Assign a controller and
keyboard, or two controllers, in Controls. Each player keeps their own HP,
ammo, weapons, abilities and E-tanks. **Separate E-tanks** is enabled by default
in Co-op: each pickup belongs to its collector, each player can hold four, and
using a tank heals only its owner. Turn the option off to share one stock of
four E-tanks. Unlocks and lives are shared.

Choose a shared screen, split screen or an individual online view. Start pauses
the common world; independent views show each player's inventory, and only the
original pauser resumes play. Hold Select for 1.5 seconds to withdraw, then
release and press again on safe ground to return with the same HP and equipment.
A fallen player returns at a checkpoint with their Buster selected and their
weapon energy retained. The survivor continues, and only a team wipe spends
a shared life.

By default, either player can trigger a room transition. The partner follows
the native room movement and joins the leader's ladder or entry position,
keeping their own health and equipment. Enable **Both players must reach
transitions** in Co-op to open a shutter when both players are against it.
On ladders, the first player stays visible at the edge and can climb back into
the room. A player falling through a downward exit waits offscreen without
falling farther until the transition starts. If the players request opposing
exits, Player 1's exit wins.
A lone surviving player can still continue.

Online rooms require two occupied seats and matching builds. Backports also
require each player's verified local MM4 source. Views and control bindings remain local. See
[co-op settings and netplay](docs/COOP-NETPLAY.md) for configuration and
[the implementation contract](docs/COOP-PLAN.md) for mechanics and qualification.

## License

For this project's code covered by the [PolyForm Noncommercial License](LICENSE),
[PERMISSIONS.md](PERMISSIONS.md) grants standing permission for voluntary
donations, sponsorships, and advertising revenue, including support for broader
development initiatives. Payment must not buy access to the software, games
built with it, or their updates, features, or game content, including early access.

Matthew Stanley has authority from the relevant copyright holders to grant
these permissions for the project's PolyForm-covered code. Third-party
components and code explicitly licensed under other terms retain those terms.
