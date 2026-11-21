#include "SoundSystem.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace {

const char *kImpactFolder = "Resources/Sounds/kenney_impact/";

// The pack's files come in fives: footstep_wood_000.ogg to _004.
std::vector<std::string> fiveOf(const std::string &name) {
  std::vector<std::string> paths;
  for (int i = 0; i < 5; ++i)
    paths.push_back(std::format("{}{}_{:03}.ogg", kImpactFolder, name, i));
  return paths;
}

// Loudness, dB SPL at 1 m (est.): a footstep a little louder the faster
// it's taken, a hit by how hard it was.
float footstepLoudness(float speed) { return 58.0f + 10.0f * std::log10(1.0f + speed); }
float impactLoudness(float impulse) {
  return std::clamp(80.0f + 10.0f * std::log10(std::max(impulse, 1.0f) / 10.0f), 65.0f, 115.0f);
}
constexpr float kHeavyImpact = 100.0f;   // N s: past this, the heavy recordings
constexpr int kImpactSoundsPerFrame = 6; // the loudest few

} // namespace

SoundSurface soundSurfaceOf(const std::optional<std::string> &material) {
  if (!material)
    return SoundSurface::Stone;
  if (*material == "wood")
    return SoundSurface::Wood;
  if (*material == "metal")
    return SoundSurface::Metal;
  if (*material == "rubber")
    return SoundSurface::Rubber;
  if (*material == "ice")
    return SoundSurface::Ice;
  return SoundSurface::Stone;
}

void SoundSystem::start(AudioDevice::Output output, const std::string &file) {
  if (!device) {
    device = std::make_unique<AudioDevice>(output, file);
    auto load = [&](const std::vector<std::string> &names) {
      SoundSet set;
      for (const std::string &name : names)
        for (const std::string &path : fiveOf(name))
          if (const SoundClip *clip = device->load(path))
            set.clips.push_back(clip);
      return set;
    };
    using S = SoundSurface;
    auto at = [](S s) { return static_cast<size_t>(s); };
    // Kenney's pack has no metal or gravel footsteps: concrete stands in for
    // metal, and the crunch of snow for rubble.
    footstepSounds[at(S::Stone)] = load({"footstep_concrete"});
    footstepSounds[at(S::Wood)] = load({"footstep_wood"});
    footstepSounds[at(S::Metal)] = load({"footstep_concrete"});
    footstepSounds[at(S::Rubber)] = load({"footstep_carpet"});
    footstepSounds[at(S::Ice)] = load({"footstep_concrete"});
    footstepSounds[at(S::Rubble)] = load({"footstep_snow"});
    knockSounds[at(S::Stone)] = load({"impactMining"});
    knockSounds[at(S::Wood)] = load({"impactWood_light", "impactPlank_medium"});
    knockSounds[at(S::Metal)] = load({"impactMetal_light"});
    knockSounds[at(S::Rubber)] = load({"impactSoft_medium"});
    knockSounds[at(S::Ice)] = load({"impactGlass_light"});
    knockSounds[at(S::Rubble)] = load({"impactMining"});
    breakSounds[at(S::Stone)] = load({"impactMining", "impactPlate_heavy"});
    breakSounds[at(S::Wood)] = load({"impactWood_heavy"});
    breakSounds[at(S::Metal)] = load({"impactMetal_heavy"});
    breakSounds[at(S::Rubber)] = load({"impactSoft_heavy"});
    breakSounds[at(S::Ice)] = load({"impactGlass_heavy"});
    breakSounds[at(S::Rubble)] = load({"impactMining"});
  }
  open = true;
  listenerPlaced = false;
  sentTuning = AudioMixerTuning{};
  device->setTuning(sentTuning);
}

void SoundSystem::stop() {
  if (device)
    device->stopAll();
  open = false;
}

void SoundSystem::setVolume(float volume, bool mute) {
  if (!device)
    return;
  AudioMixerTuning tuning;
  tuning.volume = mute ? 0.0f : volume;
  if (!(tuning == sentTuning)) {
    device->setTuning(tuning);
    sentTuning = tuning;
  }
}

int SoundSystem::play(const SoundSet &set, glm::vec3 where, float loudness) {
  if (!device || set.clips.empty())
    return 0;
  // xorshift32: which of the recordings this time.
  dice ^= dice << 13;
  dice ^= dice >> 17;
  dice ^= dice << 5;
  SoundParams params;
  params.position = where;
  params.loudness = loudness;
  // A little pitch spread, so the same recording twice doesn't sound copied.
  params.pitch = 0.94f + 0.12f * static_cast<float>(dice % 1000) / 1000.0f;
  return device->play(set.clips[dice % set.clips.size()], params);
}

void SoundSystem::update(AudioListener listener, float seconds, const std::vector<Footstep> &steps) {
  if (!device)
    return;
  // Its velocity for Doppler: none across a jump (a respawn, the camera
  // popping in at a wall), and never faster than a car.
  const glm::vec3 moved = listener.position - lastListener;
  if (listenerPlaced && seconds > 0.0f && glm::length(moved) < 3.0f) {
    listener.velocity = moved / seconds;
    if (const float speed = glm::length(listener.velocity); speed > 50.0f)
      listener.velocity *= 50.0f / speed;
  }
  const bool first = !listenerPlaced;
  lastListener = listener.position;
  listenerPlaced = true;
  if (seconds > 0.0f || first)
    device->setListener(listener);

  for (const Footstep &step : steps)
    play(footstepSounds[static_cast<size_t>(step.surface)], step.point, footstepLoudness(step.speed));

  device->advance(seconds); // a capture's file keeps up with the game
}

void SoundSystem::playHits(const std::vector<Hit> &hits) {
  if (!device || hits.empty())
    return;
  std::vector<const Hit *> hardest;
  for (const Hit &hit : hits)
    hardest.push_back(&hit);
  std::sort(hardest.begin(), hardest.end(),
            [](const Hit *a, const Hit *b) { return a->impulse > b->impulse; });
  std::vector<glm::vec3> played;
  for (const Hit *hit : hardest) {
    if (static_cast<int>(played.size()) >= kImpactSoundsPerFrame)
      break;
    const bool near = std::any_of(played.begin(), played.end(),
                                  [&](glm::vec3 p) { return glm::distance(p, hit->point) < 0.5f; });
    if (near)
      continue;
    const size_t surface = static_cast<size_t>(hit->surface);
    const SoundSet &set = hit->impulse >= kHeavyImpact ? breakSounds[surface] : knockSounds[surface];
    if (play(set, hit->point, impactLoudness(hit->impulse)))
      played.push_back(hit->point);
  }
}

void SoundSystem::playFile(const std::string &path, glm::vec3 where, float loudness, float pitch) {
  if (!device)
    return;
  if (const SoundClip *clip = device->load(path)) {
    SoundParams params;
    params.position = where;
    params.loudness = loudness;
    params.pitch = pitch;
    device->play(clip, params);
  }
}
