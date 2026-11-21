#pragma once

#include "PhysicsWorld.h"
#include "PrimitiveMesh.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include "Scatter.h"
#include "Terrain.h"

#include <string>
#include <string_view>
#include <vector>

// Procedural per-node animation evaluated from elapsed time each frame.
// This is the first dynamic-object path: transforms change per frame and flow
// through the existing per-frame draw-item build (push constants on the CPU
// path, per-frame transform records on the GPU-driven path), so no extra GPU
// synchronization is required.
struct NodeAnimation {
  glm::vec3 spinDegPerSec = glm::vec3(0.0f); // rotation around local X/Y/Z
  float orbitDegPerSec = 0.0f;               // circles the base position…
  float orbitRadius = 0.0f;                  // …at this radius (world units)
  float bobAmplitude = 0.0f;                 // vertical sine offset amplitude
  float bobFrequency = 0.0f;                 // in cycles per second

  bool active() const {
    return spinDegPerSec != glm::vec3(0.0f) ||
           (orbitDegPerSec != 0.0f && orbitRadius != 0.0f) ||
           (bobAmplitude != 0.0f && bobFrequency != 0.0f);
  }
  bool operator==(const NodeAnimation &) const = default;
};

// Decomposed transform kept alongside the matrix so animation can recompose
// position/rotation/scale against time without decomposing a mat4.
struct NodeTransform {
  glm::vec3 position = glm::vec3(0.0f);
  glm::vec3 rotationDeg = glm::vec3(0.0f); // applied Y, then X, then Z
  float scale = 1.0f;
  bool operator==(const NodeTransform &) const = default;
};

// Where a section sat in its file and the comment lines right above it, so a
// saved scene keeps a person's notes and the order they wrote things in.
struct SceneSectionInfo {
  int order = 0;       // position among the file's [model], [grid], [ring], [character]
  std::string comment; // the '#' lines above the section, as written
  bool operator==(const SceneSectionInfo &) const = default;
};

// rotationDeg as a quaternion. Scene nodes and physics bodies both build
// their rotation through this, so a body spawns at exactly its node's angle.
glm::quat rotationFromDegrees(glm::vec3 degrees);
// The reverse: degrees that rotationFromDegrees turns back into rotation,
// with x from -90 to 90 and y and z from -180 to 180. Pointing straight up
// or down, y and z turn about the same axis, so z comes back as 0.
glm::vec3 degreesFromRotation(const glm::quat &rotation);

// How a model file collides. Auto: its exact triangles if it never moves,
// one hull per part if it does. Box: one box around the whole model.
enum class SceneCollider : uint8_t { Auto, Hull, Mesh, Box };

// Breakable objects: the most pieces one is cut into, and how strongly its
// pieces hold by default (N s per m^2 of cut face).
constexpr int kMaxBreakPieces = 500;
constexpr float kDefaultBreakStrength = 300.0f;

// A model is a file (path) or a shape generated in code (shape), never both.
struct SceneModelEntry {
  std::string path;
  std::optional<PrimitiveShape> shape;
  glm::vec3 size = glm::vec3(1.0f);  // box: full extents; plane: x and z
  float radius = 0.5f;               // sphere and capsule
  float height = 2.0f;               // capsule, end to end
  glm::vec3 color = glm::vec3(0.8f); // tint for generated shapes
  // Set for shapes that take part in physics. The collider is the shape
  // itself; a plane becomes a static slab under its surface.
  std::optional<PhysicsMotion> body;
  // Only with a body. Unset keeps PhysicsBodyDesc's defaults.
  std::optional<float> mass;        // kg
  std::optional<float> density;     // kg/m^3
  std::optional<std::string> material; // wood, stone, metal, rubber, ice
  std::optional<SceneCollider> collider; // model files only; unset is Auto
  std::optional<float> friction;    // 0 and up
  std::optional<float> restitution; // bounciness, 0 to 1
  // Breakable (boxes with a body): pre-cut into this many pieces (Fracture.h)
  // from this seed, the links between them holding up to this impulse per
  // square metre of cut face (N s per m^2). Unset: it doesn't break.
  std::optional<int> breakPieces;
  uint32_t breakSeed = 0;
  std::optional<float> breakStrength; // unset: kDefaultBreakStrength
  // Cast together with the breakables it touches: its links to them are
  // glued (they pull) instead of resting, as for a balcony out of a wall.
  bool glued = false;
  // A shape wearing a texture set (a folder of maps, Megascans' or Poly
  // Haven's) instead of a flat colour, repeating every textureSize m (0:
  // the size its scan was taken at, else 2 m). Its pieces wear it too.
  std::string texture;
  float textureSize = 0.0f;
  // On a scene's generated ground: its height is from the ground under it
  // (a rock on a slope, a wall in the forest) instead of from zero.
  bool onGround = false;
  NodeTransform transform;
  NodeAnimation animation;
  // A copy of an object asset (a prefab, Resources/Objects/*.object): its
  // path, and the keys this copy sets itself; every other key comes from
  // the object (resolvePrefab in Prefab.h). Empty for an ordinary object.
  std::string object;
  std::vector<std::string> overrides;
  SceneSectionInfo info;
  bool operator==(const SceneModelEntry &) const = default;
};

// The keys that say what a [model] is, as opposed to where it stands
// (position, rotation, scale) or how it moves (spin, orbit, bob): what an
// object asset holds, and what a copy of one can override.
bool isModelDataKey(std::string_view key);
// One [model] key read into model, as scene files read it (throws naming the
// line for a bad value); false if it isn't a [model] key. For object files.
bool readModelKey(SceneModelEntry &model, const std::string &key, const std::string &value,
                  int lineNumber);
// A [model]'s keys as scene files write them.
std::string modelKeysText(const SceneModelEntry &model);

// Whether it's drawn with the 1 m world grid over its colour: generated
// shapes with a static body, the pieces a level is built from.
bool showsWorldGrid(const SceneModelEntry &entry);

// An instanced ring layout (the stress-test arrangement): `count` copies of
// one model placed on a circle, drawn with one indexed draw per mesh.
struct SceneRingEntry {
  std::string path;
  int count = 8;
  float radius = 5.0f;
  float height = 1.5f;
  float scale = 1.0f;
  SceneSectionInfo info;
  bool operator==(const SceneRingEntry &) const = default;
};

// Many copies of one model, laid out in a grid: centred on the model's
// position in x and z, stacking upwards from it in y. Each copy keeps the
// model's rotation.
struct SceneGridEntry {
  SceneModelEntry model;
  glm::ivec3 count = glm::ivec3(1);
  glm::vec3 spacing = glm::vec3(1.0f); // centre to centre
  // Degrees about the vertical axis through the model's position. Turns the
  // whole arrangement, copies included, so the model's own rotation keeps
  // meaning each copy's rotation.
  float layoutRotation = 0.0f;
  SceneSectionInfo info;
  bool operator==(const SceneGridEntry &) const = default;
};

// One SceneModelEntry per copy of the grid.
std::vector<SceneModelEntry> expandGrid(const SceneGridEntry &grid);

// Which entry of a SceneDescription a scene node was built from, or what the
// editor has selected. Every copy of a grid points at the grid, so clicking
// one brick selects all of them. The player start has no nodes; there's one
// per scene at most, so its index is always 0.
struct SceneEntryRef {
  enum class Kind : uint8_t { None, Model, Grid, Player, Character };
  Kind kind = Kind::None;
  int index = -1; // into SceneDescription::models, ::grids or ::characters
  bool operator==(const SceneEntryRef &) const = default;
};

struct SceneCameraPose {
  glm::vec3 position = glm::vec3(0.0f, 2.0f, 0.0f);
  float yaw = -90.0f;
  float pitch = 0.0f;
  float speed = 15.0f;
  SceneSectionInfo info; // only the comment is used
  bool operator==(const SceneCameraPose &) const = default;
};

// direction is the way the light travels, so it points down. It needn't be
// unit length in the file; the renderer normalizes it.
struct SceneSun {
  glm::vec3 direction = glm::normalize(glm::vec3(-0.3f, -1.0f, 0.2f));
  glm::vec3 color = glm::vec3(1.0f, 0.93f, 0.78f);
  // At 5.5 the tonemap crushed sunlit floors into a flat bright wash. 2.5
  // keeps their texture visible.
  float intensity = 2.5f;
  SceneSectionInfo info; // only the comment is used
  bool operator==(const SceneSun &) const = default;
};

// Height fog.
struct SceneFog {
  float density = 0.0f;  // how fast fog builds up per metre; 0 is no fog
  float falloff = 0.25f; // how fast it thins as the camera climbs
  float max = 1.0f;      // the most fog a pixel can get, 0 to 1
  // What it fades to: a hazy day's grey-blue unless the scene says (a
  // night's fog is dark: the fog isn't lit, it's this colour).
  glm::vec3 color{0.55f, 0.62f, 0.72f};
  SceneSectionInfo info; // only the comment is used
  bool operator==(const SceneFog &) const = default;
};

// A point light. The lit pass has four (MAX_POINT_LIGHTS), and the first
// casts a shadow. Its light falls off as 1 / (1 + 0.1 d^2), times intensity.
constexpr size_t kMaxSceneLights = 4;
struct SceneLight {
  glm::vec3 position{0.0f, 3.0f, 0.0f};
  glm::vec3 color{1.0f, 0.8f, 0.55f}; // a warm lamp
  float intensity = 20.0f;
  SceneSectionInfo info;
  bool operator==(const SceneLight &) const = default;
};

// Where the character starts when Play is pressed. One per scene at most.
// yaw is in degrees about +y, 0 facing -z (CharacterMovement's way round,
// in degrees like the rest of the file).
struct ScenePlayerStart {
  glm::vec3 position = glm::vec3(0.0f); // the feet
  float yaw = 0.0f;
  // The character file's variant this scene plays with ("rage"), or the
  // base tuning when empty.
  std::string variant;
  SceneSectionInfo info; // only the comment is used
  bool operator==(const ScenePlayerStart &) const = default;
};

// A character standing in the scene: its .character file, where its feet
// are and which way it faces (degrees, like [player]), and the variant of
// the file's tuning it plays with. The one marked player is who the player
// plays as, one per scene at most; the rest stand still until there's AI.
struct SceneCharacterEntry {
  std::string file; // Resources/Characters/remy.character
  glm::vec3 position = glm::vec3(0.0f);
  float yaw = 0.0f;
  std::string variant; // empty: the file's base tuning
  bool player = false;
  SceneSectionInfo info; // numbered with the models, grids and rings
  bool operator==(const SceneCharacterEntry &) const = default;
};

// Generated ground (step F5): the height field Terrain.h makes, drawn and
// given to the physics in place of a ground plane, and how far from the
// middle the player can go (0: anywhere on it).
struct SceneTerrain {
  TerrainDesc desc;
  float playRadius = 0.0f;
  SceneSectionInfo info; // only the comment is used
  bool operator==(const SceneTerrain &) const = default;
};

// A forest of generated pines scattered over the ground (step F5); see
// ForestDesc in Scatter.h.
struct SceneForest {
  ForestDesc desc;
  SceneSectionInfo info; // only the comment is used
  bool operator==(const SceneForest &) const = default;
};

// Plants scattered over generated ground (step F5): a Megascans plant
// folder (every variant in it used), placed by FoliageDesc (Scatter.h), drawn
// within drawDistance m of the camera and casting shadows within
// shadowDistance (0: none).
struct SceneFoliage {
  std::string path;
  FoliageDesc desc;
  float drawDistance = 50.0f;
  float shadowDistance = 20.0f;
  // Full detail within the first, the middle LOD within the second, m.
  glm::vec2 lodDistances{6.0f, 20.0f};
  SceneSectionInfo info;
  bool operator==(const SceneFoliage &) const = default;
};

struct SceneDescription {
  std::string name;           // display name (defaults to file stem)
  std::string filePath;       // where this description was parsed from
  std::string environmentHdr; // HDRI path; empty = keep the current sky/IBL
  glm::vec3 wind{0.0f};       // m/s, the way the air moves (rockets turn into it); still by default
  // How far it draws, m (the far plane): 0 keeps the Render tab's setting;
  // a big outdoor place sets more.
  float drawDistance = 0.0f;
  // How bright its sky and the light from it are, times the Render tab's
  // ambient: a night sky photographed bright (moonlit skies are long
  // exposures) is turned down here.
  float skyBrightness = 1.0f;
  SceneCameraPose camera;
  SceneSun sun;
  SceneFog fog;
  std::vector<SceneLight> lights;
  std::optional<SceneTerrain> terrain;
  std::optional<SceneForest> forest;
  std::vector<SceneFoliage> foliage;
  std::optional<ScenePlayerStart> player;
  std::vector<SceneModelEntry> models;
  std::vector<SceneGridEntry> grids;
  std::vector<SceneRingEntry> rings;
  std::vector<SceneCharacterEntry> characters;
  std::string headerComment; // '#' lines at the top of the file
  bool operator==(const SceneDescription &) const = default;
};

// Limits on counts in a scene file: per grid axis and per ring, and a grid's
// copies in all, so a typo can't ask for a trillion of them.
constexpr int kMaxCountPerAxis = 10000;
constexpr int64_t kMaxGridCopies = 1000000;

// What's wrong with an entry, by the parser's rules, or nothing. The
// Inspector checks edits with it, so a saved scene always loads again.
std::optional<std::string> problemWith(const SceneModelEntry &model);
std::optional<std::string> problemWith(const SceneGridEntry &grid);
// The same for the sun and fog, which the Lighting tab edits.
std::optional<std::string> problemWith(const SceneSun &sun);
std::optional<std::string> problemWith(const SceneFog &fog);
// And the player start and characters, which the Inspector and the gizmo
// edit.
std::optional<std::string> problemWith(const ScenePlayerStart &start);
std::optional<std::string> problemWith(const SceneCharacterEntry &character);

// The character the player plays as, if one is ticked. Without one the
// player starts at [player] as the default character.
std::optional<int> playerCharacter(const SceneDescription &scene);
// Ticks that one as the player and unticks the rest; -1 unticks them all.
void setPlayerCharacter(SceneDescription &scene, int index);
// Adds a character after everything else in the file and returns where it
// went: the end of the characters list.
SceneEntryRef addCharacter(SceneDescription &scene, SceneCharacterEntry character);

// Takes the entry out (for the player start, the scene's [player]). The
// others keep their order in the file, but entries of the same kind after it
// move down one index.
void removeEntry(SceneDescription &scene, SceneEntryRef ref);

// Turns a grid into one [model] per copy, where the grid was in the file;
// the first copy keeps the grid's comment. Returns the new models, which sit
// next to each other in the models list: models after them move up by the
// number of copies, and grids after the grid move down one.
std::vector<SceneEntryRef> splitGrid(SceneDescription &scene, int gridIndex);

// Adds a model after everything else in the file and returns where it went:
// the end of the models list.
SceneEntryRef addModel(SceneDescription &scene, SceneModelEntry model);

// A copy of a model, a whole grid or a character, moved by offset, added
// after everything else in the file like addModel. The comment above the
// original stays with it, and so does the player tick (one per scene).
// Nothing for the player start (one per scene) or an entry that isn't there.
std::optional<SceneEntryRef> duplicateEntry(SceneDescription &scene,
                                            SceneEntryRef ref,
                                            glm::vec3 offset);

// Save as: the file name for a scene name, like "My_level.scene". Letters,
// digits, - and _ are kept, spaces become _, and the ends are trimmed. Nothing
// for an empty name or any other character, so a name can't reach outside
// the scenes folder ("..", "/", "\\") or make a file other tools trip on.
std::optional<std::string> sceneFileNameFor(std::string_view name);

namespace SceneIO {

// Parses a .scene file (INI-style: `key = value` lines under [camera], [sun],
// [fog], [player], [model], [grid], [ring] and [character] sections; `#`
// starts a comment). Throws
// std::runtime_error with a line number on malformed input.
SceneDescription loadFromFile(const std::string &path);

// The same, from any stream. sourceName gives the default scene name and
// goes into error messages.
SceneDescription parse(std::istream &in, const std::string &sourceName);

// Loads every *.scene file in `directory`, sorted by filename. Tries the
// directory as given and prefixed with "../" (the binary runs from build/).
// Files that fail to parse are skipped with a logged warning.
std::vector<SceneDescription> discover(const std::string &directory);

// Which of these scenes was read from a file of this name ("02_yard.scene"),
// whatever folder it was read from; -1 for none.
int indexOfFile(const std::vector<SceneDescription> &scenes, std::string_view fileName);

// The scene as .scene text: the header comment, the global keys, [camera],
// [sun], [fog], [player], then every [model], [grid], [ring] and [character]
// in their original order, each with the comment that sat above it. Only keys that differ from
// their defaults are written, so a saved file reads like a hand-written one.
std::string write(const SceneDescription &scene);

// Writes write(scene) to path through a temporary file next to it, so a
// failed save never leaves a half-written scene. Throws on failure.
void saveToFile(const SceneDescription &scene, const std::string &path);

} // namespace SceneIO
