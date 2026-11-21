#include "SoundSystem.h"
#include "TestRunner.h"

TEST(a_surface_sounds_like_its_material) {
  CHECK(soundSurfaceOf(std::nullopt) == SoundSurface::Stone);
  CHECK(soundSurfaceOf(std::string("wood")) == SoundSurface::Wood);
  CHECK(soundSurfaceOf(std::string("metal")) == SoundSurface::Metal);
  CHECK(soundSurfaceOf(std::string("rubber")) == SoundSurface::Rubber);
  CHECK(soundSurfaceOf(std::string("ice")) == SoundSurface::Ice);
  CHECK(soundSurfaceOf(std::string("concrete")) == SoundSurface::Stone); // anything else
}

TEST(a_sound_system_not_started_plays_nothing_and_doesnt_break) {
  SoundSystem sound;
  CHECK(!sound.running());
  sound.setVolume(0.5f, false);
  sound.update(AudioListener{}, 1.0f / 60.0f, {{glm::vec3(0.0f), SoundSurface::Wood, 1.4f}});
  sound.playHits({{glm::vec3(1.0f), SoundSurface::Stone, 500.0f}});
  sound.playFile("Resources/Sounds/blast/boom_standin.ogg", glm::vec3(0.0f), 180.0f);
  CHECK(sound.voices() == 0);
}
