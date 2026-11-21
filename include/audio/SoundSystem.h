#pragma once

#include "AudioDevice.h"

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// The engine's sound: the device, the recordings, and turning what happened
// this frame (footsteps, hits) into sounds. It knows nothing about the scene:
// the engine tells it what a step landed on or a hit struck. The mixing is
// AudioMixer's, the device AudioDevice's.

// What a surface sounds like when stepped on or hit, from its material.
enum class SoundSurface : uint8_t { Stone, Wood, Metal, Rubber, Ice, Rubble, Count };
SoundSurface soundSurfaceOf(const std::optional<std::string> &material);

class SoundSystem {
public:
  // Where the sound goes: the speakers, nowhere (a capture), or a WAV file.
  void start(AudioDevice::Output output, const std::string &file);
  void stop();
  bool running() const { return open; }
  // 0 to 1; muted plays nothing.
  void setVolume(float volume, bool mute);

  struct Footstep {
    glm::vec3 point{0.0f};
    SoundSurface surface = SoundSurface::Stone;
    float speed = 0.0f; // m/s the character moved at: faster is louder
  };
  struct Hit {
    glm::vec3 point{0.0f};
    SoundSurface surface = SoundSurface::Stone;
    float impulse = 0.0f; // N s
  };
  // Each frame: the listener (its velocity for Doppler worked out from where
  // it was last frame), then the footsteps. 0 seconds while paused.
  void update(AudioListener listener, float seconds, const std::vector<Footstep> &steps);
  // The hardest few hits this frame, not two on the same spot: a collapse is
  // hundreds of hits.
  void playHits(const std::vector<Hit> &hits);
  // A one-off sound from a file (cached after the first load).
  void playFile(const std::string &path, glm::vec3 where, float loudness, float pitch = 1.0f);

  // For the Sound panel.
  float windowTop() const { return device ? device->windowTop() : 0.0f; }
  int voices() const { return device ? device->voices() : 0; }
  float ringing() const { return device ? device->ringing() : 0.0f; }

private:
  // A few recordings of each, one picked at random each time.
  struct SoundSet {
    std::vector<const SoundClip *> clips;
  };
  static constexpr size_t kSurfaces = static_cast<size_t>(SoundSurface::Count);
  int play(const SoundSet &set, glm::vec3 where, float loudness);

  std::unique_ptr<AudioDevice> device;
  std::array<SoundSet, kSurfaces> footstepSounds;
  std::array<SoundSet, kSurfaces> knockSounds; // light hits
  std::array<SoundSet, kSurfaces> breakSounds; // heavy hits and breaking
  uint32_t dice = 0x9e3779b9u;
  glm::vec3 lastListener{0.0f};
  bool listenerPlaced = false;
  bool open = false;
  AudioMixerTuning sentTuning{}; // the last sent, so it's sent only when it changes
};
