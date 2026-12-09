# Title build 6AF783D4

Read-only research notes for this title build. All addresses are
relative virtual addresses (RVAs), not process addresses.

## Identity

- PE timestamp: `6AF783D4`
- Image size: `0B06D000`
- SHA-256: `E95020B2FA4A721DB3DF59FDECF75621730AC559D8835252F6C3B658D5A08993`
- CodeView GUID and age: `2A6912BAEB4F427F4C4C44205044422E1`

## Validated string anchors

| Label | RVA | Direct xrefs |
| --- | ---: | ---: |
| Ped Population | `0677F2DE` | 3 |
| PedMotionData | `06785DF7` | 1 |
| Task Tuning | `067810BC` | 8 |
| General Tasks | `0677BDBF` | 1 |
| MotionMatcherStore | `06782158` | 1 |
| ClipStore | `06782197` | 1 |
| AnimStore | `0678221E` | 1 |
| atMemoryPool | `0677FD39` | 5 |
| player | `0677D733` | 0 |
| Player | `0677D74A` | 1 |
| playerType | `067824C7` | 1 |
| PedFlg | `06781344` | 2 |
| PedName | `06782BA0` | 6 |
| PedProfile | `06782DD7` | 4 |
| TaskState | `06781C8B` | 1 |
| TaskId | `06784D4F` | 1 |
| fieldOfView | `06778FCD` | 0 |
| CameraSetting | `06780E78` | 5 |
| Camera_Move | `0678187F` | 1 |
| ptxu_CameraEvolution | `0677EDA2` | 2 |
| core_cameras_cinematic | `067858B4` | 1 |
| EntityInteractionCamera | `06785E83` | 1 |
| CashBal | `06780471` | 2 |
| position | `0677EE5A` | 0 |
| transform | `0677F9E0` | 0 |

The `Task Tuning` and `General Tasks` anchors converge at function
`05A689C0-05A68A1E`. Its code constructs a tuning descriptor; it is not yet
evidence of a live task tree or pedestrian task function.

`PedMotionData` is referenced by `0598AAE0-0598AB17`, which forwards the path
to `01795170`. This appears to be resource registration or loading, not a
validated pedestrian instance accessor.

The additional player, pedestrian, and task-name xrefs are metadata paths,
not live object accessors. `Player` at `05A29F20-05A29F89` performs hashed
registration. The `PedName`/`PedProfile` functions serialize configuration
fields, while `TaskId`/`TaskState` at `057682C0-057683E5` build descriptors.

Legacy RAGE signatures for GTA V/RDR-style world, player-array, and replay
roots do not occur in this build. They were tested at runtime by the read-only
inspector and must not be used as fallbacks.

## Camera candidates

The read-only inspector validated these camera xrefs at runtime:

| Anchor | Referencing functions |
| --- | --- |
| CameraSetting | `0324A230-0324A3FF`, `0324A400-0324A57F`, `0324A580-0324A849`, `05A44800-05A448F0` |
| Camera_Move | `02650D40-02651340` |
| ptxu_CameraEvolution | `05915250-059154F5` and one xref without a `.pdata` boundary |
| core_cameras_cinematic | `0416CAC0-0416CB58` |
| EntityInteractionCamera | `02F8F340-02F8F5DA` |

`fieldOfView` has no direct RIP-relative code reference, so it cannot currently
be used to derive a live camera field. `CameraSetting` is the strongest schema
candidate, but none of these functions is yet proven to expose the active
gameplay camera. No camera memory writes are enabled.

## Vehicle content boundary

VIctory mounts the title folder directly as the virtual `G:` drive in
`apps/victory/src/run.rs`; DirectStorage opens flow through that same virtual
file layer. There is no higher-priority mod directory or resource-registration
API. The `.ttpf` vehicle metadata files are treated as opaque metadata packs,
and no native model converter or RPF/`.ttpf` writer exists in the current tree.

`tools/victory-content` therefore defines and validates a glTF-first authoring
package without pretending it is a native title resource. Runtime vehicle
loading remains blocked on native format decoding and either a lookup overlay
or a validated registration function.

## Cheat action candidates

`CashBal` is referenced twice by `004E4280-004E4AEA`. Disassembly shows a
large serializer that passes the qword at source-object offset `+0xA8` under
the `CashBal` name. This establishes a serialized field offset only; it does
not identify a live wallet instance, ownership, currency semantics, or the
transaction path needed to update money safely.

The generic `position` and `transform` anchors have no direct RIP-relative
code references. Searches for `localPlayer`, player-ped/entity variants,
wanted level, health, armor, and world/entity transform names found no usable
anchors. Legacy world/player signatures also remain absent. The live bindings
below were found by other means: data breakpoints, memory diffs, and call
graphs.

## Gameplay bindings (the game API, `src/game`)

All are RVAs (static VA = `0x140000000` + RVA). The image base changes per
launch. Every function below is signature-checked by the SDK before use, and
the feature that needs it reports itself unavailable when the bytes differ.

### Local player

- `image+0x0AB56E38` holds the local player's physical entity. Its `+0x9C` is
  the ped's entity handle. `entity_from_handle` is at `0x050AB0D0`
  (`entity* (uint32 handle)`).
- Entity handles: bits 0-16 index, bits 17-21 kind (`(h >> 17) & 0x1F`): 2 =
  vehicle, 3 = ped. Peds and vehicles keep their handle at `+0x9C`.

### Position and teleport

- Entity matrix at `+0x40` (rows of 16 bytes). It is sector-encoded: the
  position row at `+0x70` holds float local x, y, z and int16 sector x, y, and
  world = local + sector * 32.
- A write to the entity alone only moves the map arrow. The character
  controller (`entity+0x38`) keeps its own sector-encoded matrix at `+0x50`
  (position row `+0x80`) and the physics capsule's world position at `+0x90`.
  Writing all three teleports the player; the title streams the destination in
  and lands the player.
- Map waypoint: `image+0x076CFCE0`, float x, y, then the ground z under it.
  (0, 0) when none was ever placed.

### World clock

- `image+0x0AB5CDD0` hour, `image+0x0AB5CDD4` minute (uint32).

### Wallet

- Money is an inventory item of type `joaat("currency_cash")` = `0x7C407083`
  in a per-currency container on the ped (currency hash `0x96F2DE61`). Item
  layout: `+0x18` int64 quantity (the balance), `+0x38` the item definition,
  whose `+0x08` is the type hash.
- Read-only getters: `0x00B7C910` bank, `0x00B7C990` stash, `0x00B7C9E0`
  cash, `0x00B7CA30` total.
- Walking the inventory: `0x00129270` inventory ready
  (`ped[+0x0C]`, `ped[+0x10]`), `0x03338D40` currency definition (hash),
  `0x02EB7360` for-each (ped, definition, inplace callback), `0x02EB6CA0` item
  lookup (items, count, type, variant).
- `0x00B7CA60` posts the HUD's "wallet updated" message
  (`void (int64 total, cash, stash, bank)`).

### Ped damage and god mode

- `0x026D22A0` is the ped damage event handler:
  `(event, victim = [event+0x20], r8, result, event+0x10, event+0x18, 3 more
  stack values)`. Its only caller is the thunk `0x0161DAD0`, which the event
  dispatcher `0x01F9ED70` calls. It has five paths that write health:
  - two through `0x026D4660` (apply damage: reads health, subtracts, sets the
    "killed" bit `0x04` in `result+0x08`);
  - three that call `0x0191D850` directly (at `0x026D3384`, `0x026D376F`,
    `0x026D395B`).

  Hooking the handler and returning early for the local player blocks every
  kind of ped damage. This is `set_god_mode` (`src/game/god_mode.cpp`).
- Vehicle damage does **not** go through this handler.
- One punch: the event keeps the ped handle of whoever is behind the hit at
  `+0x60` (found there in 36 of 36 hits the player landed, punches and
  bullets). When that is the local player and the victim is somebody else, the
  hit is made lethal on both ways the handler writes health: the damage passed
  to `0x026D4660` becomes one no health survives (a punch goes this way), and
  the health `0x0191D850` is about to write becomes 0 (a bullet goes this way;
  26 of 38 lethal writes in a test). Without the second, a shot to the leg only
  disables the ped, as the title intends.
- A hit that body armour takes writes no health at all, so neither change
  applies and the ped lives. After such an event the ped's health is set to 0
  with `set_health` (`0x0191D9B0`, the routine the direct write ends in). In a
  test 13 of 61 lethal hits were finished off this way, on police with body
  armour and on SWAT. The title has chosen its hit marker by then, so it shows
  the white marker of a hit on armour although the ped dies.
- Breaking out of an officer's hold counts as a hit the player landed, so it
  is lethal too.
- Gap: the hit has to land on the ped. A ped on a bicycle dies when the punch
  reaches the rider, and lives when it lands on the bicycle, which takes the
  hit as a vehicle.
- `0x0191D9B0` is `set_health(entity, float, int)`, called from about 30
  places: scripts, healing, respawn. `0x0062DE50` is `get_health(entity)`.
- Health is stored encrypted, as three entries of `0x44` bytes whose sum is
  the health. The "current" field decodes at `0x054130C0`:
  `k = ror32([e+8], 18); v = [e+4] ^ k; v = ror32(v, 16); v = rol32(v, (k & 0xF) + 2); health += float(~v)`.
- A plaintext observer copy exists at `[[component+0x20]+0x68]`: `+0x38` max,
  `+0x40` current (reader `0x04E3FA80`). Writing it does nothing, because the
  title recomputes it from the encrypted value.
- Component lookup by handle: `0x05049640` / `0x04DB7B80`, which are
  identical. The table is at `image+0x0ABBF3B0`, `0x238` bytes per entity
  kind. The component (vtable `0x0650F810`, stride `0x8B0`) is shared by peds
  and vehicles, and its `+0x08` points back to the entity. Its `+0x20` is a
  kind-specific object: ped vtable `0x066E2430`, vehicle vtable `0x06679E20`.

### Vehicles

- Vehicle pool: `image+0x0ABBE7D0` points to the pool: `+0x00` items, `+0x08`
  item size (`0x100`), `+0x0C` capacity. Entities are laid out like the player:
  `+0x20` model info, `+0x40` sector-encoded matrix, `+0x9C` handle.
- Model info: vtable `0x063E5DE0`, `+0x5C` registry model id
  (tag `0x0B` | 22-bit index), `+0x118` `joaat(model name)`.
- Creating a vehicle (`0x02363CB0`) and registering it (`0x00A7E7E0`) is
  **not** enough: the vehicle is never inserted into the world and the title
  crashes later. Spawning needs a real request to the title's spawner
  (`0x00C2F900`). This is unsolved.

### Weapons (`src/game/weapons.cpp`)

Weapons go through the title's own NPC loadout code, with no write to the
inventory.

- The title gives NPCs weapons through loadouts (`0x004DD290`). A loadout entry
  (vtable `0x063951D0`) names an item preset at `+0x1C` and the rounds at
  `+0x24`, and is turned into an inventory transaction.
- `give_weapon` hands the player a one-entry loadout of its own. A hook on the
  loadout lookup (`0x011CF810`) returns it for the SDK's own id only.
- The player's inventory is normally refused by the loadout gate
  (`0x004DD0A0`). The gate is forced open for the duration of that one call.
- The give runs on the title's update thread, from a hook on its per-frame tick
  (`0x03D816C0`).
- The weapon list is read from the title: item definitions at
  `*(image+0x0ABB75A0)` (`+0x58` entries of `0x68` bytes, `+0x60` count; entry
  `+0x10` type hash, `+0x18` kind, `0xE68A4A98` for weapons), presets at
  `*(image+0x0AAE38B8)`, names through `text_find` `0x00C3F5D0` in the game's
  language.
- Equipped weapons: ped component slot `0x4B`, at `+0x1410`: `+0x78` entry
  pointers, `+0x88` an 18-byte slot map; each entry's `+0x28` is the item type.

### Unlimited ammo (`src/game/ammo.cpp`)

- The two routines that set a weapon's clip (`0x00DFA360`) and reserve
  (`0x00DFB290`) are hooked. A write that would lower the count is turned into
  the present value, for the player's weapons only.
- Counts live in 20-byte records at `[weapon+0x328]` (`+0x0C` clip, `+0x10`
  total; count at `+0x330`, current record at `+0x338`). Weapons without the
  record flag (mask `0x02` of `+0x11CB`) keep an int16 total at `+0x31A`.
- A weapon is the player's when its ammo store (`weapon+0x348`, vtable
  `0x06396DB0`) belongs to the player's ped: the store is a part of a larger
  object whose owner sits just before it (`[store - 8]`). Weapons with no store
  are left alone.
- Jam their guns uses the same two hooks the other way round: a write for a
  weapon that is not the player's becomes 0. It only acts once the player and
  their ped are known, so the player's own weapon is never taken for somebody
  else's, and while it is on the ped is read every frame. A gun is emptied when
  its count next changes, so everyone gets one last round. Police were seen to
  stop firing after it in game.
- Only a weapon whose store names a holder other than the player is emptied. A
  weapon with no store, or a store naming nobody, is left alone, as for
  unlimited ammo: it may be one being given to the player, lying on the
  ground, or mounted on a vehicle.
- It has no range and takes no sides: allies in a mission lose their guns too,
  which may stall a scripted shootout.

### Wanted level (`src/game/wanted.cpp`)

`0x04F68B80` maps a ped handle to that ped's crime state.

- A wanted score (`+0x5F28`) is turned into a level (`+0x5F2C`) by
  `0x009B1440`. The level most of the title reads, at `+0xCC84`, is a copy
  refreshed every frame by `0x03BB4E00`; writing the copy does nothing lasting.
- Never wanted drops the player's crimes at two points: where a crime is
  created (`0x030170D0`, the crime names its culprit through its virtual call
  at `+0x2F0`) and where a crime is filed against a crime state
  (`0x02DC30C0`). Crimes against the police only pass the second.
- A running chase is an object of its own (pool at `image+0x0A02CEB8`, suspect
  at `+0x2A78`). Never wanted ends the player's chases with the title's own
  routine (`0x02F483A0`), then resets the crime state with the title's reset
  (`0x02DC1550`).
- An officer having the player in sight raises a separate status (`+0x5F84`,
  `0x00E4F470`), which Never wanted blocks and clears (`0x009B1BA0`).
- Hide identity empties the score before it becomes a level and resets the
  crime state whenever something lands on it. It does not drop crimes or end
  chases.
- Known gaps: with Never wanted, an officer who is watching the player commit
  a crime still gives one blinking star until that officer is out of action,
  and a heat zone that already exists stays. With Hide identity the gun can
  still be reported; two attempts to clear it failed and are recorded in a
  comment in `src/game/wanted.cpp`.

## Fixed allocators

Function `00CC0F80-00CC13A9` constructs 24 fixed-size `atMemoryPool`
allocators and publishes their pointers at `08F23608`. The observed header is:

| Offset | Meaning |
| --- | --- |
| `+00` | separately allocated per-slot state bytes |
| `+08` | item backing storage |
| `+10` | initialized backing-storage pointer |
| `+18` | packed allocator state: low 17 bits are free-list head; upper bits are allocated count |
| `+20` | item size (`uint32`) |
| `+24` | capacity (`uint32`) |
| `+28` | allocator key (`uint32`) |

Construction links free items through the first dword of each backing slot and
uses `0001FFFF` as the terminator. Consequently, the first word of an unused
slot is not a vtable. The 24 allocator keys and the secondary registration
hash table at `06500950` do not match any printable executable string under
lowercase JOAAT. Direct xrefs to individual registry entries are absent because
the constructor and consumers use indexed/common access paths. No allocator is
currently proven to contain pedestrians.

At the initial rendered screen, every pool has packed state `00020001`:
free-list head `1`, allocated count `1`, and one nonzero state byte. The Go
example now polls these values every two seconds and logs only changes, allowing
pool activity to be correlated with entry into a populated scene without hooks
or writes.

## Animation stores

The store-name constructors identify these static objects:

| Store | Object RVA | Vtable RVA | Observed code refs |
| --- | ---: | ---: | ---: |
| MotionMatcherStore | `093F3668` | `061CF100` | 33 |
| ClipStore | `0AB3CDF8` | `061CE500` | 98 |
| AnimStore | `08004810` | `061CE610` | 15 |

The constructors are:

- MotionMatcherStore: `05B40DF0-05B40E97`, type ID `66`
- ClipStore: `05BADF30-05BADFD7`, type ID `43`
- AnimStore: `05BAE100-05BAE1A7`, type ID `4E`

Repeated references to fields `+0x80` and `+0x90` are the strongest current
candidates for store lookup paths. Initial functions to inspect are:

- MotionMatcherStore: `015D5F50-015D5FE8`, `02275960-02275AEC`,
  `02276E80-022771A3`
- ClipStore: `0003BF10-0003C487`, `00435240-00435310`,
  `00659DB0-00659EEE`, `00747740-007478B9`, `009765D0-00976718`
- AnimStore: `031A5920-031A5D00`, `05B790C0-05B79154`

These are candidates only. No entity layout, pedestrian pool, crouch task, or
animation invocation ABI has been validated. Do not hook or call them until
their arguments and ownership rules are established from passive analysis.
