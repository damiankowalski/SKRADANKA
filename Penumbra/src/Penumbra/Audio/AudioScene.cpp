#include "pnpch.h"
#include "Penumbra/Audio/AudioScene.h"

#include "Penumbra/AI/PerceptionModel.h"
#include "Penumbra/AI/PerceptionSystem.h"
#include "Penumbra/Project/Project.h"

#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

namespace Penumbra {

	namespace {
		constexpr float NoiseInterval = 0.25f; // seconds between noise events of a looping source
		constexpr uint32_t SampleRate = 48000;
		// Files above this are read as they play instead of being decoded whole when they start: a track of a minute
		// stopped the game for some 45 ms.
		constexpr uintmax_t StreamedFileSize = 1'000'000;
		constexpr float WallInterval = 0.2f;     // seconds between looks at what stands between a sound and the player
		constexpr float WallSmoothing = 0.12f;   // seconds in which most of a change of it is heard
		constexpr double WallCutoff = 500.0;     // Hz: what passes a wall
		constexpr uint32_t WallFilterOrder = 2;
		constexpr float RangeEnd = 0.25f;        // the last part of MaxDistance, over which a source dies away
		constexpr float EarHeight = 1.5f;        // the listener stands on the ground

		void CollectBodies(Entity entity, std::vector<UUID>& out)
		{
			out.push_back(entity.GetUUID());
			for (Entity child : entity.GetChildren())
				CollectBodies(child, out);
		}
	}

	AudioVolumes& AudioVolumes::Get()
	{
		static AudioVolumes s_Volumes;
		return s_Volumes;
	}

	struct AudioScene::Impl
	{
		struct Voice
		{
			std::unique_ptr<ma_sound> Sound;
			// A 3D sound goes two ways at once: as it is, and through its group's filter (the part a wall lets by).
			std::unique_ptr<ma_splitter_node> Split;
			std::string Clip;
			AudioGroup Group = AudioGroup::Effects;
			float Volume = 1.0f; // its own, as faded
			float FadeFrom = 0.0f;
			float FadeTo = 0.0f;
			float FadeTime = 0.0f; // 0: not fading
			float FadePassed = 0.0f;
			bool StopAfterFade = false;
			float MaxDistance = 0.0f; // 0: no end
			float Loss = 0.0f;        // as heard
			float LossNow = 0.0f;     // as measured
			float LossTimer = 0.0f;
			float Gain = 1.0f;
			UUID Owner = UUID::Invalid; // invalid for one-shots
			glm::vec3 Position{ 0.0f };
			float NoiseLoudness = 0.0f;
			float NoiseTimer = 0.0f;
		};

		Scene& SceneRef;
		ma_engine Engine{};
		bool Initialized = false;
		bool HasDevice = false;
		std::vector<Voice> Voices;
		struct GroupNodes
		{
			ma_sound_group Bus{};
			ma_lpf_node Wall{};
			bool HasBus = false;
			bool HasWall = false;
		};
		std::array<GroupNodes, AudioVolumes::GroupCount> Groups{};
		std::unordered_set<std::string> KeptClips; // short clips decoded once and kept for the scene's life

		explicit Impl(Scene& scene) : SceneRef(scene) {}

		Voice* FindVoice(UUID owner)
		{
			for (Voice& voice : Voices)
			{
				if (voice.Owner == owner)
					return &voice;
			}
			return nullptr;
		}

		std::unique_ptr<ma_sound> LoadSound(const std::string& clip)
		{
			if (!Initialized || clip.empty())
				return nullptr;
			const std::filesystem::path path = Project::ResolveAssetPath(clip);
			std::error_code unreadable;
			const uintmax_t size = std::filesystem::file_size(path, unreadable);
			// Without a device the mix runs ahead of the clock: nothing may arrive late there.
			const bool stream = HasDevice && !unreadable && size > StreamedFileSize;
			const ma_uint32 flags = (stream ? MA_SOUND_FLAG_STREAM : MA_SOUND_FLAG_DECODE) | MA_SOUND_FLAG_NO_DEFAULT_ATTACHMENT;
			if (!unreadable && size <= StreamedFileSize && KeptClips.insert(clip).second)
			{
				ma_resource_manager* resources = ma_engine_get_resource_manager(&Engine);
#ifdef _WIN32
				ma_resource_manager_register_file_w(resources, path.wstring().c_str(), MA_RESOURCE_MANAGER_DATA_SOURCE_FLAG_DECODE);
#else
				ma_resource_manager_register_file(resources, path.c_str(), MA_RESOURCE_MANAGER_DATA_SOURCE_FLAG_DECODE);
#endif
			}
			auto sound = std::make_unique<ma_sound>();
#ifdef _WIN32
			// Wide paths on Windows (non-ASCII user folders); POSIX paths are UTF-8 already.
			const ma_result result = ma_sound_init_from_file_w(&Engine, path.wstring().c_str(), flags, nullptr, nullptr, sound.get());
#else
			const ma_result result = ma_sound_init_from_file(&Engine, path.c_str(), flags, nullptr, nullptr, sound.get());
#endif
			if (result != MA_SUCCESS)
			{
				PN_CORE_ERROR("Audio: cannot load '{}': {}", clip, ma_result_description(result));
				return nullptr;
			}
			return sound;
		}

		static void Destroy(Voice& voice)
		{
			if (voice.Sound)
			{
				ma_sound_uninit(voice.Sound.get());
				voice.Sound.reset();
			}
			if (voice.Split)
			{
				ma_splitter_node_uninit(voice.Split.get(), nullptr);
				voice.Split.reset();
			}
		}

		void CreateGroups()
		{
			ma_node_graph* graph = ma_engine_get_node_graph(&Engine);
			const ma_uint32 channels = ma_engine_get_channels(&Engine);
			const ma_lpf_node_config filter = ma_lpf_node_config_init(channels, ma_engine_get_sample_rate(&Engine), WallCutoff, WallFilterOrder);
			for (GroupNodes& group : Groups)
			{
				group.HasBus = ma_sound_group_init(&Engine, MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, &group.Bus) == MA_SUCCESS;
				group.HasWall = group.HasBus && ma_lpf_node_init(graph, &filter, nullptr, &group.Wall) == MA_SUCCESS;
				if (group.HasWall)
					ma_node_attach_output_bus(&group.Wall, 0, &group.Bus, 0);
				else
					PN_CORE_ERROR("Audio: a sound group could not be made");
			}
		}

		void DestroyGroups()
		{
			for (GroupNodes& group : Groups)
			{
				if (group.HasWall)
					ma_lpf_node_uninit(&group.Wall, nullptr);
				if (group.HasBus)
					ma_sound_group_uninit(&group.Bus);
				group.HasWall = group.HasBus = false;
			}
		}

		// Joins the sound to its group, a 3D one also through the group's filter.
		void Connect(Voice& voice, bool spatial)
		{
			GroupNodes& group = Groups[static_cast<size_t>(voice.Group)];
			ma_node* bus = group.HasBus ? static_cast<ma_node*>(&group.Bus) : ma_engine_get_endpoint(&Engine);
			if (spatial && group.HasWall)
			{
				voice.Split = std::make_unique<ma_splitter_node>();
				const ma_splitter_node_config config = ma_splitter_node_config_init(ma_engine_get_channels(&Engine));
				if (ma_splitter_node_init(ma_engine_get_node_graph(&Engine), &config, nullptr, voice.Split.get()) == MA_SUCCESS)
				{
					ma_node_attach_output_bus(voice.Split.get(), 0, bus, 0);
					ma_node_attach_output_bus(voice.Split.get(), 1, &group.Wall, 0);
					ma_node_attach_output_bus(voice.Sound.get(), 0, voice.Split.get(), 0);
					return;
				}
				voice.Split.reset();
			}
			ma_node_attach_output_bus(voice.Sound.get(), 0, bus, 0);
		}

		Entity FindListener() const
		{
			for (auto [handle, component] : SceneRef.GetRegistry().view<AudioListenerComponent>().each())
			{
				if (component.Active)
					return Entity(handle, &SceneRef);
			}
			return SceneRef.GetPrimaryCameraEntity();
		}

		float MeasureLoss(const Voice& voice, Entity listener) const
		{
			PerceptionSystem* perception = SceneRef.GetPerceptionSystem();
			if (!perception || !listener)
				return 0.0f;
			// Out of reach: not heard anyway.
			if (voice.MaxDistance > 0.0f && glm::distance(SceneRef.GetWorldPosition(listener), voice.Position) >= voice.MaxDistance)
				return PerceptionModel::WallLoss;
			std::vector<UUID> ignore;
			CollectBodies(listener, ignore);
			if (std::optional<Entity> owner = SceneRef.TryGetEntityByUUID(voice.Owner))
				CollectBodies(*owner, ignore);
			// A listener who walks stands on the ground; a camera is where its ears are.
			const glm::vec3 position = SceneRef.GetWorldPosition(listener);
			const float height = listener.HasComponent<CharacterControllerComponent>() ? EarHeight : 0.0f;
			return perception->ListenerSoundLoss(voice.Position, position + glm::vec3(0.0f, height, 0.0f), position, ignore);
		}

		void Begin(Voice&& voice, bool spatial)
		{
			Connect(voice, spatial);
			const Entity listener = FindListener();
			if (voice.Split)
				voice.Loss = voice.LossNow = MeasureLoss(voice, listener);
			Apply(voice, listener);
			ma_sound_start(voice.Sound.get());
			Voices.push_back(std::move(voice));
		}

		// Volume, walls and range into the mix.
		void Apply(Voice& voice, Entity listener)
		{
			voice.Gain = voice.Volume;
			if (voice.Split)
			{
				voice.Gain *= std::exp2(-voice.Loss / PerceptionModel::LevelsPerDoubling);
				if (voice.MaxDistance > 0.0f && listener)
				{
					const float distance = glm::distance(SceneRef.GetWorldPosition(listener), voice.Position);
					voice.Gain *= std::clamp((voice.MaxDistance - distance) / (voice.MaxDistance * RangeEnd), 0.0f, 1.0f);
				}
				const float dull = std::clamp(voice.Loss / PerceptionModel::WallLoss, 0.0f, 1.0f);
				ma_node_set_output_bus_volume(voice.Split.get(), 0, 1.0f - dull);
				ma_node_set_output_bus_volume(voice.Split.get(), 1, dull);
			}
			ma_sound_set_volume(voice.Sound.get(), voice.Gain);
		}

		void ApplySettings()
		{
			const AudioVolumes& volumes = AudioVolumes::Get();
			ma_engine_set_volume(&Engine, std::clamp(volumes.Master, 0.0f, 1.0f));
			for (size_t i = 0; i < Groups.size(); i++)
			{
				if (Groups[i].HasBus)
					ma_sound_group_set_volume(&Groups[i].Bus, std::clamp(volumes.Groups[i], 0.0f, 1.0f));
			}
		}
	};

	AudioScene::AudioScene(Scene& scene, bool deviceEnabled)
		: m_Impl(CreateScope<Impl>(scene))
	{
		ma_engine_config config = ma_engine_config_init();
		config.sampleRate = SampleRate;
		if (!deviceEnabled)
		{
			config.noDevice = MA_TRUE;
			config.channels = 2;
		}

		ma_result result = ma_engine_init(&config, &m_Impl->Engine);
		if (result != MA_SUCCESS && deviceEnabled)
		{
			// No audio hardware: keep the game running silently.
			PN_CORE_WARN("Audio: no output device ({}), running without sound output", ma_result_description(result));
			config.noDevice = MA_TRUE;
			config.channels = 2;
			result = ma_engine_init(&config, &m_Impl->Engine);
		}
		m_Impl->Initialized = result == MA_SUCCESS;
		m_Impl->HasDevice = m_Impl->Initialized && !config.noDevice;
		if (m_Impl->Initialized)
		{
			m_Impl->CreateGroups();
			m_Impl->ApplySettings();
		}
		if (!m_Impl->Initialized)
			PN_CORE_ERROR("Audio: engine initialization failed: {}", ma_result_description(result));
	}

	AudioScene::~AudioScene()
	{
		Stop();
		if (m_Impl->Initialized)
		{
			m_Impl->DestroyGroups();
			ma_engine_uninit(&m_Impl->Engine);
		}
	}

	bool AudioScene::IsInitialized() const { return m_Impl->Initialized; }
	size_t AudioScene::GetActiveVoiceCount() const { return m_Impl->Voices.size(); }

	std::vector<AudioScene::VoiceInfo> AudioScene::GetVoices() const
	{
		std::vector<VoiceInfo> voices;
		for (const Impl::Voice& voice : m_Impl->Voices)
			voices.push_back({ voice.Clip, voice.Owner, voice.Group, voice.Position, voice.Volume, voice.Loss, voice.Gain });
		return voices;
	}

	void AudioScene::Start()
	{
		for (auto [handle, source] : m_Impl->SceneRef.GetRegistry().view<AudioSourceComponent>().each())
		{
			if (source.PlayOnStart)
				Play(Entity(handle, &m_Impl->SceneRef));
		}
	}

	void AudioScene::Stop()
	{
		for (Impl::Voice& voice : m_Impl->Voices)
			Impl::Destroy(voice);
		m_Impl->Voices.clear();
	}

	bool AudioScene::Play(Entity entity)
	{
		if (!entity.IsValid() || !entity.HasComponent<AudioSourceComponent>())
			return false;
		const auto& source = entity.GetComponent<AudioSourceComponent>();

		StopSource(entity);
		std::unique_ptr<ma_sound> sound = m_Impl->LoadSound(source.Clip);
		if (!sound)
			return false;

		ma_sound_set_pitch(sound.get(), std::max(source.Pitch, 0.01f));
		ma_sound_set_looping(sound.get(), source.Loop ? MA_TRUE : MA_FALSE);
		ma_sound_set_spatialization_enabled(sound.get(), source.Spatial ? MA_TRUE : MA_FALSE);
		ma_sound_set_min_distance(sound.get(), source.MinDistance);
		ma_sound_set_max_distance(sound.get(), source.MaxDistance);
		ma_sound_set_attenuation_model(sound.get(), ma_attenuation_model_inverse);
		const glm::vec3 position = m_Impl->SceneRef.GetWorldPosition(entity);
		ma_sound_set_position(sound.get(), position.x, position.y, position.z);

		Impl::Voice voice;
		voice.Sound = std::move(sound);
		voice.Clip = source.Clip;
		voice.Group = source.Group;
		voice.Owner = entity.GetUUID();
		voice.Position = position;
		voice.Volume = std::max(source.Volume, 0.0f);
		voice.MaxDistance = source.MaxDistance;
		voice.NoiseLoudness = source.NoiseLoudness;
		m_Impl->Begin(std::move(voice), source.Spatial);

		if (source.NoiseLoudness > 0.0f)
		{
			if (PerceptionSystem* perception = m_Impl->SceneRef.GetPerceptionSystem())
				perception->EmitNoise(position, source.NoiseLoudness, entity.GetUUID());
		}
		return true;
	}

	bool AudioScene::Fade(Entity entity, float volume, float seconds)
	{
		if (!entity.IsValid() || !entity.HasComponent<AudioSourceComponent>())
			return false;
		auto& source = entity.GetComponent<AudioSourceComponent>();
		Impl::Voice* voice = m_Impl->FindVoice(entity.GetUUID());
		if (!voice)
		{
			source.Volume = 0.0f;
			if (!Play(entity))
				return false;
			voice = m_Impl->FindVoice(entity.GetUUID());
		}
		source.Volume = std::max(volume, 0.0f);
		voice->StopAfterFade = false;
		voice->FadeFrom = voice->Volume;
		voice->FadeTo = source.Volume;
		voice->FadeTime = std::max(seconds, 0.0f);
		voice->FadePassed = 0.0f;
		return true;
	}

	void AudioScene::StopSource(Entity entity, float fadeSeconds)
	{
		if (!entity.IsValid())
			return;
		if (fadeSeconds > 0.0f)
		{
			if (Impl::Voice* voice = m_Impl->FindVoice(entity.GetUUID()))
			{
				voice->FadeFrom = voice->Volume;
				voice->FadeTo = 0.0f;
				voice->FadeTime = fadeSeconds;
				voice->FadePassed = 0.0f;
				voice->StopAfterFade = true;
			}
			return;
		}
		const UUID owner = entity.GetUUID();
		for (auto it = m_Impl->Voices.begin(); it != m_Impl->Voices.end();)
		{
			if (it->Owner == owner)
			{
				Impl::Destroy(*it);
				it = m_Impl->Voices.erase(it);
			}
			else
			{
				++it;
			}
		}
	}

	bool AudioScene::IsPlaying(Entity entity) const
	{
		if (!entity.IsValid())
			return false;
		Impl::Voice* voice = m_Impl->FindVoice(entity.GetUUID());
		return voice && voice->Sound && ma_sound_is_playing(voice->Sound.get());
	}

	bool AudioScene::PlayOneShot(const std::string& clip, const glm::vec3& position, float volume, float noiseLoudness, AudioGroup group)
	{
		if (noiseLoudness > 0.0f)
		{
			if (PerceptionSystem* perception = m_Impl->SceneRef.GetPerceptionSystem())
				perception->EmitNoise(position, noiseLoudness, UUID::Invalid);
		}

		std::unique_ptr<ma_sound> sound = m_Impl->LoadSound(clip);
		if (!sound)
			return false;
		ma_sound_set_position(sound.get(), position.x, position.y, position.z);
		ma_sound_set_attenuation_model(sound.get(), ma_attenuation_model_inverse);

		Impl::Voice voice;
		voice.Sound = std::move(sound);
		voice.Clip = clip;
		voice.Group = group;
		voice.Position = position;
		voice.Volume = std::max(volume, 0.0f);
		m_Impl->Begin(std::move(voice), true);
		return true;
	}

	void AudioScene::OnEntityDestroyed(Entity entity) { StopSource(entity); }

	void AudioScene::Update(Timestep ts)
	{
		if (!m_Impl->Initialized)
			return;
		Scene& scene = m_Impl->SceneRef;

		m_Impl->ApplySettings();
		// Listener: the active AudioListener, otherwise the primary camera.
		const Entity listener = m_Impl->FindListener();
		if (listener)
		{
			const glm::vec3 position = scene.GetWorldPosition(listener);
			const glm::vec3 forward = Math::Forward(scene.GetWorldRotation(listener));
			ma_engine_listener_set_position(&m_Impl->Engine, 0, position.x, position.y, position.z);
			ma_engine_listener_set_direction(&m_Impl->Engine, 0, forward.x, forward.y, forward.z);
			ma_engine_listener_set_world_up(&m_Impl->Engine, 0, 0.0f, 1.0f, 0.0f);
		}

		PerceptionSystem* perception = scene.GetPerceptionSystem();
		for (auto it = m_Impl->Voices.begin(); it != m_Impl->Voices.end();)
		{
			Impl::Voice& voice = *it;
			if (voice.Owner.IsValid())
			{
				if (std::optional<Entity> owner = scene.TryGetEntityByUUID(voice.Owner))
				{
					voice.Position = scene.GetWorldPosition(*owner);
					ma_sound_set_position(voice.Sound.get(), voice.Position.x, voice.Position.y, voice.Position.z);
					if (const auto* source = owner->TryGetComponent<AudioSourceComponent>(); source && voice.FadeTime <= 0.0f)
						voice.Volume = std::max(source->Volume, 0.0f);
				}
			}
			bool faded = false;
			if (voice.FadeTime > 0.0f)
			{
				voice.FadePassed += ts;
				const float part = std::min(voice.FadePassed / voice.FadeTime, 1.0f);
				voice.Volume = glm::mix(voice.FadeFrom, voice.FadeTo, part);
				if (part >= 1.0f)
				{
					voice.FadeTime = 0.0f;
					faded = voice.StopAfterFade;
				}
			}
			if (voice.Split)
			{
				voice.LossTimer += ts;
				if (voice.LossTimer >= WallInterval && voice.Volume > 0.0f)
				{
					voice.LossTimer = 0.0f;
					voice.LossNow = m_Impl->MeasureLoss(voice, listener);
				}
				voice.Loss = glm::mix(voice.LossNow, voice.Loss, std::exp(-ts.GetSeconds() / WallSmoothing));
			}
			m_Impl->Apply(voice, listener);

			const bool playing = !faded && ma_sound_is_playing(voice.Sound.get()) && !ma_sound_at_end(voice.Sound.get());
			if (playing && voice.NoiseLoudness > 0.0f && perception)
			{
				voice.NoiseTimer += ts;
				if (voice.NoiseTimer >= NoiseInterval)
				{
					voice.NoiseTimer = 0.0f;
					perception->EmitNoise(voice.Position, voice.NoiseLoudness, voice.Owner);
				}
			}

			if (!playing)
			{
				Impl::Destroy(voice);
				it = m_Impl->Voices.erase(it);
			}
			else
			{
				++it;
			}
		}

		// Without a device nothing pulls audio; advance the mix manually so playback progresses.
		if (!m_Impl->HasDevice)
		{
			const ma_uint64 frames = static_cast<ma_uint64>(ts.GetSeconds() * SampleRate);
			std::array<float, 4096 * 2> scratch{};
			ma_uint64 remaining = frames;
			while (remaining > 0)
			{
				const ma_uint64 chunk = std::min<ma_uint64>(remaining, 4096);
				ma_engine_read_pcm_frames(&m_Impl->Engine, scratch.data(), chunk, nullptr);
				remaining -= chunk;
			}
		}
	}

}
