#include "TestHelpers.h"

#include "Penumbra/AI/PerceptionSystem.h"
#include "Penumbra/Core/Input.h"
#include "Penumbra/Project/Project.h"
#include "Penumbra/Scene/SceneSerializer.h"
#include "Penumbra/Scripting/ScriptEngine.h"

using namespace Penumbra;

// The thief's flint and steel (Scripts/Flint.lua, docs/research/FlintBrief.md) in the long dark passage of the manor's
// catacombs, with the real scripts. The watchman stands still there, his lantern out: the only light is the thief's.

namespace {

	struct Passage
	{
		Scene SceneInstance;

		// thiefYaw 0: his back to a watchman who stands down the passage (both look north); 180: his face.
		explicit Passage(const std::string& watchmanAt, int thiefYaw = 0)
		{
			std::string error;
			REQUIRE_MESSAGE(Project::Load(std::filesystem::path(PENUMBRA_DEMO_PROJECT_DIR) / "project.json", error), error);
			SceneInstance.SetAudioDeviceEnabled(false);
			REQUIRE_MESSAGE(SceneSerializer::Deserialize(SceneInstance, Project::GetAssetDirectory() / "Scenes/MayorsManor.pscene", error), error);
			Input::Reset();
			SceneInstance.OnRuntimeStart();
			Lua("local w = scene.find('CryptWatch'); w:script().on_update = function() end; nav.stop(w); w:set_position(" + watchmanAt + "); w:set_rotation(vec3(0, 0, 0)) "
				"local function out(e) for _, c in ipairs(e:children()) do if c:has('SpotLight') then c:set('SpotLight', { Enabled = false }) end out(c) end end out(w) "
				"local p = scene.find('Player'); p:set_position(vec3(23, -3.95, -17)); p:script().yaw = " + std::to_string(thiefYaw));
			Run(1.0f);
			Perception().RuntimeSuspicion = 0.0f;
			PerceptionSystem::Calm(Perception());
		}

		~Passage()
		{
			Input::Reset();
			SceneInstance.OnRuntimeStop();
			Project::Unload();
		}

		Penumbra::Entity Entity(const std::string& name)
		{
			Penumbra::Entity entity = SceneInstance.FindEntityByName(name);
			REQUIRE_MESSAGE(entity, name);
			return entity;
		}

		std::string Lua(const std::string& code)
		{
			std::string output;
			REQUIRE_MESSAGE(SceneInstance.GetScriptEngine()->Execute(code, output), output);
			return output;
		}

		bool Strike() { return Lua("return scene.find('Player'):script():strike_flint()") == "true"; }
		float Gem() { return Entity("Player").GetComponent<PerceptionTargetComponent>().RuntimeLightGem; }
		PerceptionComponent& Perception() { return Entity("CryptWatch").GetComponent<PerceptionComponent>(); }
		void Run(float seconds) { Test::Simulate(SceneInstance, seconds); }
	};

	constexpr const char* InTheCrypt = "vec3(8, -3.95, -4)";
	constexpr const char* DownThePassage = "vec3(23, -3.95, -7)";

}

TEST_SUITE("World")
{
	TEST_CASE("Flint: struck, the light gem jumps and falls back within the burn; no second strike before the pause")
	{
		Passage passage(InTheCrypt);
		const float dark = passage.Gem();
		CHECK(dark < 0.1f);
		CHECK_FALSE(passage.SceneInstance.FindEntityByName("FlintLight")); // nothing in the scene until he strikes
		REQUIRE(passage.Strike());
		passage.Run(0.2f);
		const float flare = passage.Gem();
		CHECK(flare > 0.5f);
		CHECK(passage.Entity("FlintLight").GetComponent<PointLightComponent>().Enabled);
		CHECK(passage.Entity("Flint").GetComponent<MeshComponent>().Visible);
		passage.Run(1.0f);
		CHECK(passage.Gem() < flare);
		CHECK_FALSE(passage.Strike()); // still burning
		passage.Run(0.5f);
		CHECK(passage.Gem() == doctest::Approx(dark).epsilon(0.05));
		CHECK_FALSE(passage.Entity("FlintLight").GetComponent<PointLightComponent>().Enabled);
		CHECK_FALSE(passage.Entity("Flint").GetComponent<MeshComponent>().Visible);
		CHECK_FALSE(passage.Strike()); // out, but the pause is 2.5 s
		passage.Run(1.0f);
		CHECK(passage.Strike());
		CHECK(passage.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Flint: not with the hand taken (aiming, a swing, a body, a lock); a menu or a hiding place lets it burn down")
	{
		Passage passage(InTheCrypt);
		for (const std::string taken : { "aiming", "carrying", "busy", "hidden_in" })
		{
			INFO(taken);
			CHECK(passage.Lua("local p = scene.find('Player'):script(); local was = p." + taken + "; p." + taken + " = {}; local lit = p:strike_flint(); p." + taken +
				" = was; return lit") == "false");
		}
		CHECK(passage.Lua("local p = scene.find('Player'):script(); p.swing_timer = 0.3; local lit = p:strike_flint(); p.swing_timer = 0; return lit") == "false");
		// Taken while it burns, the hand puts it out.
		REQUIRE(passage.Strike());
		passage.Run(0.2f);
		REQUIRE(passage.Entity("FlintLight").GetComponent<PointLightComponent>().Enabled);
		passage.Lua("scene.find('Player'):script():blackjack()");
		passage.Run(0.1f);
		CHECK_FALSE(passage.Entity("FlintLight").GetComponent<PointLightComponent>().Enabled);
		CHECK_FALSE(passage.Entity("Flint").GetComponent<MeshComponent>().Visible);
		passage.Run(2.5f);
		REQUIRE(passage.Strike());
		passage.Lua("game.set('ui_open', true)"); // the thief stands still, his script returns early
		passage.Run(1.6f);
		CHECK_FALSE(passage.Entity("FlintLight").GetComponent<PointLightComponent>().Enabled);
		CHECK(passage.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Flint: a guard he faces, ten metres down the dark passage, sees nobody until it is struck, then raises the alarm")
	{
		Passage passage(DownThePassage, 180);
		passage.Run(4.0f);
		REQUIRE(passage.Perception().RuntimeState == AwarenessState::Unaware);
		REQUIRE(passage.Strike());
		passage.Run(1.5f);
		CHECK(passage.Perception().RuntimeState == AwarenessState::Alarmed);
		CHECK(passage.Perception().RuntimeStimulusCause == "Seen");
	}

	TEST_CASE("Flint: with his back to the guard he is no more than a glow on the walls: the guard comes to look, without an alarm")
	{
		Passage passage(DownThePassage);
		passage.Lua("scene.find('CryptWatch'):script().on_update = nil"); // his own mind again (the class's)
		REQUIRE(passage.Perception().RuntimeState == AwarenessState::Unaware);
		REQUIRE(passage.Strike());
		passage.Run(0.5f);
		CHECK(passage.Perception().RuntimeState == AwarenessState::Investigating);
		CHECK(passage.Perception().RuntimeStimulusCause == "Glow");
		CHECK(passage.Lua("return scene.find('CryptWatch'):script().bark_text or ''").find("ight") != std::string::npos); // "Was that a light?"
		CHECK(passage.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Flint: a servant who sees its glow stops and stares; he does not run for the bell")
	{
		Passage passage(InTheCrypt);
		// The scullion in the dark passage instead of the watchman, the thief's back to him.
		passage.Lua("local s = scene.find('Scullion'); nav.stop(s); s:set_position(vec3(23, -3.95, -7)); s:set_rotation(vec3(0, 0, 0)); s:script().points = {}");
		passage.Run(4.0f);
		REQUIRE(passage.Strike());
		passage.Run(1.0f);
		CHECK(passage.Lua("local s = scene.find('Scullion'); local r = ai.reaction(s); return r.cause == 'Glow' and r.state == 'Suspicious'") == "true");
		CHECK(passage.Lua("local s = scene.find('Scullion'):script(); return s.fleeing == nil and s.rang == 0") == "true");
		CHECK(passage.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Flint: a guard behind the walls neither sees nor hears it")
	{
		Passage passage(InTheCrypt);
		passage.Run(2.0f);
		REQUIRE(passage.Strike());
		passage.Run(2.0f);
		CHECK(passage.Perception().RuntimeState == AwarenessState::Unaware);
		CHECK(passage.Perception().RuntimeSuspicion == 0.0f);
	}
}
