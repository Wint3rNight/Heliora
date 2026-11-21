#pragma once

#include <glm/glm.hpp>

#include <functional>
#include <optional>

// The playground's physics gun: take hold of a moving body under the
// crosshair, hold it out in front of the camera, throw it. The maths of
// holding and throwing, no Vulkan and no physics, tested like the rest of
// the physics layer (src/engine/Playground.cpp does the rest).

struct GrabTuning {
  float reach = 30.0f;         // m from the camera: what's further can't be taken
  float heaviest = 2500.0f;    // kg; heavier won't come
  float holdDistance = 4.0f;   // m past the character, along the aim
  float holdNearest = 2.0f;    // m, as close as the wheel brings it
  float holdFarthest = 10.0f;  // m, as far as the wheel pushes it
  float holdRaise = 0.4f;      // m up
  float holdLag = 0.12f;       // s: it closes its distance in about this
  float holdSpeed = 20.0f;     // m/s at most
  float holdResponse = 30.0f;  // 1/s: how quickly its velocity turns to what it wants
  float holdHeavy = 300.0f;    // kg: heavier is slower by (this / mass)^0.5
  float tumble = 0.4f;         // rad/s, its slow turn while held
  float lostDistance = 6.0f;   // m from the hold point, for lostSeconds: let go
  float lostSeconds = 1.0f;
  float throwSpeed = 30.0f;    // m/s
  float throwHeavy = 25.0f;    // kg: heavier is thrown slower by (this / mass)^0.5
};

// How much slower something heavy goes: 1 up to `from` kg, then
// (from / mass)^0.5.
float heavySlowdown(float mass, float from);

// Where a held body is pulled to: from the camera along the aim (unit), past
// the character (characterDistance from the camera) by distance, and raised.
glm::vec3 holdPoint(glm::vec3 camera, glm::vec3 aim, float characterDistance, float distance,
                    float raise);

// What a held body swept from `start` by `move` runs into: how far along it
// gets (0 to 1) and the way the surface faces (unit).
struct HoldContact {
  float fraction = 1.0f;
  glm::vec3 normal{0.0f, 1.0f, 0.0f};
};
using HoldSweep = std::function<std::optional<HoldContact>(glm::vec3 start, glm::vec3 move)>;
// Where a held body at `from` is pulled to, with what doesn't move in its
// way: as far toward `target` as it goes, then along what it meets for the
// rest, swept again each time (a corner has two walls). Without it a hold
// point behind a wall rams what's held into the wall every step.
glm::vec3 slideHoldPoint(glm::vec3 from, glm::vec3 target, const HoldSweep &sweep);

// The velocity to give a held body before a physics step of dt: toward
// target, no faster than its cap, heavier things slower, with the step's
// gravity taken back off so it floats. Its spin eased toward a slow tumble
// about axis (unit).
glm::vec3 holdVelocity(glm::vec3 position, glm::vec3 velocity, glm::vec3 target, float mass,
                       glm::vec3 gravity, float dt, const GrabTuning &t);
glm::vec3 holdSpin(glm::vec3 spin, glm::vec3 axis, float dt, const GrabTuning &t);

// How fast a body of this mass is thrown.
float throwSpeed(float mass, const GrabTuning &t);
