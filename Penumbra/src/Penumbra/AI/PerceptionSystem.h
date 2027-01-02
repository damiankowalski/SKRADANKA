#pragma once

#include "Penumbra/AI/AlbedoCache.h"
#include "Penumbra/AI/LuminanceProvider.h"
#include "Penumbra/Core/Timestep.h"
#include "Penumbra/Scene/Entity.h"

#include <glm/glm.hpp>

#include <functional>
#include <optional>

#include <unordered_set>
#include <vector>

namespace Penumbra {

	// Everything that went into one observer -> target evaluation; exposed to scripts
	// and the editor so designers can see *why* a guard did or did not notice the player.
	struct VisibilityResult
	{
		float Stimulus = 0.0f;          // B
		float VisibleFraction = 0.0f;   // f
		float Contrast = 0.0f;          // C_eff after fog and smoke
		float ContrastThreshold = 0.0f; // C_t
		float SizeFactor = 0.0f;        // S
		float Peripheral = 0.0f;        // P(theta)
		float Motion = 1.0f;            // M
		// exp(-optical depth) multiplying the contrast: smoke's; also the fog's when it is not seen lit
		// (no fog in the level, or the fog glow switch off).
		float Atmosphere = 1.0f;
		// Mean L_p and L_b over visible points, as the eye gets them through the fog (docs/Perception.md):
		// L_p' = L_p T1 + S1, L_b' = (L_b T2 + S2) T1 + S1.
		float TargetLuminance = 0.0f;
		float BackgroundLuminance = 0.0f;
		// The fog on the sight line: how much of the thief gets through (T1), the light it adds in front of him
		// (S1) and behind him, in front of the background (S2, as seen from him). 1, 0, 0 without fog.
		float FogTransmittance = 1.0f;
		float FogGlowFront = 0.0f;
		float FogGlowBehind = 0.0f;
		// The target's own shading as it counts (mean over visible points of SelfShading x detail x its lit side
		// against its shadowed side, through the fog); the contrast per point is the larger of this and the
		// contrast with the background.
		float SelfContrast = 0.0f;
		float Distance = 0.0f;
		// The mean share of the visible points' sight lines that gets through leaves (RigidBodyComponent::SightDensity):
		// each point counts this much towards VisibleFraction and the means above. 1 with no leaves in the way.
		float FoliageTransmittance = 1.0f;
		uint32_t VisiblePoints = 0;
		uint32_t TotalPoints = 0;
	};

	// What an observer makes of a light that does not belong there (StrayLightComponent): the places it lights that he can
	// see and that stand out from what was there without it.
	struct GlowResult
	{
		float Stimulus = 0.0f;   // B, as VisibilityResult's: >= 1 he notices
		float Contrast = 0.0f;   // mean over the places that stand out, after fog and smoke
		float SolidAngle = 0.0f; // steradians they fill in his eye
		glm::vec3 Position{ 0.0f }; // the floor below the plainest of them
		uint32_t LitPoints = 0;  // places the light reaches
		std::vector<glm::vec3> Seen; // those that stand out to him
	};

	struct NoiseEvent
	{
		glm::vec3 Position{ 0.0f };
		float Loudness = 0.0f; // 0-10
		UUID Source = UUID::Invalid;
		std::string Cause;     // what made it ("Footstep", "Impact"...), reported to scripts
	};

	class PerceptionSystem
	{
	public:
		// Vision is re-evaluated at this interval (spec suggests 5-10 Hz); suspicion integrates every frame.
		static constexpr float VisionInterval = 0.1f;
		// How long the light on a target stays valid. Shadow rays to every light are the expensive
		// part; refreshing at 20 Hz is invisible (the HUD gem smooths it) and shared by all observers.
		static constexpr float LightingRefresh = 0.05f;

		explicit PerceptionSystem(Scene& scene);

		void Update(Timestep ts);

		// A noise NPCs may hear, processed on the next perception update. Loudness is on the
		// 0-10 scale of docs/Perception.md (3 = a quiet crack, 9 = a metal bucket on cobbles).
		void EmitNoise(const glm::vec3& position, float loudness, UUID source, std::string cause = {});
		// Loudness (0-10) the observer would hear a noise at, after distance, walls and paths
		// around them; <= 0 means inaudible. Does not include the scene's ambient masking.
		float HearingLevel(Entity observer, const glm::vec3& position, float loudness, UUID source = UUID::Invalid);
		// Levels a sound loses to walls, closed doors and corners on its way to the player's ears (0: none, at most
		// PerceptionModel::WallLoss), by the same rules. `ignore`: bodies of the listener and of the sound's source.
		float ListenerSoundLoss(const glm::vec3& position, const glm::vec3& ear, const glm::vec3& feet, const std::vector<UUID>& ignore);

		// Gives the observer a stimulus of the given strength (0-10). It is taken when it is at
		// least as strong as what the observer is still reacting to; it then sets the reaction
		// time, the stimulus position and the state. Returns whether it was taken.
		bool Notify(Entity observer, const glm::vec3& position, float strength, StimulusKind kind, std::string_view cause);
		// Ends any reaction and clears suspicion (alert memory is kept).
		static void Calm(PerceptionComponent& perception);

		// A distraction offers an innocent explanation ("just the storm") to every NPC reacting to
		// something it heard or was told (never to what it saw), optionally only within radius of
		// a centre. Those for whom it wins (PerceptionModel::DistractionWins, rolls from the scene's
		// random generator) calm down. Returns them.
		std::vector<Entity> ExplainAway(float strength, std::string_view cause, std::optional<glm::vec3> center = std::nullopt,
			float radius = 0.0f, float spread = 0.0f);

		// Knocks an NPC out (or kills it): it stops perceiving and walking, its reaction ends, its
		// physics character is removed (the body lies where it fell) and it becomes a Body target
		// other NPCs can notice. Returns false when it was already down.
		bool KnockOut(Entity npc, VitalState state = VitalState::Unconscious);
		// Takes health from an NPC (adding Vitality with full health when missing); at 0 it dies
		// (KnockOut Dead). Returns the health left.
		float Damage(Entity npc, float amount);
		static bool IsAwake(Entity entity);

		// Each body and arrow is news to an observer once. Knows: has he already noticed it. Remember: from now on it is no
		// news to him (a checkpoint puts back what he knew).
		bool Knows(Entity observer, Entity target) const;
		void Remember(Entity observer, Entity target);

		// The speaker calls out what he is reacting to. Every other awake NPC who hears the shout
		// (loudness 0-10, like any noise) gets a Reported stimulus at the speaker's stimulus
		// position, one level weaker than the speaker's reaction. Returns those who took it.
		std::vector<Entity> Shout(Entity speaker, float loudness = 8.0f);

		// Full evaluation of what observer sees of target right now (changes no state but the target's RuntimeReflectance).
		VisibilityResult ComputeVisibility(Entity observer, Entity target);
		// What the observer makes of the glow of a light, marked as out of place or not (changes no state).
		GlowResult ComputeGlow(Entity observer, Entity light);
		// The clothing albedo vision weighs a target by: its Reflectance, or with ReflectanceFromModel the mean albedo
		// of the model it wears (Reflectance when it wears none). Also kept in PerceptionTarget.RuntimeReflectance.
		float VisionReflectance(Entity target);
		// Whether the observer's body and the target's are in contact: their capsules (the
		// character controllers, or the target's Radius) closer than the observer's TouchRange.
		bool IsTouching(Entity observer, Entity target);
		// Brightness at a point as perceived by NPC eyes (omnidirectional).
		float SampleLuminance(const glm::vec3& point);
		// Integrated extinction (fog + smoke) along a segment.
		float OpticalDepth(const glm::vec3& from, const glm::vec3& to);
		// Smoke's part of it (SmokeVolume).
		float SmokeOpticalDepth(const glm::vec3& from, const glm::vec3& to);

		// Guards see the light the fog scatters (on by default). Off: the model before it, where fog only
		// dims contrast. For comparisons and tuning (tests, the runtime's debug panel).
		void SetFogGlow(bool enabled) { m_FogGlow = enabled; }
		bool IsFogGlowEnabled() const { return m_FogGlow; }

		void SetLuminanceProvider(Scope<LuminanceProvider> provider) { m_Provider = std::move(provider); }

		// Light on the target's silhouette points this frame (shared by every observer).
		struct TargetLighting
		{
			std::vector<PointLighting> Points; // one per silhouette point, same order
			float Bounce = 0.0f;               // irradiance reflected up from the floor under the target
			float Time = -1.0f; // perception time of the last refresh
		};
		const TargetLighting& GetTargetLighting(Entity target);

		// A place a stray light falls on: rays from the light, the same directions every time.
		// 512 agree with 2048 to a few percent; 128 lost small bright corners.
		static constexpr int GlowRays = 512;
		struct GlowPoint
		{
			glm::vec3 Point{ 0.0f }; // a hair off the surface
			glm::vec3 Normal{ 0.0f, 1.0f, 0.0f };
			UUID Surface = UUID::Invalid;
			float Area = 0.0f;    // square metres of surface it stands for
			// Luminance with the light and without it. Shadow rays to every lamp are the expensive part, so it is worked
			// out for a place only once somebody can see it (LightGlowPoint).
			bool Measured = false;
			float With = 0.0f;
			float Without = 0.0f;
		};
		LuminanceProvider& GetLuminanceProvider() { return *m_Provider; }

		const std::vector<NoiseEvent>& GetRecentNoises() const { return m_RecentNoises; }

		// Testing aid (the runtime's debug panel): NPCs neither see, touch nor hear intruders (noises
		// an intruder makes, such as footsteps). Everything else (bodies, arrows, thrown objects) still counts.
		void SetIgnoreIntruders(bool ignore) { m_IgnoreIntruders = ignore; }
		bool IsIgnoringIntruders() const { return m_IgnoreIntruders; }
		// The same for one NPC (the runtime's inspector); the global switch above still applies to all.
		void SetIgnoresIntruders(Entity observer, bool ignore);
		bool IgnoresIntruders(Entity observer) const;

	private:
		void UpdateTargets(float dt);
		void ProcessNoises();
		// visionElapsed > 0 re-evaluates vision and adaptation over that much time.
		void UpdateObserver(Entity observer, float dt, float visionElapsed);
		// Refreshed once per VisionInterval; shared by every observer.
		std::vector<GlowPoint>& GetGlowPoints(Entity light);
		void LightGlowPoint(Entity light, GlowPoint& point);
		void NoticeGlows(Entity observer);
		// Whether the light hangs on an intruder (the testing switches hide his glow with him).
		bool IsIntrudersLight(Entity light) const;
		float EnvironmentLuminanceFor(Entity observer, float extraLuminanceSum, uint32_t extraSamples);
		// The share of a sight line the entity stops (RigidBodyComponent::SightStop): 0 not in the way, 1 a wall.
		float SightStop(UUID entity, const std::vector<UUID>& ignore);
		// A wall to the eye and the ear: it stops a sight line whole (leaves only thin it, and sound passes them).
		bool IsSightBlocker(UUID entity, const std::vector<UUID>& ignore);
		// The share of a sight line that gets from one point to another through leaves: 0 behind a wall.
		float SightTransmittance(const glm::vec3& from, const glm::vec3& to, const std::vector<UUID>& ignore);
		// Loudness left of a noise at an ear: straight, through what stands between (from `origin`), or around it.
		float LevelAtEar(const glm::vec3& position, const glm::vec3& origin, const glm::vec3& ear, const glm::vec3& feet, float loudness,
			float sensitivity, const std::function<bool(UUID)>& blocker);
		// Surface.SoundLoss of a body (negative: a wall).
		float SoundLossOf(UUID entity);
		// Levels lost by sound going straight from one point to another through doors (Surface.SoundLoss),
		// or nullopt when a wall is in the way. doorsOnly ignores everything but doors.
		std::optional<float> TransmissionLoss(const glm::vec3& from, const glm::vec3& to, const std::function<bool(UUID)>& blocker, bool doorsOnly);
		float HorizontalDistance(Entity a, Entity b);

	private:
		Scene& m_Scene;
		Scope<LuminanceProvider> m_Provider;
		AlbedoCache m_Albedo; // the models targets wear (PerceptionTarget.ReflectanceFromModel)
		std::vector<NoiseEvent> m_PendingNoises;
		std::vector<NoiseEvent> m_RecentNoises;
		bool m_IgnoreIntruders = false;
		bool m_FogGlow = true;
		std::unordered_set<UUID> m_IgnoringObservers;
		std::unordered_map<UUID, TargetLighting> m_TargetLighting;
		std::unordered_map<UUID, float> m_VisionTimers; // per observer, staggered so guards do not all think on one frame
		struct ObserverFocus
		{
			UUID Target = UUID::Invalid;
			float Stimulus = 0.0f;
		};
		std::unordered_map<UUID, ObserverFocus> m_Focus; // last evaluation of each observer
		std::unordered_map<UUID, UUID> m_Seeing;         // target each observer currently sees clearly (B >= 1)
		std::unordered_map<UUID, std::unordered_set<UUID>> m_Noticed; // bodies and arrows each observer has already noticed
		struct GlowLighting
		{
			std::vector<GlowPoint> Points;
			float Time = -1.0f;
		};
		std::unordered_map<UUID, GlowLighting> m_Glows; // per stray light
		std::unordered_map<UUID, std::unordered_map<UUID, glm::vec3>> m_NoticedGlows; // per observer: burning lights he noticed, and where they were
		float m_Time = 0.0f;
	};

}
