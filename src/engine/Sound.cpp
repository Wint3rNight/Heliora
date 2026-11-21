// The engine's side of sound: what a step or a hit landed on (from the
// physics body's userData), and where the listener is. The rest is
// SoundSystem's, in the audio layer.

#include "VulkanRenderer.h"

#include <cstdlib>

SoundSurface VulkanRenderer::surfaceUnder(uint64_t userData) const {
  if (userData & kRubbleBodyFlag)
    return SoundSurface::Rubble;
  if (userData & kBreakBodyFlag) {
    const uint64_t index = userData & ~kBreakBodyFlag;
    if (index < breakBodies.size() && !breakBodies[index].pieces.empty()) {
      const int object = breakPieces[breakBodies[index].pieces.front()].object;
      if (object >= 0 && object < static_cast<int>(breakables.size()))
        return breakables[object].surface;
    }
    return SoundSurface::Stone;
  }
  if (userData < physicsLinks.size())
    return physicsLinks[userData].surface;
  return SoundSurface::Stone;
}

void VulkanRenderer::startSound() {
  // Captures run unattended: never out loud; into a file if asked.
  const char *capture = std::getenv("HELIORA_CAPTURE");
  const char *file = std::getenv("HELIORA_CAPTURE_AUDIO");
  sound.start(!capture ? AudioDevice::Output::Speakers
              : file   ? AudioDevice::Output::File
                       : AudioDevice::Output::Silent,
              file ? file : "");
  soundPanel.open = true;
}

void VulkanRenderer::stopSound() {
  sound.stop();
  footsteps.clear();
  soundPanel.open = false;
}

void VulkanRenderer::updateSound(float seconds) {
  // The game starts in play mode without a Play press: start here then.
  if (!sound.running())
    startSound();
  sound.setVolume(soundPanel.volume, soundPanel.mute);

  // The listener is the camera: the player's, or the one this frame is
  // drawn from if nobody is played.
  AudioListener listener;
  if (playerController) {
    const ThirdPersonCamera &view = playerController->camera();
    listener.position = view.position();
    listener.forward = view.forward();
  } else {
    const glm::mat4 toCamera = glm::inverse(sceneUbo.view);
    listener.position = glm::vec3(toCamera[3]);
    listener.forward = -glm::vec3(toCamera[2]);
    listener.up = glm::vec3(toCamera[1]);
  }
  std::vector<SoundSystem::Footstep> steps;
  steps.reserve(footsteps.size());
  for (const Footstep &step : footsteps)
    steps.push_back({step.point, surfaceUnder(step.ground), step.speed});
  footsteps.clear();
  sound.update(listener, seconds, steps);

  soundPanel.windowTop = sound.windowTop();
  soundPanel.voices = sound.voices();
  soundPanel.ringing = sound.ringing();
}

void VulkanRenderer::soundImpacts(const std::vector<PhysicsImpact> &impacts) {
  if (!sound.running() || impacts.empty())
    return;
  std::vector<SoundSystem::Hit> hits;
  hits.reserve(impacts.size());
  for (const PhysicsImpact &impact : impacts)
    hits.push_back({impact.point, surfaceUnder(impact.userData), impact.impulse});
  sound.playHits(hits);
}
