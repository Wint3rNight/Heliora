#pragma once

#include "Vertex.h"

#include <cstdint>
#include <vector>

// Meshes generated in code, so scenes can use boxes, spheres, capsules and
// planes without a model file. Centred on the origin, counter-clockwise
// winding seen from outside (same as glTF), every vertex tinted by color.

enum class PrimitiveShape : uint8_t { Box, Sphere, Capsule, Plane };

struct MeshData {
  std::vector<Vertex> vertices;
  std::vector<uint32_t> indices;
};

// size is the full extent on each axis.
MeshData makeBox(glm::vec3 size, glm::vec3 color);
MeshData makeSphere(float radius, glm::vec3 color);
// Along Y. height is end to end, round caps included.
MeshData makeCapsule(float radius, float height, glm::vec3 color);
// Flat in XZ, facing +Y.
MeshData makePlane(float sizeX, float sizeZ, glm::vec3 color);

// A pine (step F5, the forest), cheap enough to scatter by the thousand: a
// tapering trunk, and above crownBase of its height, tiers of cones each a
// little narrower than the one below, open underneath but closed by a
// drooping underside. Stands on the origin, up +Y.
struct PineDesc {
  float height = 18.0f;      // m
  float trunkRadius = 0.25f; // m at the foot
  float crownBase = 0.3f;    // share of the height where the branches start
  float crownRadius = 2.5f;  // m, the lowest tier's
  int tiers = 6;
  int sides = 7;
  glm::vec3 bark{0.23f, 0.16f, 0.11f};
  glm::vec3 needles{0.10f, 0.17f, 0.09f};
};
MeshData makePine(const PineDesc &desc);
