# Units (units.dat)

units.dat has one entry for each unit type (228 entries: 0 is the Terran Marine). Each field below tells what it does
in the game, its raw value, and the value that the Data form shows after the box. For the units of the values, see
[Values and units](values-and-units.md).

The descriptions are from the StarCraft DAT page of Darkened Fantasies (game version 1.16.1):
<https://www.darkenedfantasies.com/resources/?i=sc_fmt_dat>.

## Graphics and parts

### Graphics

[Flingy.dat](flingy-dat.md) index for the unit's flingy property.

- Raw value: a flingy.dat entry.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The unit's flingy gives its speed, acceleration, turn radius and sprite. A flingy with Acceleration 0 and a Speed above 0 crashes the game (a division by zero).
- Flingies 141-171 and 201-206 turn faster over time: their turn radius grows by 1 at each facing update. See [Flingy turn growth](#flingy-turn-growth).

### Subunit 1

Units.dat index for the unit to be used as a turret.

- Raw value: a units.dat entry. 228 is none.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The value 228 means "none". Any other value makes a second unit (the turret) when the game makes the unit.
- When a unit has a Subunit 1, the game uses the subunit's weapons for range, attack angle, target acquisition range and the computer AI's strength.
- A map's UNIS section (weapon damage settings) changes the weapons of the Subunit 1, not the unit's own weapons.

### Subunit 2

Unused. No unit of the game uses it.

- Raw value: a units.dat entry. 228 is none.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game never reads this field. A value has no effect.

### Infestation

Units.dat index for the unit to transform into after being infested.

This field only has 96 entries, pertaining to unit IDs 106-201.

- Raw value: a units.dat entry.
- Type: u16 (0 to 65,535).
- Entries: 106 to 201 only. The other units have no value for this field.
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game reads it only when a Queen infests a Command Center.

### Construction animation

[Images.dat](images-dat.md) index for the image used for the generic construction graphic for Zerg and Terran
structures being built, the Zerg birth animation, and the overlay created after infestation.

- Raw value: an images.dat entry.
- Type: u32 (0 to 4,294,967,295).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The value 0 means "none": the unit then uses its own sprite while it is built.

### Unit direction

The visual direction the unit will be facing when created, and the direction the siege tank base and turret will face
before switching mode.

A valid range of 0 to 31 for a specific direction, and 32 for a random direction. 0-16 are the angles matching the GRP
frameset angles (clockwise turntable), and 17-31 are the mirrored angles of angles 1-15. Values above 32 will wrap
around, but only 32 will give a random direction.

- Raw value: one of 32 directions (0 is up; the numbers go clockwise). 32 is a random direction.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game turns the value into a facing by multiplying it by 8 (256 facings). Only 0 to 31 give a fixed facing; 32 gives a random one.
- The Siege Tank and its turret use this value as their facing when they change mode.

### Elevation level

Z-sorting for the unit's sprite, determining which unit appears above or below others. Other criteria come into play
for sprites on the same elevation level, which can be described as:

```
(Sprite Index) | (isSubunit << 13) | ((Elevation <= 4 ? (Sprite PosY) : 0) << 14) | (Elevation << 27)
```

- Raw value: a number from 0 to 19.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- A value below 12 makes the unit use ground pathing. A value of 12 or more makes it use air pathing.
- A building that lifts off gets elevation 12; when it lands, it gets 4. A preplaced building that the map sets as lifted starts at 12, whatever this value is.
- A unit that unburrows gets this value back.

### StarEdit placement box width

Width of a rectangle centered on the unit, used mostly for building placement.

- Raw value: pixels.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game counts the width in whole tiles of 32 pixels and drops the rest. For example, a width of 40 pixels (1 tile and 8 pixels) gives a building footprint of 1 tile: the extra 8 pixels have no effect on it.
- The game uses it for building placement, creep, the minimap dot (cut to 0-255) and to choose between two units under a click (the smaller box wins).
- A placement box wider than 6 tiles or taller than 8 tiles overflows the placement preview and can corrupt memory. Keep boxes at 6 x 8 tiles or less.

### StarEdit placement box height

Height of a rectangle centered on the unit, used mostly for building placement.

- Raw value: pixels.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- Same rules as the width: divided by 32, at most 8 tiles tall for the placement preview.

### Addon horizontal (X) position

X position of the unit as an add-on, in pixels, relative to the upper-left corner of the building it connects to.

This field only has 96 entries, pertaining to unit IDs 106-201.

- Raw value: pixels.
- Type: u16 (0 to 65,535).
- Entries: 106 to 201 only. The other units have no value for this field.
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game adds the add-on's own offset to its parent building's position, then divides by 32 for the tile.

### Addon vertical (Y) position

Y position of the unit as an add-on, in pixels, relative to the upper-left corner of the building it connects to.

This field only has 96 entries, pertaining to unit IDs 106-201.

- Raw value: pixels.
- Type: u16 (0 to 65,535).
- Entries: 106 to 201 only. The other units have no value for this field.
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- Same rules as the X position.

### Unit size left

Distance in pixels of the left rectangle edge around the unit, shaping its collision box (the four Unit size fields
are the Unit Dimensions). While the collision box may be asymmetrical, it does not change the position of the unit's
center point.

- Raw value: pixels.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game reads all four sides as signed 16-bit values: a value above 32767 counts as negative.
- The four sides are the unit's collision box. The game uses them for movement, pathing, clicks, selection and to keep the unit inside the map.
- The Nuclear Missile (14) uses its own box as fixed limits for its flight. See [Nuclear Missile](#14-terran-nuclear-missile).

### Unit size up

Distance in pixels of the top rectangle edge around the unit, shaping its collision box.

- Raw value: pixels.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- See Unit size left.

### Unit size right

Distance in pixels of the right rectangle edge around the unit, shaping its collision box. Units inherently have a
size of 1x1, so consider 1 pixel to be added to the right and bottom lengths.

- Raw value: pixels.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- See Unit size left.

### Unit size down

Distance in pixels of the bottom rectangle edge around the unit, shaping its collision box. Units inherently have a
size of 1x1, so consider 1 pixel to be added to the right and bottom lengths.

- Raw value: pixels.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- See Unit size left.

### Portrait

[Portdata.dat](portdata-dat.md) index for the unit's portrait. A value of 65535 is defined as having no portrait.

- Raw value: a portdata.dat entry. 65535 is no portrait.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The value 65535 means "no portrait": the panel hides it.
- The game has only 110 portraits (0 to 109). A value of 110 or more reads data past the portrait tables.
- In the campaign, portrait 38 is replaced by the portrait of unit 152 (Daggoth) after mission 31, and portrait 60 by the portrait of unit 78 (Fenix, Dragoon) from mission 28. *Needs a game test.*

## Health and armor

### Shield enable

If set, the unit will use shield points (the source calls it Has Shields).

- Raw value: 0 (no) or 1 (yes).
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- Any value other than 0 turns shields on.
- A unit takes shield damage only while it has at least 1 whole shield point.
- A unit with shields has a taller health bar (7 pixels, not 5).

### Shield amount

How much shields the unit has.

- Raw value: shield points.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game uses it only when Shield enable is on.
- Shields regenerate 7/256 of a point each frame.
- A Shield Battery restores at most 1280/256 shields (5 points) each frame, for 640/256 energy (2.5 points): 512/256 shields for each 256/256 energy. When less is missing, it uses less energy.
- The status panel shows the shield and life numbers only when both maximums are 9999 or less.

### Hit points

How much health the unit has. 256 is equal to 1 full point.

- Raw value: 1/256 hit points. A Marine has 40 hit points: the raw value is 10240.
- The form shows: hit points (raw / 256).
- Type: u32 (0 to 4,294,967,295).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game reads it as a signed 32-bit value in 1/256 points: the raw value 256 is 1 hit point. The form shows whole hit points.
- When it is 0, the game uses the unit's current hit points as its maximum.
- The status panel shows the life numbers only when the maximum is 9999 hit points or less.
- A unit is on fire (small flames) from 34% to 66% of its life, and burning (large flames) at 33% or less. A burning Terran building loses life over time.
- Stim Packs cost 10 hit points and need more than 10.

### Armor

Base armor level. Damage taken by the unit is reduced by armor points. In the event that armor exceeds the damage
received, units cannot take less than half a point of damage.

- Raw value: armor points.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- Each point of armor removes 1 point of damage from each hit. A hit never goes below 0.5 damage.
- Armor does not apply when the weapon's Weapon Type is 4 (Ignore Armor).

### Armor upgrade

[Upgrades.dat](upgrades-dat.md) index that will increase the unit's armor.

- Raw value: an upgrades.dat entry.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The value 60 means "no upgrade": the status panel then hides the armor icon.

### Unit size

Modifies the amount of damage taken by certain weapon types.

- Raw value: 0 (independent), 1 (small), 2 (medium) or 3 (large).

| Value | Size | Damage taken |
| --- | --- | --- |
| 0 | None (the form calls it Independent) | Takes 0% damage from all sources. |
| 1 | Small | Takes 50% damage from Explosive. |
| 2 | Medium | Takes 75% damage from Explosive and 50% from Concussive. |
| 3 | Large | Takes 25% damage from Concussive. |
| Other | | Other values are undefined and will result in out-of-bounds array access. |

The unit takes 100% damage from all other weapon types.

- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The value is a row of the damage table: 0 Independent, 1 Small, 2 Medium, 3 Large. A value above 3 reads past the table.
- Spell overlays (Stasis, Mind Control, Feedback, Plague, recharge) are not chosen by this field. They use the unit-size flags in Special ability flags (Use Medium Overlays, Use Large Overlays).

## Weapons and AI

### Ground weapon

[Weapons.dat](weapons-dat.md) index for the ground attack.

- Raw value: a weapons.dat entry. 130 is none.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The value 130 means "no weapon".
- The Lurker (103) has no ground weapon until it burrows, whatever this value is. See [Lurker](#103-zerg-lurker).
- When the air weapon is the same as the ground weapon, the status panel shows only one weapon.

### Max ground hits

Used only by StarEdit. The console shows it as the number of hits of the ground weapon (for example "x2"); the hits
that an attack really does come from the unit's animation script.

- Raw value: hits.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game never reads this field. A value has no effect.
- The hits of one attack come from the unit's iscript: each attack opcode fires the weapon once, and fires it twice when the weapon's Damage Factor (weapons.dat) is exactly 2. A Damage Factor above 2 still fires once.
- The damage that the status panel shows on the weapon icon is Damage Amount × Damage Factor, with fixed exceptions (see [Double-Hit Display](#double-hit-display)). This field is not part of it.
- The stock values match the iscripts: for example, the Firebat has 3 here and its iscript fires 3 flames. The game itself does not use the value.

### Air weapon

[Weapons.dat](weapons-dat.md) index for the air attack.

- Raw value: a weapons.dat entry. 130 is none.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The value 130 means "no weapon".

### Max air hits

Used only by StarEdit. The console shows it as the number of hits of the air weapon.

- Raw value: hits.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game never reads this field. A value has no effect. See Max ground hits.

### Target acquisition range

Radius in tiles (32 pixels) at which an enemy unit will be automatically acquired. If this value is 0, the ground
weapon's Max Range in tiles will be used, or that of the air weapon if no ground weapon is specified.

- Raw value: tiles.
- The form shows: pixels (raw x 32).
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- At game start, the game raises this value to at least the unit's longest weapon range (in tiles). A lower value has no effect.
- When the unit has a Subunit 1, the game uses the subunit's weapon ranges.

### Sight range

Radius in tiles (32 pixels) that the fog will be revealed around the unit.

Values above 11 will crash the game unless more sight ranges have been modded in.

- Raw value: tiles.
- The form shows: pixels (raw x 32).
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- A building that is not complete sees 4 tiles. A unit under Optical Flare sees 2 tiles.
- Some upgrades set the sight to 11 for fixed units. See [Sight Upgrade](#sight-upgrade).
- The Nuclear Missile (14) gives no vision, whatever this value is.

### Comp AI idle

[Orders.dat](orders-dat.md) entry: the order to be performed when the unit is initially created or changes ownership,
if owned by a Computer player (the source calls it Computer Idle Order).

- Raw value: an orders.dat entry.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The order that a computer-owned unit gets when the game makes it or when it is finished.

### Human AI idle

[Orders.dat](orders-dat.md) entry: the order to be performed when the unit is initially created or changes ownership,
if the unit is (generally) owned by a Human player (the source calls it Human Idle Order).

- Raw value: an orders.dat entry.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The order that a human-owned unit gets when the game makes it or when it is finished.

### Return to idle

[Orders.dat](orders-dat.md) entry: the order to be performed when the unit is made to become idle.

- Raw value: an orders.dat entry.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game gives this order after most finished actions: a build, a morph, an interrupted order, a lift-off. A worker gets it after it places a building.
- A unit with a turret copies this order, Attack unit and Attack move to the turret from the turret's own values.

### Attack unit

[Orders.dat](orders-dat.md) entry: the order to be performed when using Attack on a unit.

- Raw value: an orders.dat entry.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The order that the game gives to attack a target: a right-click, an automatic attack, and the computer AI.

### Attack move

[Orders.dat](orders-dat.md) entry: the order to be performed when using Attack on the ground.

- Raw value: an orders.dat entry.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game gives this order when the player uses Attack on the ground. A unit with a turret also copies it to the turret, from the turret's own value.

### Right-click action

- Raw value: a choice (the form names each one).

| Value | Right-click action |
| --- | --- |
| 0 | No Commands/Auto Attack |
| 1 | Normal Movement/Normal Attack |
| 2 | Normal Movement/No Attack/Rally |
| 3 | No Movement/Normal Attack |
| 4 | Harvest |
| 5 | Harvest/Repair/SCV Build |
| 6 | Nothing (with indicator) |
| 7 and above | Undefined: the game reads past its list of 7 actions. |

- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game has 7 right-click actions (0 to 6). A value of 7 or more reads past the game's list of actions, so its effect is undefined.
- A burrowed Lurker (103) always uses action 3 (attack only), whatever this value is.

### AI internal

The AI Action Flags.

- Raw value: a set of flags.
- 0x01: Unit will not be included in Strategic Suicide Mission.
- 0x02: Unit will not be assigned as a guard by Computer players.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game reads only the two lowest bits. Bit 1 (value 1): the computer AI does not use the unit to harass. Bit 2 (value 2): a new computer unit joins the first town, not a guard post.

## Flags

### Special ability flags

The general attributes of the unit (the source calls them Base Properties), some of which have too many effects for an
exhaustive list here.

- Raw value: a set of 32 flags.

The flags (where the form uses another name, it is in parentheses):

- 0x00000001 Building: Considered to be a building for weapon targeting and other various behaviors. Also does not
  take cover from Dark Swarm.
- 0x00000002 Addon: Allows the unit to connect to a parent building.
- 0x00000004 Flyer: Considered an "air" unit for weapon targeting, and does not use terrain pathfinding.
- 0x00000008 Worker: Considered to be a worker for AI town management, and can mine resources and carry powerups.
- 0x00000010 Subunit: Considered to be a turret attached to a base unit.
- 0x00000020 Flying Building: Allows the unit to use the lift-off and landing abilities.
- 0x00000040 Hero: The unit has unrestricted tech and upgrade usage, and prevents the unit from being targeted by
  Spawn Broodling, Yamato Gun, Plague, Feedback, and Mind Control. Also gives the group-selection and transport
  wireframes a white border.
- 0x00000080 Regenerate (the form calls it Regenerates HP): Health will be slowly replenished if below max.
- 0x00000100 Has Overlay (the form calls it Animated Idle(?)): If set, clickable overlays are included in
  click-through detection. Otherwise, only the main graphic is checked.
- 0x00000200 Cloakable: Allows the unit to use the cloaking and decloaking abilities.
- 0x00000400 Paired Spawn (the form calls it Two Units in 1 Egg): Sets the unit to be duplicated when birthing from
  Zerg eggs, and the displayed supply cost is doubled.
- 0x00000800 Single Entity: Cannot be group-selected, and is ignored by contextual right-click commands.
- 0x00001000 Resource Depot: Considered to be a town center for returning resources to, and AI town management.
- 0x00002000 Resource Container: Considered to be a resource node for AI town management, and prevents Resource Depots
  from being located near the unit. Can also be targeted by Harvest orders, although which units can actually be
  harvested from is hardcoded.
- 0x00004000 Robotic (the form calls it Robotic Unit): Considered a "robotic" unit for weapon targeting.
- 0x00008000 Detector: Reveals cloaked units within its sight range, or within 7 tiles if a building. Will display
  the "Detector" status.
- 0x00010000 Organic (the form calls it Organic Unit): Considered an "organic" unit for weapon targeting.
- 0x00020000 Requires Creep: If a building, cannot be placed off the creep.
- 0x00040000 Unused (the form calls it Unused(?)).
- 0x00080000 Requires Psi: If a building, cannot be placed outside of the psi field, and will become unpowered if no
  longer in it.
- 0x00100000 Burrowable: Allows the unit to use the burrow and unburrow abilities.
- 0x00200000 Spellcaster: Considered to be a spellcaster, and displays the energy bar and counter.
- 0x00400000 Permanently Cloaked (the form calls it Permanent Cloak): Unit is cloaked for free.
- 0x00800000 Unused (the form calls it Pickup Item(?)).
- 0x01000000 Ignore Supply Check: Training/construction will not be blocked if there isn't enough available supply.
- 0x02000000 Use Medium Overlays: +1 is added to the specified effect overlay Image ID, which is typically the
  "medium" graphic.
- 0x04000000 Use Large Overlays: +2 is added to the specified effect overlay Image ID, which is typically the "large"
  graphic. Use Medium Overlays takes precedence if both flags are set.
- 0x08000000 Battle Reactions: Will react to enemies by chasing after them if they enter within the Target
  Acquisition Range, or by fleeing from them if it cannot retaliate and the order being performed has the Fleeable
  flag set.
- 0x10000000 Full Auto-Attack: If not set, the unit will only auto-attack an enemy if it is in front, within its
  weapon's Attack Angle.
- 0x20000000 Invincible: Cannot be targeted or receive damage.
- 0x40000000 Mechanical (the form calls it Mechanical Unit): Considered a "mechanical" unit for weapon targeting.
- 0x80000000 Wide Starting Creep (the form calls it Produces Units(?)): If set, creep appears in a wider area around
  the building when built, created, or moved. This flag only works for Hatchery, Lair, Hive, Creep Colony, Sunken
  Colony, and Spore Colony due to hardcode.
- Type: u32 (0 to 4,294,967,295).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- Each flag is a fixed rule in the game code, read in many places (about 350).
- A unit with the Hero flag (0x40) gets a maximum energy of 250, and a Carrier or Reaver type with it gets a full hangar of 8.
- A unit with the Subunit flag (0x10) gets no minimap dot, and a click on it selects its parent.
- The unit-size flags (Use Medium Overlays 0x2000000, Use Large Overlays 0x4000000) choose the spell overlay images, which must exist in 3 images in a row.

### Unknown (old movement)

The Movement Flags. The form names the flags as the community does.

Relatively unused. It is set to 64 (0x40) for sunken colony, 65 (0x41) for ground units, 193 (0xC1) for ground
hovering units, 197 (0xC5) for air units and powerups, and 0 for non-flying buildings and anything else.

However the only significance it has in the game is whether it is equal to 193 (0xC1) or not; if it is, the unit
cannot be targeted by spider mines and the unit will be moved by 7 pixels upwards when birthing from a Zerg egg. The
flag 0x80 (Mine-safe) alone does nothing.

- Raw value: a set of flags.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game only tests for the value 193. With 193, Spider Mines do not target the unit, and a unit born from an egg is placed 7 pixels higher. Every other value does nothing.

### Staredit group flags

The Group Flags. The race flags determine which supply type the unit will use and some race-specific text, among some
other things. The other flags generally are for the purpose of triggers.

- Raw value: a set of flags.
- 0x01 Zerg: Allows units to enter Nydus Canals, and buildings to be placed on creep.
- 0x02 Terran: Allows units to enter Bunkers, show unit rank, and buildings will burn down when below 33% health.
- 0x04 Protoss: Allows units to have their shields recharged by Shield Batteries.
- 0x08 Men.
- 0x10 Building.
- 0x20 Factory.
- 0x40 Independent: Unused.
- 0x80 Neutral: Preplaced units will not be removed in non-UMS game modes.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The race bits (Zerg, Terran, Protoss) are the unit's race in the game. The race decides which supply the unit uses and gives, the load and unload sounds, Nydus travel (Zerg only), repair and Bunker entry (Terran only), the add-on link (Terran only) and the burning sounds.
- The Men, Building and Factory bits decide how trigger conditions and actions count the unit ("Men", "Buildings", "Factories").
- The Neutral bit (0x80): in a scenario game, a preplaced unit of a player with a selectable race is not made unless this bit is set.

### Staredit availability flags

The usage of these flags is mostly related to StarEdit, with only the first two having in-game behavior.

- Raw value: a set of flags.
- 0x0001 Non-Neutral: If the unit doesn't have the Building flag (in Special ability flags) set, it will be included
  in the vision hash (multiplayer game desync detection).
- 0x0002 Unit Listing&Palette: The unit can be created by the "Create Unit" and "Create Unit With Properties" trigger
  actions.
- 0x0004 Mission Briefing.
- 0x0008 Player Settings.
- 0x0010 All Races.
- 0x0020 Set Doodad State.
- 0x0040 Non-Location Triggers.
- 0x0080 Unit&Hero Settings.
- 0x0100 Location Triggers.
- 0x0200 BroodWar Only.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game reads only three bits. Bit 0x1: the unit takes part in the sprite sync check. Bit 0x2: a trigger can create the unit. Bit 0x200 (BroodWar Only): the game does not make a preplaced or trigger-made unit when the game is not Brood War.

### Broodwar unit flag

Unused in the game.

- Raw value: 0 (no) or 1 (yes).
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game never reads this field. A value has no effect. The Brood War limit is bit 0x200 of Staredit availability flags.

## Sounds

### Ready sound

[Sfxdata.dat](sfxdata-dat.md) index for the sound played when the unit finishes training. Only entries 0 to 105 have
this field.

- Raw value: a sfxdata.dat entry.
- Type: u16 (0 to 65,535).
- Entries: 0 to 105 only. The other units have no value for this field.
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- Only units 0 to 105 have a value here. See [Voice Sounds](#voice-sounds).

### What sound start

First [sfxdata.dat](sfxdata-dat.md) index of the range for the sounds played when the unit is selected.

- Raw value: a sfxdata.dat entry.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game picks a random sound between Start and End. A value of 0 is not "none": it plays sound 0.

### What sound end

Last [sfxdata.dat](sfxdata-dat.md) index of the range for the sounds played when the unit is selected.

- Raw value: a sfxdata.dat entry.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- See What sound start.

### Piss sound start

First [sfxdata.dat](sfxdata-dat.md) index of the range for the sounds played when the unit is being excessively
selected (the source calls it Annoyed Start). Only entries 0 to 105 have this field.

- Raw value: a sfxdata.dat entry.
- Type: u16 (0 to 65,535).
- Entries: 0 to 105 only. The other units have no value for this field.
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- Only units 0 to 105 have a value here. A value of 0 means "none". See [Voice Sounds](#voice-sounds).

### Piss sound end

Last [sfxdata.dat](sfxdata-dat.md) index of the range for the sounds played when the unit is being excessively
selected (the source calls it Annoyed End). Only entries 0 to 105 have this field.

- Raw value: a sfxdata.dat entry.
- Type: u16 (0 to 65,535).
- Entries: 0 to 105 only. The other units have no value for this field.
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- See Piss sound start.

### Yes sound start

First [sfxdata.dat](sfxdata-dat.md) index of the range for the sounds played when the unit is ordered. Only entries 0
to 105 have this field.

- Raw value: a sfxdata.dat entry.
- Type: u16 (0 to 65,535).
- Entries: 0 to 105 only. The other units have no value for this field.
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- Only units 0 to 105 have a value here. A value of 0 means "none". The game never plays the same sound twice in a row. See [Voice Sounds](#voice-sounds).

### Yes sound end

Last [sfxdata.dat](sfxdata-dat.md) index of the range for the sounds played when the unit is ordered. Only entries 0
to 105 have this field.

- Raw value: a sfxdata.dat entry.
- Type: u16 (0 to 65,535).
- Entries: 0 to 105 only. The other units have no value for this field.
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- See Yes sound start.

## Costs and score

### Mineral cost

Mineral cost to be trained/constructed.

- Raw value: minerals.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- A cancelled unit or building gives back the full cost; a cancelled build that has started gives back 3/4.

### Vespene cost

Vespene cost to be trained/constructed.

- Raw value: vespene gas.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- Same rules as Mineral cost.

### Build time

Training/construction time in logical frames. 1 is equal to 42 milliseconds at fastest game speed.

A value of 0 will crash the game.

- Raw value: frames.
- The form shows: seconds at Fastest (raw / 24).
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- A build time of 0 can crash the game: the build progress divides by it. (A few places treat 0 as 1.)
- A Zerg morph uses the build time of the new unit, with animation stages at 3/4 and 1/2 of the build time.

### Supply provided

How much supply the unit adds to the total supply pool.

A value of 1 is equal to half a supply point in-game (e.g. Zerglings and Scourge), whereas 2 is one full supply point.
Meaning even numbers are integral supply points, and odd numbers are so-and-a-half points.

- Raw value: half supply. A Supply Depot gives 8 supply: the raw value is 16.
- The form shows: supply (raw / 2).
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The status panel shows (value + 1) / 2: the value is in half-supplies.
- The computer AI divides by the supply of its race's supply building: a value of 0 there can crash the game.

### Supply required

How much the unit uses from the available supply pool.

A value of 1 is equal to half a supply point in-game (e.g. Zerglings and Scourge), whereas 2 is one full supply point.
Meaning even numbers are integral supply points, and odd numbers are so-and-a-half points.

- Raw value: half supply. A Marine takes 1 supply: the raw value is 2. A Zergling takes half a supply: the raw value
  is 1.
- The form shows: supply (raw / 2).
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The value is in half-supplies.
- A unit with the Two Units in 1 Egg flag (0x400) uses twice its supply while it is in the egg.

### Space required

How much room the unit takes up when entering a transport (a Marine takes 1, a Siege Tank takes 4).

- Raw value: transport slots.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- A building transport (a Bunker) takes only a Terran unit with a Space required of 1 or less.

### Space provided

How much room the unit has to carry other units (a Dropship has 8).

- Raw value: transport slots.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- A transport holds at most 8 units, whatever this value is.
- The Overlord (42) carries units only with Ventral Sacs. See [Overlord](#42-zerg-overlord).

### Build score

The score points given for training the unit, for the purpose of the Score triggers and the post-game scoreboard.

- Raw value: points.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game adds it to the player's score when the unit is made. Morphs do not raise the "units produced" count. See [Morph Result](#morph-result).

### Destroy score

The score points given for killing the unit, for the purpose of the Score triggers and the post-game scoreboard.

- Raw value: points.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game adds it to the killer's score.

## Strings

### Rank/sublabel

The unit with the highest rank will have its portrait and unit responses used when multiple units are selected.

Also the string index within stat_txt.tbl to be displayed under the unit name if the unit is Terran.

- Raw value: a rank number (0 is none). The game reads the title from stat_txt.tbl.
- Type: u8 (0 to 255).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- Only Terran units show a rank. The game adds the unit's kills to this value (it wraps at 256).
- The unit with the highest rank in a selection speaks for the selection.

### Unit map string

Intended to be set internally by the game, and should be left as 0. If not, the unit name will use the specified
string index from the map, provided it contains at least that many strings.

- Raw value: a string number.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The value 0 means "use the default name".

### Unknown1

The DatReqs Index. Intended to be set internally by the game, and should be left as 65535.

- Raw value: a number.
- Type: u16 (0 to 65,535).
- In StarCraft: Remastered, a map can change it (EUD).

**Hardcoded in the game:**

- The game rebuilds this value from the requirement data at game start. A value here has no effect.

## Hardcoded behavior by unit

The game's code treats the units below differently from the others. No units.dat value can give these behaviors
to another unit, or take them away. A link is a behavior that more than one unit has: its full explanation and
the list of all its units are under [Behaviors](#behaviors). The facts are from the 1.17 game code; a line marked
*Needs a game test* is not yet seen in a game.

All units also follow these ID rules: units 0 to 105 have the [Unit ID 0-105](#unit-id-0-105) rules and the
[Voice Sounds](#voice-sounds) rules.

### 0 Terran Marine

- Unit is a [Bunker Shooter](#bunker-shooter).
- Unit gets the [Range Upgrade](#range-upgrade) of U-238 Shells (upgrade 16): +1 tile.
- When it changes owner, the new owner gets Stim Packs and the U-238 Shells level of the old owner. See
  [Owner Change Gifts](#owner-change-gifts).

**Computer AI**

- Unit is an [AI Stim User](#ai-stim-user), an [AI Bunker Crew](#ai-bunker-crew) unit and
  [AI Always Recruitable](#ai-always-recruitable).
- A Barracks of the AI trains Marines first. See [AI Trainer](#ai-trainer).
- The AI's rush decisions count the enemy's Marines and Bunkers.

### 1 Terran Ghost

- Unit is a [Ghost Type](#ghost-type) and a [Bunker Shooter](#bunker-shooter).
- Unit is a [Cloaker](#cloaker) with Personnel Cloaking.
- Unit gets the [Sight Upgrade](#sight-upgrade) of Ocular Implants and the [Energy Upgrade](#energy-upgrade) of
  Moebius Reactor.
- When it changes owner, the new owner gets Lockdown and Personnel Cloaking. See
  [Owner Change Gifts](#owner-change-gifts).

**Computer AI**

- Unit is an [AI Caster](#ai-caster): the AI casts Lockdown and launches nukes only with unit 1.

### 2 Terran Vulture

- A new Vulture gets 3 Spider Mines. *An EUD can change the count on each unit after.*
- Only this unit and Jim Raynor (Vulture, 19) show the Spider Mine count in the status panel.
- Unit gets the [Speed Upgrade](#speed-upgrade) of Ion Thrusters (upgrade 17).

**Computer AI**

- Only Vultures lay Spider Mines for the AI. The AI does not lay a mine within 96 pixels of another of its mines.

### 3 Terran Goliath

- Unit is a [Goliath Type](#goliath-type).
- Unit gets the [Range Upgrade](#range-upgrade) of Charon Boosters (upgrade 54): +3 tiles, for its air weapon
  (weapon 8) only.

### 4 Goliath Turret

- When the Goliath turns, this turret keeps its facing aligned with the base. Other turrets turn with the base
  without this alignment. *Shared only with 18 (Alan Schezar's turret).*
- Unit gets the [Range Upgrade](#range-upgrade) of Charon Boosters (upgrade 54).

### 5 Terran Siege Tank (Tank Mode)

- Unit is a [Siege Tank](#siege-tank): it can change to Siege Mode (30).
- The game reads its Attack unit order at a fixed index when the tank turret attacks.

**Computer AI**

- The AI treats Tank Mode and Siege Mode as one unit: see [AI Tank](#ai-tank).

### 6 Tank Turret (Tank Mode)

- The game compares the ranges of this turret and of the Siege Mode turret (31) at fixed indexes to decide when an
  AI tank sieges.

### 7 Terran SCV

- An SCV that is building refuses every order except Stop, and has no right-click action.
- A completed Terran unit plays sound 136 when it is an SCV, and sound 126 for every other Terran unit.
- A requirement check fails while the checking unit is an SCV that is building.

**Computer AI**

- Unit is the Terran [AI Worker](#ai-worker).
- The AI does not ask for a transport for an SCV that repairs a flying unit.

### 8 Terran Wraith

- Unit is a [Cloaker](#cloaker) with Cloaking Field.
- Unit gets the [Energy Upgrade](#energy-upgrade) of Apollo Reactor.

**Computer AI**

- When the AI's Wraith picks its target, a cloaked target gets +1000 to its score. *Needs a game test.*
- The AI's Wraith retreats at 3/4 of its toughness or less.

### 9 Terran Science Vessel

- Unit gets the [Energy Upgrade](#energy-upgrade) of Titan Reactor.
- When it changes owner, the new owner gets Defensive Matrix, Irradiate and EMP Shockwave. See
  [Owner Change Gifts](#owner-change-gifts).

**Computer AI**

- Unit is an [AI Caster](#ai-caster) of EMP Shockwave, Defensive Matrix and Irradiate, and an
  [AI Detector](#ai-detector).

### 10 Gui Montag (Firebat)

- Unit has a [Double-Hit Display](#double-hit-display) and is a [Bunker Shooter](#bunker-shooter).
- Its attack in a Bunker shows a flame at 16 facings (sprite 378), not the usual flash. *Shared only with 32
  Firebat.*

### 11 Terran Dropship

**Computer AI**

- Unit is an [AI Transport](#ai-transport).

### 12 Terran Battlecruiser

- With the Hero flag and a custom name, it shows a fixed string instead of a rank. *Shared with 28 Norad II and 29
  Hyperion.*
- Unit gets the [Energy Upgrade](#energy-upgrade) of Colossus Reactor.

**Computer AI**

- Unit is an [AI Caster](#ai-caster) of Yamato Gun. The AI's Battlecruiser retreats at 2/3 of its toughness or
  less.

### 13 Spider Mine

- Unit is [Not Group-Selectable](#not-group-selectable) and [Mind-Control-Proof](#mind-control-proof).
- The Vulture's mine order makes this unit, with the Vulture's Spider Mines tech.
- It never shows a rank. *Shared with 15.*
- A computer-owned burrowed Spider Mine does not unburrow when it gets a new order.

### 14 Terran Nuclear Missile

- Unit is [Unselectable](#unselectable), [Trigger-Proof](#trigger-proof),
  [Cloak-Field-Proof](#cloak-field-proof) and a [Stray Unit](#stray-unit).
- It gives no vision, whatever its Sight Range is.
- The Select command does not add it to a selection.
- Its launch uses its own Unit Size (Up and Left) as fixed flight limits: it climbs to its top bound, appears 320
  pixels above the target and falls.
- A Nuclear Silo (108) that holds it counts it as a completed unit, and kills it when the silo dies.

### 15 Civilian

- It never shows a rank. *Shared with 13.*

### 16 Sarah Kerrigan (Ghost)

- Unit is a [Ghost Type](#ghost-type), a [Bunker Shooter](#bunker-shooter) and a [Cloaker](#cloaker) with
  Personnel Cloaking.

### 17 Alan Schezar (Goliath)

- Unit is a [Goliath Type](#goliath-type).
- In Brood War it has the [Range Upgrade](#range-upgrade) +3 tiles for its air weapon (weapon 10), with no upgrade.

### 18 Alan Schezar Turret

- In Brood War it has the [Range Upgrade](#range-upgrade) +3 tiles, with no upgrade.
- When the Goliath turns, this turret keeps its facing aligned with the base. *Shared only with 4.*

### 19 Jim Raynor (Vulture)

- A new unit gets 3 Spider Mines, and the status panel shows the mine count. *Shared with 2.*
- Unit gets the [Speed Upgrade](#speed-upgrade) of Ion Thrusters.

### 20 Jim Raynor (Marine)

- Unit is a [Bunker Shooter](#bunker-shooter).

### 21 Tom Kazansky (Wraith)

- Unit is a [Cloaker](#cloaker) with Cloaking Field.

### 23 Edmund Duke (Tank Mode)

- Unit is a [Siege Tank](#siege-tank): it changes to Edmund Duke (Siege Mode, 25).

### 25 Edmund Duke (Siege Mode)

- Unit is a [Siege Tank](#siege-tank): it changes back to Edmund Duke (Tank Mode, 23).

### 28 Norad II (Battlecruiser) and 29 Hyperion (Battlecruiser)

- With the Hero flag and a custom name, they show a fixed string instead of a rank. *Shared with 12.*

### 30 Terran Siege Tank (Siege Mode)

- Unit is a [Siege Tank](#siege-tank): it changes back to Tank Mode (5).
- When a selection holds a Siege Mode tank, the siege button is off and the move buttons do not work.

**Computer AI**

- See [AI Tank](#ai-tank). The AI's Siege Mode tank adds 25% to its threat.

### 31 Tank Turret (Siege Mode)

- The game reads its Attack unit order and range at fixed indexes in the siege code.

### 32 Terran Firebat

- Unit has a [Double-Hit Display](#double-hit-display) and is a [Bunker Shooter](#bunker-shooter).
- Its attack in a Bunker shows a flame at 16 facings (sprite 378), not the usual flash. *Shared only with 10.*
- When it changes owner, the new owner gets Stim Packs. See [Owner Change Gifts](#owner-change-gifts).

**Computer AI**

- Unit is an [AI Stim User](#ai-stim-user), an [AI Bunker Crew](#ai-bunker-crew) unit,
  [AI Always Recruitable](#ai-always-recruitable) and an [AI Double Threat](#ai-double-threat).

### 33 Scanner Sweep

- The Scanner Sweep order makes this unit at the target, with the energy cost of tech 4 (Scanner Sweep).
- The game keeps it in its scanner list when it is made and when it dies. *Shared with 101 Map Revealer.*

### 34 Terran Medic

- Hold Position gives it the Medic hold order (178). Every other unit gets order 107.
- An Attack or Attack Move given to a selection gives a Medic the Heal Move order (177) instead.
- A right-click on the ground gives it Heal Move. Other units get Follow.
- Its Patrol order and its computer-AI return order also heal nearby units.
- Unit gets the [Energy Upgrade](#energy-upgrade) of Caduceus Reactor.

**Computer AI**

- Unit is an [AI Caster](#ai-caster) of Restoration and Optical Flare. The AI keeps one Medic for each player as
  its healer, and moves Medics with their captain.

### 35 Zerg Larva

- Unit is a [Morph Source](#morph-source), [Queue Locked](#queue-locked), [Mind-Control-Proof](#mind-control-proof)
  and [Recall-Proof](#recall-proof).
- It never blocks moving units, and moving units never block it. It blocks only buildings. *Needs a game test.*
- When it is attacked, it does nothing: it does not flee and does not remember the attacker.
- Consume cannot target it.
- A [Zerg Town Hall](#zerg-town-hall) makes only this unit as larva. "Select Larva" picks only this unit.
- It is a [Starting Unit](#starting-unit) of a Zerg player (two Larvae).

**Computer AI**

- Unit is [AI Ignored](#ai-ignored). The AI trains an idle Larva by its own rules: a Hydralisk if allowed, else a
  Mutalisk.

### 36 Zerg Egg

- Unit is a [Morph Egg](#morph-egg), [Not Group-Selectable](#not-group-selectable),
  [Mind-Control-Proof](#mind-control-proof) and [Recall-Proof](#recall-proof).
- When a selected unit morphs into an Egg, it stays in the selection.
- A hatched unit goes to its Hatchery's rally point.

### 37 Zerg Zergling

- Unit gets the [Speed Upgrade](#speed-upgrade) of Metabolic Boost. Adrenal Glands (upgrade 28) gives it faster
  attacks.
- A twin birth turns the second Zergling to face direction 144.

**Computer AI**

- Unit is [AI Always Recruitable](#ai-always-recruitable). When a Zergling attacks, the AI's workers fight back.

### 38 Zerg Hydralisk

- Unit is a [Morph Source](#morph-source) (into the Lurker, 103) and [Queue Locked](#queue-locked).
- Unit gets the [Speed Upgrade](#speed-upgrade) of Muscular Augments and the [Range Upgrade](#range-upgrade) of
  Grooved Spines (+1 tile).
- A burrowed Hydralisk that gets the morph order unburrows first.

**Computer AI**

- Unit is [AI Always Recruitable](#ai-always-recruitable).

### 39 Zerg Ultralisk

- Unit gets the [Speed Upgrade](#speed-upgrade) of Anabolic Synthesis.
- In Brood War, Chitinous Plating (upgrade 52) gives it +2 armor. *Shared with 48 Torrasque.*

### 40 Zerg Broodling

- It has a life timer of 1800 frames. The status panel and the health bar show the time left.
- Spawn Broodlings makes two of this unit.
- Set Hit Points resets its time to live when it is 0 or above the maximum.

### 41 Zerg Drone

- Cancelling a Zerg building gives back a Drone (41), with the building's hit points.
- When a Drone becomes a building, the game takes the Drone's Build Score off the player's score.
- Unit is a [Starting Unit](#starting-unit) of a Zerg player.

**Computer AI**

- Unit is the Zerg [AI Worker](#ai-worker). The AI never burrows a Drone.

### 42 Zerg Overlord

- It carries units only when its owner has Ventral Sacs (upgrade 24). Every other unit carries units whenever its
  Space Provided is above 0.
- Unit gets the [Speed Upgrade](#speed-upgrade) of Pneumatized Carapace and the [Sight Upgrade](#sight-upgrade) of
  Antennae.
- Its supply panel shows an armor row. *Shared only with 57 Yggdrasill.*
- It is a [Starting Unit](#starting-unit) of a Zerg player, placed with the Hatchery's box.

**Computer AI**

- Unit is an [AI Detector](#ai-detector), an [AI Transport](#ai-transport) and the Zerg
  [AI Supply Building](#ai-supply-building).

### 43 Zerg Mutalisk

- Unit is a [Morph Source](#morph-source) (into the Guardian and the Devourer) and [Queue Locked](#queue-locked).

**Computer AI**

- Unit is an [AI Double Threat](#ai-double-threat). It retreats at 3/4 of its toughness or less.

### 44 Zerg Guardian

- Unit is a [Morph Result](#morph-result).

### 45 Zerg Queen

- Unit is a [Queen Type](#queen-type).
- Unit gets the [Energy Upgrade](#energy-upgrade) of Gamete Meiosis.

**Computer AI**

- Unit is an [AI Caster](#ai-caster) of Parasite, Spawn Broodlings and Ensnare.

### 46 Zerg Defiler

- A Defiler may target itself with Dark Swarm. Other units drop a self-target. *Shared with 52.*
- Unit gets the [Energy Upgrade](#energy-upgrade) of Metasynaptic Node.

**Computer AI**

- Unit is an [AI Caster](#ai-caster) of Plague and Dark Swarm.

### 47 Zerg Scourge

- Unit is a [Suicide Unit](#suicide-unit).
- When it chases a target, it never stops to wait.
- A twin birth turns the second Scourge to face direction 16.

### 48 Torrasque (Ultralisk)

- In Brood War it has the [Free Speed](#free-speed) bonus, and +2 armor. *Shared with 39 for the armor.*

### 49 Matriarch (Queen)

- Unit is a [Queen Type](#queen-type).

### 50 Zerg Infested Terran

- Unit is a [Suicide Unit](#suicide-unit).
- An attack order on empty ground always works for it.

### 51 Samir Duran (Infested Terran)

- Unit is a [Cloaker](#cloaker) with Personnel Cloaking.

### 52 Unclean One (Defiler)

- It may target itself with Dark Swarm. *Shared with 46.*

### 53 Hunter Killer (Hydralisk), 57 Yggdrasill (Overlord), 77 Fenix (Zealot), 80 Mojo (Scout), 88 Artanis (Scout)

- Unit has [Free Speed](#free-speed).
- 57 Yggdrasill's supply panel shows an armor row. *Shared only with 42.*
- 77 Fenix (Zealot) also has a [Double-Hit Display](#double-hit-display).

### 54 Devouring One (Zergling)

- It always has its speed bonus and fast attacks, with no upgrade.

### 58 Terran Valkyrie

- The status panel always shows its damage ×1, whatever the weapon's Damage Factor is. This is display only.
- Its 8 rockets come from its iscript (4 attacks) and Damage Factor 2 (two bullets for each attack).

### 59 Mutalisk Cocoon

- Unit is a [Morph Egg](#morph-egg), [Mind-Control-Proof](#mind-control-proof) and
  [Not Group-Selectable](#not-group-selectable) while it morphs.
- A recalled Cocoon gets no idle order when it arrives.
- A cancelled Cocoon becomes a Mutalisk (43) again.

### 60 Protoss Corsair

- Unit gets the [Energy Upgrade](#energy-upgrade) of Argus Jewel.

**Computer AI**

- Unit is an [AI Caster](#ai-caster) of Disruption Web.

### 61 Protoss Dark Templar

- The Summon Dark Archon command pairs only Dark Templar (61).

**Computer AI**

- The AI makes a Dark Archon by merging two of this unit (only type 61, not the heroes).

### 63 Protoss Dark Archon

- Unit is a [Morph Result](#morph-result).
- Merging two Dark Templar always makes this unit, with 50 energy. While it forms, its maximum energy is 50 and it
  refuses every order.
- When it is mind controlled, its energy becomes 0.
- Unit gets the [Energy Upgrade](#energy-upgrade) of Argus Talisman.

**Computer AI**

- Unit is an [AI Caster](#ai-caster) of Feedback, Mind Control and Maelstrom.

### 65 Protoss Zealot

- Unit has a [Double-Hit Display](#double-hit-display).
- Unit gets the [Speed Upgrade](#speed-upgrade) of Leg Enhancements.

**Computer AI**

- Unit is [AI Always Recruitable](#ai-always-recruitable) and an [AI Double Threat](#ai-double-threat).
- The AI's rush decisions count the enemy's Zealots.

### 66 Protoss Dragoon

- Unit gets the [Range Upgrade](#range-upgrade) of Singularity Charge (+2 tiles).

**Computer AI**

- Unit is [AI Always Recruitable](#ai-always-recruitable).

### 67 Protoss High Templar

- The Summon Archon command pairs only High Templar (67).
- Unit gets the [Energy Upgrade](#energy-upgrade) of Khaydarin Amulet.

**Computer AI**

- Unit is an [AI Caster](#ai-caster) of Psionic Storm and Hallucination. The AI makes an Archon by merging two of
  this unit.

### 68 Protoss Archon

- Unit is a [Morph Result](#morph-result).
- Merging two High Templar always makes this unit. While it forms, it refuses every order and has no right-click
  action.

### 69 Protoss Shuttle

- Unit gets the [Speed Upgrade](#speed-upgrade) of Gravitic Drive.

**Computer AI**

- Unit is an [AI Transport](#ai-transport).

### 70 Protoss Scout

- Unit gets the [Speed Upgrade](#speed-upgrade) of Gravitic Thrusters and the [Sight Upgrade](#sight-upgrade) of
  Apial Sensors.
- With a speed bonus, it moves at a fixed speed (1707/256) instead of ×1.5. *Shared with 80 and 88.*

### 71 Protoss Arbiter

- Unit makes the cloaking field. See [Cloak-Field-Proof](#cloak-field-proof).
- The game reads the Arbiter's own values at fixed index 71 for the cloaking field order.
- Unit gets the [Energy Upgrade](#energy-upgrade) of Khaydarin Core.

**Computer AI**

- Unit is an [AI Caster](#ai-caster) of Stasis Field and Recall. A computer-owned Arbiter does not auto-attack.

### 72 Protoss Carrier

- Unit is a [Hangar Unit](#hangar-unit) with Interceptors.
- Hold Position gives it the Carrier hold order (57).
- It can attack whenever it has an Interceptor, whatever its weapons are.

### 73 Protoss Interceptor

- Unit is a [Fighter](#fighter), a [Stray Unit](#stray-unit) and [Mind-Control-Proof](#mind-control-proof).
- Splash damage hurts it only by a direct hit or the inner ring.
- Hallucination cannot target it.
- A unit that targets an Interceptor targets its Carrier instead.

### 81 Warbringer (Reaver) and 83 Protoss Reaver

- Unit is a [Hangar Unit](#hangar-unit) with Scarabs.
- Hold Position gives it the Reaver hold order (62).
- It cannot target air units.
- 83: Unit gets Reaver Capacity (upgrade 36) and Scarab Damage (upgrade 35).

**Computer AI**

- A Reaver that leaves a transport gets no weapon cooldown, so it can fire at once. Other units get a cooldown.
  *Needs a game test.*
- The AI moves a Reaver by transport even when it can walk.

### 82 Gantrithor (Carrier)

- Unit is a [Hangar Unit](#hangar-unit) with Interceptors.
- It never shows a rank: it shows a fixed string when its Unit map string is 0.

### 84 Protoss Observer

- Unit gets the [Speed Upgrade](#speed-upgrade) of Gravitic Boosters and the [Sight Upgrade](#sight-upgrade) of
  Sensor Array.

**Computer AI**

- Unit is an [AI Detector](#ai-detector). A Protoss AI keeps 2 Observers.

### 85 Protoss Scarab

- Unit is [Unselectable](#unselectable), a [Fighter](#fighter), a [Stray Unit](#stray-unit) and
  [Mind-Control-Proof](#mind-control-proof).
- The kills of its bullet go to its Reaver.

### 86 Danimoth (Arbiter)

- Unit is [Cloak-Field-Proof](#cloak-field-proof).

### 89, 90, 93, 94, 95, 96 Critters

- Unit is a [Critter](#critter).
- 94 Kakaru walks 160 to 640 pixels when it wanders (other critters walk 32).

### 97 Lurker Egg

- Unit is a [Morph Egg](#morph-egg), [Mind-Control-Proof](#mind-control-proof) and [Recall-Proof](#recall-proof).
- A cancelled Lurker Egg becomes a Hydralisk (38) again.

### 99 Alexei Stukov, 100 Samir Duran, 104 Infested Duran (Ghosts)

- Unit is a [Ghost Type](#ghost-type), a [Bunker Shooter](#bunker-shooter) and a [Cloaker](#cloaker) with
  Personnel Cloaking.

### 101 Map Revealer

- The game keeps it in its scanner list. *Shared with 33.*

### 103 Zerg Lurker

- Unit is a [Morph Result](#morph-result) and has [Free Speed](#free-speed).
- It has no ground weapon until it burrows, whatever its Ground Weapon is.
- When burrowed, it can still take any order and right-click (always "attack"). Every other burrowed unit can only
  unburrow.
- When burrowed and attacked, it does not unburrow.
- It attacks in any direction, with no Attack Angle check.
- It uses its own burrowed sprite (504). Other units use sprite 300.
- Only a Hydralisk can morph into it, and the morph costs only the supply difference.

**Computer AI**

- The AI makes it by morphing a spare Hydralisk, and does not unburrow it to give it orders.

### 105 Disruption Web

- Unit is a [Spell Unit](#spell-unit), [Unselectable](#unselectable), [Not Group-Selectable](#not-group-selectable)
  and has [No Minimap Dot](#no-minimap-dot).
- Each frame, ground units inside it cannot attack.

### 106 Terran Command Center

- Only this unit can be infested: a Queen infests it when it has less than half of its hit points.
- Unit is a [Starting Unit](#starting-unit), a [Rally Building](#rally-building) and takes an add-on.

### 108 Terran Nuclear Silo

- It has its own status panel: the nuke progress, or a nuke count of 0 or 1.
- Its stored nuke takes the silo's owner, counts as a completed Nuclear Missile, and dies with the silo.

### 110 Terran Refinery, 149 Zerg Extractor, 157 Protoss Assimilator

- Unit is a [Gas Building](#gas-building).
- 110: an SCV builds it on a geyser. 149: a Drone needs a Vespene Geyser within 32 pixels. 157: a Probe builds it
  from 88 pixels (other buildings: 70).

### 114 Terran Starport, 155 Protoss Robotics Facility, 167 Protoss Stargate

- Unit is a [Launch Bay](#launch-bay).

### 125 Terran Bunker

- When a Bunker dies, the units inside leave alive. Every other transport kills its units.
- A Bunker with units inside counts as attackable even when it cannot target the attacker.

### 128, 129 Powerups

- A unit that carries them shows the overlay images 958 and 959.

### 130 Infested Command Center

- It is the only Zerg unit that can train units, and the only one whose lift-off clears creep.

### 131 Zerg Hatchery, 132 Zerg Lair, 133 Zerg Hive

- Unit is a [Zerg Town Hall](#zerg-town-hall) and a [Creep Building](#creep-building).
- 131 is a [Starting Unit](#starting-unit) and [Queue Locked](#queue-locked); 132 and 133 are
  [Morph Buildings](#morph-building).

### 134 Zerg Nydus Canal

- It is linked to its exit canal. When it dies, the exit dies. Give Units gives both.
- It does not block a build cell.
- Its exit is placed with its own placement box.

### 156 Protoss Pylon

- It is the only power source: the psi field, its picture and the loss of power on death all follow unit 156.

### 160 Protoss Gateway, 167 Protoss Stargate

- The training panel shows "warping" instead of "training". *Needs a game test.*

### 172 Protoss Shield Battery

- A new Shield Battery starts with 100 energy. Every other unit starts with a quarter of its maximum energy.
- A unit that follows it gets the recharge order.

### 176, 177, 178 Mineral Field (Types 1 to 3)

- Unit is a [Mineral Source](#mineral-source) and a [Neutral Resource](#neutral-resource).

### 188 Vespene Geyser

- Unit is a [Neutral Resource](#neutral-resource). A [Gas Building](#gas-building) is built on it, and becomes it
  again when destroyed.
- A worker that right-clicks it gets the "build a refinery first" error.

### 194 to 199 Beacons

- Unit is a [Beacon](#beacon).

### 202 Dark Swarm

- Unit is a [Spell Unit](#spell-unit), [Unselectable](#unselectable), [Trigger-Proof](#trigger-proof),
  [Not Group-Selectable](#not-group-selectable) and has [No Minimap Dot](#no-minimap-dot).
- A ground unit inside it that is not a building is hard to hit.

### 203 to 213 Doodad units (traps and doors)

- Unit is a [Doodad Unit](#doodad-unit).

### 214 Start Location

- It makes no unit: the map uses its position as the owner's start location.

### 215 Flag

- It is the capture-the-flag item. A unit that carries it gives vision to all players. Its portrait (82) shows the
  owner's color.

### 215 to 227 Powerups

- A unit that carries one shows the overlay image with ID unit + 177.

## Behaviors

Each behavior below is the same rule for every unit in its list. The game's code names the units by ID, so a
.dat value cannot add a unit to the list or remove one.

### Unit ID 0-105

Units 0 to 105 are the "unit" range of the game. Only they:

- can be trained or queued with a command (a building's queue of a higher ID never shows as "training");
- get their Subunit 1 (turret) made when the game makes them;
- have the [Voice Sounds](#voice-sounds).

Applies to: units 0 to 105.

*Sources: recv_net_cmd_Build (net_cmds.cpp); CreateUnitAt (CUnitInit.cpp:812); statdraw and statbtn queue tests.*

### Voice Sounds

Only units 0 to 105 can play Yes (acknowledge) and Pissed sounds; a higher unit uses its What sound when it is
clicked many times. The game reads a Ready sound for units 0 to 107, but units.dat has Ready sound values only
for 0 to 105, so 106 and 107 read other data. Units 73 and 85 never play a Ready sound.

Applies to: units 0 to 105 (all voice sounds); 106 and 107 (Ready sound only).

*Sources: pick_rnd_snd_ack (gamesnd.cpp:615); pick_rnd_snd_select (gamesnd.cpp:641); gamesnd_create_man
(gamesnd.cpp:518).*

### Unselectable

The player cannot select the unit by a click or by a drag box. A fogged copy of the unit cannot be clicked either.

Applies to: 14 Nuclear Missile, 85 Scarab, 105 Disruption Web, 202 Dark Swarm, 205-208 (doors).

*Source: usel_type_unselectable (usel.cpp:852-864).*

### Not Group-Selectable

The unit cannot join a group: a drag box or a double-click does not add it. Buildings cannot join a group either
(by their flag).

Applies to: 13 Spider Mine, 36 Egg, 89, 90, 93-96 (critters), 105 Disruption Web, 202 Dark Swarm, 203-213 (traps
and doors).

*Source: CUnit::IsMultiSelectable (CUnitMisc.cpp:1142-1157).*

### No Minimap Dot

The unit never has a dot on the minimap, for any player. A fogged copy of 203-213 has no dot either.

Applies to: 105 Disruption Web, 202 Dark Swarm, 203-213 (traps and doors).

*Source: minimap.cpp (sub_46E490, sub_46E5B0, sub_46E700).*

### Trigger-Proof

Trigger actions skip the unit:

- Move Unit: 14 Nuclear Missile, 176-178 Mineral Fields, 188 Vespene Geyser, 202 Dark Swarm, 203-213.
- Order: 14 Nuclear Missile, 73 Interceptor, 85 Scarab.
- Give Units: 73 Interceptor, 85 Scarab, 176-178, 188.

Applies to: 14, 73, 85, 176-178, 188, 202, 203-213.

*Sources: trigact_moveunit_cb (TrigAct.cpp:2452); TrigOrderUnit (TrigAct.cpp:2199, 2213); set_owner
(TrigAct.cpp:2783).*

### Cloak-Field-Proof

An Arbiter's cloaking field does not cloak the unit.

Applies to: 14 Nuclear Missile, 71 Arbiter, 86 Danimoth.

*Source: DispatchCloakNeighbors (CUnitSpells.cpp:398-412).*

### Stray Unit

After a change of owner, the unit gets no idle order from its new owner.

Applies to: 14 Nuclear Missile, 73 Interceptor, 85 Scarab.

*Source: GiveToPlayer (CUnitMisc.cpp:1027).*

### Fighter

The unit is made and launched by a [Hangar Unit](#hangar-unit). A Shield Battery cannot recharge it. It plays no
Ready sound and no portrait when it is made. Give Units and Order skip it. The computer AI's spell searches skip
it.

Applies to: 73 Interceptor, 85 Scarab.

*Sources: IsFighterType; CanRechargeShieldsAt; gamesnd_create_man (gamesnd.cpp:518); set_owner; TrigOrderUnit.*

### Hangar Unit

The unit has a hangar. The kind of unit in it is fixed: Interceptors (73) for 72 and 82, Scarabs (85) for 81 and
83. The hangar holds 4 (Carrier) or 5 (Reaver); twice that with Carrier Capacity (43) or Reaver Capacity (36), or
with the Hero flag. The Build Fighter command, the Set Hangar Count trigger action and the hangar row of the status
panel work only for these units. When it dies, its hangar units die. When it changes owner, they change owner too
and its build queue is emptied. A hallucination of a Reaver type gets hallucinated Scarabs. Unit counts in
triggers add the docked hangar units.

Applies to: 72 Carrier, 81 Warbringer, 82 Gantrithor, 83 Reaver.

*Sources: GetHangarType (CUnitCarrier.cpp:557); GetHangarCapacity (CUnitCarrier.cpp:533); set_hangar
(TrigAct.cpp:2711); recv_net_cmd_BuildFighter (net_cmds.cpp:323); count_completed (TrigEnum.cpp:284).*

### Ghost Type

The unit can call a nuke. While it calls one, it refuses every other order and has no right-click action. Cancel
Nuke works only for it. When it dies, is recalled or is stopped by Lockdown or Stasis, the nuke is cancelled. While
it is cloaked, it does not auto-attack.

Applies to: 1 Ghost, 16 Sarah Kerrigan, 99 Alexei Stukov, 100 Samir Duran, 104 Infested Duran.

*Sources: IsGhostType; CancelNuke; EnemyTrackingRange (CUnitCombat.cpp).*

### Cloaker

The unit can cloak with a fixed tech: Personnel Cloaking (tech 10, energy 10) or Cloaking Field (tech 9, energy
13). The tech and the cost are fixed by the unit, not by data.

Applies to: Personnel Cloaking: 1, 16, 51, 99, 100, 104. Cloaking Field: 8 Wraith, 21 Tom Kazansky.

*Sources: GetCloakingTech, GetCloakingCost (CUnitSpells.cpp).*

### Bunker Shooter

The unit can attack from inside a Bunker. Other units in a Bunker do nothing.

Applies to: 0 Marine, 1 Ghost, 10 Gui Montag, 16 Sarah Kerrigan, 20 Jim Raynor (Marine), 32 Firebat, 99 Alexei
Stukov, 100 Samir Duran, 104 Infested Duran.

*Source: DispatchGuardBunker (CUnitCombat.cpp:1237).*

### Double-Hit Display

The status panel shows the unit's damage ×2, whatever the weapon's Damage Factor is. This is display only: the
real hits come from the iscript and the Damage Factor. (58 Valkyrie is the opposite case: it always shows ×1.)

Applies to: 10 Gui Montag, 32 Firebat, 65 Zealot, 77 Fenix (Zealot).

*Source: GetDisplayBaseDamage (CUnitCombat.cpp:2695).*

### Speed Upgrade

A fixed upgrade gives the unit its speed bonus:

| Upgrade | Units |
| --- | --- |
| 17 Ion Thrusters | 2 Vulture, 19 Jim Raynor (Vulture) |
| 26 Pneumatized Carapace | 42 Overlord |
| 27 Metabolic Boost | 37 Zergling |
| 29 Muscular Augments | 38 Hydralisk |
| 34 Leg Enhancements | 65 Zealot |
| 37 Gravitic Drive | 69 Shuttle |
| 39 Gravitic Boosters | 84 Observer |
| 42 Gravitic Thrusters | 70 Scout |
| 53 Anabolic Synthesis | 39 Ultralisk |

Applies to: 2, 19, 37, 38, 39, 42, 65, 69, 70, 84.

*Sources: ApplyUpgrades (CUnitUpgrade.cpp:149-197); sub_43B0B0 (CUnitUpgrade.cpp:501).*

### Free Speed

The unit always has its speed bonus, with no upgrade.

Applies to: 53 Hunter Killer, 54 Devouring One (also fast attacks), 57 Yggdrasill, 77 Fenix (Zealot), 80 Mojo, 88
Artanis, 103 Lurker; 48 Torrasque in Brood War. *(The units sweep lists 53, 57, 77, 80, 88, 103; the upgrades
sweep adds 54. Needs a check.)*

*Source: ApplyUpgrades (CUnitUpgrade.cpp:191-197).*

### Range Upgrade

A fixed upgrade adds weapon range and target acquisition range:

| Upgrade | Units | Bonus |
| --- | --- | --- |
| 16 U-238 Shells | 0 Marine | +1 tile |
| 30 Grooved Spines | 38 Hydralisk | +1 tile |
| 33 Singularity Charge | 66 Dragoon | +2 tiles |
| 54 Charon Boosters | 3 Goliath, 4 Goliath Turret (air weapon 8 only) | +3 tiles |
| none (Brood War) | 17, 18 Alan Schezar (weapon 10 only) | +3 tiles |
| none (Brood War) | 78 Fenix (Dragoon) | +2 tiles |

*Sources: GetWeaponRange, EnemyTrackingRange (CUnitCombat.cpp).*

### Sight Upgrade

A fixed upgrade sets the unit's sight range to 11.

| Upgrade | Unit |
| --- | --- |
| 20 Ocular Implants | 1 Ghost |
| 25 Antennae | 42 Overlord |
| 38 Sensor Array | 84 Observer |
| 41 Apial Sensors | 70 Scout |

*Source: sub_423150 (CUnitGUI.cpp:692).*

### Energy Upgrade

The unit's maximum energy is 250 with its fixed upgrade, else 200 (a unit with the Hero flag always has 250).

| Upgrade | Unit |
| --- | --- |
| 19 Titan Reactor | 9 Science Vessel |
| 21 Moebius Reactor | 1 Ghost |
| 22 Apollo Reactor | 8 Wraith |
| 23 Colossus Reactor | 12 Battlecruiser |
| 31 Gamete Meiosis | 45 Queen |
| 32 Metasynaptic Node | 46 Defiler |
| 40 Khaydarin Amulet | 67 High Templar |
| 44 Khaydarin Core | 71 Arbiter |
| 47 Argus Jewel | 60 Corsair |
| 49 Argus Talisman | 63 Dark Archon |
| 51 Caduceus Reactor | 34 Medic |

*Source: GetMaxEnergy (CUnitUpgrade.cpp).*

### Owner Change Gifts

When the unit changes owner, the new owner gets the techs and upgrade levels that the unit uses, if the old owner
had them (levels never go down). Examples: 0 Marine gives Stim Packs and U-238 Shells; 1 Ghost gives Lockdown and
Personnel Cloaking; 9 Science Vessel gives Defensive Matrix, Irradiate and EMP Shockwave. The lists are a table in
the game's code (23 units for techs, 25 for upgrades) that EUD cannot reach in SC:R.

Applies to: the units in the game's tech and upgrade lists (0, 1, 9, 32 and others).

*Sources: sub_4BBCB0, sub_4BBD40 (upgrade.cpp:24-111).*

### Siege Tank

The unit changes between Tank Mode and Siege Mode: 5 and 30, 23 and 25. Only these units take the Siege Mode and
Tank Mode commands.

Applies to: 5, 23, 25, 30.

*Sources: siege and tank-mode orders; recv_net_cmd_SiegeMode (net_cmds.cpp).*

### Goliath Type

The unit's missile trail uses sprite 505. In Hold Position, it does not move while its turret has a target. When it
stays in range, it turns to face a target at 45 degrees or more.

Applies to: 3 Goliath, 17 Alan Schezar.

*Sources: IsGoliathType; CImage sprol opcode (sprite 505).*

### Queen Type

The unit can target only a Command Center that it can infest. Hold Position gives it the Queen hold order (108). A
right-click on a damaged Command Center gives the Infest order.

Applies to: 45 Queen, 49 Matriarch.

*Source: IsQueenType; CanTarget (CUnitCombat.cpp).*

### Suicide Unit

Hold Position gives the unit the suicide hold order (136). The status panel does not show its kill count.

Applies to: 47 Scourge, 50 Infested Terran.

*Sources: HoldOrder (CUnitCombat.cpp:1740); statdraw.cpp.*

### Morph Source

The unit can morph into another unit: a Larva becomes an Egg (36), a Hydralisk a Lurker Egg (97), a Mutalisk a
Mutalisk Cocoon (59). With more than one unit selected, the morph buttons work only for these units.

Applies to: 35 Larva, 38 Hydralisk, 43 Mutalisk.

*Sources: DispatchMorph (CUnitZBuild.cpp:524); recv_net_cmd_Morph (net_cmds.cpp:589).*

### Morph Egg

The unit is a unit in the middle of a morph. Its cancel button kills it. It uses the supply, the build time and the
refund of the unit in its queue, not its own.

Applies to: 36 Egg, 59 Mutalisk Cocoon, 97 Lurker Egg.

*Source: CUnitZBuild.cpp, statbtn.cpp.*

### Morph Result

When the unit is made by a morph or a merge, the "units produced" score does not go up.

Applies to: 44 Guardian, 62 Devourer, 63 Dark Archon, 68 Archon, 103 Lurker.

*Source: count_unit_complete (count.cpp:319-321).*

### Morph Building

The building is made by a morph of another building. It does not raise the "buildings constructed" score, and
while it morphs it uses the build time, cancel and life gain of the new building.

Applies to: 132 Lair, 133 Hive, 137 Greater Spire, 144 Spore Colony, 146 Sunken Colony.

*Source: type_is_morphed_structure.*

### Queue Locked

The player cannot cancel the unit's build or morph from its queue.

Applies to: 35 Larva, 38 Hydralisk, 43 Mutalisk, 131 Hatchery, 132 Lair, 141 Spire, 143 Creep Colony.

*Source: recv_net_cmd_StopBuild (net_cmds.cpp:1217).*

### Mind-Control-Proof

Mind Control cannot target the unit.

Applies to: 13 Spider Mine, 35 Larva, 36 Egg, 59 Mutalisk Cocoon, 73 Interceptor, 85 Scarab, 97 Lurker Egg.

*Source: get_target_spell_err_str (CUnitSpells.cpp:854-861).*

### Recall-Proof

Recall does not take the unit.

Applies to: 35 Larva, 36 Egg, 97 Lurker Egg.

*Source: do_recall_single (CUnitProtoss.cpp:928-931).*

### Zerg Town Hall

The building makes Larvae: at most 3 within 256 pixels, one every 342 frames (a timer of 37 that counts down once every 9 frames), and keeps spreading creep. Only it has
the "select larva" button and the larva rally button. Workers can return resources to a Lair or a Hive that is not
complete.

Applies to: 131 Hatchery, 132 Lair, 133 Hive.

*Sources: DispatchSpreadCreep; DispatchSpawningLarva (CUnitZerg.cpp:641); IsZergTownhall.*

### Creep Building

The building's creep area is a fixed box of 640 x 400 pixels cut by an ellipse, whatever its size. 131 and 143
spread creep only when the game asks for it (map start, Move Unit).

Applies to: 131 Hatchery, 132 Lair, 133 Hive, 143 Creep Colony, 144 Spore Colony, 146 Sunken Colony.

*Sources: creep.cpp (unit_type_spreads_creep, creep area).*

### Rally Building

Only these buildings can have a rally point.

Applies to: 106, 111, 113, 114, 130, 131, 132, 133, 154, 155, 160, 167.

*Source: IsRallyer.*

### Starting Unit

At the start of a melee game, each race gets fixed units: a town hall (131 Hatchery, 106 Command Center, 154
Nexus), workers (41 Drone, 7 SCV, 64 Probe), and for Zerg two Larvae (35) and an Overlord (42).

Applies to: 7, 35, 41, 42, 64, 106, 131, 154.

*Source: PlaceStartingUnits (placebox.cpp:1100-1203).*

### Gas Building

Workers can mine gas only from these units. A destroyed one turns back into a Vespene Geyser (188) for the
neutral player, with its gas amount. Give Units also gives the worker inside it. Each race builds its own: Terran
110, Zerg 149, Protoss 157.

Applies to: 110 Refinery, 149 Extractor, 157 Assimilator.

*Sources: IsBuiltRefineryType, IsRefinery (CUnitHarvest.cpp); ReplaceGeyser.*

### Mineral Source

Workers can mine the unit for minerals. Its picture changes with the amount left (at 750, 500 and 250), and it is
removed when it is empty.

Applies to: 176, 177, 178 Mineral Field (Types 1-3).

*Sources: IsMineralSrc (CUnitHarvest.cpp:894); UpdateResourceAnim (CUnitHarvest.cpp:1086).*

### Neutral Resource

Move Unit and Give Units skip the unit, and Create Unit with Properties always makes it for player 12. A trigger
gives a new one 1500 minerals or 5000 gas.

Applies to: 176, 177, 178 Mineral Field (Types 1-3), 188 Vespene Geyser.

*Sources: IsNeutralResource (CUnitHarvest.cpp:908); Trig_CreateUnitWithProperties (TrigAct.cpp:1958).*

### Launch Bay

Units that the building makes may stand on it when they appear.

Applies to: 114 Starport (8, 9, 11, 12, 58), 155 Robotics Facility (69, 84), 167 Stargate (60, 70, 71, 72).

*Source: collide.cpp.*

### Spell Unit

A spell makes the unit for the neutral player, with a life timer: 105 Disruption Web (360 frames), 202 Dark
Swarm (900 frames). It never blocks a build cell.

Applies to: 105 Disruption Web, 202 Dark Swarm.

*Sources: CUnitSpells.cpp; collide.cpp.*

### Critter

The unit is a neutral animal. Units do not auto-attack it. Its selection plays its sound. The computer AI gives it
a low threat.

Applies to: 89, 90, 93, 94, 95, 96.

*Sources: CUnit::IsCritter (CUnitMisc.cpp:1052); AIPickAttackTarget (CUnitCombat.cpp).*

### Beacon

The unit is a beacon: it cannot be a right-click target, never blocks paths, and the computer AI never attacks it.
In capture the flag, the game makes beacon 197 + race (Zerg 0, Terran 1, Protoss 2) at each start location.

Applies to: 194-199 (and 204 for some beacon tests).

*Sources: IsBeaconType; CUnitCOP.cpp.*

### Doodad Unit

The unit is a map trap or door. Move Unit skips it. Traps (203, 209-213) are cloaked and hidden. Doors (205-208)
always belong to player 12, play their What sounds when they open and close, and are
[Unselectable](#unselectable).

Applies to: 203-213.

*Sources: IsDoodad, IsTrap, IsDoor (CUnitMisc.cpp).*

### Flingy Turn Growth

A unit whose flingy is in 141-171 or 201-206 turns faster over time: its turn radius grows by 1 at each facing
update. *Needs a game test.*

Applies to: flingies 141-171, 201-206 (the units that use them).

*Source: UpdateRotation (CFlingy.cpp).*

### AI Stim User

The computer AI uses Stim Packs on the unit, when the unit is healthy and has a strong target in range.

Applies to: 0 Marine, 32 Firebat.

*Source: tai_soldier_try_stim (TAI_Captain.cpp:2439).*

### AI Bunker Crew

The computer AI puts the unit in Bunkers. It never puts two Firebats in one Bunker.

Applies to: 0 Marine, 32 Firebat.

*Source: tai_captain_crew_bunkers (TAI_Captain.cpp:4146).*

### AI Always Recruitable

The computer AI takes the unit into attacks at any health. It takes other units only at half health or more.

Applies to: 0 Marine, 32 Firebat, 37 Zergling, 38 Hydralisk, 65 Zealot, 66 Dragoon.

*Source: tai_captain_unit_is_recruitable (TAI_Captain.cpp:2580).*

### AI Double Threat

The computer AI counts the unit as twice as dangerous.

Applies to: 32 Firebat, 43 Mutalisk, 65 Zealot.

*Source: tai_compute_splash_damage_threat (TAI_AreaStrength.cpp:133).*

### AI Caster

The computer AI casts each spell only with fixed units:

| Unit | Spells |
| --- | --- |
| 1 Ghost | Lockdown, nukes |
| 9 Science Vessel | EMP Shockwave, Defensive Matrix, Irradiate |
| 12 Battlecruiser | Yamato Gun |
| 34 Medic | Restoration, Optical Flare |
| 45 Queen | Parasite, Spawn Broodlings, Ensnare |
| 46 Defiler | Plague, Dark Swarm |
| 60 Corsair | Disruption Web |
| 63 Dark Archon | Feedback, Mind Control, Maelstrom |
| 67 High Templar | Psionic Storm, Hallucination |
| 71 Arbiter | Stasis Field, Recall |

*Source: TAI_Captain.cpp spell routines.*

### AI Worker

The computer AI takes its worker from the player's race: 7 SCV, 41 Drone, 64 Probe. Each worker builds with its
own order.

Applies to: 7, 41, 64.

*Source: get_player_worker_type (SAI_Banker.cpp:1581).*

### AI Supply Building

The computer AI takes its supply unit from the player's race: 109 Supply Depot, 42 Overlord, 156 Pylon.

Applies to: 42, 109, 156.

*Source: SAI_Banker.cpp race tables.*

### AI Town Hall

The computer AI takes its town hall and gas building from the player's race: 106, 131, 154 and 110, 149, 157.

Applies to: 106, 110, 131, 149, 154, 157.

*Source: SAI_Banker.cpp race tables.*

### AI Transport

The computer AI uses the unit to carry its soldiers. A Terran AI needs a Control Tower first; a Zerg AI needs
Ventral Sacs.

Applies to: 11 Dropship, 42 Overlord, 69 Shuttle.

*Source: TAI_Captain.cpp.*

### AI Detector

The computer AI calls the unit to detect cloaked enemies.

Applies to: 9 Science Vessel, 42 Overlord, 84 Observer.

*Source: tai_call_support_units (TAI_Captain.cpp).*

### AI Tank

The computer AI treats 5 and 30 as one unit: it counts both, recruits either, and sieges its tanks at their posts.

Applies to: 5, 30.

*Source: TAI_Captain.cpp, SAI_Build.cpp.*

### AI Trainer

An idle production building of the computer AI trains by fixed rules: Barracks (111) Marines first; Factory (113)
Goliaths, else Siege Tanks; Starport (114) Wraiths; Robotics Facility (155) only Reavers; Gateway (160)
Dragoons, else Zealots; Stargate (167) Scouts; Larva (35) Hydralisks, else Mutalisks.

*Source: SAI_Build.cpp.*

### AI Ignored

The computer AI gives the unit no threat and never picks it as a target first.

Applies to: 35 Larva, 36 Egg, 59 Mutalisk Cocoon, 97 Lurker Egg.

*Source: tai_compute_unit_threat_scores (TAI_AreaStrength.cpp:671).*

## Sources and credits

- The meaning of the fields and their values: the StarCraft DAT page of Darkened Fantasies
  (<https://www.darkenedfantasies.com/resources/?i=sc_fmt_dat>).
- The fields, their names and their places in the game's memory: EUD Editor 2 (<https://github.com/Buizz/EUDEditor>,
  MIT license, LeeJungHun).
- The fields that a map can change, and the units of the values: the EUD Book (<https://armoha.github.io/eud-book/>),
  the community's book about the game's memory and data.
- The field descriptions are from the StarCraft DAT page of Darkened Fantasies. The rest of this page is from the other
  sources and from the game's data.
- The hardcoded behavior (the "Hardcoded in the game" lines, the units and the behaviors): the game code of patch 1.17 as
  rebuilt by Hyperion (<https://github.com/Mad-Man-Dan/hyperion-public>, MIT license), commit c70a67b.
- What a map can change in StarCraft: Remastered: the SC:R EUD whitelist
  (<https://docs.google.com/spreadsheets/d/195jZK7Ap71eO1-qdVskC2xsVl7EbNdVp0hbh7N3D38A>) and eudplib
  (<https://github.com/armoha/eudplib>, MIT license).
