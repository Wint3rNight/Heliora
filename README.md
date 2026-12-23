# Heliora

A small 3D game engine in C++20 and Vulkan 1.3, written to learn how engines work. It has a deferred PBR renderer that culls big scenes on the GPU, Jolt physics, walls that break and carry their weight, an animated third-person character, positional sound, and an editor inside the engine. It's a playground for engine systems, not a finished product: there's no scripting and no AI for characters yet.

## What It Renders

![The Bistro street before and after the reflection fix](docs/images/bistro-reflections.jpg)

*The Bistro before and after a reflection fix. The shader had been reading the BRDF lookup table upside down, and a minimum roughness had been hiding it. With both gone, the iron post catches the light, and at night the café window mirrors a street lamp.*

Scenes are data-driven: `.scene` files in `Resources/Scenes/` declare the environment HDRI, camera, model placement, instanced rings, and per-object animation (spin / orbit / bob), and can be switched at runtime from the ImGui panel without restarting. The game opens whichever scene was open last (kept in `Resources/.last_scene`, not in git); a scene path or index on the command line overrides it. The default scene is a physics sandbox (Jolt rigid bodies) built from shapes generated in code (boxes, spheres, capsules, a ground plane), with no model files. `01_climb.scene` is a rage-game climb for the character: a heap of floating junk about 53 m up to a gold platform, in five zones with two or three ways through each, crossing back and forth over each other so a fall lands on whatever is below. Every jump on the routes was run in the physics with the character's `rage` tuning, and most from the second zone up only work pressed in the last 0.4 m before the edge. `02_yard.scene` is for breaking things: a concrete wall, a wooden fence (breakable boards), a hut whose roof rests on its walls, a tower of three blocks, a bridge on two pillars, and crates. `03_bistro.scene` and `04_bistro_night.scene` are the renderer's test scenes: the Amazon Lumberyard Bistro (NVIDIA ORCA, CC BY 4.0), a Paris street corner with a café, walkable, by day and at night with moonlight, fog and four street lamps (`[light]`: up to four point lights, the first with a shadow). The model is too big for git: `next.md` and `Resources/Models/CREDITS.md` say where to get it, and `tools/dds_to_png.py` turns its DDS textures into PNGs the engine reads. Scenes can have generated ground (`[terrain]`: rolling hills rising to ridges, pads and tracks, drawn in 64 m tiles that blend four scanned layers by height, and given to Jolt as one height field), pines scattered on it (`[forest]`), and plants in patches (`[foliage]`, any Megascans plant folder, every variant, drawn instanced near the camera with their own LODs and shadows). A breakable box can wear scanned textures (`texture =` a folder of maps, Megascans' or Poly Haven's, at the size its scan covers; the broken pieces wear it too), and Megascans scans load straight from their folders (`path = Resources/Models/Megascans/<asset>`, `#B` for another variant). `on_ground = true` stands a model on the generated ground. A scene can also set its fog's `color`, a `sky_brightness` (a moonlit sky is photographed as bright as day) and a `draw_distance`, and its `environment` HDRI sets both the sky and the light it gives. Two stress scenes drop 1,000 and 5,000 boxes to measure physics and draw cost. A fly camera and the ImGui overlay handle runtime tuning.

At a high level, one frame looks like this:

```mermaid
flowchart TD
    subgraph STARTUP ["Startup (once)"]
        A["Assimp glTF loading"] --> B["ModelManager\n(vertex/index buffers, bounding\nspheres, LODs via meshoptimizer)"]
        A --> C["TextureManager\n(bindless texture array, fallbacks,\nper-model-directory deduplication)"]
        H["HDRI .hdr file"] --> SKY["Equirect → cubemap"]
        SKY --> IRR["Compute: irradiance map"]
        SKY --> PRE["Compute: prefiltered env map\n(5 mips)"]
        LUT["CPU: BRDF lookup table"]
    end

    subgraph SCENE ["Scene Setup (Resources/Scenes/*.scene)"]
        SF["Scene file: camera, HDRI, models,\nrings, spin/orbit/bob animation"] --> SG["SceneNode tree\n(animated locals recomposed per frame)"]
        B --> SG
    end

    subgraph FRAME ["One frame · 4 submits across 2 queues"]
        CPU["CPU: animate nodes, frustum-cull,\nbuild mesh + transform SSBO records"] --> GB

        subgraph SUB1 ["Submit 1 · graphics queue"]
            GB["G-buffer pass — GPU-driven:\ncompute frustum + HZB occlusion cull\n→ compacted indirect draws, bindless"] --> GBUF["GB0 albedo+metallic · GB1 normal+rough\nGB2 AO+cloth+geoNormal · depth"]
            GB --> HZB["HZB compute build\n(depth pyramid for next frame's cull)"]
        end

        subgraph SUB2 ["Submit 2 · async compute queue"]
            SSAO["SSAO compute\n(can overlap the shadow submit)"]
        end

        subgraph SUB3 ["Submit 3 · graphics queue"]
            SHADOW["CSM ×4 cascades +\npoint cubemap ×6 faces (depth-only)"]
        end

        subgraph SUB4 ["Submit 4 · graphics queue"]
            SSGI["SSGI half-res one-bounce\n(temporal history, off by default)"] --> LIT["Deferred lit: Cook-Torrance PBR\n+ IBL + shadows + SSAO + SSGI\n+ height fog + sky"]
            LIT --> TRANS["Forward transparent\n(sorted back-to-front)"]
            TRANS --> BLOOM["Bloom pyramid + histogram\nauto-exposure (compute)"]
            BLOOM --> SSR["SSR composite (subpass 0)"]
            SSR --> TAA["TAA resolve + AgX tonemap\n+ edge AA + sharpen (subpass 1)"]
            TAA --> IMGUI["ImGui overlay\n(F1 hides for screenshots)"]
        end

        GBUF --> SSAO
        GBUF --> SSGI
        SSAO --> LIT
        SHADOW --> LIT
        IMGUI --> PRESENT["vkQueuePresent"]
    end

    IRR --> LIT
    PRE --> LIT
    LUT --> LIT
    C --> GB
```

Cross-submit edges are timeline-semaphore waits: the async-compute SSAO submit doesn't wait on the shadow submit, so the two can overlap, and the post submit waits on both.

## Feature Set

- Vulkan renderer with separate device, swapchain, pipeline, descriptor, render pass, model, texture, and performance systems.
- Deferred rendering pipeline with a G-buffer for albedo/metallic, normal/roughness, AO, and depth.
- Cook-Torrance PBR lighting with metallic-roughness materials.
- glTF material support, including ORM-style roughness/metallic channel usage.
- Normal mapping through tangent-space TBN data generated by Assimp.
- Image-based lighting from an HDRI skybox:
  - irradiance cubemap for diffuse ambient,
  - prefiltered environment cubemap for specular IBL,
  - BRDF lookup table for the split-sum approximation, computed at startup with the same visibility term as the lighting shader.
- GPU compute shaders for IBL precomputation.
- Cascaded shadow maps for directional light shadows.
- Omnidirectional point light shadows through a depth cubemap.
- Screen-space ambient occlusion, computed async on a dedicated compute queue.
- Screen-space one-bounce global illumination (SSGI) with temporal history. Off by default: its reach is too short to show in the Bistro, and it costs almost 3 ms.
- Screen-space reflections in a separate composite pass.
- Compute bloom pyramid (downsample/upsample) with histogram-based auto-exposure.
- Temporal anti-aliasing: jittered projection, YCoCg neighborhood clamp, Catmull-Rom history resampling.
- AgX tonemapping, plus optional post edge AA and CAS-style sharpening.
- Forward transparent pass for glTF `alphaMode=BLEND` materials, sorted back-to-front over the deferred result.
- GPU-driven rendering path: compute frustum + HZB occlusion culling feeding indirect draws.
- Bindless material textures via `VK_EXT_descriptor_indexing`.
- Data-driven scene files (`Resources/Scenes/*.scene`) with runtime scene switching and animated scene nodes. A `[model]` can be a file (`path`) or a generated shape (`shape = box | sphere | capsule | plane`, with `size`, `radius`, `height` and `color`); an entry with `body = static | dynamic | kinematic` becomes a Jolt rigid body (optional `mass`, `density`, `material`, `friction`, `restitution`; model files get a `collider = auto | hull | mesh | box`), stepped at a fixed 60 Hz and interpolated for rendering. A `[grid]` block places many copies of one model.
- An in-game editor: edit and play modes, click to select, move, rotate and scale handles, an Inspector, adding shapes and model files, undo and redo, Save and Save as that keep the file's comments and order, and render and physics settings saved to `Resources/settings.cfg`. Its panels dock: drag them to any side, stack them as tabs or float them, and the scene renders at the size of the space they leave, so nothing covers it. The arrangement is saved between runs.
- Physics debugging: a Physics panel (pause, single step, body and awake counts, step time), wireframes of every collision shape (`F2`), and throwing balls from the camera (`F`). Stress scenes with 1,000 and 5,000 boxes (`90_stress_1k.scene`, `91_stress_5k.scene`).
- Exponential height fog.
- ImGui runtime overlay with:
  - FPS and frame-time graph,
  - per-pass GPU timing,
  - draw call and triangle counts,
  - VRAM budget reporting,
  - camera speed/FOV/draw distance controls,
  - light controls,
  - fog and LOD controls,
  - G-buffer debug views.
- Scene graph with parent/child transforms.
- Instanced rendering for repeated meshes.
- Dynamic LOD generation with meshoptimizer.
- CPU frustum culling using bounding spheres.
- Vulkan debug labels for RenderDoc-friendly captures.

## Architecture

The project used to be closer to a typical single-file Vulkan experiment. The current code is split into smaller systems so the renderer can grow without turning into a pile of global state.

| System | Responsibility |
| --- | --- |
| `VulkanDevice` | Instance creation, validation/debug utilities, physical/logical device selection, queues, allocator setup |
| `VulkanSwapchain` | Swapchain creation, resize handling, swapchain image views, composition framebuffers |
| `RenderPassManager` | G-buffer, lit, composition, shadow, and ImGui render passes |
| `VulkanPipeline` | Graphics pipeline creation, pipeline layouts, shader modules, pipeline cache |
| `DescriptorManager` | Uniform buffers, material texture sets, G-buffer descriptors, input attachments, IBL descriptors |
| `TextureManager` | Texture loading, fallback textures, HDR cubemap creation, compute IBL resources, texture deduplication |
| `ModelManager` / `Model` | Assimp loading, mesh buffers, material extraction, bounding spheres, generated LOD buffers |
| `SceneNode` | Transform hierarchy, model placement, per-node animation |
| `Scene` | Scene-file parsing and writing (`Resources/Scenes/*.scene`), runtime scene switching |
| Editor | `Picking`, `GizmoMath`, `EditHistory`, `Spawning` and `SettingsFile` hold the editor's logic, GPU-free and tested; `ImGuiLayer` draws it and `VulkanRenderer` applies the edits |
| `RenderResources` | Per-swap-image render-target registry, tracked image layouts and transitions |
| Pass modules | `GpuDrivenGBufferPass`, `ShadowPass`, `BloomPass`, `AutoExposurePass`, `SsaoPass`, `SsgiPass`, `CompositePass`, `ImGuiLayer` — each owns its resources, pipelines, and command recording |
| `InputManager` | GLFW input state, mouse delta tracking, resize events |
| `PerformanceMetrics` | CPU frame time, Vulkan timestamp queries, draw/triangle counts, VRAM budget |

`VulkanRenderer` is still the orchestrator, but the low-level jobs have been pulled into focused classes. It owns the frame flow, creates the major GPU resources, records command buffers, and coordinates the render passes.

## Render Pipeline

The renderer is built around a deferred pipeline:

1. Shadow passes

   Directional lighting uses four cascaded shadow maps. The cascade split scheme blends logarithmic and uniform splits, and the renderer snaps cascade projections to texels to reduce shimmering. Point light shadowing renders six faces into a cubemap depth image.

2. G-buffer pass

   Scene geometry writes material and geometric data:

   - `GB0`: `R16G16B16A16_SFLOAT` - albedo RGB + metallic
   - `GB1`: `R16G16B16A16_SFLOAT` - world normal RGB + roughness
   - `GB2`: `R8G8B8A8_UNORM` - ambient occlusion, cloth flag, octahedral geometric normal
   - depth: sampled later for position reconstruction

3. SSAO and SSGI passes

   SSAO runs as a compute dispatch on the dedicated compute queue, so it can overlap the graphics work. SSGI, when it's on, gathers a one-bounce diffuse fill at half resolution with a temporal history ring.

4. Lit pass

   A fullscreen triangle reads the G-buffer and runs the main lighting shader. This pass handles PBR direct lighting, CSM shadows, point shadows, IBL, the SSAO/SSGI results, skybox background, and height fog. The result is written to an HDR lit buffer, then the forward transparent pass blends `alphaMode=BLEND` geometry on top.

5. Bloom and auto-exposure

   A compute bloom pyramid (box-filtered downsample, tent upsample) and a luminance-histogram auto-exposure pass run on the lit buffer.

6. Composition pass

   Screen-space reflections sample the lit buffer and G-buffer depth/normal data. The second subpass then resolves TAA against the history buffer and applies AgX tonemapping (plus optional edge AA / sharpening) into the swapchain image.

7. ImGui pass

   The UI is drawn over the final image using a separate render pass that loads the swapchain image instead of clearing it.

## Optimization Notes

This project is not only about getting pixels on screen. A lot of the work is about making the renderer behave like a renderer that expects scale.

- VMA-backed resources: buffers and images go through Vulkan Memory Allocator instead of raw `vkAllocateMemory` calls.
- RAII wrappers: `AllocatedBuffer`, `AllocatedImage`, and `ImageViewHandle` own Vulkan resources and clean them up through move-safe wrappers.
- Pipeline cache: `pipeline_cache.bin` is loaded and saved so pipeline creation can reuse driver cache data between runs.
- Texture and material deduplication: loaded textures are cached by path/key, and missing maps use generated fallback textures.
- GPU-side IBL precomputation: irradiance and prefilter maps are generated with compute shaders instead of slow startup CPU loops.
- Frustum culling: models and submeshes are skipped before draw submission when their bounding sphere is outside the camera frustum.
- Dynamic LODs: each mesh gets simplified index buffers at load time using meshoptimizer, and LOD is selected by camera distance.
- Instancing: repeated meshes in a scene's `[ring]` use an instance buffer and `VK_VERTEX_INPUT_RATE_INSTANCE`.
- GPU-driven G-buffer: from 256 meshes up, a compute shader culls them against the view and last frame's depth pyramid and writes the draw commands itself. Below that the CPU does it, because it's just as fast. With 5,000 boxes it saves 0.7 ms a frame.
- Bindless materials: the G-buffer path binds the scene set and the bindless texture set once per pipeline, with no per-material rebinds.
- Shadow passes render LOD0, since reduced LODs can drop thin shadow casters.
- Timestamp profiling: GPU timestamps measure shadow, point shadow, G-buffer, and deferred/composition costs separately.
- RenderDoc labels: debug labels mark major passes and cascade/face work so captures are easier to read.

## Benchmark Snapshot

The renderer logs per-pass GPU timings live and prints a benchmark report on shutdown. These are from the Amazon Lumberyard Bistro at 1920x1080 on an RTX 3050 mobile (4 GB), **Release build**, `balanced` power profile, 2026-12-22.

| Metric | By day | At night |
| --- | ---: | ---: |
| Average frame time | 9.5 ms | 12.5 ms |
| Average FPS | 105 | 80 |

By day that's 2.8 M triangles in the scene, about 1.56 M drawn after culling and LODs, and 2.9 GiB of VRAM. The night scene adds fog and four street lamps, one with a shadow.

GPU pass timing, by day:

| Pass | Time |
| --- | ---: |
| Cascaded shadow maps | 4.0 ms |
| G-buffer | 2.4 ms |
| Deferred lit | 1.1 ms |
| SSR / TAA / tonemap composite | 0.9 ms |
| Bloom pyramid | 0.7 ms |
| Auto-exposure | 0.1 ms |
| SSAO (its own queue, overlaps the shadows) | 1.6 ms |

Shadows cost the most, because the street is drawn again into four cascades, always at full detail.

### The old Sponza numbers

Crytek Sponza was the test scene until 2026-11-01. Same machine and resolution, Release build, over 2,500+ frames.

| Metric | Value |
| --- | ---: |
| Average frame time | 11.4 ms |
| Average FPS | ~88 |
| G-buffer draws per frame | 38 in the benchmark view (after frustum culling; varies with camera) |
| G-buffer triangles per frame | ~1.13 M |
| Steady-state VRAM | ~1.2 GiB |

GPU pass timing (same run):

| Pass | Time |
| --- | ---: |
| Cascaded shadow maps | 0.52 ms |
| Point shadow cubemap | 1.19 ms |
| G-buffer | 1.5 ms |
| SSGI | 3.1 ms |
| Deferred lit | 3.0 ms |
| Bloom pyramid | 0.70 ms |
| Auto-exposure | 0.13 ms |
| SSR / TAA / tonemap composite | 0.54 ms |
| ImGui | 0.06 ms |

The shadow number above is too low: until a fix on 2026-11-01, the three near cascades never held any geometry (their depth range sat behind the light), so the shadow pass mostly drew nothing and every shadow came from the coarsest cascade. With the fix the cascaded shadow pass took about 2.2 ms in Sponza.

Most of that frame was screen-space lighting (SSGI and the deferred lit pass), not geometry. A Debug build with validation on ran within about 1 ms of it, because the GPU was the limit, not the CPU.

## Controls

The play-mode keys below are the defaults: the Controls tab rebinds them (click an action, press a key or mouse button), saved in `settings.cfg` under `[controls]`.

| Input | Action |
| --- | --- |
| `W`, `A`, `S`, `D` | Walk the character, relative to the camera (play mode); move the camera (edit mode) |
| Mouse | Orbit the character's camera (play mode); look around (edit mode, camera mode) |
| `W` alone | Walk (play mode) |
| `Shift`, held | Run; let go and press it again quickly, then hold, to sprint (play mode) |
| `Space` | Jump (play mode) |
| `Ctrl`, held | Crouch (play mode); stands back up once there's room |
| Left `Alt` | Dodge (play mode) |
| Right mouse button, held | Aim over the shoulder, and the physics gun takes hold of the loose thing under the crosshair until you let go (play mode); fly while in UI mode (edit mode) |
| Left mouse button | Throw what the physics gun holds (play mode) |
| `G` | A blast where the crosshair is (play mode) |
| `F9` | Save the last 10 s of the character's movement to `recordings/` (play mode; it also saves by itself if he's thrown into the air) |
| Mouse wheel | Zoom the character's camera (play mode) |
| `Tab` | Toggle between camera mode and UI mode. Play locks the mouse to the game (the panels ignore it), Stop frees it for the editor, and switching to another window frees it too |
| `F5` | Switch between play mode and edit mode (also the Play/Stop button in the toolbar) |
| Left click | Select an object (edit mode, UI mode); click empty space to deselect |
| `1`, `2`, `3` | Move, rotate or scale handles for the selected object |
| `Ctrl` while dragging a handle | Snap to 0.25 m, 15° or 0.1 scale steps (also the Snap box in the toolbar) |
| `Ctrl+Z`, `Ctrl+Shift+Z` | Undo, redo (edit mode) |
| `Ctrl+D` | Duplicate everything selected, each placed beside itself (edit mode; also in the Inspector) |
| `Ctrl`+click | Add what's under the cursor to the selection, or take it out (edit mode; also in the Outliner, where `Shift`+click takes a range) |
| `Delete` | Delete everything selected (edit mode, one undo step) |
| `Ctrl+S`, `Ctrl+Shift+S` | Save, Save as (not while the character has the mouse: `Ctrl` is crouch) |
| `F1` | Hide the menu bar and panels; the scene takes the whole window |
| `F2` | Show physics collision shapes as wireframes |
| `F` | Throw a ball where the camera looks (camera mode, play mode); `Shift+F` throws a heavy one |
| `Esc` | Quit, asking first if something isn't saved |

The game starts in play mode. Play puts you in the scene's ticked character (see Characters below) or, with none, puts the default character at the scene's `[player]` start (or on the ground below the camera), with a third-person camera behind it; Stop removes it and gives the editor camera back where it was. The character is animated: its clips (idle, walk, run and sprint, the directions while aiming, jump, fall, a soft and a hard landing, crouch, dodge) are picked and blended from what the controller does and bent on the GPU. A change of state is inertialized: the new clips play at once and the old pose eases into them, nothing frozen. Sound is positional and arrives at the speed of sound: quieter and duller with distance, panned by direction, with a loudness window that lets a crash cover footsteps for a moment the way ears do (volume and mute in the Render tab). His feet stay on the ground on steps, slopes and rubble: a ray under each foot, the hips lowered to the lower foot, the legs bent by IK and a planted foot turned to the slope (Foot IK in the Character panel). While aiming, his spine leans with the camera. The scene is a playground for the engine, not a game (the fantasy game and the shooter before it are in git, tags `shooter-final` and the commits before `engine-cleanup`): the right mouse held is a physics gun that takes hold of a loose body or a breakable chunk and holds it out where the wheel puts it, his right arm reaching for it by IK, and the left mouse throws it. G sets off a blast where the crosshair is (`Blast.h`, Kinney and Graham's measured overpressure and impulse: it pushes what's loose and the characters by their drag and hits breakable pieces through the destruction). He walks with W, runs with Shift held, and sprints when Shift is let go and pressed again quickly; running clips play at the cadence people really run at for that speed, the stride stretched to cover the ground. He moves with momentum: speed builds up, turns widen with speed, going back at speed plants and turns, and stopping takes a step or two; aiming keeps quick footwork. Its model and clips come from Mixamo, whose licence doesn't allow sharing the raw files, so they aren't in the repository: `Resources/Characters/remy.character` lists the files, and without them in `Resources/Characters/mixamo/` the character is a capsule. The Character panel's Show skeleton draws its bones instead of its body, and its Animation section shows the state and each clip playing with its share of the pose, above the movement, animation timing and camera settings. Its Clips section picks the clip each move plays from tiles that play on hover, with a start and end time. The character's tuning and clips live in its `.character` file, the same on every machine: Save character writes them there, while the camera's settings stay in `settings.cfg`. The file can hold named variants a scene asks for: `01_climb.scene` plays `rage`, tuned like 3D rage climbers: he starts, stops and turns on a coin, the air steers him up to running speed even from a standing jump, he jumps a bit higher, and a ledge forgives a late press only briefly. Everywhere else he has momentum, and the air can steer and slow him but not speed him up. The **Outliner** lists everything in the scene, one row each with its kind, material, body, breakable pieces, mass and position, named from the comment above it in the scene file: search it, filter by kind, sort by any column, click to select (Ctrl to add, Shift for a range), double-click to fly the camera there, and change the material, body, pieces or mass right in the table. With several selected, a change in the Inspector or the table is made on all of them, the gizmo moves them together, and Delete and Duplicate take them all. In edit mode physics is paused and everything sits where the scene's layout puts it: select an object and drag its handles or type values in the Inspector, drag shapes and model files in from the Assets panel under the scene (each tile shows a picture of it, drawn once and cached in `Resources/.thumbnails/`; the panel browses `Resources/` as a folder tree with a search box, and models from outside come in by dropping `.gltf` or `.glb` files on the window or with Import, copied into `Resources/Models/` with the files they use; a folder of animation clips shows each as a still of the character mid-clip, and the one under the mouse plays; they land on the surface under the cursor, turned to its slope unless Turn to the surface is off; double-click adds one where the camera looks), and save. **Prefabs:** Make prefab in the Inspector saves what an object is (its model or shape, colour, material, body) as a `.object` file in `Resources/Objects/` and makes the object a copy of it; the Assets panel places copies; editing a copy records its own values, Apply to prefab pushes them into the file so every copy changes, Revert drops them and Unpack makes it an ordinary object again. In a scene file a copy is `object = Resources/Objects/crate.object` with its place and any values it overrides. **Characters:** the `.character` files in `Resources/Characters/` drag in from the Assets panel like objects and stand in the scene in their idle pose. The Inspector picks a character's file and variant, and its Player tick says who you play, one per scene. The others stand still until there's AI, and they're solid, so you bump into them. In a scene file each is a `[character]` with `file =`, its place and facing, `variant =` and `player = true`. In code a character is a body (`CharacterMovement`) and a brain (`Controller`), Unreal's Pawn and Controller: the `PlayerController` turns your keys into the body's commands and follows it with the camera, and a `CharacterRoster` steps every body, the ones nobody drives standing still. **Destruction:** a box with a body can be breakable (`break = 24` in the scene file, or Breakable in the Inspector, with a seed and a strength): it's cut ahead of time into that many Voronoi pieces, our own cutter, and selecting it shows the cuts. In play, its pieces hold onto each other, and onto the pieces of other breakable things that don't move and touch them, so a building of breakable walls and a roof is one structure; pieces resting on something that doesn't break hold it up. A hard hit (`F` throws a ball, `Shift+F` a heavy one) breaks the links near it, more for a harder hit, and throws the pieces it frees; whatever is left with nothing holding it up falls as one chunk, and can break again when it lands. Knock out the bottom of a wall and the top comes down; break a bridge's middle and the ends stay on their pillars. A piece a hit reaches harder than it can hold is cut again on the spot, small pieces near the hit and bigger ones further out, in its material's pattern: stone in clustered chunks, wood in long splinters, ice in shards around the hit, while metal and rubber don't split. Loose pieces move and can be knocked about; only what still holds up a real part of an object stays fixed. Rubble builds up as part of the ground: every break sheds some, pieces too small to pick up stop moving and lie in it, and it slumps the way loose rubble does, so rubble close together runs into one pile. A smashed wall leaves a heap along its foot that you can walk over. Structures carry their weight: every piece that stays put is balanced on the links under it, and a link pulled, pushed or slid past what its material holds breaks, so a slab whose columns are shot out tips off, a balcony cut at its root snaps, and a wall whose weight ends up past what's left of its base topples. What rests on a structure weighs on it too: debris lying on a floor, the character standing on a bridge, so pile enough onto something and it gives way. Things resting on each other only push (a roof on its walls, a block on a block) unless one is glued (`glued = true`, or Glued in the Inspector), and Loads in the Physics panel shows every link from green to red as it nears its limit. No two breaks are the same: every Play draws a seed for the link strengths and the cuts. The player start shows as a red capsule outline with an arrow for the way it faces; click it to move and turn it like an object, or press Player start in the Scene panel to put it where the camera looks. Static generated shapes, the pieces a level is built from, show a 1 m grid fixed in the world, so sizes and distances read while there's no art. Stop puts everything back to the layout, and Save always writes the layout, never where things fell.

The window is a docked editor: a menu bar on top (File: Save, Save as, Quit; View: show or hide each panel, Reset layout; then Play/Stop, the handle modes and Snap) and panels down the sides, with the scene in the space they leave. Drag a panel's tab to another side, onto another panel's tabs, or out to float it; drag a divider to resize. The arrangement is saved to `Resources/editor_layout.ini` when you quit. The Render, Physics and Character panels save their settings to `Resources/settings.cfg`, read at startup. The Character panel, next to the Inspector, tunes the character and its camera: movement and the camera change while you play, the body's size on the next Play.

## Requirements

- C++20 compiler
- CMake 3.20 or newer
- An x86-64 CPU with AVX2 and FMA (Jolt Physics is built with them)
- Vulkan SDK / Vulkan loader and headers
- GLFW
- GLM
- Assimp
- spdlog
- glslangValidator, only needed if you want to recompile shaders

On Ubuntu/Debian-style systems, the dependency set is roughly:

```bash
sudo apt install cmake g++ libvulkan-dev vulkan-tools glslang-tools \
  libglfw3-dev libglm-dev libassimp-dev libspdlog-dev
```

CMake also fetches:

- `meshoptimizer` for runtime LOD generation
- Dear ImGui docking branch for the overlay
- Jolt Physics v5.6.0 for rigid-body physics

That means the first CMake configure needs network access unless those dependencies are already available through CMake's FetchContent cache.

## Building

Clone the repository and configure a release build:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Run it from the build directory, since shaders load from `../Shaders`:

```bash
cd build && ./VulkanRenderer
```

Run the tests (no GPU needed):

```bash
ctest --test-dir build --output-on-failure
```

The project currently assumes an X11 GLFW platform in `src/engine/main.cpp`, so Linux/X11 is the path of least resistance right now. Other platforms should be possible, but they are not the focus of the current setup.

## Recompiling Shaders

Precompiled SPIR-V shader files are committed in `Shaders/`. If you edit GLSL, rebuild them with:

```bash
chmod +x Shaders/compile_shaders.sh
./Shaders/compile_shaders.sh
```

The script compiles `.vert`, `.frag`, and `.comp` files with `glslangValidator`.

## Repository Layout

```text
include/                 Public headers for renderer systems
src/                     C++ implementation
tests/                   Test program (CTest), GPU-free
Shaders/                 GLSL shaders and compiled SPIR-V
Resources/Models/        Demo glTF assets
Resources/Scenes/        Data-driven scene files (runtime-switchable)
Resources/HDRIs/         HDR environment maps
Resources/LUTs/          BRDF LUT
Resources/Textures/      PBR texture sets
third_party/             Vendored third-party code kept with the repo
```

## Current Status

This is an engine project, Heliora: a Vulkan renderer with physics, destruction, animated characters, sound and an in-game editor, and a playground scene to test them in. The games built on it went back into git history on 2026-11-21; game ideas now get built in Unreal, and this engine stays the place for the low-level work.

Working well:

- Modular Vulkan renderer structure with per-pass modules
- Deferred PBR scene rendering with a forward transparent pass
- glTF model and material loading; scene files with runtime switching and animated nodes
- IBL, CSM + point shadows, SSAO, SSR, fog, bloom pyramid, auto-exposure, SSGI (off by default)
- GPU particles (a compute shader moves up to 65,536 a frame) and additive light strips, drawn before bloom
- TAA + AgX tonemapping, post edge AA, sharpening
- Bindless material textures, GPU-driven culling (frustum + HZB occlusion) with indirect draws
- Async compute SSAO on a dedicated queue
- ImGui debugging and profiling overlay
- LODs, instancing, pipeline cache, VMA resource management

Still on the roadmap:

- Screenshot/video capture for portfolio output
- Hot shader reload
- Multi-threaded command buffer recording
- Volumetric lighting
- Optional hardware ray-traced shadows/reflections or VXGI

## Assets And Credits

This repository includes third-party assets and libraries for testing the renderer:

- The Kloppenheim 02 HDRI from Poly Haven (`Resources/HDRIs/`).
- Screenshots show the [Amazon Lumberyard Bistro](https://developer.nvidia.com/orca/amazon-lumberyard-bistro) from NVIDIA's ORCA library (CC BY 4.0). The model itself isn't in the repository.
- The Inter font (SIL Open Font License, `Resources/Fonts/Inter-LICENSE.txt`).
- Dear ImGui, meshoptimizer, Jolt Physics, stb, Vulkan Memory Allocator, GLFW, GLM, Assimp, and spdlog are used by the renderer or build.

Earlier versions shipped Crytek Sponza, DamagedHelmet and FlightHelmet as test scenes; they are still in the git history.

## Why This Project Matters To Me

This started from a stubborn feeling: I was interested in game development, but using a full engine made the system feel too far away. Everything was convenient, but also hidden. The first plan was a small monolithic engine in OpenGL, but then I got curious about Vulkan, and it became obvious very quickly that "just the renderer" was already a serious project.

The point of this repository is not just "I can use Vulkan." It is proof that I wanted to understand the uncomfortable parts: why a frame needs multiple passes, why descriptor layouts shape an engine, why memory ownership matters, why a shadow map shimmers, why PBR needs precomputed environment data, why a profiler is part of the renderer and not an afterthought.

Building this has made graphics feel less like a black box. That was the original goal: to get closer to the system, one painfully explicit Vulkan object at a time.
