#include "Terrain.h"

#include <algorithm>
#include <cmath>

namespace {

uint32_t hash(int32_t x, int32_t y, uint32_t seed) {
  uint32_t h = seed * 0x9e3779b9u ^ static_cast<uint32_t>(x) * 0x85ebca6bu ^
               static_cast<uint32_t>(y) * 0xc2b2ae35u;
  h ^= h >> 16;
  h *= 0x7feb352du;
  h ^= h >> 15;
  h *= 0x846ca68bu;
  h ^= h >> 16;
  return h;
}

float smoothstep(float edge0, float edge1, float x) {
  const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

// Hills: a few octaves of noise, each twice as fine and half as high.
float hillsAt(glm::vec2 p, const TerrainDesc &d) {
  if (d.hills <= 0.0f || d.hillWidth <= 0.0f)
    return 0.0f;
  float sum = 0.0f, amplitude = 1.0f, frequency = 1.0f / d.hillWidth;
  for (int octave = 0; octave < 5; ++octave) {
    sum += amplitude * gradientNoise(p * frequency, d.seed + static_cast<uint32_t>(octave));
    amplitude *= 0.5f;
    frequency *= 2.0f;
  }
  return d.hills * sum;
}

// The bowl's rise: nothing within bowlRadius, up to ridgeHeight past its
// width, uneven along the ridges (between about a third and all of it).
float bowlAt(glm::vec2 p, const TerrainDesc &d) {
  if (d.ridgeHeight <= 0.0f)
    return 0.0f;
  const float rise = smoothstep(d.bowlRadius, d.bowlRadius + std::max(d.ridgeWidth, 1.0f),
                                glm::length(p));
  const float uneven = 0.65f + 0.35f * gradientNoise(p / 300.0f, d.seed + 101u);
  return d.ridgeHeight * rise * uneven;
}

// The land before the roads: hills, the bowl, the pads.
float landAt(glm::vec2 p, const TerrainDesc &d) {
  float h = hillsAt(p, d) + bowlAt(p, d);
  for (const TerrainPad &pad : d.pads) {
    const glm::vec2 out = glm::max(glm::abs(p - pad.centre) - pad.halfSize, glm::vec2(0.0f));
    const float weight = 1.0f - smoothstep(0.0f, std::max(pad.blend, 1e-3f), glm::length(out));
    h += (pad.height - h) * weight;
  }
  return h;
}

// The nearest point on a road's line to p, and how far it is.
glm::vec2 nearestOnRoad(const TerrainRoad &road, glm::vec2 p, float &distance) {
  distance = 1e30f;
  glm::vec2 best = road.points.empty() ? p : road.points.front();
  for (size_t i = 0; i + 1 < road.points.size(); ++i) {
    const glm::vec2 a = road.points[i], b = road.points[i + 1];
    const glm::vec2 ab = b - a;
    const float length2 = glm::dot(ab, ab);
    const float t = length2 > 0.0f ? std::clamp(glm::dot(p - a, ab) / length2, 0.0f, 1.0f) : 0.0f;
    const glm::vec2 q = a + ab * t;
    if (const float dq = glm::length(p - q); dq < distance) {
      distance = dq;
      best = q;
    }
  }
  if (road.points.size() == 1)
    distance = glm::length(p - best);
  return best;
}

} // namespace

float gradientNoise(glm::vec2 p, uint32_t seed) {
  const glm::vec2 cell = glm::floor(p);
  const glm::vec2 f = p - cell;
  const int32_t x = static_cast<int32_t>(cell.x), y = static_cast<int32_t>(cell.y);
  const auto corner = [&](int32_t cx, int32_t cy) {
    const float angle = static_cast<float>(hash(x + cx, y + cy, seed)) * (6.28318531f / 4294967296.0f);
    return glm::dot(glm::vec2(std::cos(angle), std::sin(angle)),
                    f - glm::vec2(static_cast<float>(cx), static_cast<float>(cy)));
  };
  // Quintic fade, so the slope is smooth across cells too.
  const glm::vec2 u = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
  const float bottom = corner(0, 0) + (corner(1, 0) - corner(0, 0)) * u.x;
  const float top = corner(0, 1) + (corner(1, 1) - corner(0, 1)) * u.x;
  // A 2D gradient noise reaches about 0.7 at most; scaled to about 1.
  return std::clamp((bottom + (top - bottom) * u.y) * 1.41421356f, -1.0f, 1.0f);
}

glm::vec2 HeightGrid::pointAt(int x, int z) const {
  const float half = size * 0.5f, s = spacing();
  return {-half + static_cast<float>(x) * s, -half + static_cast<float>(z) * s};
}

float HeightGrid::heightAt(float x, float z) const {
  if (samples < 2 || heights.size() != static_cast<size_t>(samples) * samples)
    return 0.0f;
  const float s = spacing(), last = static_cast<float>(samples - 1);
  const float u = std::clamp((x + size * 0.5f) / s, 0.0f, last);
  const float v = std::clamp((z + size * 0.5f) / s, 0.0f, last);
  const int i = std::min(static_cast<int>(u), samples - 2);
  const int j = std::min(static_cast<int>(v), samples - 2);
  const float tu = u - static_cast<float>(i), tv = v - static_cast<float>(j);
  const auto h = [&](int a, int b) { return heights[static_cast<size_t>(b) * samples + a]; };
  const float near = h(i, j) + (h(i + 1, j) - h(i, j)) * tu;
  const float far = h(i, j + 1) + (h(i + 1, j + 1) - h(i, j + 1)) * tu;
  return near + (far - near) * tv;
}

glm::vec3 HeightGrid::normalAt(float x, float z) const {
  const float s = std::max(spacing(), 1e-3f);
  const float dx = (heightAt(x + s, z) - heightAt(x - s, z)) / (2.0f * s);
  const float dz = (heightAt(x, z + s) - heightAt(x, z - s)) / (2.0f * s);
  return glm::normalize(glm::vec3(-dx, 1.0f, -dz));
}

HeightGrid generateTerrain(const TerrainDesc &d) {
  HeightGrid g;
  g.samples = std::max(d.samples, 2);
  g.size = std::max(d.size, 1.0f);
  g.heights.resize(static_cast<size_t>(g.samples) * g.samples);
  for (int z = 0; z < g.samples; ++z)
    for (int x = 0; x < g.samples; ++x) {
      const glm::vec2 p = g.pointAt(x, z);
      float h = landAt(p, d);
      // Each road: level across, at the land of its middle, sunk a little.
      for (const TerrainRoad &road : d.roads) {
        if (road.points.empty())
          continue;
        float distance = 0.0f;
        const glm::vec2 middle = nearestOnRoad(road, p, distance);
        const float half = road.width * 0.5f;
        const float weight =
            distance <= half ? 1.0f : 1.0f - smoothstep(half, half + std::max(road.blend, 1e-3f), distance);
        if (weight > 0.0f)
          h += (landAt(middle, d) - road.sink - h) * weight;
      }
      g.heights[static_cast<size_t>(z) * g.samples + x] = h;
    }
  return g;
}

MeshData makeTerrainMesh(const HeightGrid &g, glm::vec3 color, float uvTile) {
  return makeTerrainTile(g, 0, 0, std::max(g.samples - 1, 1), color, uvTile);
}

MeshData makeTerrainTile(const HeightGrid &g, int x0, int z0, int cells, glm::vec3 color,
                         float uvTile, const TerrainTint &tint) {
  MeshData mesh;
  const int n = g.samples;
  if (n < 2 || cells < 1 || x0 < 0 || z0 < 0 || x0 >= n - 1 || z0 >= n - 1)
    return mesh;
  const int x1 = std::min(x0 + cells, n - 1), z1 = std::min(z0 + cells, n - 1);
  const int wide = x1 - x0 + 1, deep = z1 - z0 + 1;
  const float tile = std::max(uvTile, 1e-3f);
  const auto h = [&](int x, int z) {
    return g.heights[static_cast<size_t>(std::clamp(z, 0, n - 1)) * n + std::clamp(x, 0, n - 1)];
  };
  const float s = g.spacing();
  mesh.vertices.reserve(static_cast<size_t>(wide) * deep);
  for (int z = z0; z <= z1; ++z)
    for (int x = x0; x <= x1; ++x) {
      const glm::vec2 p = g.pointAt(x, z);
      // Slopes from the neighbours across the whole grid (one-sided at its
      // edges), so tiles meet without a crease.
      const float dx = (h(x + 1, z) - h(x - 1, z)) /
                       (s * static_cast<float>(std::min(x + 1, n - 1) - std::max(x - 1, 0)));
      const float dz = (h(x, z + 1) - h(x, z - 1)) /
                       (s * static_cast<float>(std::min(z + 1, n - 1) - std::max(z - 1, 0)));
      const glm::vec3 normal = glm::normalize(glm::vec3(-dx, 1.0f, -dz));
      // Texture u runs along +x and v along +z, like makePlane.
      const glm::vec3 tangent = glm::normalize(glm::vec3(1.0f, dx, 0.0f));
      const glm::vec3 bitangent = glm::normalize(glm::vec3(0.0f, dz, 1.0f));
      mesh.vertices.push_back({glm::vec3(p.x, h(x, z), p.y), tint ? tint(p, normal) : color,
                               p / tile, normal, tangent, bitangent});
    }
  mesh.indices.reserve(static_cast<size_t>(wide - 1) * (deep - 1) * 6);
  for (int z = 0; z + 1 < deep; ++z)
    for (int x = 0; x + 1 < wide; ++x) {
      const uint32_t a = static_cast<uint32_t>(z * wide + x), b = a + 1;
      const uint32_t c = a + static_cast<uint32_t>(wide), e = c + 1;
      // Split from a (x, z) to e (x+1, z+1), like Jolt; counter-clockwise
      // seen from above.
      for (uint32_t i : {a, c, e, a, e, b})
        mesh.indices.push_back(i);
    }
  return mesh;
}

std::vector<MeshData> makeTerrainTileParts(const HeightGrid &g, int x0, int z0, int cells,
                                           int kinds, const TerrainKind &kind, float uvTile) {
  std::vector<MeshData> parts(static_cast<size_t>(std::max(kinds, 1)));
  const MeshData whole = makeTerrainTile(g, x0, z0, cells, glm::vec3(1.0f), uvTile);
  if (whole.indices.empty())
    return parts;
  const int n = g.samples;
  const int wide = std::min(x0 + cells, n - 1) - x0 + 1;
  std::vector<std::vector<int>> remap(parts.size(), std::vector<int>(whole.vertices.size(), -1));
  // Two triangles a cell, cells in rows: cell k is triangles 2k and 2k + 1.
  for (size_t t = 0; t < whole.indices.size(); t += 6) {
    const size_t cell = t / 6;
    const int cx = static_cast<int>(cell % static_cast<size_t>(wide - 1));
    const int cz = static_cast<int>(cell / static_cast<size_t>(wide - 1));
    const Vertex &a = whole.vertices[static_cast<size_t>(cz) * wide + cx];
    const Vertex &e = whole.vertices[static_cast<size_t>(cz + 1) * wide + cx + 1];
    const glm::vec2 centre((a.pos.x + e.pos.x) * 0.5f, (a.pos.z + e.pos.z) * 0.5f);
    const int k = std::clamp(kind(centre, glm::normalize(a.normal + e.normal)), 0,
                             static_cast<int>(parts.size()) - 1);
    MeshData &part = parts[static_cast<size_t>(k)];
    for (size_t i = t; i < t + 6; ++i) {
      int &to = remap[static_cast<size_t>(k)][whole.indices[i]];
      if (to < 0) {
        to = static_cast<int>(part.vertices.size());
        part.vertices.push_back(whole.vertices[whole.indices[i]]);
      }
      part.indices.push_back(static_cast<uint32_t>(to));
    }
  }
  return parts;
}
