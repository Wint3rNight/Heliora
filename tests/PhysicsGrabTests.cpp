#include "PhysicsGrab.h"
#include "TestRunner.h"

#include <cmath>
#include <optional>
#include <vector>

namespace {

constexpr float kDt = 1.0f / 60.0f;
const glm::vec3 kGravity(0.0f, -9.81f, 0.0f);

// A held point mass over `seconds`, stepped the way Jolt steps a body: the
// velocity the hold sets, then gravity, then the move. Returns how far it
// ever went past the target along the way it came from, and when it first
// got within `near` of it (or -1).
struct Held {
  glm::vec3 position{0.0f};
  glm::vec3 velocity{0.0f};
  float overshoot = 0.0f;
  float reached = -1.0f;
  float fastest = 0.0f;
};
Held holdFor(glm::vec3 start, glm::vec3 target, float mass, float seconds, float near = 0.1f) {
  const GrabTuning t;
  Held h;
  h.position = start;
  const glm::vec3 way = glm::normalize(target - start);
  for (int i = 0; i * kDt < seconds; ++i) {
    h.velocity = holdVelocity(h.position, h.velocity, target, mass, kGravity, kDt, t);
    h.velocity += kGravity * kDt;
    h.position += h.velocity * kDt;
    h.overshoot = std::max(h.overshoot, glm::dot(h.position - target, way));
    h.fastest = std::max(h.fastest, glm::length(h.velocity));
    if (h.reached < 0.0f && glm::distance(h.position, target) < near)
      h.reached = (i + 1) * kDt;
  }
  return h;
}

// A point swept among walls, each a point on it and the way it faces.
struct Wall {
  glm::vec3 on, facing;
};
HoldSweep sweepAmong(std::vector<Wall> walls) {
  return [walls](glm::vec3 start, glm::vec3 move) {
    std::optional<HoldContact> first;
    for (const Wall &w : walls) {
      const float gap = glm::dot(start - w.on, w.facing);
      const float closing = -glm::dot(move, w.facing);
      if (closing <= 1e-6f || gap < -1e-4f)
        continue; // along it, away from it, or behind it
      const float f = std::max(0.0f, gap) / closing;
      if (f <= 1.0f && (!first || f < first->fraction))
        first = HoldContact{f, w.facing};
    }
    return first;
  };
}

} // namespace

TEST(heavy_things_slow_down_by_the_root_of_their_mass) {
  CHECK_NEAR(heavySlowdown(100.0f, 300.0f), 1.0, 1e-6);
  CHECK_NEAR(heavySlowdown(300.0f, 300.0f), 1.0, 1e-6);
  CHECK_NEAR(heavySlowdown(1200.0f, 300.0f), 0.5, 1e-6);
}


TEST(the_hold_point_is_past_the_character_along_the_aim_and_raised) {
  const glm::vec3 p = holdPoint({0, 2, 5}, {0, 0, -1}, 3.0f, 4.0f, 0.5f);
  CHECK_NEAR(glm::distance(p, glm::vec3(0, 2.5f, -2)), 0.0, 1e-5);
}


TEST(a_held_thing_stops_at_what_is_in_its_way_and_slides_along_it) {
  const glm::vec3 at(0, 1, 0), hold(2, 1, -4);
  const Wall ahead{{0, 0, -2}, {0, 0, 1}};
  CHECK_NEAR(glm::distance(slideHoldPoint(at, hold, sweepAmong({})), hold), 0.0, 1e-5);
  // A wall halfway: it gets there, then the rest of the way across, not in.
  CHECK_NEAR(glm::distance(slideHoldPoint(at, hold, sweepAmong({ahead})), glm::vec3(2, 1, -2)), 0.0, 1e-4);
  // Already against it.
  CHECK_NEAR(glm::distance(slideHoldPoint({0, 1, -2}, {2, 1, -4}, sweepAmong({ahead})),
                           glm::vec3(2, 1, -2)),
             0.0, 1e-4);
}

TEST(a_held_thing_pulled_into_a_corner_stays_in_it) {
  const Wall ahead{{0, 0, -2}, {0, 0, 1}}, side{{1, 0, 0}, {-1, 0, 0}};
  // It meets the side first, slides along it, then meets the wall ahead: not
  // through either.
  const glm::vec3 p = slideHoldPoint({0, 1, 0}, {3, 1, -4}, sweepAmong({ahead, side}));
  CHECK_NEAR(glm::distance(p, glm::vec3(1, 1, -2)), 0.0, 1e-4);
}

TEST(a_held_thing_reaches_its_point_without_going_past_it) {
  const Held h = holdFor({0, 0, 0}, {0, 1.5f, -4}, 50.0f, 2.0f);
  CHECK(h.reached > 0.0f);
  CHECK(h.overshoot < 0.02f);
  CHECK(glm::distance(h.position, glm::vec3(0, 1.5f, -4)) < 0.01f);
}

TEST(a_heavy_thing_gets_there_slower_than_a_light_one) {
  const Held light = holdFor({0, 0, 0}, {0, 1.5f, -4}, 50.0f, 4.0f);
  const Held heavy = holdFor({0, 0, 0}, {0, 1.5f, -4}, 2000.0f, 4.0f);
  CHECK(light.reached > 0.0f && heavy.reached > 0.0f);
  CHECK(heavy.reached > 1.5f * light.reached);
  CHECK(heavy.overshoot < 0.02f); // slower, not floppier
}

TEST(a_held_thing_hangs_still_against_gravity) {
  const Held h = holdFor({1, 2, 3}, {1, 2, 3.0001f}, 500.0f, 3.0f);
  CHECK(glm::distance(h.position, glm::vec3(1, 2, 3)) < 0.005f);
}

TEST(a_held_thing_is_no_faster_than_its_cap) {
  const GrabTuning t;
  const Held light = holdFor({0, 0, 0}, {0, 0, -100}, 50.0f, 1.0f);
  CHECK(light.fastest <= t.holdSpeed + 1e-3f);
  CHECK(light.fastest > 0.9f * t.holdSpeed);
  const Held heavy = holdFor({0, 0, 0}, {0, 0, -100}, 1200.0f, 2.0f);
  CHECK(heavy.fastest <= 0.5f * t.holdSpeed + 1e-3f);
}

TEST(a_held_things_spin_eases_to_a_slow_tumble) {
  const GrabTuning t;
  glm::vec3 spin(5.0f, 0.0f, 0.0f);
  for (int i = 0; i < 180; ++i)
    spin = holdSpin(spin, {0, 1, 0}, kDt, t);
  CHECK_NEAR(glm::distance(spin, glm::vec3(0, t.tumble, 0)), 0.0, 0.02);
}

TEST(heavier_things_are_thrown_slower) {
  const GrabTuning t;
  CHECK_NEAR(throwSpeed(25.0f, t), t.throwSpeed, 1e-4);         // a crate, full speed
  CHECK_NEAR(throwSpeed(100.0f, t), 0.5 * t.throwSpeed, 1e-4);  // a stone piece: one heavy ball's hit
  CHECK_NEAR(throwSpeed(400.0f, t), 0.25 * t.throwSpeed, 1e-4);
}

