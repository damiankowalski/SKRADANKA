#pragma once

#include "Penumbra/Core/Timestep.h"
#include "Penumbra/Scene/Entity.h"

#include <glm/glm.hpp>

#include <array>
#include <string>
#include <vector>

namespace Penumbra {

	// How loud the player wants things, 0-1: everything together and each AudioGroup. One set for the whole program: it
	// outlives scenes, and the runtime keeps it in the user's settings (Core/UserSettings.h).
	struct AudioVolumes
	{
		static constexpr size_t GroupCount = 4;

		float Master = 1.0f;
		std::array<float, GroupCount> Groups{ 1.0f, 1.0f, 1.0f, 1.0f }; // by AudioGroup

		bool operator==(const AudioVolumes&) const = default;

		static AudioVolumes& Get();
	};

	// miniaudio-backed audio for a running scene: 3D sources, one-shots and the listener.
	// Sounds with a NoiseLoudness also emit noise events that NPCs can hear.
	// The player hears a 3D sound quieter and duller through walls, closed doors and round corners, by the rules of the
	// guards' hearing (PerceptionSystem::ListenerSoundLoss).
	class AudioScene
	{
	public:
		// deviceEnabled = false creates the engine without an output device (tests, CI),
		// sounds are still decoded and advanced in time.
		AudioScene(Scene& scene, bool deviceEnabled);
		~AudioScene();

		AudioScene(const AudioScene&) = delete;
		AudioScene& operator=(const AudioScene&) = delete;

		void Start();
		void Stop();
		void Update(Timestep ts);
		void OnEntityDestroyed(Entity entity);

		bool Play(Entity entity);
		void StopSource(Entity entity, float fadeSeconds = 0.0f);
		// Takes the source's Volume to `volume` over `seconds`; a silent source starts from nothing.
		bool Fade(Entity entity, float volume, float seconds);
		bool IsPlaying(Entity entity) const;
		bool PlayOneShot(const std::string& clip, const glm::vec3& position, float volume = 1.0f, float noiseLoudness = 0.0f,
			AudioGroup group = AudioGroup::Effects);

		bool IsInitialized() const;
		size_t GetActiveVoiceCount() const;

		// What plays now, for tests, tools and scripts.
		struct VoiceInfo
		{
			std::string Clip;
			UUID Owner = UUID::Invalid; // invalid for one-shots
			AudioGroup Group = AudioGroup::Effects;
			glm::vec3 Position{ 0.0f };
			float Volume = 0.0f; // its own, as faded
			float Loss = 0.0f;   // levels lost on the way to the player (0: nothing in between)
			float Gain = 0.0f;   // what is played: its volume after walls and range (distance and the player's settings come on top)
		};
		std::vector<VoiceInfo> GetVoices() const;

	private:
		struct Impl;
		Scope<Impl> m_Impl;
	};

}
