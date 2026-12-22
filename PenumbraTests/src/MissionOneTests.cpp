#include "TestHelpers.h"

#include "Penumbra/Core/Input.h"
#include "Penumbra/AI/PerceptionSystem.h"
#include "Penumbra/Navigation/NavigationSystem.h"
#include "Penumbra/Project/Project.h"
#include "Penumbra/Scene/SceneSerializer.h"
#include "Penumbra/Scripting/ScriptEngine.h"

#include <map>
#include <set>

using namespace Penumbra;

// The first mission's blockout (Scenes/Mission1.pscene, docs/research/MissionOne.md) with the real scripts: the route
// from the tavern through the catacombs and the tunnel to the manor, its two staircases, the patrols, and the mission's
// way out back into the tunnel.

namespace {

	struct MissionOne
	{
		Scene SceneInstance;

		explicit MissionOne(const std::string& difficulty = "", const std::string& scenePath = "Scenes/Mission1.pscene")
		{
			std::string error;
			REQUIRE_MESSAGE(Project::Load(std::filesystem::path(PENUMBRA_DEMO_PROJECT_DIR) / "project.json", error), error);
			SceneInstance.SetAudioDeviceEnabled(false);
			const std::filesystem::path scene = Project::GetAssetDirectory() / scenePath;
			REQUIRE_MESSAGE(SceneSerializer::Deserialize(SceneInstance, scene, error), error);
			if (!difficulty.empty())
				SceneInstance.GetGameState()["difficulty"] = difficulty;
			// The thief unseen: these tests are about the level, not about being spotted.
			Entity("Player").GetComponent<PerceptionTargetComponent>().SilhouettePoints.clear();
			Input::Reset();
			SceneInstance.OnRuntimeStart();
		}

		~MissionOne()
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

		bool Holds(const std::string& condition)
		{
			return Lua("local M = require('Scripts/Mission/Mission'); return " + condition) == "true";
		}

		glm::vec3 Position(const std::string& name) { return SceneInstance.GetWorldPosition(Entity(name)); }
		void Run(float seconds) { Test::Simulate(SceneInstance, seconds); }

		NavPath Path(const glm::vec3& from, const glm::vec3& to)
		{
			std::optional<NavPath> path = SceneInstance.GetNavigationSystem()->FindPath(from, to);
			REQUIRE(path.has_value());
			return *path;
		}
	};

	float Lowest(const NavPath& path)
	{
		float lowest = 1000.0f;
		for (const glm::vec3& point : path.Points)
			lowest = std::min(lowest, point.y);
		return lowest;
	}

	const glm::vec3 Tavern{ -104.0f, 0.0f, -11.0f };

}

TEST_SUITE("MissionOne")
{
	TEST_CASE("Mission 1: from the tavern the only way to the manor runs down through the catacombs and the collapsed tunnel")
	{
		MissionOne mission;
		mission.Run(0.2f);

		// Through the old town to the church and down its crypt stairs.
		const NavPath church = mission.Path(Tavern, { -20.0f, 0.0f, 0.0f });
		CHECK(church.Complete);
		CHECK(church.Length < 110.0f);
		const NavPath crypt = mission.Path(Tavern, { -8.0f, -4.0f, -4.0f });
		CHECK(crypt.Complete);

		// The vineyard lies just beyond the city wall, yet the way there goes under it: down to the catacombs' floor.
		const NavPath vineyard = mission.Path(Tavern, { 30.0f, 0.0f, 8.0f });
		CHECK(vineyard.Complete);
		CHECK(Lowest(vineyard) < -3.5f);
		const NavPath tunnel = mission.Path({ -8.0f, -4.0f, -4.0f }, { 25.0f, 0.0f, -4.0f });
		CHECK(tunnel.Complete);
		CHECK(tunnel.Length < 45.0f);

		// On to the library on the manor's first floor.
		const NavPath library = mission.Path(Tavern, { 58.0f, 4.0f, -6.0f });
		CHECK(library.Complete);
		CHECK(Lowest(library) < -3.5f);
		CHECK(library.Length > 150.0f);
		CHECK(mission.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Mission 1: both staircases lead up to the manor's first floor; the hall guard climbs the grand one and comes down")
	{
		MissionOne mission;
		mission.Run(0.2f);

		const NavPath backStairs = mission.Path({ 54.0f, 0.0f, 5.0f }, { 54.0f, 4.0f, 6.0f }); // kitchen to the maid's room
		CHECK(backStairs.Complete);
		CHECK(backStairs.Length < 30.0f);
		const NavPath grandStairs = mission.Path({ 66.0f, 0.0f, 6.0f }, { 72.0f, 4.0f, 1.5f }); // hall to the landing
		CHECK(grandStairs.Complete);
		CHECK(grandStairs.Length < 18.0f);

		// His round: the hall, the drawing room, the hall, up to the first-floor landing and back.
		float highest = 0.0f;
		bool downAgain = false;
		for (int step = 0; step < 120 * 4; ++step)
		{
			mission.Run(0.25f);
			const float y = mission.Position("HallGuard").y;
			highest = std::max(highest, y);
			downAgain = downAgain || (highest > 3.5f && y < 0.5f);
			if (downAgain)
				break;
		}
		CHECK(highest > 3.5f);
		CHECK(downAgain);
		CHECK(mission.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Mission 1: every guard and servant walks his round for a minute")
	{
		MissionOne mission;
		const std::vector<std::string> walkers = { "StreetWatch", "LaneWatch", "SouthWatch", "SquareWatch", "Sexton", "CryptWatch",
			"VineWatch", "TerraceWatch", "HallGuard", "UpperGuard", "YardGuard", "Scullion", "Maid" };
		std::map<std::string, glm::vec3> last;
		std::map<std::string, float> travelled;
		for (const std::string& name : walkers)
			last[name] = mission.Position(name);
		for (int step = 0; step < 60 * 2; ++step)
		{
			mission.Run(0.5f);
			for (const std::string& name : walkers)
			{
				const glm::vec3 position = mission.Position(name);
				travelled[name] += glm::distance(position, last[name]);
				last[name] = position;
			}
		}
		for (const std::string& name : walkers)
		{
			INFO(name);
			CHECK(travelled[name] > 20.0f);
		}
		CHECK(mission.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Mission 1: the ledger and enough loot let the thief out into the tunnel; coming in through it, he is told nothing")
	{
		MissionOne mission; // no difficulty chosen: Normal
		mission.Run(0.1f);
		CHECK(mission.Holds("M.current.difficulty == 'Normal' and #M.current.objectives == 3"));
		CHECK(mission.Holds("M.current.total_items == 17")); // pieces of value: the ledger is an item, not loot

		// He comes up through the tunnel before he has anything: no "Not yet" in his way.
		CHECK(mission.Lua("return scene.find('Goal'):script():reach()") == "false");
		CHECK(mission.Lua("return scene.find('Goal'):script().notice == nil") == "true");
		CHECK(mission.Holds("M.current.state == 'running'"));

		// Taken as F would; the ledger alone is not enough, the loot target is 400.
		mission.Lua("local p = scene.find('Player'); for _, name in ipairs({ 'Ledger', 'FeastGoblet', 'Snuffbox' }) do "
					"scene.find(name):script():on_use(p) end");
		CHECK(mission.Holds("M.has('Ledger') and M.current.loot == 275"));
		CHECK(mission.Lua("return scene.find('Goal'):script():reach()") == "false");
		mission.Lua("local p = scene.find('Player'); for i = 1, 2 do scene.find('SilverPlate' .. i):script():on_use(p) end");
		CHECK(mission.Holds("M.current.loot == 425"));

		// Back in the tunnel: the mission is won.
		mission.Lua("scene.find('Player'):set_position(vec3(12, -3.9, -4))");
		mission.Run(0.5f);
		CHECK(mission.Holds("M.current.state == 'complete'"));
		CHECK(mission.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Mission 1: the manor's alarm bell calls the manor's guards, not the city watch beyond the wall")
	{
		MissionOne mission;
		mission.Run(0.2f);
		mission.Lua("local s = scene.find('Scullion'):script(); s.fleeing = vec3(56, 0, -5); s:ring()");
		mission.Run(0.1f);
		for (const std::string name : { "HallGuard", "UpperGuard", "YardGuard", "TerraceWatch" })
		{
			INFO(name);
			CHECK(mission.Entity(name).GetComponent<PerceptionComponent>().RuntimeStimulusCause == "Bell");
		}
		for (const std::string name : { "StreetWatch", "LaneWatch", "SquareWatch", "Sexton" })
		{
			INFO(name);
			CHECK(mission.Entity(name).GetComponent<PerceptionComponent>().RuntimeStimulusCause != "Bell");
		}
		CHECK(mission.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Mission 1: the guards take no note of the household's doors, only of the thief's")
	{
		MissionOne mission;
		mission.Run(0.2f);
		// Every noise offered to the guards' hearing, by name.
		mission.Lua("heard = {}; local emit = ai.emit_noise; ai.emit_noise = function(p, l, s, c) "
					"if c and c:find('^Door') then heard[#heard + 1] = c end; return emit(p, l, s, c) end");
		// The scullion opens and shuts the kitchen door: a sound, nothing for the guards.
		mission.Lua("scene.find('KitchenDoor'):script():open(scene.find('Scullion'))");
		mission.Run(1.0f);
		mission.Lua("scene.find('KitchenDoor'):script():close(scene.find('Scullion'))");
		mission.Run(1.0f);
		CHECK(mission.Lua("return #heard") == "0");
		// The thief does the same: both reach the guards' ears.
		mission.Lua("scene.find('KitchenDoor'):script():open(scene.find('Player'))");
		mission.Run(1.0f);
		mission.Lua("scene.find('KitchenDoor'):script():close(scene.find('Player'))");
		mission.Run(1.0f);
		CHECK(mission.Lua("return table.concat(heard, ',')") == "\"DoorOpen,DoorShut\"");
		CHECK(mission.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Mission 1: doors open for the people on their own storey; a leaf turned half round knows its hinge")
	{
		MissionOne mission;
		mission.Run(0.1f);
		// The right leaf of a double door in a wall along X stands turned 180 degrees: its middle is the opening's right half.
		CHECK(mission.Lua("local c = scene.find('HallDrawingDoorRight'):script():center(); return string.format('%.2f %.2f', c.x, c.z)") ==
			  "\"66.60 0.00\"");
		// The scullion walks below the maid's door (the first floor) towards its plane: it stays shut.
		mission.Lua("local s = scene.find('Scullion'); s:set_position(vec3(54, 0.05, 1.6))");
		mission.Lua("nav.move_to(scene.find('Scullion'), vec3(54, 0, 8), 1.2)");
		mission.Run(1.5f);
		CHECK(mission.Lua("return scene.find('MaidDoor'):script():is_open()") == "false");
		CHECK(mission.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Mission 1: Manuel's note on the kitchen wall is read with F and put down with F or Esc; the thief stands meanwhile")
	{
		MissionOne mission;
		mission.Run(0.1f);
		// The thief in the kitchen, facing the note on the wall by the back door: the prompt offers to read it.
		mission.Lua("local p = scene.find('Player'); p:set_position(vec3(55.7, 0.05, 8.3)); local s = p:script(); "
					"s.yaw = 180; s.pitch = -13"); // the camera looks over his left shoulder, down at the sheet
		mission.Run(0.1f);
		CHECK(mission.Lua("return scene.find('Player'):script():interaction_prompt()") == "\"[F] read the note\"");
		CHECK(mission.Lua("return scene.find('Player'):script():use()") == "\"used\"");
		const std::string note = "local n = scene.find('ManuelsNote'):script(); ";
		mission.Run(0.1f);
		CHECK(mission.Lua(note + "return n.open and n.times_read == 1 and game.get('ui_open', false)") == "true");
		CHECK(mission.Lua("return game.get('reading', false)") == "true"); // the mission's HUD steps aside
		// The sheet shows Manuel's whole note, every line on the paper.
		CHECK(mission.Lua(note + "return n.fits") == "true");
		CHECK(mission.Lua(note + "return n.text:find('Ring the bell by the back door') ~= nil and n.signature == 'Manuel'") == "true");
		// While he reads, W does not walk him away.
		const glm::vec3 before = mission.Position("Player");
		Input::SetKeyState(Key::W, true);
		mission.Run(0.5f);
		Input::SetKeyState(Key::W, false);
		CHECK(glm::distance(mission.Position("Player"), before) < 0.05f);
		// F puts it down; the mouse and the legs are his again.
		Input::SetKeyState(Key::F, true);
		mission.Run(0.05f);
		Input::EndFrame(); // the press is seen for one frame in the game; the test's frames do not end it
		Input::SetKeyState(Key::F, false);
		mission.Run(0.1f);
		CHECK(mission.Lua(note + "return not n.open and not game.get('ui_open', false)") == "true");
		// Esc puts it down too; the F that opens it does not, nor the F that puts it down pick it up again.
		mission.Lua(note + "n:on_use(scene.find('Player'))");
		mission.Run(0.1f);
		CHECK(mission.Lua(note + "return n.open") == "true");
		Input::SetKeyState(Key::Escape, true);
		mission.Run(0.05f);
		Input::EndFrame(); // the press is seen for one frame in the game; the test's frames do not end it
		Input::SetKeyState(Key::Escape, false);
		mission.Run(0.1f);
		CHECK(mission.Lua(note + "return not n.open and n.times_read == 2") == "true");
		CHECK(mission.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("The slice's manor: from the crypt's door the tunnel leads up into the garden and on to the library; everyone walks his round")
	{
		MissionOne manor("", "Scenes/MayorsManor.pscene");
		manor.Run(0.2f);
		const glm::vec3 crypt = manor.Position("Player");
		CHECK(crypt.y < -3.5f);
		const NavPath garden = manor.Path(crypt, { 39.5f, 0.0f, -4.0f });
		CHECK(garden.Complete);
		CHECK(garden.Length < 60.0f);
		const NavPath library = manor.Path(crypt, { 58.0f, 4.0f, -6.0f });
		CHECK(library.Complete);
		CHECK(library.Length < 130.0f); // the blockout's thief walks over 150 m from the tavern
		// Nothing leads out over the garden's walls or up from the crypt by another way.
		CHECK(manor.Holds("M.current.definition.name == \"The Mayor's Leftovers\" and M.current.total_items == 13"));

		const std::vector<std::string> walkers = { "CryptWatch", "TerraceWatch", "HallGuard", "UpperGuard", "YardGuard", "Scullion", "Maid" };
		std::map<std::string, glm::vec3> last;
		std::map<std::string, float> travelled;
		for (const std::string& name : walkers)
			last[name] = manor.Position(name);
		for (int step = 0; step < 60 * 2; ++step)
		{
			manor.Run(0.5f);
			for (const std::string& name : walkers)
			{
				const glm::vec3 position = manor.Position(name);
				travelled[name] += glm::distance(position, last[name]);
				last[name] = position;
			}
		}
		for (const std::string& name : walkers)
		{
			INFO(name);
			CHECK(travelled[name] > 20.0f);
		}
		CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Mission 1 on Hard also asks for the signet ring")
	{
		MissionOne mission("Hard");
		mission.Run(0.1f);
		CHECK(mission.Holds("#M.current.objectives == 4"));
		CHECK(mission.Lua("local M = require('Scripts/Mission/Mission'); for _, o in ipairs(M.current.objectives) do "
						  "if o.item == 'SignetRing' then return true end end return false") == "true");
	}

	TEST_CASE("Stress test: the first mission at the finished map's density, PropGen's props among it, plays like the blockout")
	{
		// docs/research/StressTest.md: what every engine package for the big map is measured on, before and after.
		MissionOne mission("", "Scenes/Stress.pscene");
		size_t meshes = 0, lamps = 0;
		std::set<std::string> models;
		for (auto [handle, mesh] : mission.SceneInstance.GetRegistry().view<MeshComponent>().each())
		{
			++meshes;
			if (mesh.Mesh.rfind("Models/Props/", 0) == 0)
			{
				models.insert(mesh.Mesh);
				CHECK_MESSAGE(std::filesystem::is_regular_file(Project::GetAssetDirectory() / mesh.Mesh), mesh.Mesh);
			}
		}
		lamps = mission.SceneInstance.GetRegistry().view<PointLightComponent>().size() + mission.SceneInstance.GetRegistry().view<SpotLightComponent>().size();
		CHECK(meshes > 5000);  // MissionOne.md: 1,500-2,500 pieces of architecture and 1,500-3,000 props
		CHECK(models.size() > 60); // from 120-160 models in the finished map
		CHECK(lamps >= 150);     // 150-250 lights
		// The props have no colliders: the navmesh and the patrols are the blockout's, and the playtester's route runs on both.
		mission.Run(5.0f);
		CHECK(mission.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}
}
