#include "TestHelpers.h"

#include "Penumbra/AI/PerceptionModel.h"
#include "Penumbra/AI/PerceptionSystem.h"

#include <glm/gtc/constants.hpp>

using namespace Penumbra;

// A light that does not belong there (StrayLightComponent), seen on what it lights: docs/Perception.md, "A glow round the
// corner". A dark stone corridor (x -1.5..1.5) runs from the guard at the origin down -Z to a wall at z -16; a side
// corridor (z -13..-16) leaves it there to the right, where the thief stands with a light in his hand.

namespace {

	struct Corner
	{
		Test::TemporaryProject Project;
		Scene SceneInstance;
		Entity Guard, Thief, Light;

		explicit Corner(const glm::vec3& thief, float ambient = 0.003f, bool stray = true)
		{
			SceneInstance.SetAudioDeviceEnabled(false);
			Entity environment = SceneInstance.CreateEntityWithUUID(UUID(1), "Environment");
			environment.AddComponent<EnvironmentComponent>().AmbientColor = glm::vec3(ambient);
			const glm::vec4 stone(0.3f, 0.29f, 0.28f, 1.0f);
			Test::CreateBox(SceneInstance, "Floor", { 4.0f, -0.5f, -8.0f }, { 10.0f, 0.5f, 15.0f }, stone);
			Test::CreateBox(SceneInstance, "Roof", { 4.0f, 3.5f, -8.0f }, { 10.0f, 0.5f, 15.0f }, stone);
			Test::CreateBox(SceneInstance, "West", { -1.75f, 1.5f, -8.0f }, { 0.25f, 1.5f, 15.0f }, stone);
			Test::CreateBox(SceneInstance, "End", { 4.0f, 1.5f, -16.25f }, { 10.0f, 1.5f, 0.25f }, stone);
			Test::CreateBox(SceneInstance, "Inner", { 6.5f, 1.5f, -3.5f }, { 5.0f, 1.5f, 9.5f }, stone);

			Guard = SceneInstance.CreateEntityWithUUID(UUID(1000), "Guard");
			Guard.AddComponent<PerceptionComponent>();
			Thief = SceneInstance.CreateEntityWithUUID(UUID(1001), "Thief");
			Thief.Transform().Translation = thief;
			Thief.AddComponent<PerceptionTargetComponent>().Reflectance = 0.1f;
			Light = SceneInstance.CreateEntityWithUUID(UUID(1002), "Flint");
			SceneInstance.SetParent(Light, Thief, false);
			Light.Transform().Translation = { -0.3f, 1.2f, 0.0f };
			auto& light = Light.AddComponent<PointLightComponent>();
			light.Color = { 1.0f, 0.6f, 0.28f };
			light.Intensity = 4.0f;
			light.Range = 5.0f;
			light.SourceRadius = 0.35f;
			light.Enabled = false;
			if (stray)
				Light.AddComponent<StrayLightComponent>();
		}

		void Start()
		{
			SceneInstance.OnRuntimeStart();
			Run(1.0f);
		}
		PerceptionComponent& Eyes() { return Guard.GetComponent<PerceptionComponent>(); }
		GlowResult Glow() { return SceneInstance.GetPerceptionSystem()->ComputeGlow(Guard, Light); }
		void Run(float seconds) { Test::Simulate(SceneInstance, seconds); }
		// The light on for a while; what the guard made of it just after it came on.
		GlowResult Strike(float seconds = 1.5f)
		{
			Light.GetComponent<PointLightComponent>().Enabled = true;
			Run(1.0f / 60.0f); // the lights of a frame are gathered at its start
			const GlowResult glow = Glow();
			Run(seconds);
			Light.GetComponent<PointLightComponent>().Enabled = false;
			return glow;
		}
	};

}

TEST_SUITE("Perception")
{
	TEST_CASE("Glow: the plainer it is, the stronger the reaction, up to the NPC's own GlowAlarm")
	{
		using namespace PerceptionModel;
		CHECK(GlowStrength(1.0f, 4.0f, 5.0f) == doctest::Approx(4.0f));
		CHECK(GlowStrength(2.0f, 4.0f, 5.0f) == doctest::Approx(4.5f));
		CHECK(GlowStrength(9.0f, 4.0f, 5.0f) == doctest::Approx(5.0f));
		CHECK(GlowStrength(1.0f, 4.0f, 3.0f) == doctest::Approx(3.0f)); // a servant only stares, however plain
		CHECK(GlowStrength(9.0f, 4.0f, 3.0f) == doctest::Approx(3.0f));
		CHECK(GlowStrength(9.0f, 4.0f, 0.0f) == 0.0f);
		// A disc of the reference size (0.05 rad across) counts in full, one half as wide by half.
		const float full = glm::pi<float>() * 0.025f * 0.025f;
		CHECK(GlowSizeFactor(full, 0.05f) == doctest::Approx(1.0f).epsilon(0.01));
		CHECK(GlowSizeFactor(full * 0.25f, 0.05f) == doctest::Approx(0.5f).epsilon(0.01));
		CHECK(GlowSizeFactor(0.0f, 0.05f) == 0.0f);
	}

	TEST_CASE("Glow: round the corner a guard comes to look at the lit place, not at the thief, and raises no alarm; deep inside it does not show")
	{
		float before = 11.0f;
		for (const float x : { 2.5f, 4.0f })
		{
			INFO(x);
			Corner corner({ x, 0.0f, -14.5f });
			corner.Start();
			REQUIRE(corner.Eyes().RuntimeState == AwarenessState::Unaware);
			const GlowResult glow = corner.Strike();
			CHECK(glow.Stimulus >= 1.0f);
			CHECK(corner.Eyes().RuntimeState == AwarenessState::Investigating);
			CHECK(corner.Eyes().RuntimeStimulusKind == StimulusKind::Seen);
			CHECK(corner.Eyes().RuntimeStimulusCause == "Glow");
			CHECK(corner.Eyes().RuntimeSuspicion == 0.0f); // he has not seen anybody
			CHECK(corner.Eyes().RuntimeReactionStrength < before); // the deeper, the fainter
			before = corner.Eyes().RuntimeReactionStrength;
			// On the floor under a wall he sees (past the corner his eye reaches x 1.85 at the end wall), short of the thief.
			const glm::vec3 place = corner.Eyes().RuntimeLastStimulusPosition;
			CHECK(place.x < 1.9f);
			CHECK(place.y == doctest::Approx(0.0f).epsilon(0.05));
			CHECK(glm::distance(place, corner.SceneInstance.GetWorldPosition(corner.Thief)) > 1.0f);
		}
		Corner deep({ 6.0f, 0.0f, -14.5f });
		deep.Start();
		CHECK(deep.Strike().Stimulus < 1.0f);
		CHECK(deep.Eyes().RuntimeState == AwarenessState::Unaware);
	}

	TEST_CASE("Glow: a lamp that belongs there, a lit room, a wall, a guard who looks away or does not care: nothing")
	{
		auto unaware = [](Corner& corner) {
			corner.Start();
			corner.Strike();
			CHECK(corner.Eyes().RuntimeState == AwarenessState::Unaware);
			CHECK_FALSE(corner.Eyes().RuntimeHasStimulus);
		};
		const glm::vec3 inside(4.0f, 0.0f, -14.5f);
		SUBCASE("a lamp of the house") { Corner corner(inside, 0.003f, false); unaware(corner); }
		SUBCASE("the mark switched off") { Corner corner(inside); corner.Light.GetComponent<StrayLightComponent>().Enabled = false; unaware(corner); }
		SUBCASE("a lit room") { Corner corner(inside, 1.0f); unaware(corner); }
		SUBCASE("a wall between") { Corner corner(inside); Test::CreateBox(corner.SceneInstance, "Door", { 0.0f, 1.5f, -9.0f }, { 1.5f, 1.5f, 0.1f }); unaware(corner); }
		SUBCASE("he looks away") { Corner corner(inside); corner.Guard.Transform().Rotation = Math::LookRotation({ 0.0f, 0.0f, 1.0f }); unaware(corner); }
		SUBCASE("he does not care") { Corner corner(inside); corner.Eyes().GlowAlarm = 0.0f; unaware(corner); }
		SUBCASE("he carries it himself") { Corner corner({ 0.0f, 0.0f, -30.0f }); corner.SceneInstance.SetParent(corner.Light, corner.Guard, false); unaware(corner); }
		SUBCASE("too far for his eyes") { Corner corner(inside); corner.Eyes().ViewDistance = 8.0f; unaware(corner); }
	}

	TEST_CASE("Glow: leaves and smoke in between thin it")
	{
		const glm::vec3 inside(2.5f, 0.0f, -14.5f);
		Corner clear(inside);
		clear.Start();
		const GlowResult plain = clear.Strike();
		auto leaves = [&](float density) {
			Corner corner(inside);
			Entity hedge = Test::CreateBox(corner.SceneInstance, "Hedge", { 0.0f, 1.5f, -9.0f }, { 1.5f, 1.5f, 0.3f });
			auto& body = hedge.HasComponent<RigidBodyComponent>() ? hedge.GetComponent<RigidBodyComponent>() : hedge.AddComponent<RigidBodyComponent>();
			body.SightDensity = density;
			corner.Start();
			return corner.Strike();
		};
		const GlowResult thin = leaves(0.5f);
		CHECK(thin.SolidAngle < plain.SolidAngle * 0.6f);
		CHECK(thin.Stimulus >= 1.0f);
		CHECK(leaves(1.0f).Stimulus == 0.0f);

		Corner smoky(inside);
		Entity cloud = smoky.SceneInstance.CreateEntity("Smoke");
		cloud.Transform().Translation = { 0.0f, 1.5f, -7.0f };
		cloud.AddComponent<SmokeVolumeComponent>().Radius = 2.0f;
		smoky.Start();
		CHECK(smoky.Strike().Stimulus < 1.0f);
		CHECK(smoky.Eyes().RuntimeState == AwarenessState::Unaware);
	}

	TEST_CASE("Glow: a servant only stares; the debug switch that hides the thief hides his light")
	{
		Corner servant({ 2.5f, 0.0f, -14.5f });
		servant.Eyes().GlowAlarm = 3.0f;
		servant.Start();
		servant.Strike();
		CHECK(servant.Eyes().RuntimeState == AwarenessState::Suspicious);
		CHECK(servant.Eyes().RuntimeStimulusCause == "Glow");

		Corner blind({ 2.5f, 0.0f, -14.5f });
		blind.Start();
		blind.SceneInstance.GetPerceptionSystem()->SetIgnoreIntruders(true);
		blind.Strike();
		CHECK(blind.Eyes().RuntimeState == AwarenessState::Unaware);
	}

	TEST_CASE("Glow: one light is news once while it burns, again when it moves on or is struck anew")
	{
		Corner corner({ 2.5f, 0.0f, -14.5f });
		corner.Start();
		corner.Light.GetComponent<PointLightComponent>().Enabled = true;
		corner.Run(0.3f);
		REQUIRE(corner.Eyes().RuntimeState == AwarenessState::Investigating);
		const float first = corner.Eyes().RuntimeReactionTime;
		corner.Run(3.0f);
		CHECK(corner.Eyes().RuntimeReactionTime < first - 2.5f); // his interest fades while it burns on
		corner.Light.GetComponent<PointLightComponent>().Enabled = false;
		corner.Run(0.3f);
		const float fading = corner.Eyes().RuntimeReactionTime;
		corner.Strike(0.3f);
		CHECK(corner.Eyes().RuntimeReactionTime > fading + 1.0f);
	}

	TEST_CASE("Glow: an intruder in sight outweighs it, and the same scene gives the same answer")
	{
		Corner sight({ 0.0f, 0.0f, -8.0f });
		sight.Start();
		sight.Strike();
		CHECK(sight.Eyes().RuntimeState == AwarenessState::Alarmed);
		CHECK(sight.Eyes().RuntimeStimulusCause == "Seen");

		auto run = [] {
			Corner corner({ 4.0f, 0.0f, -14.5f });
			corner.Start();
			const GlowResult glow = corner.Strike();
			return std::make_tuple(glow.Stimulus, glow.Seen.size(), glow.Position.x, glow.Position.z, corner.Eyes().RuntimeReactionTime);
		};
		CHECK(run() == run());
	}
}
