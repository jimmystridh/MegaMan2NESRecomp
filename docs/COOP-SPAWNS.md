# Co-op world actors

Authored enemies and items activate once against the union of the current
simulation rectangles. Shared mode has one rectangle; independent mode has
two complete 256-pixel rectangles, clipped to the current horizontal section.
The empty gap between them does not activate records. The rectangles are
latched before spawning and serialized, so temporary enemy reference cameras
cannot move them during AI or a save/load boundary.

An authored record stays latched while either view contains it. A surviving
actor also retains its native identity when another view leaves. Ordinary
records rearm after both views leave; collected-item flags remain authoritative.
Full native pools leave new authored records pending instead of consuming
their flags. Removal markers preserve generators still relevant to another
view. Controllers compare platforms in the player's reference frame, and a
second-player landing commits the native drop-platform trigger.

The native world pool remains slots 16–31. An additional eight serialized
records hold anonymous Copipi chicks and their proven death effects. Copipi's
handler at `$AD30` uses its own state and the selected player, without a live
parent/sibling index. The adjacent `$3D` actor does have a parent index and
stays native. Slot provenance follows `$3C` into `$06`, clears on reuse, and is
saved/restored when slot 31 is temporarily borrowed. Other actors stay pinned.

Resident actors execute in native slot order. Unprocessed overflow actors then
execute their original native handlers in stable spill order. An actor already
updated before spilling cannot receive another turn in that epoch. Native hit,
kill and drop routines remain responsible for their effects. Overflow sprite
animation uses the original drawing routine and joins the existing world-parts
list. A returning native slot receives an actor only after its overflow turn.
Pipi's native counted-existence query includes overflow chicks.

A hatch reserves combined storage for both fragments and all eight chicks.
When that bounded storage is unavailable, the egg remains pending while the
other actors continue. Native transition cleanup clears overflow storage.
Nonreturning team death restores a borrowed resident and the native camera
before entering the death script. Other enemy classes retain their native
allocation rules; an unsupported full-pool request remains explicitly visible
in `overflow.unsupported` and `slot_full_events`.

Focused fixtures cover overlapping/disjoint views and reversals, collected
items, removal markers, drop-platform landing/fall, full block encounters, two
Anko encounters and natural Goblin/Pipi hatches. The hatch fixture creates all
eight chicks without allocation loss. A simultaneous Metal Blade kill/drop
fixture reaches 24 live actors, creates all eight pickups and completes all
death effects. Body damage, lethal team death, transition cleanup and
current-build continuations also retain native/interpreter parity.
