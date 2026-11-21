#include "Fence.h"

#include <algorithm>
#include <cmath>

namespace {

// Adds mesh to into, turned about y by yaw and moved to at.
void append(MeshData &into, const MeshData &mesh, glm::vec3 at, float yaw) {
  const float c = std::cos(yaw), s = std::sin(yaw);
  const auto turn = [&](glm::vec3 v) { return glm::vec3(c * v.x + s * v.z, v.y, -s * v.x + c * v.z); };
  const uint32_t first = static_cast<uint32_t>(into.vertices.size());
  for (Vertex v : mesh.vertices) {
    v.pos = turn(v.pos) + at;
    v.normal = turn(v.normal);
    v.tangent = turn(v.tangent);
    v.bitangent = turn(v.bitangent);
    into.vertices.push_back(v);
  }
  for (uint32_t i : mesh.indices)
    into.indices.push_back(first + i);
}

// A quad from (a, ground a) to (b, ground b), height tall, facing `facing`
// (unit, flat); texture u along it a repeat a metre.
void addPanel(MeshData &into, glm::vec3 a, glm::vec3 b, float height, glm::vec3 facing,
              glm::vec3 color) {
  const glm::vec3 up(0.0f, height, 0.0f);
  const glm::vec3 along = glm::normalize(b - a);
  const float length = glm::length(glm::vec2(b.x - a.x, b.z - a.z));
  const uint32_t first = static_cast<uint32_t>(into.vertices.size());
  const glm::vec3 corners[4] = {a, b, b + up, a + up};
  const glm::vec2 uvs[4] = {{0.0f, height}, {length, height}, {length, 0.0f}, {0.0f, 0.0f}};
  for (int i = 0; i < 4; ++i)
    into.vertices.push_back({corners[i], color, uvs[i], facing, along, glm::vec3(0, -1, 0)});
  // Counter-clockwise seen from the side it faces.
  const bool flip = glm::dot(glm::cross(b - a, up), facing) < 0.0f;
  const uint32_t order[6] = {0, 1, 2, 0, 2, 3};
  for (int i = 0; i < 6; ++i)
    into.indices.push_back(first + order[flip ? 5 - i : i]);
}

} // namespace

FenceMeshes makeFence(const FenceDesc &d, const std::function<float(glm::vec2)> &groundAt,
                      glm::vec3 postColor, glm::vec3 panelColor) {
  FenceMeshes out;
  const size_t n = d.points.size();
  if (n < 2)
    return out;
  const size_t edges = d.closed ? n : n - 1;
  // Each gate goes on the side nearest it.
  std::vector<std::vector<glm::vec2>> gaps(edges); // along each side, from, to (m)
  for (const glm::vec3 &gate : d.gates) {
    const glm::vec2 g(gate.x, gate.y);
    size_t best = 0;
    float bestDistance = 1e30f, bestT = 0.0f;
    for (size_t e = 0; e < edges; ++e) {
      const glm::vec2 a = d.points[e], b = d.points[(e + 1) % n];
      const float length = glm::length(b - a);
      if (length < 1e-4f)
        continue;
      const glm::vec2 u = (b - a) / length;
      const float t = std::clamp(glm::dot(g - a, u), 0.0f, length);
      if (const float dist = glm::length(a + u * t - g); dist < bestDistance) {
        bestDistance = dist;
        best = e;
        bestT = t;
      }
    }
    gaps[best].emplace_back(bestT - gate.z * 0.5f, bestT + gate.z * 0.5f);
  }
  const MeshData post = makeBox(glm::vec3(d.postSize, d.height + 0.1f, d.postSize), postColor);
  const float spacing = std::max(d.postSpacing, 0.25f);
  for (size_t e = 0; e < edges; ++e) {
    const glm::vec2 a = d.points[e], b = d.points[(e + 1) % n];
    const float length = glm::length(b - a);
    if (length < 1e-4f)
      continue;
    const glm::vec2 u = (b - a) / length;
    const float yaw = std::atan2(-u.y, u.x);
    const glm::vec3 facing(-u.y, 0.0f, u.x);
    // The side less its gaps, in runs.
    std::vector<glm::vec2> runs{{0.0f, length}};
    for (const glm::vec2 gap : gaps[e]) {
      std::vector<glm::vec2> next;
      for (const glm::vec2 run : runs) {
        if (gap.y <= run.x || gap.x >= run.y) {
          next.push_back(run);
          continue;
        }
        if (gap.x > run.x)
          next.emplace_back(run.x, gap.x);
        if (gap.y < run.y)
          next.emplace_back(gap.y, run.y);
      }
      runs = std::move(next);
    }
    for (const glm::vec2 run : runs) {
      const float runLength = run.y - run.x;
      if (runLength < 0.05f)
        continue;
      const int panels = std::max(1, static_cast<int>(std::ceil(runLength / spacing - 1e-4f)));
      const float each = runLength / static_cast<float>(panels);
      for (int k = 0; k <= panels; ++k) {
        const glm::vec2 p = a + u * (run.x + each * static_cast<float>(k));
        const float ground = groundAt(p);
        append(out.posts, post, glm::vec3(p.x, ground + (d.height + 0.1f) * 0.5f, p.y), yaw);
        if (k == panels)
          break;
        const glm::vec2 q = a + u * (run.x + each * static_cast<float>(k + 1));
        const glm::vec3 from(p.x, ground, p.y), to(q.x, groundAt(q), q.y);
        // The mesh between, both ways round so it shows from either side.
        addPanel(out.panels, from, to, d.height, facing, panelColor);
        addPanel(out.panels, from, to, d.height, -facing, panelColor);
        // Rails along the top, the middle and the foot, so the posts read
        // as a fence even with the mesh between them not drawn.
        const glm::vec2 mid = (p + q) * 0.5f;
        const float midGround = groundAt(mid);
        const MeshData rail = makeBox(glm::vec3(each, 0.04f, 0.04f), postColor);
        for (const float up : {d.height - 0.05f, d.height * 0.55f, 0.2f})
          append(out.posts, rail, glm::vec3(mid.x, midGround + up, mid.y), yaw);
        out.boxes.push_back({glm::vec3(mid.x, midGround + d.height * 0.5f, mid.y),
                             glm::vec3(each * 0.5f, d.height * 0.5f, 0.02f), yaw});
      }
    }
  }
  return out;
}
