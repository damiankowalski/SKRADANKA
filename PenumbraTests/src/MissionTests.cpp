#include "TestHelpers.h"

#include "Penumbra/AI/PerceptionSystem.h"
#include "Penumbra/Asset/AssetManager.h"
#include "Penumbra/Project/Project.h"
#include "Penumbra/Scene/GameState.h"
#include "Penumbra/Scene/SceneSerializer.h"
#include "Penumbra/Scripting/ScriptEngine.h"

#include <algorithm>
#include <map>

using namespace Penumbra;

// The mission loop on the demo's Stealth level with the real scripts: the menu's choice of
// difficulty, loot, pickpocketing, objectives, the gate and the end-of-mission summary.

namespace {

	struct Demo
	{
		Scene SceneInstance;

		explicit Demo(const std::string& scenePath, const std::string& difficulty = "")
		{
			std::string error;
			REQUIRE_MESSAGE(Project::Load(std::filesystem::path(PENUMBRA_DEMO_PROJECT_DIR) / "project.json", error), error);
			SceneInstance.SetAudioDeviceEnabled(false);
			REQUIRE_MESSAGE(SceneSerializer::Deserialize(SceneInstance, Project::GetAssetDirectory() / scenePath, error), error);
			if (!difficulty.empty())
				SceneInstance.GetGameState()["difficulty"] = difficulty;
		}

		~Demo()
		{
			SceneInstance.OnRuntimeStop();
			Project::Unload();
		}

		// The Stealth level, quiet: no weather, no kitchen noises, the thief unseen at position facing yaw.
		void PrepareManor(const glm::vec3& playerPosition, float playerYaw, const std::string& guardBWaypoints = "")
		{
			auto& world = Entity("World").GetComponent<ScriptComponent>().Properties;
			world["storms"] = false;
			world["dogs"] = false;
			Entity("KitchenZone").GetComponent<ScriptComponent>().Properties["chance_scale"] = 0.0;
			if (!guardBWaypoints.empty())
				Entity("GuardB").GetComponent<ScriptComponent>().Properties["waypoints"] = guardBWaypoints;
			Penumbra::Entity player = Entity("Player");
			player.Transform().Translation = playerPosition;
			player.Transform().SetEulerDegrees({ 0.0f, playerYaw, 0.0f });
			player.GetComponent<PerceptionTargetComponent>().SilhouettePoints.clear();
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

		// Evaluates a Lua condition with M = the mission module.
		bool Holds(const std::string& condition)
		{
			return Lua("local M = require('Scripts/Mission/Mission'); return " + condition) == "true";
		}

		void Run(float seconds) { Test::Simulate(SceneInstance, seconds); }
	};

}

TEST_SUITE("Mission")
{
	TEST_CASE("Game values parse from the command line and outlive a scene load")
	{
		GameState values;
		std::string error;
		REQUIRE(ParseGameValues("difficulty=Hard, lives=3,cheats=true,name=", values, error));
		CHECK(std::get<std::string>(values["difficulty"]) == "Hard");
		CHECK(std::get<double>(values["lives"]) == 3.0);
		CHECK(std::get<bool>(values["cheats"]) == true);
		CHECK(std::get<std::string>(values["name"]).empty());
		CHECK_FALSE(ParseGameValues("oops", values, error));
		CHECK_FALSE(error.empty());
		CHECK(values.size() == 4); // unchanged by the bad one

		// What the hosts do on scene.load: the next scene gets the state of the one that asked.
		Demo menu("Scenes/Menu.pscene");
		menu.SceneInstance.OnRuntimeStart();
		menu.Lua("game.set('difficulty', 'Expert'); game.set('score', 40)");
		Scene next;
		next.SetGameState(menu.SceneInstance.GetGameStateRef());
		CHECK(std::get<std::string>(next.GetGameState()["difficulty"]) == "Expert");
		CHECK(std::get<double>(next.GetGameState()["score"]) == 40.0);
		std::string output;
		CHECK_FALSE(menu.SceneInstance.GetScriptEngine()->Execute("game.set('bad', {})", output));
	}

	TEST_CASE("The menu starts the mission at the chosen difficulty")
	{
		Demo menu("Scenes/Menu.pscene");
		menu.SceneInstance.OnRuntimeStart();
		menu.Run(0.1f);
		CHECK(menu.Lua("return scene.find('Menu'):script():difficulty()") == "\"Normal\"");
		CHECK(menu.Lua("return scene.find('Menu'):script():choose(3)") == "\"Expert\"");
		menu.Lua("scene.find('Menu'):script():pick_mission(2)");
		// What an earlier mission carried between its scenes is forgotten.
		menu.Lua("game.set('carried_scene', 'Scenes/Street.pscene'); game.set('carried_loot', 500)");
		CHECK(menu.Lua("return scene.find('Menu'):script():begin()") == "\"Expert\"");
		CHECK(menu.SceneInstance.GetGameState().count("carried_scene") == 0);
		CHECK(menu.SceneInstance.GetGameState().count("carried_loot") == 0);
		REQUIRE(menu.SceneInstance.GetRequestedScene());
		CHECK(*menu.SceneInstance.GetRequestedScene() == "Scenes/Stealth.pscene");
		CHECK(std::get<std::string>(menu.SceneInstance.GetGameState()["difficulty"]) == "Expert");
		CHECK(menu.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("The menu offers both missions; the one chosen is remembered for the next visit")
	{
		{
			Demo menu("Scenes/Menu.pscene");
			menu.SceneInstance.OnRuntimeStart();
			menu.Run(0.1f);
			CHECK(menu.Lua("return scene.find('Menu'):script().definition.name") == "\"The Mayor's Leftovers\"");
			CHECK(menu.Lua("return scene.find('Menu'):script():pick_mission(2)") == "\"The Ashcombe Manor\"");
			CHECK(menu.Lua("return scene.find('Menu'):script():pick_mission(3)") == "\"The Ashcombe Manor\""); // no third
			CHECK(menu.Lua("return scene.find('Menu'):script():begin()") == "\"Normal\"");
			REQUIRE(menu.SceneInstance.GetRequestedScene());
			CHECK(*menu.SceneInstance.GetRequestedScene() == "Scenes/Stealth.pscene");
			CHECK(std::get<std::string>(menu.SceneInstance.GetGameState()["mission"]) == "Scripts/Missions/Manor");
			CHECK(menu.SceneInstance.GetScriptEngine()->GetErrors().empty());
		}
		// Back at the menu (a new scene with the game's values): the last mission is chosen again.
		Demo menu("Scenes/Menu.pscene");
		menu.SceneInstance.GetGameState()["mission"] = std::string("Scripts/Missions/Manor");
		menu.SceneInstance.OnRuntimeStart();
		menu.Run(0.1f);
		CHECK(menu.Lua("return scene.find('Menu'):script().definition.name") == "\"The Ashcombe Manor\"");
		CHECK(menu.Lua("return scene.find('Menu'):script():pick_mission(1)") == "\"The Mayor's Leftovers\"");
		menu.Lua("scene.find('Menu'):script():begin()");
		CHECK(menu.SceneInstance.GetRequestedScene().value_or("") == "Scenes/Tavern.pscene");
	}

	TEST_CASE("Loot is counted; the gate lets the thief out only once the objectives are done; the summary follows")
	{
		Demo demo("Scenes/Stealth.pscene"); // no difficulty chosen: Normal
		demo.PrepareManor({ 10.0f, 0.05f, -11.5f }, 180.0f);
		demo.SceneInstance.OnRuntimeStart();
		demo.Run(0.1f);
		CHECK(demo.Holds("M.current.difficulty == 'Normal' and #M.current.objectives == 2"));
		CHECK(demo.Holds("M.current.total_items == 11"));

		CHECK(demo.Lua("return scene.find('Gate'):script():reach()") == "false");
		CHECK(demo.Holds("M.current.state == 'running'"));

		// Taken as E would (Player:use on what is under the crosshair calls on_use).
		demo.Lua("scene.find('GoldGoblet'):script():on_use(scene.find('Player'))");
		demo.Lua("local box = scene.find('JewelBox'):script(); box:on_use(scene.find('Player')); "
				 "box:on_use(scene.find('Player'))"); // the second time it is gone already: nothing more
		demo.Run(0.1f);
		CHECK(demo.Holds("M.current.loot == 350 and M.current.loot_items == 2"));
		CHECK_FALSE(demo.SceneInstance.FindEntityByName("GoldGoblet"));

		CHECK(demo.Lua("return scene.find('Gate'):script():reach()") == "true");
		CHECK(demo.Holds("M.current.state == 'complete' and M.over()"));
		const std::string summary = demo.Lua("local M = require('Scripts/Mission/Mission'); return table.concat(M.summary(M.current), '|')");
		CHECK(summary.find("Loot            350  (2 of 11 pieces)") != std::string::npos);
		CHECK(summary.find("The Ashcombe Manor  -  Normal") != std::string::npos);
		CHECK(demo.Lua("return scene.find('Mission'):script():continue()") == "\"menu\"");
		CHECK(demo.SceneInstance.GetRequestedScene().value_or("") == "Scenes/Menu.pscene");
		CHECK(demo.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Pickpocketing: purse and key from behind a calm guard; a guard on alert feels the hand")
	{
		// The captain (GuardB) waits at WP_B1 (14, 12) facing +Z; the thief stands behind him.
		Demo demo("Scenes/Stealth.pscene", "Hard");
		demo.PrepareManor({ 14.0f, 0.05f, 11.1f }, 180.0f, "WP_B1");
		demo.SceneInstance.OnRuntimeStart();
		demo.Run(1.0f);
		REQUIRE(demo.Entity("GuardB").GetComponent<PerceptionComponent>().RuntimeState == AwarenessState::Unaware);
		CHECK(demo.Holds("#M.current.objectives == 4")); // loot 500, the key, spare the servants, escape
		CHECK(demo.Lua("return scene.find('Player'):script():interaction_prompt()") == "\"[F] pick the purse (100)\"");

		// On alert he feels it and turns on the thief.
		demo.Lua("ai.notify(scene.find('GuardB'), vec3(20, 0, 20), 7.5, 'Noise')");
		CHECK(demo.Lua("return scene.find('Player'):script():use()") == "\"noticed\"");
		CHECK(demo.Entity("GuardB").GetComponent<PerceptionComponent>().RuntimeStimulusCause == "Theft");
		CHECK(demo.Entity("GuardB").GetComponent<PerceptionComponent>().RuntimeState == AwarenessState::Alarmed);
		CHECK(demo.Holds("M.current.loot == 0"));

		// Calm again: purse, then key.
		demo.Lua("ai.calm(scene.find('GuardB'))");
		CHECK(demo.Lua("return scene.find('Player'):script():use()") == "\"pickpocket\"");
		CHECK(demo.Lua("return scene.find('Player'):script():interaction_prompt()") == "\"[F] pick the cellar key\"");
		CHECK(demo.Lua("return scene.find('Player'):script():use()") == "\"pickpocket\"");
		demo.Run(0.1f);
		CHECK(demo.Holds("M.current.loot == 100 and M.current.stats.pickpocketed == 2 and M.current.items.CellarKey"));
		CHECK(demo.Holds("M.status(M.current, M.current.objectives[2]) == 'done'"));
		CHECK(demo.Entity("GuardB").GetComponent<PerceptionComponent>().RuntimeState == AwarenessState::Unaware);
		CHECK(demo.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Kills and knockouts are counted; Hard forbids killing the servants, Expert anyone")
	{
		{
			Demo demo("Scenes/Stealth.pscene", "Hard");
			demo.PrepareManor({ -17.0f, 0.05f, -17.0f }, 0.0f);
			demo.SceneInstance.OnRuntimeStart();
			demo.Run(0.1f);
			demo.Lua("ai.knock_out(scene.find('GuardA'))");
			demo.Run(0.1f);
			CHECK(demo.Holds("M.current.stats.knockouts == 1 and M.current.stats.kills == 0"));
			demo.Lua("ai.damage(scene.find('GuardA'), 100)"); // finished off: a kill, no longer a knockout
			demo.Run(0.1f);
			CHECK(demo.Holds("M.current.stats.knockouts == 0 and M.current.stats.kills == 1"));
			CHECK(demo.Holds("M.current.state == 'running'")); // a guard is not a servant
			demo.Lua("ai.damage(scene.find('Servant'), 100)");
			demo.Run(0.1f);
			CHECK(demo.Holds("M.current.state == 'failed' and M.current.reason == 'You killed Servant.'"));
			CHECK(demo.Holds("M.status(M.current, M.current.objectives[3]) == 'failed'"));
			CHECK(demo.Lua("return scene.find('Mission'):script():continue()") == "\"retry\"");
			CHECK(demo.SceneInstance.GetRequestedScene().value_or("") == "Scenes/Stealth.pscene");
			CHECK(demo.SceneInstance.GetScriptEngine()->GetErrors().empty());
		}
		{
			Demo demo("Scenes/Stealth.pscene", "Expert");
			demo.PrepareManor({ -17.0f, 0.05f, -17.0f }, 0.0f);
			demo.SceneInstance.OnRuntimeStart();
			demo.Run(0.1f);
			CHECK(demo.Holds("M.current.objectives[1].target == 700"));
			demo.Lua("ai.damage(scene.find('GuardA'), 100)");
			demo.Run(0.1f);
			CHECK(demo.Holds("M.current.state == 'failed' and M.current.reason == 'You killed GuardA.'"));
			// Over: the thief stands still and guards no longer catch him.
			CHECK(demo.Holds("M.over()"));
		}
	}

	TEST_CASE("The street's stone fronts run without a gap: nothing plain shows between the houses' ground floors")
	{
		Demo street("Scenes/Street.pscene");
		// What each front's walls cover along the lane (drawn meshes, turned a quarter: their X runs along Z).
		std::map<char, std::vector<std::pair<float, float>>> fronts;
		for (auto [handle, tag, mesh] : street.SceneInstance.GetAllEntitiesWith<TagComponent, MeshComponent>().each())
		{
			if (!tag.Tag.starts_with("Street_GroundW") && !tag.Tag.starts_with("Street_GroundE"))
				continue;
			const std::shared_ptr<const MeshData> data = AssetManager::GetMesh(mesh.Mesh);
			REQUIRE_MESSAGE(data, mesh.Mesh);
			const float z = street.Entity(tag.Tag).Transform().Translation.z;
			const float half = (data->Bounds.Max.x - data->Bounds.Min.x) * 0.5f;
			fronts[tag.Tag[13]].emplace_back(z - half, z + half);
		}
		REQUIRE(fronts.size() == 2);
		for (auto& [side, walls] : fronts)
		{
			INFO(side);
			std::sort(walls.begin(), walls.end());
			float covered = -16.0f;
			for (const auto& [from, to] : walls)
			{
				CHECK(from <= covered + 0.01f);
				covered = std::max(covered, to);
			}
			CHECK(covered >= 15.99f);
		}
	}

	TEST_CASE("The street's plain walls stop bodies where its relief stones are drawn")
	{
		// The fronts are drawn by one model a house (PropGen street_stone), their faces 3.4 m from the lane's middle; what
		// stops a body is the kit's plain walls, which nothing draws. Above the doors, under the lanterns;
		// ivy hangs up to 10 cm in front.
		Demo street("Scenes/Street.pscene");
		for (auto [handle, tag] : street.SceneInstance.GetAllEntitiesWith<TagComponent>().each())
			if (tag.Tag.starts_with("Street_Wall"))
				CHECK_MESSAGE(!street.Entity(tag.Tag).HasComponent<MeshComponent>(), tag.Tag);
		street.SceneInstance.OnRuntimeStart();
		street.Run(0.1f);
		CHECK(street.Lua("local bad = 0 for side = -1, 1, 2 do for z = -15.5, 15.5 do "
						 "local hit = physics.raycast(vec3(0, 2.6, z), vec3(side, 0, 0), 6) "
						 "if not hit or math.abs(hit.point.x) > 3.41 or math.abs(hit.point.x) < 3.3 then bad = bad + 1 end end end return bad") == "0");
	}

	TEST_CASE("The tavern's door leads into the street and back: F loads the other scene, the thief comes out at its door")
	{
		// The street: F at the tavern's door asks for the tavern and names where he comes out there.
		{
			Demo street("Scenes/Street.pscene");
			street.SceneInstance.OnRuntimeStart();
			street.Run(0.1f);
			CHECK(street.Lua("return scene.find('Street_DoorW4'):script().use_prompt") == "\"go into the tavern\"");
			street.Lua("scene.find('Street_DoorW4'):script():on_use(scene.find('Player'))");
			REQUIRE(street.SceneInstance.GetRequestedScene());
			CHECK(*street.SceneInstance.GetRequestedScene() == "Scenes/Tavern.pscene");
			CHECK(std::get<std::string>(street.SceneInstance.GetGameState()["arrival"]) == "FromStreet");
			CHECK(street.SceneInstance.GetScriptEngine()->GetErrors().empty());
		}
		// The tavern loaded with that value: wherever the scene put the thief, he stands at FromStreet, facing its way,
		// and the value is used up.
		{
			Demo tavern("Scenes/Tavern.pscene");
			tavern.SceneInstance.GetGameState()["arrival"] = std::string("FromStreet");
			tavern.Entity("Player").Transform().Translation = { 0.0f, 0.05f, 0.0f };
			tavern.SceneInstance.OnRuntimeStart();
			tavern.Run(0.2f);
			const glm::vec3 arrival = tavern.Entity("FromStreet").Transform().Translation;
			const glm::vec3 thief = tavern.Entity("Player").Transform().Translation;
			CHECK(glm::length(glm::vec2(thief.x - arrival.x, thief.z - arrival.z)) < 0.2f);
			CHECK(tavern.Lua("return math.abs(scene.find('Player'):script().yaw) < 1") == "true");
			CHECK(tavern.SceneInstance.GetGameState().count("arrival") == 0);
			// Its own door leads back out.
			tavern.Lua("scene.find('Tavern_Door'):script():on_use(scene.find('Player'))");
			REQUIRE(tavern.SceneInstance.GetRequestedScene());
			CHECK(*tavern.SceneInstance.GetRequestedScene() == "Scenes/Street.pscene");
			CHECK(std::get<std::string>(tavern.SceneInstance.GetGameState()["arrival"]) == "FromTavern");
			CHECK(tavern.SceneInstance.GetScriptEngine()->GetErrors().empty());
		}
		// Loaded any other way (no value, or one naming another place), the scene keeps its own start.
		{
			Demo tavern("Scenes/Tavern.pscene");
			tavern.SceneInstance.GetGameState()["arrival"] = std::string("Elsewhere");
			tavern.Entity("Player").Transform().Translation = { 0.0f, 0.05f, 0.0f };
			tavern.SceneInstance.OnRuntimeStart();
			tavern.Run(0.2f);
			const glm::vec3 thief = tavern.Entity("Player").Transform().Translation;
			CHECK(glm::length(glm::vec2(thief.x, thief.z)) < 0.3f);
			CHECK(std::get<std::string>(tavern.SceneInstance.GetGameState()["arrival"]) == "Elsewhere");
		}
	}

	TEST_CASE("The slice's mission goes with the thief from the tavern to the manor; caught there, he starts again there")
	{
		const std::string mission = "Scripts/Missions/Leftovers";
		// Free play: no mission in the tavern or the street, the sexton's door stays shut.
		{
			Demo street("Scenes/Street.pscene");
			street.SceneInstance.OnRuntimeStart();
			street.Run(0.1f);
			CHECK(street.Holds("M.current == nil"));
			CHECK(street.Lua("return scene.find('Street_DoorE0'):script().use_prompt") == "\"shut\"");
			street.Lua("scene.find('Street_DoorE0'):script():on_use(scene.find('Player'))");
			CHECK_FALSE(street.SceneInstance.GetRequestedScene());
			CHECK(street.SceneInstance.GetScriptEngine()->GetErrors().empty());
		}
		// Chosen in the menu, it starts in the tavern; its door takes the mission along.
		GameState carried;
		{
			Demo tavern("Scenes/Tavern.pscene", "Hard");
			tavern.SceneInstance.GetGameState()["mission"] = mission;
			tavern.SceneInstance.OnRuntimeStart();
			tavern.Run(1.0f);
			REQUIRE(tavern.Holds("M.current ~= nil and M.current.difficulty == 'Hard' and #M.current.objectives == 4"));
			tavern.Lua("local M = require('Scripts/Mission/Mission'); M.take(120, 'Token'); M.count('alerts')");
			tavern.Lua("scene.find('Tavern_Door'):script():on_use(scene.find('Player'))");
			CHECK(tavern.SceneInstance.GetRequestedScene().value_or("") == "Scenes/Street.pscene");
			CHECK(tavern.SceneInstance.GetScriptEngine()->GetErrors().empty());
			carried = tavern.SceneInstance.GetGameState();
		}
		{
			Demo street("Scenes/Street.pscene");
			street.SceneInstance.GetGameState() = carried;
			street.SceneInstance.OnRuntimeStart();
			street.Run(1.0f);
			CHECK(street.Holds("M.current.loot == 120 and M.current.loot_items == 1 and M.has('Token') and M.current.stats.alerts == 1"));
			CHECK(street.Holds("time.elapsed() - M.current.started > 1.9")); // the clock runs on
			CHECK(street.Lua("return scene.find('Street_DoorE0'):script().use_prompt") == "\"go down into the old crypt\"");
			street.Lua("scene.find('Street_DoorE0'):script():on_use(scene.find('Player'))");
			CHECK(street.SceneInstance.GetRequestedScene().value_or("") == "Scenes/MayorsManor.pscene");
			CHECK(street.SceneInstance.GetScriptEngine()->GetErrors().empty());
			carried = street.SceneInstance.GetGameState();
		}
		// In the manor he takes more and fails: again from the crypt, with what he had when he came down.
		{
			Demo manor("Scenes/MayorsManor.pscene");
			manor.SceneInstance.GetGameState() = carried;
			manor.SceneInstance.OnRuntimeStart();
			manor.Run(0.1f);
			CHECK(manor.Holds("M.current.difficulty == 'Hard' and M.current.loot == 120"));
			manor.Lua("scene.find('FeastGoblet'):script():on_use(scene.find('Player')); require('Scripts/Mission/Mission').fail('Seen.')");
			CHECK(manor.Holds("M.current.loot == 270"));
			CHECK(manor.Lua("return scene.find('Mission'):script():continue()") == "\"retry\"");
			CHECK(manor.SceneInstance.GetRequestedScene().value_or("") == "Scenes/MayorsManor.pscene");
			CHECK(std::get<double>(manor.SceneInstance.GetGameState()["carried_loot"]) == 120.0);
			CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
		}
	}

	TEST_CASE("The street's watchman walks his round with a lantern and only greets the thief: the street is neutral ground")
	{
		Demo street("Scenes/Street.pscene");
		street.SceneInstance.OnRuntimeStart();
		// Nothing in him perceives: no suspicion, no search, no alarm on the street.
		CHECK(street.Lua("return scene.find('Street_Watchman'):has('Perception')") == "false");
		const float startZ = street.Entity("Street_Watchman").Transform().Translation.z;
		// Northward first, along the navmesh to his first waypoint at z -13 (7 m at 1.1 m/s).
		street.Run(6.0f);
		const float z = street.Entity("Street_Watchman").Transform().Translation.z;
		CHECK(z < startZ - 4.0f);
		// The thief steps up to him: he says good evening, and says it once while the thief stays.
		street.Lua("local w = scene.find('Street_Watchman'):get_position(); scene.find('Player'):set_position(vec3(w.x - 1.2, 0.05, w.z))");
		street.Run(0.2f);
		CHECK(street.Lua("return scene.find('Street_Watchman'):script().bark_text ~= nil") == "true");
		CHECK(street.Lua("return scene.find('Street_Watchman'):script().greeted") == "true");
		street.Run(3.0f);
		CHECK(street.Lua("return scene.find('Street_Watchman'):script().bark_text == nil") == "true");
		CHECK(street.SceneInstance.GetRequestedScene() == std::nullopt);  // nobody catches him here
		CHECK(street.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}
}
