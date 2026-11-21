#include "Scatter.h"
#include "TestRunner.h"

#include <cmath>

TEST(scattered_points_keep_their_spacing_fill_the_area_and_repeat_by_seed) {
  const auto everywhere = [](glm::vec2) { return 1.0f; };
  const std::vector<glm::vec2> a =
      scatterPoints(glm::vec2(-50.0f), glm::vec2(50.0f), 4.0f, 3u, everywhere);
  for (size_t i = 0; i < a.size(); ++i) {
    CHECK(a[i].x >= -50.0f && a[i].x <= 50.0f && a[i].y >= -50.0f && a[i].y <= 50.0f);
    for (size_t j = i + 1; j < a.size(); ++j)
      CHECK(glm::length(a[i] - a[j]) >= 4.0f - 1e-4f);
  }
  // Poisson-disk sampling fills about one point per 1.5 to 2 r^2 at most.
  const float perPoint = 100.0f * 100.0f / static_cast<float>(a.size());
  CHECK(perPoint > 1.3f * 16.0f && perPoint < 2.6f * 16.0f);
  CHECK(scatterPoints(glm::vec2(-50.0f), glm::vec2(50.0f), 4.0f, 3u, everywhere) == a);
  CHECK(scatterPoints(glm::vec2(-50.0f), glm::vec2(50.0f), 4.0f, 4u, everywhere) != a);
}

TEST(scattered_points_stay_out_of_where_they_are_not_wanted_and_thin_where_asked) {
  // None in the middle square, half as many in the right half.
  const auto rule = [](glm::vec2 p) {
    if (std::abs(p.x) < 20.0f && std::abs(p.y) < 20.0f)
      return 0.0f;
    return p.x > 0.0f ? 0.5f : 1.0f;
  };
  const std::vector<glm::vec2> pts =
      scatterPoints(glm::vec2(-60.0f), glm::vec2(60.0f), 3.0f, 9u, rule);
  int left = 0, right = 0;
  for (glm::vec2 p : pts) {
    CHECK(!(std::abs(p.x) < 20.0f && std::abs(p.y) < 20.0f));
    if (p.x > 0.0f)
      ++right;
    else
      ++left;
  }
  CHECK(right > 0.35f * left && right < 0.65f * left);
}

TEST(the_forest_keeps_off_the_pads_and_roads_stands_on_the_ground_and_thins_out) {
  TerrainDesc t;
  t.size = 512.0f;
  t.samples = 129;
  t.pads.push_back({glm::vec2(0.0f), glm::vec2(30.0f, 20.0f), 0.0f, 10.0f});
  TerrainRoad road;
  road.points = {glm::vec2(0.0f, -20.0f), glm::vec2(0.0f, -250.0f)};
  road.width = 6.0f;
  t.roads.push_back(road);
  const HeightGrid ground = generateTerrain(t);
  ForestDesc f;
  f.spacing = 5.0f;
  f.reach = 200.0f;
  f.thinFrom = 120.0f;
  f.clearing = 8.0f;
  f.height = glm::vec2(14.0f, 24.0f);
  const std::vector<TreePlace> trees = placeForest(f, t, ground);
  CHECK(trees.size() > 500);
  int near = 0, far = 0;
  for (const TreePlace &tree : trees) {
    const glm::vec2 p(tree.position.x, tree.position.z);
    const float r = glm::length(p);
    CHECK(r <= f.reach + 1e-3f);
    // Off the pad and its clearing, off the road and its.
    const glm::vec2 out = glm::max(glm::abs(p) - glm::vec2(30.0f, 20.0f), glm::vec2(0.0f));
    CHECK(glm::length(out) >= f.clearing - 1e-3f);
    CHECK(!(std::abs(p.x) < 3.0f + f.clearing && p.y < -20.0f && p.y > -250.0f));
    CHECK_NEAR(tree.position.y, ground.heightAt(p.x, p.y), 1e-4);
    CHECK(tree.height >= 14.0f - 1e-3f && tree.height <= 24.0f + 1e-3f);
    // Per square metre, inside the thinning ring and outside it.
    if (r > 60.0f && r < 110.0f)
      ++near;
    else if (r > 130.0f && r < 180.0f)
      ++far;
  }
  const float nearArea = 3.14159f * (110.0f * 110.0f - 60.0f * 60.0f);
  const float farArea = 3.14159f * (180.0f * 180.0f - 130.0f * 130.0f);
  CHECK(far / farArea < 0.7f * (near / nearArea));
}

TEST(foliage_grows_in_patches_off_the_pads_and_roads_on_the_ground) {
  TerrainDesc t;
  t.size = 256.0f;
  t.samples = 65;
  t.pads.push_back({glm::vec2(0.0f), glm::vec2(20.0f, 15.0f), 0.0f, 8.0f});
  const HeightGrid ground = generateTerrain(t);
  FoliageDesc f;
  f.spacing = 1.5f;
  f.reach = 100.0f;
  f.clearing = 1.0f;
  f.scale = glm::vec2(0.8f, 1.2f);
  f.variants = 3;
  f.patchiness = 0.6f;
  const std::vector<FoliagePlace> plants = placeFoliage(f, t, ground);
  CHECK(plants.size() > 1000);
  int used[3] = {0, 0, 0};
  for (const FoliagePlace &p : plants) {
    const glm::vec2 at(p.position.x, p.position.z);
    CHECK(glm::length(at) <= f.reach + 1e-3f);
    const glm::vec2 out = glm::max(glm::abs(at) - glm::vec2(20.0f, 15.0f), glm::vec2(0.0f));
    CHECK(glm::length(out) >= f.clearing - 1e-3f);
    CHECK_NEAR(p.position.y, ground.heightAt(at.x, at.y), 1e-4);
    CHECK(p.scale >= 0.8f - 1e-4f && p.scale <= 1.2f + 1e-4f);
    CHECK(p.variant >= 0 && p.variant < 3);
    ++used[p.variant];
  }
  CHECK(used[0] > 0 && used[1] > 0 && used[2] > 0);
  // Patchy: far fewer than an even spread would give.
  const float even = 3.14159f * 100.0f * 100.0f / (1.7f * 1.5f * 1.5f);
  CHECK(static_cast<float>(plants.size()) < 0.85f * even);
}
