#include "Fence.h"
#include "TestRunner.h"

#include <cmath>

namespace {

float slope(glm::vec2 p) { return 0.1f * p.x; } // rising along +x

} // namespace

TEST(a_fence_goes_round_with_posts_close_enough_and_panels_between) {
  FenceDesc d;
  d.points = {{-10, -5}, {10, -5}, {10, 5}, {-10, 5}};
  d.postSpacing = 3.0f;
  const FenceMeshes f = makeFence(d, slope, glm::vec3(0.3f), glm::vec3(0.5f));
  // 60 m round at 3 m at most: 20 m sides in 7 panels, 10 m sides in 4.
  CHECK(f.boxes.size() == 2 * 7 + 2 * 4);
  for (const FencePanel &b : f.boxes) {
    CHECK(2.0f * b.halfExtents.x <= 3.0f + 1e-4f);
    CHECK_NEAR(2.0f * b.halfExtents.y, d.height, 1e-4);
    // Standing on the ground where it is.
    CHECK_NEAR(b.centre.y - b.halfExtents.y, slope(glm::vec2(b.centre.x, b.centre.z)), 0.16);
  }
  CHECK(!f.posts.vertices.empty() && !f.panels.vertices.empty());
}

TEST(a_gate_leaves_a_gap_as_wide_as_asked) {
  FenceDesc d;
  d.points = {{-10, -5}, {10, -5}, {10, 5}, {-10, 5}};
  d.gates = {glm::vec3(0.0f, -5.0f, 4.0f)}; // in the middle of the south side
  const FenceMeshes f = makeFence(d, [](glm::vec2) { return 0.0f; }, glm::vec3(0.3f), glm::vec3(0.5f));
  for (const FencePanel &b : f.boxes) {
    if (std::abs(b.centre.z + 5.0f) > 0.01f)
      continue;
    // Nothing of a south panel reaches into the gap.
    CHECK(std::abs(b.centre.x) - b.halfExtents.x >= 2.0f - 1e-4f);
  }
  // Panels still run up to both sides of it.
  bool left = false, right = false;
  for (const FencePanel &b : f.boxes)
    if (std::abs(b.centre.z + 5.0f) < 0.01f) {
      left = left || std::abs(b.centre.x + b.halfExtents.x + 2.0f) < 1e-3f;
      right = right || std::abs(b.centre.x - b.halfExtents.x - 2.0f) < 1e-3f;
    }
  CHECK(left && right);
}
