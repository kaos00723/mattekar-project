# Native keyboard selection keys

Retail's selection keys (input actions `0x1000002E` to `0x1000003F`, plus
`0x10000121` and `0x10000122` for unopened corpses) reach
`CPlayerSystem::OnAction` (`0x562600`). Under the native backend the input layer
sends them to the session's gameplay queue (#5765, #8489). The worker runs
`AcCore::FindSelectionKeyTarget` over its own world and changes the selection the
same way a click does; the two Use Unopened Corpse keys also invoke `Use` on the
selected object when it is a corpse.

## Dispatch

`SelectNext(bBackward, bFromEnds, kind, bSkipOwn)` (`0x560710`) is the cycle:

| Key | Call | When nothing is found |
|---|---|---|
| Closest X | `SelectNext(1, 1, X, 0)`; Closest Item passes `bSkipOwn` | the selection stays |
| Next X | `SelectNext(0, 0, X, 0)` | `SelectNext(1, 1, X, 0)`: the closest |
| Previous X | `SelectNext(1, 0, X, 0)` | `SelectNext(0, 1, X, 0)`: the farthest |

The kinds are item (`0x32`-`0x34`), compass item (`0x2F`-`0x31`), monster
(`0x35`-`0x37`), player (`0x39`-`0x3B`) and unopened corpse (`0x121`/`0x122`
select, `0x3E`/`0x3F` select and use). Previous Selection (`0x2E`), Last
Attacker (`0x38`) and the fellow keys (`0x3C`, `0x3D`) have their own paths. A
key that finds nothing says nothing.

## Candidates

`SelectNext` walks every object it knows. A candidate first passes its kind's
test:

- **Item:** wielded by no one, and either no radar behaviour or a lifestone,
  portal or bindstone (`0x8044000`).
- **Compass item:** a lifestone, portal or bindstone, or shown on the radar
  (`InqShowableOnRadar`, `0x58D080`: ShowMovement, ShowAttacking or
  ShowAlways). In melee or missile mode it must also be attackable, not a
  fellow, not a vendor, and must not report collisions as environment.
- **Monster:** attackable (`ClientCombatSystem::ObjectIsAttackable`,
  `0x56B340`), not a vendor, shown on the radar, and not a fellow. An
  attackable player-killer counts as a monster.
- **Player:** a player shown on the radar.
- **Unopened corpse:** a corpse (`DescriptionFlags & 0x2000`, `ACCWeenieObject::IsCorpse`)
  that has not been opened this session (`ACCWeenieObject::HasCorpseBeenOpened`).
  Retail records a corpse as opened in `ClientUISystem::SetGroundObject` (`0x5652B0`,
  called when opening a ground container) and removes it on `DeleteObject`
  (`ACCWeenieObject::SetCorpseDeleted`, `0x58F4F0`). The two Use variants run the
  same `SelectNext` cycle and then call `UseObject` when the resulting selection is
  a corpse.

Every candidate must also pass these tests:

- It is not hidden (`0x80`).
- It is placed: it has a cell and no container.
- It is not cloaked (`0x100000`).
- It is within the radar radius, 2D: 75 m outdoors, 25 m inside.
- It is not the player.
- For Closest Item, the player does not wield it.

## Order

Each candidate's score is its 2D distance plus 1.2 times the height difference.
Candidates are ordered by score, then id (`Farther`, `0x55E550`).

- **Reference point:** the cycle starts from the selection. With nothing
  selected, it starts from the previous selection.
  - That object need not be a candidate.
  - When it has no place in the world, the search turns around and starts from
    the far end (Next) or the near end (Previous).
- **Next** takes the first object farther than the reference point.
- **Previous** takes the first object nearer than it.
- **Closest** starts from the near end. The current selection can win.

## History and the last attacker

`SetSelectedObject` (`0x58D110`) keeps the object a change replaces, 0 included.
Previous Selection selects that object, so the key toggles between the last two
objects. The worker keeps the same slot for every change: a click, a Decal
plugin, a key, or a deletion.

Retail would also select an object the world no longer holds. The native path
leaves the selection alone instead.

Last Attacker selects the player's CurrentAttacker (InstanceID quality `0xB`,
from the server) while that object is within the radar radius. There is no time
limit. Only auto-target checks the 15-second window.

## Fellows

Next Fellow and Previous Fellow step through the fellowship roster and wrap.
Any other selection starts from the first or the last member. An empty roster
clears the selection, and without a fellowship the keys do nothing. There is no
range test, and the player is one of the members.

Retail steps in its member hash table's order. The native roster keeps the
wire order of the full update, with later joins after it.

## Not yet ported

`SelectNext` also skips the object at `CPlayerSystem+0x244`, which is not
identified.
