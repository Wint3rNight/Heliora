#pragma once

#include "PrimitiveMesh.h"

#include <glm/glm.hpp>

#include <functional>
#include <vector>

// A fence along a line on the ground (step F5: the compound's): posts at
// every corner and no further apart than postSpacing, a panel between each
// two, rails along the top, the middle and the foot, and gaps where the
// gates are. Each post stands
// on the ground where it is. No Vulkan or physics, tested like the rest of
// heliora_core.
struct FenceDesc {
  std::vector<glm::vec2> points; // on the ground, x z
  bool closed = true;            // back from the last point to the first
  float height = 2.5f;           // m
  float postSpacing = 3.0f;      // m at most
  float postSize = 0.08f;        // m across
  // Gates: a gap this wide centred where each is (on the nearest side).
  std::vector<glm::vec3> gates; // x z width
  bool operator==(const FenceDesc &) const = default;
};

// A panel between two posts: its middle, half its size along the fence,
// up and across, and its turn about y (radians), for a physics box each.
struct FencePanel {
  glm::vec3 centre{0.0f};
  glm::vec3 halfExtents{0.0f};
  float yaw = 0.0f;
};

struct FenceMeshes {
  MeshData posts;  // posts and rails, solid
  MeshData panels; // the mesh between them, to draw see-through
  std::vector<FencePanel> boxes;
};

FenceMeshes makeFence(const FenceDesc &desc, const std::function<float(glm::vec2)> &groundAt,
                      glm::vec3 postColor, glm::vec3 panelColor);
