// VulkanRenderer's explosions (the playground's G). The blast (Blast.h)
// pushes bodies and hits breakable pieces through the destruction's own
// impacts; a fireball, a light, dust, smoke and a boom.

#include "VulkanRenderer.h"

#include "Particles.h"
#include "ScenePhysics.h"

#include <glm/gtc/quaternion.hpp>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <cmath>

namespace {

// A blast's push: the drag coefficient of a body (est., between a front
// face's 1.0 and a beam's 1.5); behind something solid, a quarter (est.:
// blast bends round corners but loses most of its push).
constexpr float kBlastDrag = 1.2f, kShadowed = 0.25f;
constexpr float kPersonArea = 0.5f, kPersonMass = 80.0f;
// The fireball: at most 3.6 W^(1/3) m across, reached after about
// 7 W^(1/3) ms (one Southampton measurement, scaled); its light (est.).
constexpr float kFireballWidth = 3.6f, kBlastLightSeconds = 0.06f, kBlastLightPower = 3000.0f;
// The smoke cloud's puffs (est.).
constexpr int kCloudPuffs = 60;

float dice(uint32_t &state) {
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return static_cast<float>(state % 100000u) / 100000.0f;
}

} // namespace

void VulkanRenderer::updateBlasts(float seconds) {
  if (blastLight > 0.0f)
    blastLight -= seconds;
  // A blast lights its surroundings for a few frames (no shadow).
  sceneUbo.flashColour = glm::vec4(0.0f);
  if (blastLight > 0.0f) {
    sceneUbo.flashPosition = glm::vec4(blastLightAt, 1.0f);
    sceneUbo.flashColour = glm::vec4(1.0f, 0.7f, 0.4f, blastLightPower);
  }
}

void VulkanRenderer::explode(glm::vec3 at, const Charge &charge) {
  const float tnt = charge.mass * tntEquivalent(charge.explosive, 1e5f, false);
  const float cube = std::cbrt(tnt);
  spdlog::info("Explosion at {:.1f}, {:.1f}, {:.1f}: {:.0f} g of TNT", at.x, at.y, at.z, tnt * 1000.0f);
  // Blocked by something solid on the way?
  auto shadowed = [&](glm::vec3 to, PhysicsBodyId self) {
    const glm::vec3 d = to - at;
    const float length = glm::length(d);
    if (length < 1e-3f)
      return false;
    const std::optional<PhysicsRayHit> hit = physics->castRay(at, d / length, length - 0.05f, {self});
    return hit.has_value();
  };

  // Bodies that move: the blast's impulse as a push, Cd A I / m, out from
  // the blast; less behind cover. Out to where it's down to a fraction of a
  // pascal-second (a scaled distance of 20).
  const float pushReach = 20.0f * cube;
  for (const PhysicsBodyFound &found : physics->bodiesInSphere(at, pushReach)) {
    const float mass = physics->mass(found.body);
    if (!(mass > 0.0f) || (found.userData & kBreakBodyFlag))
      continue;
    const glm::vec3 where = physics->pose(found.body).position;
    const float distance = std::max(glm::distance(where, at), 0.1f);
    const float impulse = positiveImpulse(scaledDistance(distance, tnt), tnt);
    // The area facing it: a box's average face, else from its mass (est.
    // 600 kg/m^3).
    float area = std::pow(mass / 600.0f, 2.0f / 3.0f);
    if (found.userData < physicsLinks.size() && physicsLinks[found.userData].node) {
      const SceneEntryRef ref = physicsLinks[found.userData].node->entry();
      if (ref.kind == SceneEntryRef::Kind::Model && ref.index < currentScene.models.size()) {
        const SceneModelEntry &e = currentScene.models[ref.index];
        if (e.shape == PrimitiveShape::Box)
          area = (e.size.x * e.size.y + e.size.y * e.size.z + e.size.z * e.size.x) / 3.0f;
      }
    }
    float push = blastPush(kBlastDrag, area, impulse, mass);
    if (shadowed(where, found.body))
      push *= kShadowed;
    const glm::vec3 out = glm::normalize(where - at + glm::vec3(0.0f, 0.05f, 0.0f));
    physics->setLinearVelocity(found.body, physics->linearVelocity(found.body) + out * push);
    physics->setAngularVelocity(found.body, physics->angularVelocity(found.body) +
                                                glm::cross(out, glm::vec3(0.0f, 1.0f, 0.0f)) * (0.5f * push));
  }

  // Characters are pushed the same way: a standing person's half square
  // metre facing it and about 80 kg (est.), along the ground.
  if (roster)
    for (const LiveCharacter &c : characters) {
      if (c.body < 0)
        continue;
      CharacterMovement &body = roster->body(c.body);
      const glm::vec3 middle = body.position() + glm::vec3(0.0f, 0.5f * body.height(), 0.0f);
      const float distance = std::max(glm::distance(middle, at), 0.1f);
      if (distance > pushReach)
        continue;
      float push = blastPush(kBlastDrag, kPersonArea,
                             positiveImpulse(scaledDistance(distance, tnt), tnt), kPersonMass);
      if (shadowed(middle, PhysicsBodyId{}))
        push *= kShadowed;
      const glm::vec3 out(middle.x - at.x, 0.0f, middle.z - at.z);
      if (glm::length(out) > 1e-3f)
        body.knock(glm::normalize(out) * push);
    }

  // Breakable pieces facing it: the reflected impulse over each piece's
  // face, as a hit the destruction takes (links break, pieces are cut).
  if (breakGraphReady)
    for (size_t b = 0; b < breakBodies.size(); ++b) {
      const BreakBody &body = breakBodies[b];
      if (!body.id.isValid())
        continue;
      for (int p : body.pieces) {
        const BreakPiece &piece = breakPieces[p];
        if (!piece.alive)
          continue;
        const PhysicsPose world = pieceWorld(piece);
        const glm::vec3 centre = world.position + world.rotation * piece.shape->centre;
        // From the blast to the piece's near side (half its size short of its
        // middle): a charge set on a wall is at its face, not half a metre
        // off.
        const float size = std::cbrt(piece.shape->volume);
        const float toCentre = glm::distance(centre, at);
        const float distance = std::max(toCentre - 0.5f * size, 0.05f);
        if (distance > pushReach)
          continue;
        const float z = scaledDistance(distance, tnt);
        const float pressure = peakOverpressure(z);
        const float impulse = positiveImpulse(z, tnt) * reflectionFactor(pressure) * size * size;
        if (impulse < 1.0f || shadowed(centre, body.id))
          continue;
        const glm::vec3 back = toCentre > 1e-4f ? (at - centre) / toCentre : glm::vec3(0.0f, 1.0f, 0.0f);
        PhysicsImpact hit;
        hit.body = body.id;
        hit.userData = kBreakBodyFlag | static_cast<uint64_t>(b);
        hit.point = centre + back * std::min(0.5f * size, toCentre);
        hit.normal = back; // the push goes against it
        hit.impulse = impulse;
        blastImpacts.push_back(hit);
      }
    }

  // What you see and hear: the fireball for a frame or two, its light,
  // dust thrown along the ground, grit, a cloud of the explosive's smoke
  // (TNT's near black, C-4's grey) spreading and rising; the boom; the
  // camera shaken by the pressure where it is.
  static ParticleRandom random(0x7a3d1e55u);
  ParticleSpawn fire;
  fire.position = at;
  fire.colour = glm::vec3(30.0f, 14.0f, 4.0f);
  fire.size = 0.35f * kFireballWidth * cube;
  fire.life = 0.09f;
  fire.drag = 12.0f;
  emitInCone(particleSpawns, at, glm::vec3(0.0f, 1.0f, 0.0f), 3.14159f, 160, 4.0f, 18.0f, fire, random);
  ParticleSpawn dust;
  dust.colour = glm::vec3(0.4f, 0.37f, 0.32f);
  dust.opacity = 0.7f; // laid over, not glowing (est.)
  dust.size = 0.9f;
  dust.spread = 4.0f;
  dust.life = 3.5f;
  dust.drag = 2.5f;
  dust.swirl = 1.0f;
  dust.gravity = -0.02f; // it rises a little
  for (int k = 0; k < 60; ++k) {
    const float a = 6.2831853f * static_cast<float>(k) / 60.0f;
    dust.position = at + glm::vec3(0.0f, 0.1f, 0.0f);
    dust.velocity = glm::vec3(std::cos(a), 0.15f, std::sin(a)) * (6.0f + 4.0f * random.next());
    particleSpawns.push_back(dust);
  }
  ParticleSpawn grit;
  grit.colour = glm::vec3(0.3f, 0.27f, 0.22f);
  grit.opacity = 0.9f;
  grit.size = 0.03f;
  grit.life = 1.5f;
  grit.drag = 0.5f;
  grit.gravity = 1.0f;
  emitInCone(particleSpawns, at, glm::vec3(0.0f, 1.0f, 0.0f), glm::radians(70.0f), 120, 4.0f, 14.0f, grit, random);
  // The cloud billows out of where the fireball was: puffs through its
  // volume, thrown out and up, some lighter (the sky on top) and some darker,
  // a third of it dust off what it hit (est.).
  const float fireball = 0.5f * kFireballWidth * cube; // m, its radius
  const glm::vec3 dusty(0.4f, 0.37f, 0.32f);
  ParticleSpawn cloud;
  cloud.opacity = 0.5f;
  cloud.spread = 2.5f;
  cloud.life = 8.0f;
  cloud.drag = 1.5f;
  cloud.swirl = 0.8f;
  cloud.gravity = -0.05f;
  for (int k = 0; k < kCloudPuffs; ++k) {
    const glm::vec3 out = random.onSphere();
    const glm::vec3 up(out.x, std::abs(out.y) * 0.8f + 0.2f, out.z);
    cloud.position = at + out * (fireball * 0.4f * random.next());
    cloud.velocity = glm::normalize(up) * (1.0f + 3.0f * random.next());
    cloud.size = fireball * (0.6f + 0.5f * random.next());
    const float shade = 0.75f + 0.5f * random.next() + 0.25f * up.y;
    cloud.colour = glm::mix(glm::vec3(smokeShade(charge.explosive)), dusty, 0.3f) * shade;
    particleSpawns.push_back(cloud);
  }
  blastLight = kBlastLightSeconds;
  blastLightAt = at + glm::vec3(0.0f, 0.5f, 0.0f);
  blastLightPower = kBlastLightPower * cube;
  if (audio)
    if (const SoundClip *boom = audio->load("Resources/Sounds/blast/boom_standin.ogg")) {
      SoundParams params;
      params.position = at;
      params.loudness = 180.0f; // dB at 1 m (est.)
      params.pitch = 0.4f;      // a deeper, longer report (a stand-in until a recorded blast)
      audio->play(boom, params);
    }
  if (playedCharacter >= 0 && playedCharacter < static_cast<int>(characters.size())) {
    LiveCharacter &player = characters[playedCharacter];
    const float pressure = peakOverpressure(
        scaledDistance(std::max(glm::distance(glm::vec3(sceneUbo.cameraPosition), at), 0.1f), tnt));
    const float strength = std::clamp(pressure / 30e3f, 0.0f, 1.0f); // est.
    player.shake.kick({0.0f, glm::radians(3.0f) * strength, glm::radians(2.0f) * strength * (2.0f * dice(fireDice) - 1.0f)},
                      0.05f);
  }
}

void VulkanRenderer::clearBlasts() {
  blastImpacts.clear();
  blastLight = 0.0f;
}
