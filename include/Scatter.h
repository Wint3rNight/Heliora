#pragma once

#include "Terrain.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <vector>

// Scattering things over the ground (step F5: the forest): points no closer
// than minSpacing to each other, filling the rectangle from lo to hi as
// evenly as random points can (Poisson-disk sampling, Bridson 2007), each
// kept with the chance keep(p) gives (0 keeps none there, 1 all). The same
// seed scatters the same points.
std::vector<glm::vec2> scatterPoints(glm::vec2 lo, glm::vec2 hi, float minSpacing,
                                     uint32_t seed,
                                     const std::function<float(glm::vec2)> &keep);

// A number from 0 to 1 for this point and seed, the same every time: for
// what varies from one scattered thing to the next (size, turn).
float scatterRandom(glm::vec2 p, uint32_t seed);

// A forest scattered over generated ground (step F5): trees at least
// spacing m apart out to reach m from the middle, half as many past
// thinFrom, none within clearing m of the ground's pads and roads.
struct ForestDesc {
  uint32_t seed = 1;
  float spacing = 4.5f;
  float reach = 480.0f;
  float thinFrom = 250.0f;
  float clearing = 12.0f;
  glm::vec2 height{14.0f, 24.0f}; // m, shortest and tallest
  bool operator==(const ForestDesc &) const = default;
};

// Where one tree stands (its foot, on the ground), how tall, turned how
// far about y (radians).
struct TreePlace {
  glm::vec3 position{0.0f};
  float height = 18.0f;
  float yaw = 0.0f;
};

std::vector<TreePlace> placeForest(const ForestDesc &forest, const TerrainDesc &terrain,
                                   const HeightGrid &ground);

// Plants scattered over generated ground (step F5: grass, ferns): at least
// spacing m apart out to reach m from the middle, none within clearing m of
// the pads and roads, in patches (patchiness 0: everywhere, toward 1: a
// few clumps here and there, from noise about patchSize m across), each a
// random one of variants shapes, scaled within scale and turned at random.
struct FoliageDesc {
  uint32_t seed = 1;
  float spacing = 1.2f;
  float reach = 160.0f;
  float clearing = 1.0f;
  float patchiness = 0.4f;
  float patchSize = 18.0f;
  glm::vec2 scale{0.8f, 1.25f};
  int variants = 1;
  bool operator==(const FoliageDesc &) const = default;
};

struct FoliagePlace {
  glm::vec3 position{0.0f};
  float scale = 1.0f;
  float yaw = 0.0f;
  int variant = 0;
};

std::vector<FoliagePlace> placeFoliage(const FoliageDesc &foliage, const TerrainDesc &terrain,
                                       const HeightGrid &ground);
