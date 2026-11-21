#include "Scatter.h"

#include <algorithm>
#include <cmath>
#include <random>

float scatterRandom(glm::vec2 p, uint32_t seed) {
  uint32_t h = seed * 0x9e3779b9u;
  h ^= static_cast<uint32_t>(std::lround(p.x * 1024.0f)) * 0x85ebca6bu;
  h ^= static_cast<uint32_t>(std::lround(p.y * 1024.0f)) * 0xc2b2ae35u;
  h ^= h >> 16;
  h *= 0x7feb352du;
  h ^= h >> 15;
  h *= 0x846ca68bu;
  h ^= h >> 16;
  return static_cast<float>(h >> 8) / 16777216.0f;
}

std::vector<glm::vec2> scatterPoints(glm::vec2 lo, glm::vec2 hi, float minSpacing,
                                     uint32_t seed,
                                     const std::function<float(glm::vec2)> &keep) {
  std::vector<glm::vec2> placed;
  if (!(minSpacing > 0.0f) || hi.x <= lo.x || hi.y <= lo.y)
    return placed;
  // Bridson: a grid of cells r/sqrt(2) across holds at most one point each,
  // so a new point only checks the cells around it; points spread from an
  // active list, trying up to kTries spots between r and 2r from one.
  constexpr int kTries = 30;
  const float cell = minSpacing / std::sqrt(2.0f);
  const int columns = std::max(1, static_cast<int>(std::ceil((hi.x - lo.x) / cell)));
  const int rows = std::max(1, static_cast<int>(std::ceil((hi.y - lo.y) / cell)));
  std::vector<int> grid(static_cast<size_t>(columns) * rows, -1);
  const auto cellOf = [&](glm::vec2 p) {
    return glm::ivec2(std::clamp(static_cast<int>((p.x - lo.x) / cell), 0, columns - 1),
                      std::clamp(static_cast<int>((p.y - lo.y) / cell), 0, rows - 1));
  };
  std::mt19937 random(seed);
  std::uniform_real_distribution<float> unit(0.0f, 1.0f);
  const auto fits = [&](glm::vec2 p) {
    if (p.x < lo.x || p.x > hi.x || p.y < lo.y || p.y > hi.y)
      return false;
    const glm::ivec2 c = cellOf(p);
    for (int y = std::max(c.y - 2, 0); y <= std::min(c.y + 2, rows - 1); ++y)
      for (int x = std::max(c.x - 2, 0); x <= std::min(c.x + 2, columns - 1); ++x)
        if (const int i = grid[static_cast<size_t>(y) * columns + x];
            i >= 0 && glm::length(placed[i] - p) < minSpacing)
          return false;
    return true;
  };
  std::vector<int> active;
  const auto add = [&](glm::vec2 p) {
    const glm::ivec2 c = cellOf(p);
    grid[static_cast<size_t>(c.y) * columns + c.x] = static_cast<int>(placed.size());
    placed.push_back(p);
    active.push_back(static_cast<int>(placed.size()) - 1);
  };
  add(lo + (hi - lo) * glm::vec2(unit(random), unit(random)));
  while (!active.empty()) {
    const size_t pick = static_cast<size_t>(unit(random) * static_cast<float>(active.size())) %
                        active.size();
    const glm::vec2 from = placed[active[pick]];
    bool found = false;
    for (int t = 0; t < kTries && !found; ++t) {
      const float angle = unit(random) * 6.28318531f;
      const float distance = minSpacing * (1.0f + unit(random));
      const glm::vec2 p = from + distance * glm::vec2(std::cos(angle), std::sin(angle));
      if (fits(p)) {
        add(p);
        found = true;
      }
    }
    if (!found) {
      active[pick] = active.back();
      active.pop_back();
    }
  }
  // Thinned afterwards, so what's left keeps the even spread.
  std::vector<glm::vec2> kept;
  kept.reserve(placed.size());
  for (glm::vec2 p : placed)
    if (scatterRandom(p, seed + 7u) < std::clamp(keep(p), 0.0f, 1.0f))
      kept.push_back(p);
  return kept;
}

std::vector<TreePlace> placeForest(const ForestDesc &f, const TerrainDesc &t,
                                   const HeightGrid &ground) {
  const float reach = std::min(f.reach, ground.size * 0.5f);
  const auto keep = [&](glm::vec2 p) -> float {
    const float r = glm::length(p);
    if (r > reach)
      return 0.0f;
    for (const TerrainPad &pad : t.pads) {
      const glm::vec2 out = glm::max(glm::abs(p - pad.centre) - pad.halfSize, glm::vec2(0.0f));
      if (glm::length(out) < f.clearing)
        return 0.0f;
    }
    for (const TerrainRoad &road : t.roads)
      for (size_t i = 0; i + 1 < road.points.size(); ++i) {
        const glm::vec2 a = road.points[i], ab = road.points[i + 1] - a;
        const float length2 = glm::dot(ab, ab);
        const float u = length2 > 0.0f ? std::clamp(glm::dot(p - a, ab) / length2, 0.0f, 1.0f) : 0.0f;
        if (glm::length(p - (a + ab * u)) < road.width * 0.5f + f.clearing)
          return 0.0f;
      }
    return r > f.thinFrom ? 0.5f : 1.0f;
  };
  const std::vector<glm::vec2> points =
      scatterPoints(glm::vec2(-reach), glm::vec2(reach), f.spacing, f.seed, keep);
  std::vector<TreePlace> trees;
  trees.reserve(points.size());
  for (glm::vec2 p : points) {
    TreePlace tree;
    tree.position = glm::vec3(p.x, ground.heightAt(p.x, p.y), p.y);
    tree.height = f.height.x + (f.height.y - f.height.x) * scatterRandom(p, f.seed + 11u);
    tree.yaw = 6.28318531f * scatterRandom(p, f.seed + 23u);
    trees.push_back(tree);
  }
  return trees;
}

std::vector<FoliagePlace> placeFoliage(const FoliageDesc &f, const TerrainDesc &t,
                                       const HeightGrid &ground) {
  const float reach = std::min(f.reach, ground.size * 0.5f);
  const float patchiness = std::clamp(f.patchiness, 0.0f, 0.95f);
  const auto keep = [&](glm::vec2 p) -> float {
    if (glm::length(p) > reach)
      return 0.0f;
    for (const TerrainPad &pad : t.pads)
      if (glm::length(glm::max(glm::abs(p - pad.centre) - pad.halfSize, glm::vec2(0.0f))) < f.clearing)
        return 0.0f;
    for (const TerrainRoad &road : t.roads)
      for (size_t i = 0; i + 1 < road.points.size(); ++i) {
        const glm::vec2 a = road.points[i], ab = road.points[i + 1] - a;
        const float length2 = glm::dot(ab, ab);
        const float u = length2 > 0.0f ? std::clamp(glm::dot(p - a, ab) / length2, 0.0f, 1.0f) : 0.0f;
        if (glm::length(p - (a + ab * u)) < road.width * 0.5f + f.clearing)
          return 0.0f;
      }
    // Patches: noise from -1 to 1, kept above a threshold that rises with
    // the patchiness, with a soft edge.
    const float n = gradientNoise(p / std::max(f.patchSize, 1.0f), f.seed + 911u);
    const float threshold = -1.0f + 2.0f * patchiness;
    return std::clamp((n - threshold) / 0.35f + 0.5f, 0.0f, 1.0f);
  };
  const std::vector<glm::vec2> points =
      scatterPoints(glm::vec2(-reach), glm::vec2(reach), f.spacing, f.seed, keep);
  std::vector<FoliagePlace> plants;
  plants.reserve(points.size());
  const int variants = std::max(f.variants, 1);
  for (glm::vec2 p : points) {
    FoliagePlace plant;
    plant.position = glm::vec3(p.x, ground.heightAt(p.x, p.y), p.y);
    plant.scale = f.scale.x + (f.scale.y - f.scale.x) * scatterRandom(p, f.seed + 13u);
    plant.yaw = 6.28318531f * scatterRandom(p, f.seed + 29u);
    plant.variant = std::min(variants - 1, static_cast<int>(scatterRandom(p, f.seed + 41u) * variants));
    plants.push_back(plant);
  }
  return plants;
}
