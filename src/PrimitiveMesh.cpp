#include "PrimitiveMesh.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>

namespace {

// Sphere and capsule detail. 24 x 12 is about 550 triangles for a sphere:
// round enough up close, and the meshoptimizer LODs take over further away.
constexpr int kSegments = 24; // around Y
constexpr int kRings = 12;    // pole to pole, even so a capsule splits in half

// One flat quad: corners at center +- u*halfU +- v*halfV. Counter-clockwise
// seen from the normal side, because cross(u, v) = normal for every caller.
void addQuad(MeshData &mesh, glm::vec3 center, glm::vec3 normal, glm::vec3 u,
             glm::vec3 v, float halfU, float halfV, glm::vec3 color) {
  const uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
  // v runs up the face but texture v runs down (images load top row first),
  // so the bitangent, which follows texture v, is -v.
  const glm::vec2 uvs[4] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
  const float su[4] = {-1, 1, 1, -1};
  const float sv[4] = {-1, -1, 1, 1};
  for (int i = 0; i < 4; ++i)
    mesh.vertices.push_back({center + u * (su[i] * halfU) + v * (sv[i] * halfV),
                             color, uvs[i], normal, u, -v});
  for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u})
    mesh.indices.push_back(first + i);
}

// A grid of rows around the Y axis: row r sits at polar angle theta[r] (0 at
// the top pole) and is shifted by yOffset[r]. A sphere is one offset for every
// row; a capsule repeats the equator row with two offsets, which makes the
// straight band. The seam column is doubled so texture u can wrap 0 to 1.
MeshData makeRows(float radius, const std::vector<float> &theta,
                  const std::vector<float> &yOffset, glm::vec3 color) {
  MeshData mesh;
  const int rows = static_cast<int>(theta.size());
  for (int r = 0; r < rows; ++r) {
    const float st = std::sin(theta[r]), ct = std::cos(theta[r]);
    for (int s = 0; s <= kSegments; ++s) {
      const float phi = glm::two_pi<float>() * s / kSegments;
      const float sp = std::sin(phi), cp = std::cos(phi);
      const glm::vec3 normal(st * cp, ct, -st * sp);
      // Tangent follows texture u (around), bitangent follows texture v
      // (down from the top). Both come from the angles, not from neighbouring
      // vertices, so they stay valid at the poles where rows shrink to a point.
      const glm::vec3 tangent(-sp, 0.0f, -cp);
      const glm::vec3 bitangent(ct * cp, -st, -ct * sp);
      mesh.vertices.push_back({normal * radius + glm::vec3(0, yOffset[r], 0),
                               color,
                               {float(s) / kSegments, float(r) / (rows - 1)},
                               normal, tangent, bitangent});
    }
  }
  const uint32_t stride = kSegments + 1;
  for (int r = 0; r + 1 < rows; ++r) {
    for (int s = 0; s < kSegments; ++s) {
      const uint32_t a = r * stride + s, b = a + 1;
      const uint32_t c = a + stride, d = c + 1;
      // Rows at a pole have zero width, so only one triangle per quad there.
      if (theta[r] > 0.0f)
        for (uint32_t i : {a, c, b})
          mesh.indices.push_back(i);
      if (theta[r + 1] < glm::pi<float>())
        for (uint32_t i : {b, c, d})
          mesh.indices.push_back(i);
    }
  }
  return mesh;
}

} // namespace

MeshData makeBox(glm::vec3 size, glm::vec3 color) {
  const glm::vec3 h = size * 0.5f;
  MeshData mesh;
  mesh.vertices.reserve(24);
  mesh.indices.reserve(36);
  // normal, u; v = cross(normal, u) keeps every face counter-clockwise.
  const glm::vec3 faces[6][2] = {
      {{1, 0, 0}, {0, 0, -1}}, {{-1, 0, 0}, {0, 0, 1}},
      {{0, 1, 0}, {1, 0, 0}},  {{0, -1, 0}, {1, 0, 0}},
      {{0, 0, 1}, {1, 0, 0}},  {{0, 0, -1}, {-1, 0, 0}},
  };
  for (const auto &face : faces) {
    const glm::vec3 n = face[0], u = face[1], v = glm::cross(n, u);
    addQuad(mesh, n * glm::dot(glm::abs(n), h), n, u, v,
            glm::dot(glm::abs(u), h), glm::dot(glm::abs(v), h), color);
  }
  return mesh;
}

MeshData makeSphere(float radius, glm::vec3 color) {
  std::vector<float> theta, yOffset;
  for (int r = 0; r <= kRings; ++r) {
    theta.push_back(glm::pi<float>() * r / kRings);
    yOffset.push_back(0.0f);
  }
  return makeRows(radius, theta, yOffset, color);
}

MeshData makeCapsule(float radius, float height, glm::vec3 color) {
  // The top half-sphere sits halfSegment up, the bottom one halfSegment down,
  // and the equator row appears once for each.
  const float halfSegment = height * 0.5f - radius;
  std::vector<float> theta, yOffset;
  for (int r = 0; r <= kRings / 2; ++r) {
    theta.push_back(glm::pi<float>() * r / kRings);
    yOffset.push_back(halfSegment);
  }
  for (int r = kRings / 2; r <= kRings; ++r) {
    theta.push_back(glm::pi<float>() * r / kRings);
    yOffset.push_back(-halfSegment);
  }
  return makeRows(radius, theta, yOffset, color);
}

MeshData makePlane(float sizeX, float sizeZ, glm::vec3 color) {
  MeshData mesh;
  addQuad(mesh, glm::vec3(0.0f), glm::vec3(0, 1, 0), glm::vec3(1, 0, 0),
          glm::vec3(0, 0, -1), sizeX * 0.5f, sizeZ * 0.5f, color);
  return mesh;
}

MeshData makePine(const PineDesc &d) {
  MeshData mesh;
  const int sides = std::max(d.sides, 3);
  const auto ring = [&](int s) {
    const float a = glm::two_pi<float>() * static_cast<float>(s) / static_cast<float>(sides);
    return glm::vec2(std::cos(a), -std::sin(a)); // counter-clockwise seen from above
  };
  const auto vertex = [&](glm::vec3 p, glm::vec3 n, glm::vec3 color, glm::vec2 uv) {
    const glm::vec3 nn = glm::normalize(n);
    glm::vec3 t = glm::cross(glm::vec3(0, 1, 0), nn);
    t = glm::length(t) > 1e-4f ? glm::normalize(t) : glm::vec3(1, 0, 0);
    mesh.vertices.push_back({p, color, uv, nn, t, glm::normalize(glm::cross(nn, t))});
    return static_cast<uint32_t>(mesh.vertices.size() - 1);
  };
  // The trunk: a tapering tube to just under the top, smooth sided.
  const float trunkTop = d.height * 0.97f;
  const uint32_t trunk = static_cast<uint32_t>(mesh.vertices.size());
  for (int s = 0; s <= sides; ++s) {
    const glm::vec2 r = ring(s % sides);
    const float u = static_cast<float>(s) / static_cast<float>(sides);
    vertex(glm::vec3(r.x, 0.0f, r.y) * d.trunkRadius, glm::vec3(r.x, 0.0f, r.y), d.bark, {u, 1.0f});
    vertex(glm::vec3(r.x * d.trunkRadius * 0.15f, trunkTop, r.y * d.trunkRadius * 0.15f),
           glm::vec3(r.x, 0.0f, r.y), d.bark, {u, 0.0f});
  }
  for (int s = 0; s < sides; ++s) {
    const uint32_t a = trunk + 2 * s, b = a + 2;
    for (uint32_t i : {a, b, a + 1, b, b + 1, a + 1})
      mesh.indices.push_back(i);
  }
  // The tiers, bottom to top, each overlapping the next; the needles darken
  // a little toward the bottom, where less light gets in.
  const int tiers = std::max(d.tiers, 1);
  const float crownFrom = d.height * std::clamp(d.crownBase, 0.0f, 0.9f);
  const float step = (d.height - crownFrom) / static_cast<float>(tiers);
  for (int k = 0; k < tiers; ++k) {
    const float t = static_cast<float>(k) / static_cast<float>(tiers);
    const float base = crownFrom + step * static_cast<float>(k);
    const float top = k == tiers - 1 ? d.height : std::min(base + step * 1.9f, d.height);
    const float radius = d.crownRadius * (1.0f - 0.8f * t);
    const float droop = std::min(0.35f * step, radius * 0.3f); // the underside's middle sits this far up
    const glm::vec3 color = d.needles * (0.8f + 0.35f * t);
    const float slope = radius / std::max(top - base, 1e-3f);
    const uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
    // The cone: a ring at the base and a tip per side (so each side keeps
    // its own normal at the tip).
    for (int s = 0; s <= sides; ++s) {
      const glm::vec2 r = ring(s % sides);
      const glm::vec3 n(r.x, slope, r.y);
      const float u = static_cast<float>(s) / static_cast<float>(sides);
      vertex(glm::vec3(r.x * radius, base, r.y * radius), n, color, {u, 1.0f});
      vertex(glm::vec3(0.0f, top, 0.0f), n, color, {u, 0.0f});
    }
    for (int s = 0; s < sides; ++s) {
      const uint32_t a = first + 2 * s, b = a + 2;
      for (uint32_t i : {a, b, a + 1})
        mesh.indices.push_back(i);
    }
    // The underside: from the rim up to a point over the trunk, facing down.
    const uint32_t under = static_cast<uint32_t>(mesh.vertices.size());
    const glm::vec3 darker = color * 0.6f;
    for (int s = 0; s < sides; ++s) {
      const glm::vec2 r = ring(s);
      vertex(glm::vec3(r.x * radius, base, r.y * radius), glm::vec3(r.x * 0.3f, -1.0f, r.y * 0.3f),
             darker, {0.0f, 0.0f});
    }
    const uint32_t middle = vertex(glm::vec3(0.0f, base + droop, 0.0f), glm::vec3(0, -1, 0), darker,
                                   {0.0f, 0.0f});
    for (int s = 0; s < sides; ++s) {
      const uint32_t a = under + s, b = under + (s + 1) % sides;
      for (uint32_t i : {a, middle, b})
        mesh.indices.push_back(i);
    }
  }
  return mesh;
}
