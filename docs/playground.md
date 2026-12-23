# Inside the playground

The details behind the [README](../README.md): how play mode and the editor work, what the character and the destruction do, and how to write a scene file. The keys are in the README's [Controls](../README.md#controls).

- [Playing](#playing)
- [The character](#the-character)
- [The editor](#the-editor)
- [Prefabs](#prefabs)
- [Destruction](#destruction)
- [Sound](#sound)
- [Scene files](#scene-files)

## Playing

Heliora opens in play mode. You start as the scene's player character, or as the default one at the scene's `[player]` start, with a third-person camera behind you. Stop takes the character away, gives the editor camera back where it was, and puts everything back to the layout.

**The physics gun.** Hold the right mouse button to grab the loose object or breakable chunk under the crosshair. The wheel moves it closer or further away, and a left click throws it. The character's right arm reaches for it with IK.

**The blast.** `G` sets one off at the crosshair. The pressure and the push come from Kinney and Graham's blast formulas (`Blast.h`). It throws loose objects, shoves the characters and breaks what's breakable.

## The character

**Movement.** He has momentum. Speed builds up, turns get wider the faster he goes, and stopping takes a step or two. In the air you can steer and slow him down, but not speed him up. Aiming switches to quick footwork.

**Animation.** The controller's state picks the clips, and the skinning runs on the GPU. State changes are inertialized: the new clip starts at once and the old pose eases into it. Running clips play at the pace people really run at for that speed.

**Feet.** A ray under each foot finds the ground. The hips drop to the lower foot, the legs bend with IK, and a planted foot turns to match the slope. It's the Foot IK box in the Character panel.

**Character files.** His tuning and clips live in a `.character` file in `Resources/Characters/`, and **Save character** writes them there. Camera settings are per machine and stay in `settings.cfg`. A file can also hold named variants: `01_climb.scene` uses `rage`, which starts, stops and turns on the spot and jumps a bit higher.

**The Character panel** shows the current state and how much each clip adds to the pose. You can draw the skeleton instead of the body, and pick the clip for each move from tiles that play when you hover over them. Movement and camera changes apply while you play, body size on the next Play.

**Missing clips.** The model and clips come from Mixamo, and its licence doesn't allow sharing the raw files. `remy.character` lists the ones you need. Without them in `Resources/Characters/mixamo/`, he's a capsule.

**In code**, a character is a body (`CharacterMovement`) and a brain (`Controller`), like Unreal's Pawn and Controller. `PlayerController` turns your keys into commands for the body and follows it with the camera. `CharacterRoster` steps every body. The ones without a player stand still, since there's no AI yet.

## The editor

In edit mode physics is paused, and everything sits where the scene file puts it. Save always writes that layout, never where things fell.

**The window.** The panels dock to any side, stack as tabs or float, and the scene fills the space that's left. The arrangement is saved when you quit. **View > Reset layout** brings back the default.

**Placing things.** Drag shapes, models and characters from the Assets panel into the scene. They land on the surface under the cursor and turn to match its slope, unless you switch off **Turn to the surface**. A double-click adds one where the camera looks.

**Importing models.** Drop `.gltf` or `.glb` files on the window, or use Import. They're copied into `Resources/Models/` with the files they need.

**The Outliner** lists every object with its material, body, pieces, mass and position. You can search, filter and sort it, edit values right in the table, and double-click a row to fly there. Names come from the comment above each object in the scene file.

**Several objects at once.** `Ctrl`+click adds to the selection. The handles then move everything together, and a change in the Inspector or the Outliner applies to all of it.

**The player start** is a red capsule outline with an arrow. Move and turn it like any object, or press **Player start** in the Scene panel to put it where the camera looks.

Static generated shapes show a 1 m grid, so you can judge sizes and distances without any art.

## Prefabs

**Make prefab** in the Inspector saves an object's model or shape, colour, material and body as a `.object` file in `Resources/Objects/`. The object becomes a copy of it, and you can place more from the Assets panel.

If you edit a copy, it keeps its own values:

- **Apply to prefab** writes them into the file, so every copy changes.
- **Revert** drops them.
- **Unpack** turns the copy back into a normal object.

## Destruction

A box with a body can be breakable. It's cut into Voronoi pieces ahead of time, and selecting it shows the cuts.

**Links.** Pieces hold on to the pieces next to them, and to other breakable objects they touch, as long as those don't move. So a hut made of breakable walls and a roof is one structure.

**Hits.** A hard hit breaks the links around it and throws the pieces it frees. Whatever has nothing holding it up falls as one chunk, and can break again when it lands.

**Smaller pieces.** A piece that's hit harder than it can take is cut again on the spot, small near the hit and bigger further out. Stone breaks into chunks, wood into long splinters and ice into shards. Metal and rubber don't split.

**Weight.** Links also break when they carry too much. Shoot out a slab's columns and it tips off. Cut a balcony at its root and it snaps. Debris and characters count as weight too, so if you pile enough onto a floor, it gives way. **Loads** in the Physics panel colours every link from green to red as it gets close to its limit.

**Resting or glued.** Separate objects only rest on each other, like a roof on its walls. **Glued** in the Inspector makes the joint hold when it's pulled as well, which a balcony needs.

**Rubble.** Pieces too small to pick up turn into rubble on the ground. It slumps like loose rubble does, runs together into heaps, and you can walk over it.

Every Play draws a new seed, so no two breaks are the same.

## Sound

Sounds get quieter and duller with distance, are panned by direction, and arrive at the speed of sound, so you see a far crash before you hear it. A loud crash covers quiet sounds like footsteps for a moment, the way it does for your ears. Volume and mute are in the Render tab.

## Scene files

A scene is a text file in `Resources/Scenes/`. The editor writes them, and keeps your comments and their order, but you can also edit them by hand. Heliora opens the scene you had open last. To pick another one, pass a path or an index:

```bash
./VulkanRenderer ../Resources/Scenes/02_yard.scene
```

This is the start of the yard, with its concrete wall:

```ini
name = Yard
environment = Resources/HDRIs/kloppenheim_02_1k.hdr

[camera]
position = 0 3.5 24
pitch = -6
speed = 10

[player]
position = 0 0 18

# A concrete wall
[model]
shape = box
size = 6 3 0.3
position = 0 1.5 6
color = 0.62 0.6 0.56
body = static
material = stone
break = 12
break_strength = 360
```

The settings at the top cover the whole scene. `environment` is the HDRI for both the sky and the light it gives, `sky_brightness` dims it for a night, and `draw_distance` and `wind` are there too.

| Section | What it does |
| --- | --- |
| `[camera]`, `[player]` | Where the editor camera and the player start |
| `[model]` | One object |
| `[grid]`, `[ring]` | Many copies of one model, in a grid or a circle |
| `[character]` | A character: `file`, `position`, `yaw`, `variant`, and `player = true` for the one you play |
| `[sun]`, `[light]`, `[fog]` | The sun, up to four point lights (the first one casts a shadow), and height fog |
| `[terrain]` | Generated hills, one per scene |
| `[forest]`, `[foliage]` | Pines and patches of plants scattered over the terrain |

The keys of a `[model]`:

| Key | What it does |
| --- | --- |
| `path`, `shape` or `object` | A model file, a generated `box`, `sphere`, `capsule` or `plane`, or a prefab |
| `position`, `rotation`, `scale` | Its place |
| `size`, `radius`, `height`, `color` | For generated shapes |
| `body` | `static`, `dynamic` or `kinematic`. Leave it out for no physics |
| `material` | `wood`, `stone`, `metal`, `rubber` or `ice`: sets density, friction and bounciness |
| `mass`, `density`, `friction`, `restitution` | Override what the material sets |
| `collider` | For model files: `auto`, `hull`, `mesh` or `box` |
| `break`, `break_seed`, `break_strength`, `glued` | How many pieces it breaks into, how it's cut, how strong it is, and whether it's glued to what it touches |
| `texture`, `texture_size` | A folder of scanned textures for a generated shape. If it breaks, its pieces wear them too |
| `on_ground` | `true` stands it on the terrain |
| `spin`, `orbit_speed`, `orbit_radius`, `bob_amplitude` | Simple movement, for models without a `body` |

`path` can also point to a Megascans folder.
