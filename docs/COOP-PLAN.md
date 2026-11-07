# Mega Man 2 simultaneous co-op

Implementation branch: `feat/two-player`. Baseline: v0.2.0. Co-op is opt-in.

## Current preview slice

Implemented: isolated second player controller and projectile movement, personal slide/charge/weapon contexts, private weapon graphics and palettes, transparent shared/split HUD presentation, complementary character assignments, and current-build serialization. Unified presentation centers between the living pair, limits their separation to the view, and immediately focuses the survivor after either death. Individual death preserves the survivor's control and equipment; only a team wipe enters the native restart and spends a shared life. A fallen seat follows the survivor's camera while retaining its own HUD, and returns on safe ground at a new authored checkpoint with full HP and its remaining ammo/selection. Development activation uses `--coop on --protoman on`, an external `--proto-sheet` and `--mm4-rom`, plus `--coop-view shared|split` and `--coop-p1 megaman|protoman`.

The current combat candidate checks native enemy/boss contact and personal shots for each seat while running shared AI once against a nearest living target. Ordinary health/ammo pickups are personal and immediate; E-tank/life pickups use shared capped stock. Native controller-led section transitions wait for the partner's departure beam, then return them near the leader with the native descent/materialization sequence, without refilling HP/ammo. Both characters use the same native sprite timers and beam speeds; Proto Man's frames come from the external sheet and retain his red palette. Initial stage-entry beams run together. A checkpoint return also materializes before control resumes. Independent views follow their own visible beam and watch the survivor while absent. Horizontal door rendering corrects the native body's temporary room-coordinate bump instead of moving the camera by a screen. The allocator serializes mutable weapon tile definitions as well as tile ownership, so current-build loads retain exact graphics and memory continuation.

Living players can withdraw with 90 consecutive gameplay frames of Select and return with a fresh press on safe ground. Release-to-arm prevents accidental withdrawal from held input across entry; script locks, an absent teammate and simultaneous requests cannot remove the last active player. Withdrawal preserves personal equipment, and the remaining player retains movement and weapon switching. A departing native leader hands control to the remaining seat; an arriving survivor completes materialization before taking over. If the last active player dies while their partner is withdrawn, the team runs one native restart and re-enrolls both seats.

The personal inventory pauses the common world through the native NMI wait. Shared view displays and accepts input only for the pauser; independent views display and control each seat's inventory. Up/Down chooses a row, A equips a weapon or uses an E-tank, and only the original pauser's Start resumes everyone. Weapon choice, graphics and ammo remain personal. E-tanks consume one shared stock entry and heal only the user; simultaneous requests use stable seat order, and full HP or empty stock consumes nothing. Charge, slide, personal controllers, projectiles and enemy AI stay frozen while the inventory is open.

Items 1–3 retain their personal native projectile pools and fuel. Either character can ride either player's active platform without equipping an Item. Item 3 receives the actual rider's contact on its owner's platform, and moving-platform direction/speed remain personal. Time Stopper has one shared world effect and one personal ammo owner, with stable seat-order arbitration for simultaneous requests. Both players can move during the ordinary effect; the non-owner can switch/fire other weapons. Native scripted player locks remain authoritative. Death, withdrawal, weapon replacement and section transport cancel the departing owner's effect without refunding ammo; the other player's departure preserves it. Boss damage uses the active owner's native context and one native timer.

This remains an incomplete co-op preview. Union-of-independent-views enemy lifetimes/pool pressure, partner-led section transitions and Wily capsule initiation, complete synchronized scenes, replay geometry, rewind/rollback and network transport remain open. The preview must stay local-only. Keep these gates open until their behavior is implemented and qualified.

Representative inputs are in `tests/routes/coop_pair.route`, `coop_ladder.route` and `coop_unified.route`. Use `tools/qa_route.py` with the development arguments above; pass external assets as separate `--extra` arguments. Current qualification also compares the per-frame `coop` diagnostics, audits shared tile allocation, and resumes states during jump, slide, charge, combat, pickups, death and a held shoulder button. The unmodified input schedule must remain stock-identical with co-op disabled. The review profile assigns a PlayStation controller exclusively to P1, and arrows/Z/X/Enter/Right Shift/Q/E to P2; verify ownership in the running build.

## Agreed behavior

- Complementary Mega Man / Proto Man pair; choose character assignments before starting.
- Three display modes in the first release: shared camera, independent side-by-side 4:3 views, and an independent local view per netplay peer.
- Shared view: two compact health/ammo pairs stacked left, with transparent surroundings and no labels, panel backing, portraits or weapon letters. Proto Man's health has a light red tint; ammo retains its normal colors. Boss health separately right.
- Independent views: only the assigned seat's HUD from the first visible frame, including spawn, checkpoint return and pause exit. Never borrow the other seat's HUD during camera/scene handoff.
- Pause freezes the common world. Shared view displays and controls only the pauser's inventory. Independent views each display/control their own inventory. The original pauser resumes everyone.
- Personal HP, ammo, weapon selection, charge, invulnerability and abilities. Shared unlocks, progression, lives and E-tanks. An E-tank heals only its user; shared stock cannot be duplicated by simultaneous requests.
- The shared slide and charged-buster feature toggles apply to both characters. Proto Man has neither ability while its shared feature is disabled; the character package has no separate override. Review setups enable both abilities explicitly.
- Health/ammo pickups affect only their collector, with native amounts/caps and no gameplay freeze. Retail MM2's refill loop blocks on NMI; replace that path in co-op.
- Either living player can hold Select for 90 consecutive gameplay frames to withdraw, following MMX's release-to-arm, living/present teammate and script/control-lock guards. Press Select to return on safe ground. Retain HP/ammo/selection; clear transient combat. Prevent both players withdrawing together.
- Death is separate from voluntary withdrawal. A fallen player returns only at a real native checkpoint, at full HP with remaining ammo retained. Ordinary transitions and Select do not revive them. The survivor continues. Only a team wipe spends a shared life and runs one native restart.
- Either player triggers a section transition: teleport the participating living partner out, run the native scene once, return them safely. Do not automatically enroll withdrawn or fallen players.
- No friendly fire/body blocking. Both players can ride usable Item platforms. Retain retail enemy/boss HP and immunity rules and existing Proto Man damage settings.

## Implementation contracts

Run player-owned work separately and enemies, RNG, audio scheduling, scripts and progression once. Use supported hooks and isolated native calls; never edit generated code. Slot 0 is the projected player, slot 1 the shared boss, slots 2-15 personal weapon/effect pools, slots 16-31 native world actors. Exclude shared unlocks, E-tanks, lives, checkpoints, camera and RNG from personal context copies. Audit additional temporaries from actual writes.

Native collision switches MMC1 banks. Isolated calls restore these device changes; controller calls commit personal RAM and sound requests. Combat calls additionally commit explicit shared actor, respawn/hit-immunity, boss-hit and shared pickup-stock results. CPU stack, RNG, camera and device changes stay isolated. Do not use unrestricted memory-only commit for the whole player controller.

Store slide/charge/weapon state per seat, and coordinate both players through one tile allocator. Different native weapon uploads need private per-seat pixels and palettes. Presentation consumes snapshots and never chooses a simulation owner.

Activate enemies/items against the union of complete simulation rectangles, bounded by the current section; shared camera uses one rectangle. Do not activate the empty gap between independent cameras. Key actors by authored spawn record, create and kill/drop once, retain actors relevant to either view, and rearm ordinary native respawns only after both views leave. Preserve collected-item flags. Handle generators/removal markers and scripted encounters separately. Use nearest living combat target with stable seat ties. Do not evict visible actors or lose spawn flags under pool pressure; qualify peak separated encounters and expand adapter capacity if needed.

Fix Fit simulation-width replay capture before using replay as the co-op oracle. Separate agreed simulation geometry from each local drawable. Extend/version the netplay payload for L/R; seal gameplay settings, source identities, timing and qualified host capabilities before frame zero. Existing local-only restrictions remain until qualification passes.

## Implementation and review gates

`tests/routes/coop_door.route` covers stage-entry and section-transport snapshots. Current-build continuation checks include the native return chain waiting for departure, hidden transit, descent and materialization.

`tests/routes/coop_withdraw.route` covers Select timing, continuing survivor control and return snapshots. Focused withdrawal qualification also covers both seats, shared/split views, partial inventory, short/preheld/simultaneous input, dead or absent teammates, script locks, unsafe return, the last active player's death and death during a partner's materialization. Compare native/interpreter hardware and personal-state logs and resume current-build snapshots through each transport phase.

`tests/routes/coop_menu.route` covers either pause initiator, independent equipment, non-pauser resume rejection, frozen movement/fire, and simultaneous requests for the final E-tank. Its header gives the two personal-RAM preconditions. Qualification compares native/interpreter hashes for 1,920 frames in shared and split view, resumes both views from the equipment and consumed-tank snapshots, checks full-HP/empty-stock requests, and compares the disabled adapter against stock. The qualified runs have no interpreted ROM cycles, failed isolated calls, tile clashes or allocation overflow.

`coop_items.route`, `coop_item3.route` and `coop_time_stop.route` provide reproducible equipment checks with the personal-RAM preconditions in their headers. Qualification naturally launches all three Items with either owner, lands both riders, checks Stopper activation/depletion and simultaneous requests, and exercises death/withdrawal/pause/transport cleanup. Seven representative native/interpreter runs match for 1,920 frames each. Equipment and active-platform states continue exactly, including Item 3 contact across personal pools. A native Quick Man encounter loses 14 HP to one full Stopper bar; non-owner body damage preserves the same native damage timer. Disabled co-op remains stock-identical, with no interpreted ROM cycles, failed isolated calls, tile clashes or allocation overflow in the qualified runs.

1. Player contexts and native controller isolation; basic current-build serialization.
2. First playable-pair human preview: independent movement, jump, ladder, fire and character abilities, with shared/split HUD presentation.
3. Personal equipment, pause, nonblocking pickups, Item ownership, withdrawal, survivor handling and checkpoint recovery.
4. Dual-view activation/lifetimes, transitions, real netplay, replay and rollback.
5. Final combined owner playtest with a small selector of reproducible setups.

Focused qualification: both character assignments; full/partial/empty HUD and first-frame transitions; both pause initiators and simultaneous E-tanks; opposing inputs and different weapons; overlapping/disjoint spawns, camera reversals, generators, drops and pool pressure; either death order, wipe, checkpoints and withdrawal guards; current-build save/load/rewind and delayed-input rollback during menus/combat/teleport/scenes. Different local window sizes must retain matching simulation digests.

Keep mods-off stock identity, native/interpreter parity and tile-clash audits. Cover distinct mechanics in representative locations; repeated walking in every stage and unrelated FDS checks are not gates.
