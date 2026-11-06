# Quick weapon switching

`mega-man-2-usa.enhancement.weapons` is enabled by default in the launcher.
L/LB selects the previous acquired weapon or item; R/RB selects the next.
The order is the original inventory's internal order, with the buster first
and Items 1–3 last. Selection wraps, skips locked equipment and permits
acquired equipment with zero energy. One press produces one change; pressing
both shoulders produces none.

The system menu's MM2 controller default is both stick clicks together.
Escape remains its keyboard default. The original inventory remains on Start.
Launcher Controls exposes Previous weapon and Next weapon; keyboard defaults
are unbound. A one-time input profile migration replaces factory shoulder
shortcuts while preserving custom bindings and subsequent saved choices.

Switching cancels a charging shot and clears the previous weapon's actors,
including item platforms. It preserves health, inventory and weapon energy.
It is ignored during death, hurt, scrolling, active Time Stopper, stage exit
and character teleport; ignored presses are not queued for later.
The native ROM supplies weapon graphics and palettes at runtime. Uploads use
the shared tile allocator's native-write interface, so borrowed character and
charge graphics retain their tiles and restore the newly selected weapon's data.

For unattended runs use `--weapon-cycle on|off`. Input schedules use
`1580 X1:R`, `1581 X1:-`; these are host game actions, separate from NES pads.
The feature declares a local-only capability: current netplay transports the
NES pad byte, not the new game-action bits.

`tests/routes/weapons.route` covers the weapon/item gallery, wrap, locked and
empty equipment, held and simultaneous inputs, charge cancellation, character
teleport and Time Stopper. Use the existing native/interpreter comparison,
`ws_state_sweep.py` and `int_clash.py` for parity, continuation and tile audits.
