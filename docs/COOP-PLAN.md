# Two-player co-op plan

Planning baseline: v0.2.0 (`0bf4fdd`). No co-op gameplay is implemented here.
This is a proposed first scope; the gameplay policies below remain decisions
to settle before implementation.

## Proposed first version

Simultaneous local co-op with one shared camera and Mega Man plus Proto Man.
Allow choosing which seat gets each character. Design state and input for
rollback from the start; qualify online play after the local mechanics work.
Independent cameras are a later extension because they also require shared
spawn, visibility and lifetime policies, not just a second renderer offset.

| Policy | Working proposal |
| --- | --- |
| Health, damage, charge, weapon selection and energy | Personal to each seat; retain the existing character's configured abilities and drawbacks |
| Weapon/item unlocks and stage progression | Shared |
| Lives and E-tank count | Shared; consumption happens once and heals the requesting player |
| Pickups | First actual collector owns the effect; stable seat order resolves simultaneous contact |
| Enemy targeting | Nearest living player, with a stable tie rule; enemy AI still updates once |
| Friendly fire / player blocking | Off |
| Start inventory | Pause the shared world; the requesting seat owns the native menu and its changes |
| L/R | Each seat cycles its own acquired equipment, with no effect on the other's shots or platforms |
| Select | Suspend single-player character exchange while co-op is active; use a join/rejoin action instead |
| One player dies | Survivor continues; death effects belong to the dead seat |
| Rejoin | Spend one shared spare life at safe ground beside the survivor; defer during locked scenes/boss introductions |
| Both players die | One native checkpoint restart and one shared life decrement |
| Doors / forced scroll / stage completion | One scene owner runs the native script; transport the partner safely, retaining personal stats |

Before coding, settle roster flexibility, Select behavior, shared versus
personal E-tanks, and whether mid-boss revival should be allowed. These are
gameplay choices, not hidden implementation defaults.

## Verified starting point and main obstacle

The cycle framework already supports `PLAYERS 2` and logical inputs through
`nes_input_seat(1..4)`. v0.2.0 adds separately bindable per-seat L/R actions via
`nes_input_game_buttons`. Actual NES ports remain unchanged. The launcher must
advertise two seats only when the game adapter can use them; adding an input
card alone does not create a second player.

MM2 has one native player, a shared world and shared weapon graphics. The
largest task is defining which writes belong to each player and which belong
to the world. Running the entire frame twice would duplicate enemies, scenes,
pickups and audio. Drawing a second body would leave gameplay single-player.

The disassembly's `engine/run_megaman.asm`, `home/sprites.asm` and `ram/ram.asm`
identify the initial boundaries:

| Domain | Initial ownership |
| --- | --- |
| Object slot 0, including HP `$06C0` | Project the currently executing seat's body into the native player slot |
| Player status, movement, hurt and input temporaries | Personal fields selected individually; do not copy a whole zero-page interval containing world state |
| Weapon energy `$009C..00A6`, selection `$00A9`, firing counters | Personal |
| Unlocks `$009A..009B`, E-tanks `$00A7`, lives `$00A8` | Shared under the proposed policy; exclude them from personal context copies |
| Player weapon/effect actors in slots 2–15 | Personal ownership and lifecycle; identify any reserved slot semantics before reusing a pool |
| Enemy actors in slots 16–31, RNG, map, checkpoint, boss state | Shared, updated once |
| Time Stopper and scripted world freezes | One shared effect with an explicit source seat; account for energy and clocks once |
| Proto Man, slide, charge and quick-switch host state | Split transient state by seat; keep configuration and source assets shared |
| CHR, palettes, OAM and HUD | One coordinated presentation pass using both immutable player snapshots |

The current weapon swap writes native weapon graphics into `$0900..09FF`.
Two different equipped weapons cannot both own that global upload. Preserve
each seat's required weapon pixels/palette privately and allocate visible
pieces through the one shared tile allocator. Seat-qualified body/effect keys
must also prevent one player's pose from replacing the other's.

## Adapter approach and ordered slices

1. **Bounded controller experiment.** Identify one complete native player
   update and balanced return. Use supported function hooks, RAM read hooks and
   isolated calls to project P2, execute memory-only player work, keep only its
   authorized results and restore the world actor. Prove which writes escape
   before choosing the final context layout. Isolated calls that touch devices
   or wait for NMI cannot be committed this way; handle those at native frame
   boundaries instead. Do not modify generated code.
2. **First playable pair.** Separate body/input/animation/charge state and draw
   both characters. One horizontal room is enough to prove independent movement,
   jumping, facing, firing, slide and mutual input isolation. Then add ladder
   movement and one vertical transition. Stop for a prepared human preview here,
   before adding the full interaction layer.
   Include basic current-build serialization so that preview setups can be
   reproduced; extend that state as later mechanics land.
3. **Combat and inventory ownership.** Attribute projectiles, charged shots,
   shields, special weapons and Item platforms to their creator. Retry native
   body/projectile contact helpers for the other seat without advancing the
   enemy twice. Preserve shared damage immunity and consume each pickup once.
   Give each Start menu and L/R action the correct owner. Add two readable HP
   and selected-weapon indicators.
4. **World progression and recovery.** Add camera tether/room bounds, either-seat
   door activation, forced scroll, ladders, moving platforms and stage hazards.
   Hand world ownership to the survivor immediately on fatal contact, before
   boss AI can interpret a projected corpse as a dead team. Complete personal
   death effects, safe rejoin, shared game over/checkpoint, boss defeat and
   stage-end transport once.
5. **Snapshots and online qualification.** Serialize both contexts, ownership,
   menus, projectile metadata, join/death phases, camera policy and input edges
   through mod save hooks with pure validators. Establish deterministic current-
   build save/load and rewind first, then enable and qualify the netplay path.

The MMX precedent supplies useful boundaries: its player context projection,
single world update, collector/menu/scene ownership, survivor handoff and
read-only rendering. Its `coop-port.md`, `coop-interaction-ownership.md` and
`netplay-independent-cameras.md` are architectural references, not MM2 address
maps or evidence that MM2 mechanics already work.

## Determinism prerequisites

- Fix the existing Fit replay gap: simulation-affecting drawable/width changes
  must be captured and reproduced headlessly. Do this before treating diagnostic
  replay as a co-op correctness oracle.
- Seal a common simulation width/activation policy for online play. Local window
  resizing may change presentation, but cannot independently change enemy spawning
  or simulation state on one peer.
- Current netplay transports native pad bytes and clears extra game actions.
  Extend and version the seat payload/compatibility identity before enabling L/R
  online. Verify delayed L/R inputs through real rollback, not only ordinary play.
- Proto Man, quick switching and Reduce Slowdown currently declare local-only
  capabilities. Qualify each feature and include all gameplay settings, source
  identities and extra-scanline timing in the agreed session profile before
  removing those restrictions.
- Follow `recomp-template/NETPLAY.md#host-optimization-capabilities`: exchange actual
  available capabilities, settle one qualified profile before frame 0 and keep it
  fixed. Unsupported peers use an agreed portable fallback or cannot start. A
  shared version number or a successful compile is not cross-build qualification.

## Focused acceptance and human review

Validate distinct interactions in a few prepared setups, extending existing
routes and cheats. Walking in every stage is not a separate acceptance item.

- Movement setup: both seats independently move/jump/climb/fire, with simultaneous
  opposing inputs; exercise each character's unique abilities and shared CHR use.
- Ownership setup: each seat takes damage and collects health/ammo, both fire at
  one enemy/boss, use different weapons/items, switch with L/R and open the native
  inventory. Include Time Stopper, charging, projectile removal and platform riders.
- Progression setup: horizontal/vertical transitions, a door and boss introduction,
  one example of each distinct moving-platform/environment interaction, survivor
  ownership, either death order, simultaneous death and actual checkpoint restart.
- State setup: save/load and rewind during charge, item use, refill, menu, teleport,
  damage/death and scene transfer. Online checks add two real peers, delayed input,
  rollback, matching simulation digests and different local window sizes.

Keep mods-off stock hash identity, native/interpreter parity and zero unexpected
interpreted ROM cycles. Run tile-clash checks with both bodies and different
weapons, including widescreen, flicker removal and slowdown interactions. Shared
runtime changes receive the relevant engine tests and representative consumer
regression; unrelated disk/audio suites are not automatic co-op gates.

Human reviews are bundled at the first playable-pair slice and at complete
mechanics qualification. Each handoff uses a small selector of current-build
states, normal window/audio and the actual two controller assignments. Leave
unimplemented or unverified mechanics explicit; final acceptance is playtesting.
