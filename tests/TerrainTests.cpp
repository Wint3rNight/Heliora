#include "Terrain.h"
#include "TestRunner.h"

#include <cmath>

namespace {

// Rolling hills only: no bowl, no pads, no roads.
TerrainDesc hills(uint32_t seed = 7) {
  TerrainDesc d;
  d.size = 256.0f;
  d.samples = 129;
  d.seed = seed;
  d.hills = 10.0f;
  d.hillWidth = 80.0f;
  d.ridgeHeight = 0.0f;
  return d;
}

} // namespace

TEST(the_grid_samples_heights_between_its_points_and_holds_its_edges) {
  HeightGrid g;
  g.samples = 3;
  g.size = 2.0f; // points at -1, 0, 1 on each axis
  g.heights = {0, 0, 0,  //
               0, 4, 0,  //
               0, 0, 8};
  CHECK_NEAR(g.spacing(), 1.0, 1e-6);
  CHECK_NEAR(g.heightAt(0.0f, 0.0f), 4.0, 1e-5);
  CHECK_NEAR(g.heightAt(0.5f, 0.0f), 2.0, 1e-5);
  CHECK_NEAR(g.heightAt(0.5f, 0.5f), (4.0 + 0 + 0 + 8) / 4.0, 1e-5);
  CHECK_NEAR(g.heightAt(5.0f, 5.0f), 8.0, 1e-5); // past the edge: the edge
  CHECK_NEAR(g.heightAt(-5.0f, -5.0f), 0.0, 1e-5);
}

TEST(the_normal_leans_away_from_the_slope) {
  HeightGrid g;
  g.samples = 5;
  g.size = 4.0f;
  g.heights.resize(25);
  for (int z = 0; z < 5; ++z)
    for (int x = 0; x < 5; ++x)
      g.heights[z * 5 + x] = static_cast<float>(x); // rising 1 m a metre along +x
  const glm::vec3 n = g.normalAt(0.0f, 0.0f);
  CHECK_NEAR(glm::length(n), 1.0, 1e-5);
  CHECK_NEAR(n.x, -std::sqrt(0.5), 1e-4);
  CHECK_NEAR(n.y, std::sqrt(0.5), 1e-4);
  CHECK_NEAR(n.z, 0.0, 1e-5);
}

TEST(the_same_seed_makes_the_same_land_and_another_seed_another) {
  const HeightGrid a = generateTerrain(hills(7));
  const HeightGrid b = generateTerrain(hills(7));
  const HeightGrid c = generateTerrain(hills(8));
  CHECK(a.heights == b.heights);
  CHECK(a.heights != c.heights);
  CHECK(a.samples == 129 && a.heights.size() == 129u * 129u);
  // Hills about as high as asked: some ups and downs, nothing wild.
  float lo = 1e9f, hi = -1e9f;
  for (float h : a.heights) {
    lo = std::min(lo, h);
    hi = std::max(hi, h);
  }
  CHECK(hi - lo > 3.0f && hi - lo < 4.0f * 10.0f);
}

TEST(the_land_rises_to_ridges_outside_the_bowl) {
  TerrainDesc d = hills();
  d.size = 1024.0f;
  d.samples = 257;
  d.bowlRadius = 150.0f;
  d.ridgeWidth = 200.0f;
  d.ridgeHeight = 60.0f;
  const HeightGrid g = generateTerrain(d);
  float inside = 0.0f, outside = 0.0f;
  int nIn = 0, nOut = 0;
  for (int z = 0; z < g.samples; ++z)
    for (int x = 0; x < g.samples; ++x) {
      const glm::vec2 p = g.pointAt(x, z);
      const float r = glm::length(p);
      if (r < d.bowlRadius) {
        inside += g.heights[z * g.samples + x];
        ++nIn;
      } else if (r > d.bowlRadius + d.ridgeWidth && r < 500.0f) {
        outside += g.heights[z * g.samples + x];
        ++nOut;
      }
    }
  CHECK(outside / nOut - inside / nIn > 0.5f * d.ridgeHeight);
}

TEST(a_pad_is_flat_at_its_height_and_blends_into_the_land_around) {
  TerrainDesc d = hills();
  const HeightGrid bare = generateTerrain(d);
  d.pads.push_back({glm::vec2(10.0f, -5.0f), glm::vec2(20.0f, 12.0f), 3.0f, 15.0f});
  const HeightGrid g = generateTerrain(d);
  // Inside: flat at its height.
  for (float x = -9.0f; x <= 29.0f; x += 4.0f)
    for (float z = -16.0f; z <= 6.0f; z += 4.0f)
      CHECK_NEAR(g.heightAt(x, z), 3.0, 1e-3);
  // Past its blend: the land as it was.
  CHECK_NEAR(g.heightAt(10.0f, 30.0f), bare.heightAt(10.0f, 30.0f), 1e-3);
  CHECK_NEAR(g.heightAt(-40.0f, -5.0f), bare.heightAt(-40.0f, -5.0f), 1e-3);
}

TEST(a_road_is_level_across_and_follows_the_land_along) {
  TerrainDesc d = hills();
  const HeightGrid bare = generateTerrain(d);
  TerrainRoad road;
  road.points = {glm::vec2(-100.0f, 0.0f), glm::vec2(100.0f, 0.0f)};
  road.width = 6.0f;
  road.blend = 8.0f;
  road.sink = 0.2f;
  d.roads.push_back(road);
  const HeightGrid g = generateTerrain(d);
  for (float x = -60.0f; x <= 60.0f; x += 15.0f) {
    // Level across: the same height from one side to the other, its
    // middle's land a little sunk.
    const float middle = g.heightAt(x, 0.0f);
    CHECK_NEAR(g.heightAt(x, -2.5f), middle, 0.05);
    CHECK_NEAR(g.heightAt(x, 2.5f), middle, 0.05);
    CHECK_NEAR(middle, bare.heightAt(x, 0.0f) - road.sink, 0.15);
    // Away from it: the land as it was.
    CHECK_NEAR(g.heightAt(x, 30.0f), bare.heightAt(x, 30.0f), 1e-3);
  }
}

TEST(the_terrain_mesh_has_a_vertex_per_sample_facing_up_on_its_heights) {
  const HeightGrid g = generateTerrain(hills());
  const MeshData m = makeTerrainMesh(g, glm::vec3(1.0f), 4.0f);
  CHECK(m.vertices.size() == static_cast<size_t>(g.samples) * g.samples);
  CHECK(m.indices.size() == static_cast<size_t>(g.samples - 1) * (g.samples - 1) * 6);
  const Vertex &v = m.vertices[40 * g.samples + 70];
  const glm::vec2 p = g.pointAt(70, 40);
  CHECK_NEAR(v.pos.x, p.x, 1e-4);
  CHECK_NEAR(v.pos.z, p.y, 1e-4);
  CHECK_NEAR(v.pos.y, g.heights[40 * g.samples + 70], 1e-5);
  CHECK(v.normal.y > 0.3f);
  CHECK_NEAR(v.tex.x, v.pos.x / 4.0f, 1e-4); // tiled by the world, 4 m a repeat
  // Counter-clockwise seen from above: every triangle faces up.
  for (size_t i = 0; i < m.indices.size(); i += 6 * 97) {
    const glm::vec3 a = m.vertices[m.indices[i]].pos, b = m.vertices[m.indices[i + 1]].pos,
                    c = m.vertices[m.indices[i + 2]].pos;
    CHECK(glm::cross(b - a, c - a).y > 0.0f);
  }
}

TEST(terrain_tiles_cover_their_part_of_the_grid_and_meet_their_neighbours) {
  const HeightGrid g = generateTerrain(hills());
  // 128 cells a side: tiles of 32 cells, the last one at 96.
  const MeshData a = makeTerrainTile(g, 0, 0, 32, glm::vec3(1.0f), 4.0f);
  const MeshData b = makeTerrainTile(g, 32, 0, 32, glm::vec3(1.0f), 4.0f);
  const MeshData last = makeTerrainTile(g, 96, 96, 32, glm::vec3(1.0f), 4.0f);
  CHECK(a.vertices.size() == 33u * 33u && a.indices.size() == 32u * 32u * 6u);
  CHECK(last.vertices.size() == 33u * 33u);
  // a's right edge is b's left edge, point for point and normal for normal.
  for (int z = 0; z <= 32; ++z) {
    const Vertex &ra = a.vertices[z * 33 + 32], &lb = b.vertices[z * 33];
    CHECK(glm::length(ra.pos - lb.pos) < 1e-5f);
    CHECK(glm::length(ra.normal - lb.normal) < 1e-5f);
  }
  // The tint sees each point and its normal.
  const MeshData tinted = makeTerrainTile(g, 0, 0, 8, glm::vec3(1.0f), 4.0f,
                                          [](glm::vec2 p, glm::vec3 n) {
                                            return glm::vec3(p.x > -124.0f ? 1.0f : 0.0f, n.y, 0.0f);
                                          });
  CHECK(tinted.vertices[0].col.x == 0.0f && tinted.vertices[3].col.x == 1.0f);
  CHECK_NEAR(tinted.vertices[5].col.y, tinted.vertices[5].normal.y, 1e-6);
}

TEST(each_cell_is_split_corner_to_corner_the_way_the_physics_splits_it) {
  // Jolt's height field splits a cell from (x, z) to (x+1, z+1); the drawn
  // ground must too, or feet float or sink where the two differ.
  HeightGrid g;
  g.samples = 2;
  g.size = 1.0f;
  g.heights = {0.0f, 0.0f, 0.0f, 1.0f}; // only the (1, 1) corner up
  const MeshData m = makeTerrainMesh(g, glm::vec3(1.0f), 1.0f);
  CHECK(m.indices.size() == 6);
  // Both triangles hold the (0, 0) and (1, 1) corners.
  for (int t = 0; t < 2; ++t) {
    bool has00 = false, has11 = false;
    for (int k = 0; k < 3; ++k) {
      const uint32_t i = m.indices[t * 3 + k];
      has00 = has00 || i == 0;
      has11 = has11 || i == 3;
    }
    CHECK(has00 && has11);
  }
}

TEST(a_tile_splits_into_parts_by_what_each_cell_is) {
  const HeightGrid g = generateTerrain(hills());
  // Cells west of x = -120 are the second kind, the rest the first.
  const auto kind = [](glm::vec2 centre, glm::vec3) { return centre.x < -120.0f ? 1 : 0; };
  const std::vector<MeshData> parts = makeTerrainTileParts(g, 0, 0, 16, 3, kind, 4.0f);
  CHECK(parts.size() == 3);
  // Points at -128, -126, ...: cells centred west of -120 are the first four columns.
  CHECK(parts[1].indices.size() == 16u * 4u * 6u);
  CHECK(parts[0].indices.size() == 16u * 12u * 6u);
  CHECK(parts[2].indices.empty() && parts[2].vertices.empty());
  // Each part keeps only the points its cells use.
  CHECK(parts[1].vertices.size() == 17u * 5u);
  for (const MeshData &part : parts)
    for (uint32_t i : part.indices)
      CHECK(i < part.vertices.size());
}
