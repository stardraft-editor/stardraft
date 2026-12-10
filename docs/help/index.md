# StarDraft 2 help

StarDraft 2 is a map editor for StarCraft: Remastered. These pages tell how to use it and what the game's data does.
The same pages are in the program (Help > Documentation, or F1) and on the web.

## Start here

- [Getting started](getting-started.md): open a map, edit it, and save it.
- [Symmetry copies](symmetry-copies.md): choose copies and terrain for symmetric editing.
- [Values and units](values-and-units.md): frames, pixels, tiles and the other units of the game's data.
- [Create a mirrored terrain version](terrain-mirror.md): reflect selected tile artwork into the paste clipboard.
- [Generated terrain](learned-terrain.md): generate terrain from random shapes, from the tile patterns of maps, or
  from an image.
- [Remix brush and Remix fill](remix-brush.md): paint new terrain that looks like an area of the same map.
- [Measure terrain area](area-measurement.md): the size of a part of the map, in tiles, with no change to the map.
- [Keyboard shortcuts](keyboard-shortcuts.md): the keys of the menus, the map, the trigger editors and the lists.

## Triggers

- [Trigger checks](trigger-checks.md): what each mark in the Triggers workspace means, and what the checks do not find.
- [Dynamic triggers](dynamic-triggers.md): triggers, functions, variables, If and While as blocks for a classic map
  (LangUMS).

## The game's data (.dat files)

The Data workspace of an EUD project changes the game's .dat files for your map. Each page tells what each field does
in the game, how the game keeps its value (the raw value), and the value in a unit that is easier to read.

- [Units (units.dat)](units-dat.md): hit points, weapons, costs, sounds and more for each unit.
- [Weapons (weapons.dat)](weapons-dat.md): damage, range, cooldown and splash.
- [Movement (flingy.dat)](flingy-dat.md): speed, acceleration and turn speed.
- [Sprites (sprites.dat)](sprites-dat.md): the image of a sprite and its selection circle.
- [Images (images.dat)](images-dat.md): graphics, animation scripts and overlays.
- [Upgrades (upgrades.dat)](upgrades-dat.md): costs and research time of each level.
- [Technologies (techdata.dat)](techdata-dat.md): costs, research time and energy.
- [Orders (orders.dat)](orders-dat.md): what each order does and how it targets.
- [Sounds (sfxdata.dat)](sfxdata-dat.md): the file, priority, flags and volume of each sound.
- [Portraits (portdata.dat)](portdata-dat.md): the animation files of each portrait and how the game selects them.

## Game memory

While the game runs, it keeps its units, bullets, sprites, images and queued orders in tables in memory. Each page
tells the place, the type and the meaning of each field of an entry (game version 1.16.1).

- [Units in memory (CUnit)](cunit.md): hit points, orders, movement, status flags and the fields of each unit kind.
- [Bullets in memory (CBullet)](cbullet.md): the weapon, the owner, the target and the movement of a missile.
- [Flingies in memory (CFlingy)](cflingy.md): the movement fields that bullets and units start with.
- [Thingies in memory (CThingy)](cthingy.md): sprites with no movement, for example doodads and fog sprites.
- [Sprites in memory (CSprite)](csprite.md): the position, the flags and the images of a sprite.
- [Images in memory (CImage)](cimage.md): the graphic, the animation script and the drawing of an image.
- [Queued orders in memory (COrder)](corder.md): the orders that wait in a unit's order queue.

## Feedback

Each page has "Send feedback about this page". Tell us when a page is not correct or not clear.

## Credits

- [Credits](credits.md): the people and the communities whose work these pages draw on, and the sources.
