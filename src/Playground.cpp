// The playground's tools: the physics gun (hold the aim to take hold of a
// moving body under the crosshair, the left mouse throws it, the wheel
// brings it in or pushes it out) and G for a blast where the crosshair is.
// They're there to poke the physics and the destruction, not a game. The
// maths is PhysicsGrab.h's.

#include "VulkanRenderer.h"

#include "Blast.h"

#include <glm/gtc/constants.hpp>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <cmath>

namespace {

constexpr float kWheelStep = 0.5f; // m a wheel notch moves what's held
// G's blast: an M112 block of C-4 without a case (Blast.h), so it pushes and
// breaks but throws no fragments.
constexpr float kBlastReach = 60.0f; // m: past this the crosshair has nothing to put it on

// A number from 0 to 1 for each n (a hash), for the tumble's axis.
float hash01(uint32_t n) {
  n = (n ^ 61u) ^ (n >> 16);
  n *= 9u;
  n ^= n >> 4;
  n *= 0x27d4eb2du;
  n ^= n >> 15;
  return static_cast<float>(n & 0xffffffu) / static_cast<float>(0x1000000);
}

} // namespace

glm::vec3 VulkanRenderer::randomAxis() {
  const float z = 2.0f * hash01(++grabDice * 2654435761u) - 1.0f;
  const float phi = glm::two_pi<float>() * hash01(++grabDice * 2246822519u);
  const float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
  return glm::vec3(r * std::cos(phi), r * std::sin(phi), z);
}

void VulkanRenderer::clearGrab() {
  heldBody = {};
  heldPiece = -1;
  heldPieces.clear();
  heldAway = 0.0f;
  aimWasHeld = false;
}

// The middle of the held body's mass: its pieces' middles weighted by their
// volume for a breakable's chunk (one material, one density), the body's own
// place for a scene object (their shapes are centred on it).
glm::vec3 VulkanRenderer::heldCentre() const {
  if (heldPiece < 0)
    return physics->pose(heldBody).position;
  const int b = breakPieces[heldPiece].body;
  glm::vec3 sum(0.0f);
  float volume = 0.0f;
  for (int p : breakBodies[b].pieces) {
    const BreakPiece &piece = breakPieces[p];
    if (!piece.alive)
      continue;
    const PhysicsPose world = pieceWorld(piece);
    sum += (world.position + world.rotation * piece.shape->centre) * piece.shape->volume;
    volume += piece.shape->volume;
  }
  return volume > 0.0f ? sum / volume : physics->pose(heldBody).position;
}

// The held body, or the one now carrying its piece if a regroup replaced
// it (a chunk that broke in the hand: the part with the piece stays held).
bool VulkanRenderer::followHeld() {
  if (heldPiece < 0)
    return physics->mass(heldBody) > 0.0f;
  if (heldPiece >= static_cast<int>(breakPieces.size()) || !breakPieces[heldPiece].alive) {
    // Its piece was cut (a hit while held): follow the biggest one left.
    int biggest = -1;
    for (int p : heldPieces)
      if (p >= 0 && p < static_cast<int>(breakPieces.size()) && breakPieces[p].alive &&
          (biggest < 0 || breakPieces[p].shape->volume > breakPieces[biggest].shape->volume))
        biggest = p;
    if (biggest < 0)
      return false;
    heldPiece = biggest;
  }
  const int b = breakPieces[heldPiece].body;
  if (b < 0 || !breakBodies[b].id.isValid() || breakBodies[b].fixed)
    return false;
  heldBody = breakBodies[b].id;
  heldPieces = breakBodies[b].pieces;
  return true;
}

void VulkanRenderer::updateGrab(float seconds) {
  (void)seconds;
  if (!physics || !roster || !playerController || !playerController->body() || playedCharacter < 0)
    return;
  const GrabTuning &t = characterPanel.grab;
  const ThirdPersonCamera &view = playerController->camera();
  const glm::vec3 eye = view.position(), aim = view.forward();
  const CharacterMovement &me = roster->body(characters[playedCharacter].body);
  const glm::vec3 chest = me.position() + glm::vec3(0.0f, 0.75f * me.height(), 0.0f);

  if (heldBody.isValid() && (!followHeld() || heldAway >= t.lostSeconds)) {
    spdlog::info("[grab] lost it");
    clearGrab();
    aimWasHeld = playerControls.aim; // don't take hold again until the aim's let go
  }

  // Pressing the aim takes hold of what the crosshair is on, if it moves
  // and isn't too heavy; letting go drops it.
  const bool pressed = playerControls.aim && !aimWasHeld;
  aimWasHeld = playerControls.aim;
  if (!playerControls.aim && heldBody.isValid()) {
    spdlog::info("[grab] dropped");
    clearGrab();
  }
  if (pressed && !heldBody.isValid())
    if (const std::optional<PhysicsRayHit> hit = physics->castRay(eye, aim, t.reach)) {
      PhysicsBodyId body;
      int piece = -1;
      if (hit->userData & kRubbleBodyFlag) {
        // the rubble layer is ground
      } else if (hit->userData & kBreakBodyFlag) {
        const uint64_t b = hit->userData & ~kBreakBodyFlag;
        if (b < breakBodies.size() && breakBodies[b].id.value == hit->body.value &&
            !breakBodies[b].fixed && !breakBodies[b].pieces.empty()) {
          body = breakBodies[b].id;
          piece = breakBodies[b].pieces.front();
        }
      } else if (hit->userData < physicsLinks.size() &&
                 physicsLinks[hit->userData].body.value == hit->body.value) {
        body = hit->body;
      }
      const float mass = body.isValid() ? physics->mass(body) : 0.0f;
      if (mass > 0.0f && mass <= t.heaviest) {
        heldBody = body;
        heldPiece = piece;
        heldPieces.clear();
        if (piece >= 0)
          heldPieces = breakBodies[breakPieces[piece].body].pieces;
        heldDistance = t.holdDistance;
        heldAway = 0.0f;
        heldAxis = randomAxis();
        spdlog::info("[grab] took hold of {} ({:.0f} kg, {:.1f} m away)",
                     piece >= 0 ? "a chunk" : "a body", mass, hit->distance);
      } else if (mass > t.heaviest) {
        spdlog::info("[grab] too heavy ({:.0f} kg)", mass);
      }
    }

  // The left mouse throws it along the aim.
  if (heldBody.isValid() && playerControls.throwPress) {
    const float mass = physics->mass(heldBody);
    const float speed = throwSpeed(mass, t);
    physics->setLinearVelocity(heldBody, aim * speed);
    physics->setAngularVelocity(heldBody, randomAxis() * (2.0f * t.tumble));
    spdlog::info("[grab] thrown at {:.1f} m/s ({:.0f} kg)", speed, mass);
    clearGrab();
    aimWasHeld = playerControls.aim;
  }

  // The wheel brings what's held in or pushes it out.
  if (heldBody.isValid())
    heldDistance =
        std::clamp(heldDistance + playerControls.wheel * kWheelStep, t.holdNearest, t.holdFarthest);
  const float characterDistance = std::max(0.0f, glm::dot(chest - eye, aim));
  holdTarget = holdPoint(eye, aim, characterDistance, heldDistance, t.holdRaise);

  if (playerControls.explode)
    blastAtCrosshair();
}

void VulkanRenderer::holdGrabbed(float stepSeconds) {
  if (!heldBody.isValid())
    return;
  const float mass = physics->mass(heldBody);
  if (mass <= 0.0f)
    return;
  const GrabTuning &t = characterPanel.grab;
  const glm::vec3 position = heldCentre();
  // Short of anything that doesn't move on its way there, and along it, or a
  // hold point behind a wall rams what's held into the wall every step. What
  // moves is shoved aside.
  const glm::vec3 target =
      slideHoldPoint(position, holdTarget, [&](glm::vec3 start, glm::vec3 move) -> std::optional<HoldContact> {
        const std::optional<PhysicsSweepHit> hit = physics->sweepBody(heldBody, move, start - position);
        if (!hit)
          return std::nullopt;
        return HoldContact{hit->fraction, hit->normal};
      });
  physics->setLinearVelocity(heldBody, holdVelocity(position, physics->linearVelocity(heldBody), target,
                                                    mass, physics->gravity(), stepSeconds, t));
  physics->setAngularVelocity(heldBody,
                              holdSpin(physics->angularVelocity(heldBody), heldAxis, stepSeconds, t));
  // Stuck behind something long enough, it's let go.
  heldAway = glm::distance(position, holdTarget) > t.lostDistance ? heldAway + stepSeconds : 0.0f;
}

void VulkanRenderer::blastAtCrosshair() {
  const ThirdPersonCamera &view = playerController->camera();
  const glm::vec3 eye = view.position(), aim = view.forward();
  const std::optional<PhysicsRayHit> hit = physics->castRay(eye, aim, kBlastReach);
  if (!hit) {
    spdlog::info("[blast] the crosshair isn't on anything within {:.0f} m", kBlastReach);
    return;
  }
  // Just off the surface, on the near side.
  explode(eye + aim * std::max(0.0f, hit->distance - 0.1f), kM112);
}
