#include "BrdfLut.h"
#include "TestRunner.h"

TEST(a_mirror_reflects_everything_and_edge_on_surfaces_reflect_more) {
  const glm::vec2 facing = integrateBrdf(0.95f, 0.05f);
  CHECK_NEAR(facing.x, 1.0, 0.01);
  CHECK_NEAR(facing.y, 0.0, 0.01);
  const glm::vec2 edgeOn = integrateBrdf(0.1f, 0.05f);
  CHECK(edgeOn.y > 0.5f);
}

TEST(no_surface_reflects_more_light_than_it_gets) {
  for (float roughness = 0.05f; roughness <= 1.0f; roughness += 0.05f)
    for (float nDotV = 0.05f; nDotV <= 1.0f; nDotV += 0.05f) {
      const glm::vec2 v = integrateBrdf(nDotV, roughness);
      CHECK(v.x >= 0.0f && v.y >= 0.0f && v.x + v.y <= 1.01f);
    }
}

// The table the engine used to load was upside down, so rough leaves and
// stone seen edge-on reflected the sky like polished ones.
TEST(the_table_keeps_smooth_at_the_top_and_rough_at_the_bottom) {
  constexpr uint32_t size = 32;
  const std::vector<uint8_t> pixels = bakeBrdfLut(size);
  CHECK(pixels.size() == size * size * 4);
  const auto edgeOnBias = [&](uint32_t row) { return pixels[(row * size + 2) * 4 + 1]; };
  CHECK(edgeOnBias(2) > 100);
  CHECK(edgeOnBias(size - 3) < 20);
}
