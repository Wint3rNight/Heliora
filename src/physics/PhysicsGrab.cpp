#include "PhysicsGrab.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr float kSpinEase = 3.0f; // 1/s, a held body's spin toward its tumble
constexpr int kSlides = 3;

} // namespace

float heavySlowdown(float mass, float from) {
  return mass <= from ? 1.0f : std::sqrt(from / mass);
}

glm::vec3 holdPoint(glm::vec3 camera, glm::vec3 aim, float characterDistance, float distance,
                    float raise) {
  return camera + aim * (characterDistance + distance) + glm::vec3(0.0f, raise, 0.0f);
}

glm::vec3 slideHoldPoint(glm::vec3 from, glm::vec3 target, const HoldSweep &sweep) {
  glm::vec3 at = from, move = target - from;
  for (int i = 0; i < kSlides; ++i) {
    if (glm::length(move) < 1e-5f)
      return at;
    const std::optional<HoldContact> hit = sweep(at, move);
    if (!hit)
      return at + move;
    at += move * hit->fraction;
    move *= 1.0f - hit->fraction;
    if (const float into = glm::dot(move, hit->normal); into < 0.0f)
      move -= hit->normal * into;
  }
  return at; // still meeting things: no further
}

glm::vec3 holdVelocity(glm::vec3 position, glm::vec3 velocity, glm::vec3 target, float mass,
                       glm::vec3 gravity, float dt, const GrabTuning &t) {
  const float slow = heavySlowdown(mass, t.holdHeavy);
  glm::vec3 want = (target - position) * (slow / t.holdLag);
  const float cap = t.holdSpeed * slow;
  const float speed = glm::length(want);
  if (speed > cap)
    want *= cap / speed;
  const float blend = 1.0f - std::exp(-t.holdResponse * slow * dt);
  return velocity + (want - velocity) * blend - gravity * dt;
}

glm::vec3 holdSpin(glm::vec3 spin, glm::vec3 axis, float dt, const GrabTuning &t) {
  return glm::mix(spin, axis * t.tumble, 1.0f - std::exp(-kSpinEase * dt));
}

float throwSpeed(float mass, const GrabTuning &t) {
  return t.throwSpeed * heavySlowdown(mass, t.throwHeavy);
}
