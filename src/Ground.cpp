// VulkanRenderer's ground (step F5): the scene's generated terrain, drawn in
// tiles so it's culled a piece at a time and given to the physics as one
// height field; an invisible wall at the edge of the play area; the forest
// of generated pines scattered on it, drawn instanced in cells, with bodies
// on the trunks the player can reach; and the fences, standing on it.

#include "VulkanRenderer.h"

#include "Megascans.h"

#include <spdlog/spdlog.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <map>
#include <tuple>

namespace {

// Tiles of 32 cells a side: 64 m at 2 m a cell.
constexpr int kTileCells = 32;
// Rock shows from this much slope (1 minus the normal's up) and is all rock
// by the second: about 30 to 40 degrees.
constexpr float kSteepFrom = 0.14f, kSteepTo = 0.25f;
// Moss grows in patches about this wide, m.
constexpr float kMossPatch = 14.0f;
// The forest is drawn in cells this wide, each culled as a whole; the
// plants under it in smaller ones, since they're drawn only near the camera.
constexpr float kForestCell = 128.0f;
constexpr float kFoliageCell = 16.0f;
// Trees this far past the play radius still get a body (beyond, nobody can
// reach them).
constexpr float kTrunkReach = 30.0f;
// The invisible wall: pieces this wide and this tall, from a little under
// the ground.
constexpr float kEdgePiece = 4.0f, kEdgeHeight = 40.0f, kEdgeSunk = 5.0f;

constexpr int kGroundLayers = 4;

struct GroundTextures {
  const char *albedo, *normal, *arm; // arm: ambient occlusion, roughness, metal in r, g, b
  float metres;                      // a repeat
};
// Poly Haven, CC0, 2k: the forest floor (twigs, needles, dry grass), moss on
// mud, rock for the slopes, forest mud for the tracks and trampled ground.
constexpr GroundTextures kGroundTextures[kGroundLayers] = {
    {"Resources/Textures/forest_leaves_02/forest_leaves_02_diffuse_2k.jpg",
     "Resources/Textures/forest_leaves_02/forest_leaves_02_nor_gl_2k.jpg",
     "Resources/Textures/forest_leaves_02/forest_leaves_02_arm_2k.jpg", 3.0f},
    {"Resources/Textures/brown_mud_leaves_01/brown_mud_leaves_01_diff_2k.jpg",
     "Resources/Textures/brown_mud_leaves_01/brown_mud_leaves_01_nor_gl_2k.jpg",
     "Resources/Textures/brown_mud_leaves_01/brown_mud_leaves_01_arm_2k.jpg", 4.0f},
    {"Resources/Textures/rock_face/rock_face_diff_2k.jpg",
     "Resources/Textures/rock_face/rock_face_nor_gl_2k.jpg",
     "Resources/Textures/rock_face/rock_face_arm_2k.jpg", 6.0f},
    {"Resources/Textures/mud_forest/mud_forest_diff_2k.jpg",
     "Resources/Textures/mud_forest/mud_forest_nor_gl_2k.jpg",
     "Resources/Textures/mud_forest/mud_forest_arm_2k.jpg", 3.0f}};

// The pines: three shapes, so the forest doesn't look stamped. All 18 m;
// each tree is scaled to its height.
const PineDesc kPines[3] = {
    {18.0f, 0.25f, 0.30f, 2.5f, 6, 7},
    {18.0f, 0.22f, 0.45f, 2.1f, 5, 6},
    {18.0f, 0.28f, 0.25f, 2.8f, 7, 7}};

// A number for what was made, so models cached by name are made again when
// what they show changes (FNV-1a over the bytes).
uint64_t fingerprint(const void *data, size_t bytes, uint64_t h = 1469598103934665603ull) {
  const auto *p = static_cast<const unsigned char *>(data);
  for (size_t i = 0; i < bytes; ++i)
    h = (h ^ p[i]) * 1099511628211ull;
  return h;
}

float distanceToRoad(const TerrainRoad &road, glm::vec2 p) {
  float best = 1e30f;
  for (size_t i = 0; i + 1 < road.points.size(); ++i) {
    const glm::vec2 a = road.points[i], ab = road.points[i + 1] - a;
    const float length2 = glm::dot(ab, ab);
    const float t = length2 > 0.0f ? std::clamp(glm::dot(p - a, ab) / length2, 0.0f, 1.0f) : 0.0f;
    best = std::min(best, glm::length(p - (a + ab * t)));
  }
  return best;
}

// A turn about y that takes +x to the way (x, z) points.
glm::quat facingAlong(glm::vec2 way) {
  return glm::angleAxis(std::atan2(-way.y, way.x), glm::vec3(0.0f, 1.0f, 0.0f));
}

} // namespace

void VulkanRenderer::buildGround() {
  terrainGrid.reset();
  if (!currentScene.terrain)
    return;
  const auto started = std::chrono::steady_clock::now();
  const SceneTerrain &terrain = *currentScene.terrain;
  const TerrainDesc &desc = terrain.desc;
  HeightGrid grid = generateTerrain(desc);
  const uint64_t made =
      fingerprint(grid.heights.data(), grid.heights.size() * sizeof(float));

  // The ground's four layers, blended by the G-buffer shaders (Shaders/
  // terrain_layers.glsl): forest floor, moss, rock, dirt; each vertex's
  // colour says how much of the last three there is.
  for (int k = 0; k < kGroundLayers; ++k) {
    const Material layer = textureManager.loadMaterial(
        kGroundTextures[k].albedo, kGroundTextures[k].normal, kGroundTextures[k].arm,
        kGroundTextures[k].arm, kGroundTextures[k].arm, device, descriptorManager);
    sceneUbo.terrainAlbedo[k] = static_cast<uint32_t>(layer.albedoTextureId);
    sceneUbo.terrainNormal[k] = static_cast<uint32_t>(layer.normalTextureId);
    sceneUbo.terrainArm[k] = static_cast<uint32_t>(layer.roughnessTextureId);
    sceneUbo.terrainScale[k] = kGroundTextures[k].metres;
  }
  const auto amounts = [&](glm::vec2 p, glm::vec3 normal) {
    // Rock where it's steep.
    const float rock = glm::smoothstep(kSteepFrom, kSteepTo, 1.0f - normal.y);
    // Dirt along the roads and on the pads, fading out past their edges.
    float dirt = 0.0f;
    for (const TerrainRoad &road : desc.roads)
      dirt = std::max(dirt, 1.0f - glm::smoothstep(road.width * 0.5f - 0.5f, road.width * 0.5f + 2.0f,
                                                   distanceToRoad(road, p)));
    for (const TerrainPad &pad : desc.pads) {
      const glm::vec2 out = glm::max(glm::abs(p - pad.centre) - pad.halfSize, glm::vec2(0.0f));
      dirt = std::max(dirt, 1.0f - glm::smoothstep(0.0f, 4.0f, glm::length(out)));
    }
    // Moss in patches on what's left.
    const float patches = glm::smoothstep(0.1f, 0.55f, gradientNoise(p / kMossPatch, desc.seed + 71u));
    const float moss = patches * (1.0f - rock) * (1.0f - dirt);
    return glm::vec3(moss, rock * (1.0f - dirt), dirt);
  };
  Material groundMaterial = textureManager.loadMaterial("", "", "", "", "", device, descriptorManager);
  groundMaterial.terrain = true;

  std::vector<int> fresh;
  const int cells = grid.samples - 1;
  int tiles = 0;
  for (int z0 = 0; z0 < cells; z0 += kTileCells)
    for (int x0 = 0; x0 < cells; x0 += kTileCells) {
      const std::string key = std::format("#terrain|{:x}|{}|{}", made, x0, z0);
      int modelId = modelManager.findModel(key);
      if (modelId < 0) {
        MeshData tile =
            makeTerrainTile(grid, x0, z0, kTileCells, glm::vec3(1.0f), kGroundTextures[0].metres, amounts);
        if (tile.indices.empty())
          continue;
        glm::vec3 lo(1e30f), hi(-1e30f);
        for (const Vertex &v : tile.vertices) {
          lo = glm::min(lo, v.pos);
          hi = glm::max(hi, v.pos);
        }
        std::vector<MeshData> meshes;
        meshes.push_back(std::move(tile));
        modelId = modelManager.createModel(key, std::move(meshes), {groundMaterial}, device);
        // In world space, the node at the origin: the tile's own box.
        if (MeshModel *model = modelManager.getModel(modelId))
          model->setBoundingSphere((lo + hi) * 0.5f, glm::length(hi - lo) * 0.5f);
        fresh.push_back(modelId);
      }
      auto node = std::make_unique<SceneNode>();
      node->setModelId(modelId);
      rootNode.addChild(std::move(node));
      ++tiles;
    }
  if (!fresh.empty())
    gpuDrivenGBufferPass.registerModelGeometries(fresh, modelManager);

  // One height field for all of it, its corner at the grid's.
  PhysicsBodyDesc body;
  body.shape = PhysicsShape::HeightField;
  body.motion = PhysicsMotion::Static;
  body.heights = grid.heights;
  body.heightSamples = grid.samples;
  body.heightSpacing = grid.spacing();
  body.position = glm::vec3(-grid.size * 0.5f, 0.0f, -grid.size * 0.5f);
  body.friction = 0.8f;
  body.userData = physicsLinks.size();
  // Footsteps on it: the rubble's crunch is nearer a forest floor than stone.
  physicsLinks.push_back({nullptr, physics->addBody(body), SoundSurface::Rubble});

  // The edge of the play area: a ring of invisible walls standing on it.
  int edgePieces = 0;
  if (terrain.playRadius > 0.0f) {
    const float r = terrain.playRadius;
    const int pieces = static_cast<int>(std::ceil(glm::two_pi<float>() * r / kEdgePiece));
    for (int i = 0; i < pieces; ++i) {
      const float a = glm::two_pi<float>() * static_cast<float>(i) / static_cast<float>(pieces);
      const glm::vec2 at(r * std::cos(a), r * std::sin(a));
      PhysicsBodyDesc wall;
      wall.shape = PhysicsShape::Box;
      wall.motion = PhysicsMotion::Static;
      wall.halfExtents = glm::vec3(kEdgePiece * 0.5f + 0.3f, kEdgeHeight * 0.5f, 0.5f);
      wall.position = glm::vec3(at.x, grid.heightAt(at.x, at.y) - kEdgeSunk + kEdgeHeight * 0.5f, at.y);
      wall.rotation = facingAlong(glm::vec2(-std::sin(a), std::cos(a)));
      wall.userData = physicsLinks.size();
      physicsLinks.push_back({nullptr, physics->addBody(wall), SoundSurface::Stone});
      ++edgePieces;
    }
  }
  terrainGrid = std::move(grid);
  spdlog::info("Ground: {:.0f} m at {:.1f} m, {} tiles ({} new), a wall of {} pieces at {:.0f} m, "
               "{:.0f} ms",
               terrainGrid->size, terrainGrid->spacing(), tiles, fresh.size(), edgePieces,
               terrain.playRadius,
               std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
                   .count());
}

void VulkanRenderer::buildForest() {
  if (!currentScene.forest || !currentScene.terrain || !terrainGrid)
    return;
  const auto started = std::chrono::steady_clock::now();
  const ForestDesc &forest = currentScene.forest->desc;
  const std::vector<TreePlace> trees = placeForest(forest, currentScene.terrain->desc, *terrainGrid);

  int pines[3];
  for (int v = 0; v < 3; ++v) {
    const std::string key = std::format("#pine|{}", v);
    pines[v] = modelManager.findModel(key);
    if (pines[v] < 0) {
      // No LODs: they'd be picked for a whole cell by its middle, and a pine
      // is cheap enough already.
      pines[v] = modelManager.createModel(key, makePine(kPines[v]), false, false, device,
                                          textureManager, descriptorManager);
      gpuDrivenGBufferPass.registerModelGeometry(pines[v], modelManager);
    }
  }

  // Into cells, one instanced draw for each cell and shape.
  std::map<std::pair<int, int>, std::array<std::vector<glm::mat4>, 3>> cells;
  const float playRadius = currentScene.terrain->playRadius;
  const float bodiesTo = playRadius > 0.0f ? playRadius + kTrunkReach : forest.reach;
  int bodies = 0;
  for (const TreePlace &tree : trees) {
    const glm::vec2 p(tree.position.x, tree.position.z);
    const int v = std::min(2, static_cast<int>(scatterRandom(p, forest.seed + 31u) * 3.0f));
    const float scale = tree.height / kPines[v].height;
    glm::mat4 t = glm::translate(glm::mat4(1.0f), tree.position);
    t = glm::rotate(t, tree.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
    t = glm::scale(t, glm::vec3(scale));
    cells[{static_cast<int>(std::floor(p.x / kForestCell)),
           static_cast<int>(std::floor(p.y / kForestCell))}][v]
        .push_back(t);
    // The trunk, where it can be walked into: a capsule up its first 4 m.
    if (glm::length(p) <= bodiesTo) {
      PhysicsBodyDesc trunk;
      trunk.shape = PhysicsShape::Capsule;
      trunk.motion = PhysicsMotion::Static;
      trunk.radius = kPines[v].trunkRadius * scale * 0.9f;
      trunk.halfHeight = 2.0f;
      trunk.position = tree.position + glm::vec3(0.0f, trunk.radius + trunk.halfHeight, 0.0f);
      trunk.friction = 0.6f;
      trunk.userData = physicsLinks.size();
      physicsLinks.push_back({nullptr, physics->addBody(trunk), SoundSurface::Wood});
      ++bodies;
    }
  }
  int draws = 0;
  for (const auto &[cell, shapes] : cells)
    for (int v = 0; v < 3; ++v)
      if (!shapes[v].empty()) {
        addInstancedModel(pines[v], shapes[v]);
        ++draws;
      }
  spdlog::info("Forest: {} pines in {} instanced draws, {} with bodies, {:.0f} ms", trees.size(),
               draws, bodies,
               std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
                   .count());
}

void VulkanRenderer::buildFoliage() {
  if (!currentScene.terrain || !terrainGrid)
    return;
  for (const SceneFoliage &foliage : currentScene.foliage) {
    const auto started = std::chrono::steady_clock::now();
    // How many shapes the plant comes in: its folder's variants.
    std::vector<std::string> names;
    for (const std::filesystem::path folder :
         {std::filesystem::path(foliage.path), std::filesystem::path("..") / foliage.path})
      if (std::filesystem::is_directory(folder)) {
        for (const auto &entry : std::filesystem::directory_iterator(folder))
          names.push_back(entry.path().filename().string());
        break;
      }
    const int variants = static_cast<int>(readMegascansFiles(names).variants.size());
    if (variants == 0) {
      spdlog::warn("Foliage: no plant in {}", foliage.path);
      continue;
    }
    std::vector<int> models;
    try {
      for (int v = 0; v < variants; ++v)
        models.push_back(createMeshModel(foliage.path + "#" + static_cast<char>('A' + v)));
    } catch (const std::exception &e) {
      spdlog::warn("Foliage {}: {}", foliage.path, e.what());
      continue;
    }
    FoliageDesc desc = foliage.desc;
    desc.variants = variants;
    const std::vector<FoliagePlace> plants = placeFoliage(desc, currentScene.terrain->desc, *terrainGrid);
    std::map<std::tuple<int, int, int>, std::vector<glm::mat4>> cells;
    for (const FoliagePlace &plant : plants) {
      glm::mat4 t = glm::translate(glm::mat4(1.0f), plant.position);
      t = glm::rotate(t, plant.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
      t = glm::scale(t, glm::vec3(plant.scale));
      cells[{static_cast<int>(std::floor(plant.position.x / kFoliageCell)),
             static_cast<int>(std::floor(plant.position.z / kFoliageCell)), plant.variant}]
          .push_back(t);
    }
    for (const auto &[cell, transforms] : cells) {
      addInstancedModel(models[std::get<2>(cell)], transforms, foliage.drawDistance,
                        foliage.shadowDistance);
      instancedDrawables.back().lodNear = foliage.lodDistances.x;
      instancedDrawables.back().lodFar = foliage.lodDistances.y;
    }
    spdlog::info("Foliage {}: {} plants in {} variants, {} cells, {:.0f} ms", foliage.path,
                 plants.size(), variants, cells.size(),
                 std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
                     .count());
  }
}

void VulkanRenderer::buildFences() {
  const auto ground = [&](glm::vec2 p) {
    return terrainGrid ? terrainGrid->heightAt(p.x, p.y) : 0.0f;
  };
  // Galvanised steel, dull.
  const glm::vec3 steel(0.42f, 0.43f, 0.45f);
  std::vector<int> fresh;
  for (size_t i = 0; i < currentScene.fences.size(); ++i) {
    FenceMeshes fence = makeFence(currentScene.fences[i].desc, ground, steel, steel);
    if (fence.posts.vertices.empty())
      continue;
    uint64_t made = 1469598103934665603ull;
    for (const Vertex &v : fence.posts.vertices)
      made = fingerprint(&v.pos, sizeof(v.pos), made);
    const std::string key = std::format("#fence|{:x}", made);
    int modelId = modelManager.findModel(key);
    if (modelId < 0) {
      modelId = modelManager.createModel(key, std::move(fence.posts), false, false, device,
                                         textureManager, descriptorManager);
      fresh.push_back(modelId);
    }
    auto node = std::make_unique<SceneNode>();
    node->setModelId(modelId);
    rootNode.addChild(std::move(node));
    // A box for each panel, so nothing walks or flies through the mesh that
    // isn't drawn yet.
    for (const FencePanel &panel : fence.boxes) {
      PhysicsBodyDesc box;
      box.shape = PhysicsShape::Box;
      box.motion = PhysicsMotion::Static;
      box.halfExtents = panel.halfExtents;
      box.position = panel.centre;
      box.rotation = glm::angleAxis(panel.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
      box.friction = 0.5f;
      box.userData = physicsLinks.size();
      physicsLinks.push_back({nullptr, physics->addBody(box), SoundSurface::Metal});
    }
  }
  if (!fresh.empty())
    gpuDrivenGBufferPass.registerModelGeometries(fresh, modelManager);
}
