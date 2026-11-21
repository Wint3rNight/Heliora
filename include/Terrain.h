#pragma once

#include "PrimitiveMesh.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <vector>

// The ground of a place (step F5): heights on a square grid, made from a
// seed and shaped by hand where the game needs it (a flat pad for a
// compound, a road), drawn as one mesh and given to the physics as a height
// field. No Vulkan and no physics here, so it's tested like the rest of
// heliora_core.

// Heights on a grid of samples x samples points over a square size m
// across, centred on the origin: x and z from -size/2 to size/2, x fastest.
struct HeightGrid {
  int samples = 0;
  float size = 0.0f;
  std::vector<float> heights;
  float spacing() const { return samples > 1 ? size / static_cast<float>(samples - 1) : 0.0f; }
  // Where grid point (x, z) is, on the ground (x, z).
  glm::vec2 pointAt(int x, int z) const;
  // Between the points, bilinear; past the edges, the edge's.
  float heightAt(float x, float z) const;
  // Up from the ground there (unit), from the heights around it.
  glm::vec3 normalAt(float x, float z) const;
};

// A flat rectangle (a compound's yard): centre, half its size on x and z,
// its height, and how far out it blends into the land around (m).
struct TerrainPad {
  glm::vec2 centre{0.0f};
  glm::vec2 halfSize{10.0f};
  float height = 0.0f;
  float blend = 10.0f;
  bool operator==(const TerrainPad &) const = default;
};

// A road along a line of points: level across its width, following the
// land along it, sunk a little into it, blending into the land beside it
// over blend m.
struct TerrainRoad {
  std::vector<glm::vec2> points;
  float width = 5.0f;
  float blend = 6.0f;
  float sink = 0.15f;
  bool operator==(const TerrainRoad &) const = default;
};

struct TerrainDesc {
  float size = 1024.0f; // m across
  int samples = 513;    // per side
  uint32_t seed = 1;
  // Rolling hills everywhere: about this high (m) and this wide (m).
  float hills = 8.0f;
  float hillWidth = 160.0f;
  // A bowl: gentle within bowlRadius of the middle, rising over ridgeWidth
  // to ridges about ridgeHeight higher, uneven along their line. 0 for none.
  float bowlRadius = 180.0f;
  float ridgeWidth = 220.0f;
  float ridgeHeight = 50.0f;
  std::vector<TerrainPad> pads;
  std::vector<TerrainRoad> roads;
  bool operator==(const TerrainDesc &) const = default;
};

HeightGrid generateTerrain(const TerrainDesc &desc);

// The grid as a mesh: a vertex on every point, two triangles a cell facing
// up, each cell split from its (x, z) corner to its (x+1, z+1) corner the
// way Jolt splits its height field; tinted color, its texture tiled across
// the world every uvTile m.
MeshData makeTerrainMesh(const HeightGrid &grid, glm::vec3 color, float uvTile);
// What a tint makes of a point on the ground and its normal: the vertex
// colour there.
using TerrainTint = std::function<glm::vec3(glm::vec2 point, glm::vec3 normal)>;
// Part of it, cells x cells from grid point (x0, z0) (fewer at the far
// edges), in world space: one tile, so the ground can be culled a piece at
// a time. With a tint, each vertex's colour comes from it.
MeshData makeTerrainTile(const HeightGrid &grid, int x0, int z0, int cells, glm::vec3 color,
                         float uvTile, const TerrainTint &tint = {});
// What a cell of ground is (0 to kinds - 1, one material each), from its
// middle and its normal: forest floor, gravel, rock.
using TerrainKind = std::function<int(glm::vec2 centre, glm::vec3 normal)>;
// The same tile in parts, one for each kind, each with only its own cells
// and the points they use (an empty part for a kind it has none of).
std::vector<MeshData> makeTerrainTileParts(const HeightGrid &grid, int x0, int z0, int cells,
                                           int kinds, const TerrainKind &kind, float uvTile);

// Smooth noise from -1 to 1 about every 1 unit (gradient noise), the same
// for the same seed.
float gradientNoise(glm::vec2 p, uint32_t seed);
