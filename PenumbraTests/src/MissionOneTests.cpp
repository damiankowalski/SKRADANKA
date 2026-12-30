#include "TestHelpers.h"

#include "Penumbra/Core/Input.h"
#include "Penumbra/AI/PerceptionSystem.h"
#include "Penumbra/Navigation/NavigationSystem.h"
#include "Penumbra/Physics/PhysicsWorld.h"
#include "Penumbra/Project/Project.h"
#include "Penumbra/Scene/LookUtils.h"
#include "Penumbra/Scene/SceneSerializer.h"
#include "Penumbra/Scripting/ScriptEngine.h"

#include <chrono>
#include <format>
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

		explicit MissionOne(const std::string& difficulty = "", const std::string& scenePath = "Scenes/Mission1.pscene",
			const GameState& carried = {})
		{
			std::string error;
			REQUIRE_MESSAGE(Project::Load(std::filesystem::path(PENUMBRA_DEMO_PROJECT_DIR) / "project.json", error), error);
			SceneInstance.SetAudioDeviceEnabled(false);
			const std::filesystem::path scene = Project::GetAssetDirectory() / scenePath;
			REQUIRE_MESSAGE(SceneSerializer::Deserialize(SceneInstance, scene, error), error);
			SceneInstance.GetGameState() = carried;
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

	TEST_CASE("The mayor's ledger: pages turn, Esc leaves it, F takes it along; its last page tells who the client is")
	{
		MissionOne manor("", "Scenes/MayorsManor.pscene");
		manor.Run(0.2f);
		const auto press = [&](KeyCode key) {
			Input::SetKeyState(key, true);
			manor.Run(1.0f / 60.0f); // one frame: the press ends with it
			Input::EndFrame();
			Input::SetKeyState(key, false);
			manor.Run(0.1f);
		};
		const std::string book = "local b = scene.find('Ledger'):script(); ";
		const std::string open = "local p = scene.find('Player'); p:set_position(vec3(58.3, 4.05, -3.3)); scene.find('Ledger'):script():on_use(p)";
		manor.Lua(open);
		manor.Run(0.1f);
		CHECK(manor.Lua(book + "return b.open and b.page == 1 and #b.pages == 6 and b.fits") == "true");
		press(Key::A); // nothing before the first page
		CHECK(manor.Lua(book + "return b.page == 1") == "true");
		press(Key::D);
		CHECK(manor.Lua(book + "return b.page == 3 and b.fits") == "true");
		CHECK_FALSE(manor.Holds("M.has('LedgerRead')"));
		press(Key::Escape);
		CHECK(manor.Lua(book + "return not b.open and not b.taken and not game.get('ui_open', false)") == "true");
		CHECK_FALSE(manor.Holds("M.has('Ledger')"));

		manor.Lua(open);
		manor.Run(0.1f);
		press(Key::D);
		press(Key::D);
		press(Key::D); // nothing after the last
		CHECK(manor.Lua(book + "return b.page == 5 and b.fits and b.pages[6]:find('heron') ~= nil") == "true");
		CHECK(manor.Holds("M.has('LedgerRead') and not M.has('Ledger')"));
		press(Key::F);
		CHECK_FALSE(manor.SceneInstance.FindEntityByName("Ledger"));
		CHECK(manor.Holds("M.has('Ledger')"));
		CHECK(manor.Lua("return game.get('ui_open', false) or game.get('reading', false)") == "false");

		// The client's letter beside it: one page, put down with F, still there.
		manor.Lua("scene.find('ClientsLetter'):script():on_use(scene.find('Player'))");
		manor.Run(0.1f);
		CHECK(manor.Lua("local n = scene.find('ClientsLetter'):script(); return n.open and n.fits and not n:turn(1)") == "true");
		press(Key::F);
		CHECK(manor.Lua("return not scene.find('ClientsLetter'):script().open") == "true");
		CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("The Mayor's Leftovers ends with its story: Enter turns the ending to the summary, another to the menu")
	{
		for (const bool read : { false, true })
		{
			CAPTURE(read);
			MissionOne manor("", "Scenes/MayorsManor.pscene");
			manor.Run(0.2f);
			manor.Lua(std::string("local M = require('Scripts/Mission/Mission'); M.current.state = 'complete'; ") +
				(read ? "M.take(0, 'LedgerRead'); M.current.items.LedgerRead = true" : ""));
			manor.Run(0.1f);
			const std::string control = "local c = scene.find('Mission'):script(); ";
			CHECK(manor.Lua(control + "return c:ending_up() and c.ending_fits") == "true");
			CHECK(manor.Lua(control + "return c:ending_text():find('Councillor Hern') ~= nil") == "true");
			CHECK(manor.Lua(control + "return c:ending_text():find('last page once more') ~= nil") == (read ? "true" : "false"));
			CHECK(manor.Lua(control + "return c:continue()") == "\"summary\"");
			CHECK(manor.Lua(control + "return not c:ending_up()") == "true");
			CHECK(manor.Lua(control + "return c:continue()") == "\"menu\"");
			CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
		}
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

	TEST_CASE("The slice's garden: by the garden door a crouching thief hides behind the low walls, only the guard's own path is open")
	{
		MissionOne manor("", "Scenes/MayorsManor.pscene");
		manor.Run(0.2f);
		// From the eyes of the guard coming up his beat to the top of a crouching thief between the tunnel and the door.
		auto seen = [&](float thiefX, float guardZ) {
			const glm::vec3 eyes{ 47.5f, 1.7f, guardZ };
			const glm::vec3 sight = glm::vec3(thiefX, 1.05f, -4.7f) - eyes;
			return !manor.SceneInstance.GetPhysicsWorld()->Raycast(eyes + glm::normalize(sight), glm::normalize(sight), glm::length(sight) - 1.4f).has_value();
		};
		for (float guardZ = 6.0f; guardZ <= 14.0f; guardZ += 1.0f)
		{
			INFO(guardZ);
			CHECK_FALSE(seen(41.0f, guardZ)); // behind the vines
			CHECK_FALSE(seen(45.5f, guardZ)); // behind the wall at their end
			CHECK_FALSE(seen(49.2f, guardZ)); // at the door
			CHECK(seen(47.5f, guardZ));
		}
		// The walls leave the beat as it was: straight past the door.
		const NavPath beat = manor.Path({ 47.5f, 0.0f, 14.0f }, { 47.5f, 0.0f, -14.0f });
		CHECK(beat.Complete);
		CHECK(beat.Length < 28.5f);
		CHECK(manor.Path({ 39.5f, 0.0f, -4.0f }, { 49.0f, 0.0f, -5.0f }).Length < 10.5f);
	}

	TEST_CASE("The slice's catacombs: what is drawn is what stops the camera, bolts and eyes; every light burns on something, dark between them")
	{
		MissionOne manor("", "Scenes/MayorsManor.pscene");
		manor.Run(0.2f);
		// Up from the floor: the drawn vault's crown, not the plan's flat ceiling at 3 m (PropGen's catacomb.py: ENTRY,
		// SPRING + RISE, OSSUARY). The camera sweeps against the same bodies.
		const auto ceiling = [&](float x, float z) {
			return std::stof(manor.Lua(std::format("local h = physics.raycast(vec3({}, -2.6, {}), vec3(0, 1, 0), 5); return h and h.point.y + 4 or 99", x, z)));
		};
		CHECK(ceiling(1.0f, -4.75f) == doctest::Approx(2.3f).epsilon(0.04));   // the way in
		CHECK(ceiling(8.0f, -12.5f) == doctest::Approx(2.85f).epsilon(0.03));  // the north passage
		CHECK(ceiling(8.0f, -16.5f) == doctest::Approx(2.7f).epsilon(0.03));   // the grating in its vault
		CHECK(ceiling(8.7f, -12.5f) < 2.6f);                                   // lower towards its wall
		CHECK(ceiling(20.0f, -4.0f) == doctest::Approx(2.85f).epsilon(0.03));  // the east passage
		CHECK(ceiling(9.0f, -28.0f) == doctest::Approx(2.95f).epsilon(0.03));  // the ossuary

		// A lit thing hangs or stands where each light is, and a watchful thief finds the dark between two of them.
		for (const std::string light : { "CryptCandle", "TombCandle", "FloorCandle", "CryptMoon", "CryptEastMoon", "OssuaryCandle", "JunctionCandle", "NorthCandle", "LinkCandle", "VotiveLight1", "VotiveLight2", "TunnelLanternLight" })
		{
			INFO(light);
			Penumbra::Entity entity = manor.Entity(light);
			CHECK(entity.GetComponent<PointLightComponent>().Enabled);
			REQUIRE(entity.GetParent());
			CHECK((entity.GetParent().HasComponent<FlameComponent>() || entity.GetParent().HasComponent<MeshComponent>())); // a flame, or the lantern itself
		}
		// The crypt keeps its dark: along the west wall, behind the sarcophagus and in the passage's first metres.
		manor.Entity("Player").GetComponent<PerceptionTargetComponent>().SilhouettePoints = PerceptionTargetComponent{}.SilhouettePoints;
		const auto lightGem = [&](float x, float z) {
			manor.Lua(std::format("scene.find('Player'):set_position(vec3({}, -3.95, {})); return true", x, z));
			manor.Run(0.3f);
			return manor.Entity("Player").GetComponent<PerceptionTargetComponent>().RuntimeLightGem;
		};
		CHECK(lightGem(4.8f, -2.0f) < 0.1f);
		CHECK(lightGem(4.8f, -0.8f) < 0.1f);
		CHECK(lightGem(8.0f, -10.0f) < 0.15f); // the passage before the grating's moonlight
		CHECK(lightGem(8.0f, -16.5f) > 0.4f);
		CHECK(lightGem(10.0f, -6.0f) > 0.4f);
		// The long passage back to the tunnel stays dark between its two candles (the owner's word), which light their own ends;
		// the watchman and his lantern wait in the crypt.
		manor.Lua("local w = scene.find('CryptWatch'); w:script().on_update = function() end; w:set_position(vec3(8, -3.95, -4)) return true");
		for (const float z : { -21.0f, -17.0f, -13.0f })
		{
			INFO(z);
			CHECK(lightGem(23.0f, z) < 0.1f);
		}
		CHECK(lightGem(23.0f, -6.0f) > 0.4f);
		CHECK(lightGem(18.0f, -28.0f) > 0.4f);
		// Down here the moon and its shadow maps are not drawn; they are again before the camera sees what the moon lights over the steps out.
		for (const glm::vec3 eye : { glm::vec3(8.0f, -2.3f, -4.0f), glm::vec3(9.0f, -2.3f, -28.0f), glm::vec3(23.0f, -2.3f, -17.0f), glm::vec3(26.5f, -2.3f, -4.0f) })
			CHECK(IsSunless(manor.SceneInstance, eye));
		for (const glm::vec3 eye : { glm::vec3(27.5f, -2.3f, -4.0f), glm::vec3(35.0f, 0.0f, -4.0f), glm::vec3(20.0f, 1.7f, -4.0f) })
			CHECK_FALSE(IsSunless(manor.SceneInstance, eye));
		// The key and the ring can be taken without a needle's aim, and lie on something.
		for (const std::string small : { "GardenKey", "GraveRing" })
		{
			INFO(small);
			const Penumbra::Entity entity = manor.Entity(small);
			const TransformComponent& place = entity.GetComponent<TransformComponent>();
			const glm::vec3 box = entity.GetComponent<BoxColliderComponent>().HalfExtents * place.Scale;
			const glm::vec3 half = glm::abs(glm::mat3_cast(place.Rotation) * box); // the key lies on its side
			CHECK(half.x >= 0.095f);
			CHECK(half.z >= 0.095f);
		}
		CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("The slice's manor from below: the house's furniture is not drawn while the thief is underground, but stays solid")
	{
		MissionOne manor("", "Scenes/MayorsManor.pscene");
		const auto drawn = [&manor]
		{
			return manor.Lua("local n, all = 0, 0; for floor, least in pairs({ GroundFurniture = 60, UpperFurniture = 90 }) do local things = scene.find(floor):children(); "
							 "if #things <= least then return 'too few on ' .. floor end all = all + #things "
							 "for _, e in ipairs(things) do if e:get('Mesh').Visible then n = n + 1 end end end "
							 "return n == all and 'all' or n == 0 and 'none' or 'some'");
		};
		const std::string bedIsSolid = "local h = physics.raycast(vec3(75, 5.6, -8.5), vec3(0, -1, 0), 1.4); return h ~= nil and h.point.y > 4.2";
		manor.Lua("scene.find('Player'):set_position(vec3(22, -3.95, -4)) return true");
		manor.Run(0.1f);
		CHECK(drawn() == "\"none\"");
		CHECK(manor.Lua(bedIsSolid) == "true");
		// Up the tunnel's stairs, before the house comes into view.
		manor.Lua("scene.find('Player'):set_position(vec3(35.5, -2.8, -4)) return true");
		manor.Run(0.1f);
		CHECK(drawn() == "\"all\"");
		CHECK(manor.Lua(bedIsSolid) == "true");
		CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("The slice's manor by candlelight and moonlight: the rooms and the grounds keep their dark places, the pools of light stay lit")
	{
		MissionOne manor("", "Scenes/MayorsManor.pscene");
		for (const std::string name : { "TerraceWatch", "HallGuard", "UpperGuard", "YardGuard", "Scullion", "Maid" })
			manor.Lua(std::format("ai.knock_out(scene.find('{}')) return true", name)); // the place, not its people
		manor.Entity("Player").GetComponent<PerceptionTargetComponent>().SilhouettePoints = PerceptionTargetComponent{}.SilhouettePoints;
		const auto lightGem = [&](float x, float z) {
			manor.Lua(std::format("scene.find('Player'):set_position(vec3({}, 0.05, {})); return true", x, z));
			manor.Run(0.3f);
			return manor.Entity("Player").GetComponent<PerceptionTargetComponent>().RuntimeLightGem;
		};
		CHECK(lightGem(63.4f, -1.8f) < 0.1f);  // the drawing room, behind its door
		CHECK(lightGem(79.4f, -1.0f) < 0.15f); // and its far corner
		CHECK(lightGem(73.0f, 4.6f) < 0.1f);   // the hall, under the great stairs
		CHECK(lightGem(57.2f, 0.6f) < 0.15f);  // the kitchen, away from the hearth
		CHECK(lightGem(74.6f, 7.2f) < 0.1f);   // the cloakroom
		CHECK(lightGem(66.0f, 5.0f) > 0.4f);   // the hall's carpet under the ring of candles
		CHECK(lightGem(55.4f, -6.2f) > 0.4f);  // at the feast table
		// Outside the moon rakes the garden: he can cross it, and the vines and the house lay darker shadows.
		const float moonlit = lightGem(47.8f, 5.0f);
		CHECK(moonlit > 0.08f);
		CHECK(moonlit < 0.22f);
		CHECK(lightGem(45.3f, 2.5f) < moonlit - 0.03f); // behind a row of vines
		CHECK(lightGem(85.0f, 13.5f) < 0.05f);          // in the house's shadow
		CHECK(lightGem(66.0f, 12.0f) > 0.4f);           // before the front door, under its lanterns
		CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("The slice's manor as drawn: the silver is in reach, the furniture leaves the ways free, every lamp burns on something")
	{
		MissionOne manor("", "Scenes/MayorsManor.pscene");
		manor.Run(0.2f);
		// From where the thief stands at the table nothing on it is in his hand's way.
		for (const std::string loot : { "SilverPlate1", "SilverPlate2", "SilverPlate3", "FeastGoblet" })
		{
			INFO(loot);
			const std::string hit = manor.Lua(std::format("local t = scene.find('{}'):get_position() + vec3(0, 0.015, 0); local from = vec3(t.x, 1.5, -6.0); "
														  "local h = physics.raycast(from, (t - from):normalized(), 3); return h and h.entity and h.entity:get_name() == '{}'", loot, loot));
			CHECK(hit == "true");
		}
		// Up the great stairs from the hall, not round by the kitchen; round the kitchen's table by the hearth as well.
		CHECK(std::stof(manor.Lua("return nav.distance(vec3(66, 0, 6), vec3(71, 4, 1.8))")) < 14.0f);
		CHECK(std::stof(manor.Lua("return nav.distance(vec3(54.3, 0, 2), vec3(52.4, 0, 7))")) < 8.0f);
		CHECK(std::stof(manor.Lua("return nav.distance(vec3(54, 0, 1), vec3(57.4, 0, 9))")) < 10.5f);
		// Upstairs the maid's ways into her room and the bathroom, and the thief's across the bedroom, go straight.
		CHECK(std::stof(manor.Lua("return nav.distance(vec3(54, 4, 4), vec3(52, 4, 6))")) < 3.2f);
		CHECK(std::stof(manor.Lua("return nav.distance(vec3(77, 4, 4), vec3(77, 4, 6))")) < 2.3f);
		CHECK(std::stof(manor.Lua("return nav.distance(vec3(72, 4, -1), vec3(72.6, 4, -7.6))")) < 7.5f);
		CHECK(std::stof(manor.Lua("return nav.distance(vec3(72, 4, -1), vec3(78.2, 4, -3.5))")) < 7.5f);
		CHECK(std::stof(manor.Lua("return nav.distance(vec3(65, 4, -2), vec3(72, 4, -1))")) < 8.0f);
		// The ring and the jewel box: nothing between them and the thief beside them.
		for (const auto& [loot, from] : { std::pair<std::string, std::string>{ "SignetRing", "vec3(72.7, 5.6, -7.9)" }, { "JewelBox", "vec3(78.7, 5.6, -8.9)" } })
		{
			INFO(loot);
			CHECK(manor.Lua(std::format("local t = scene.find('{}'):get_position() + vec3(0, 0.05, 0); local from = {}; "
										"local h = physics.raycast(from, (t - from):normalized(), 3); return h and h.entity and h.entity:get_name() == '{}'",
									 loot, from, loot)) == "true");
		}
		// The hall's carpet is one to the feet too.
		CHECK(manor.Lua("local h = physics.raycast(vec3(66, 0.5, 2), vec3(0, -1, 0), 1); return h.entity:get('Surface').Material == 'Carpet'") == "true");
		// A flame or a lantern where each lamp is, and none of the blockout's glowing cubes.
		auto& registry = manor.SceneInstance.GetRegistry();
		for (const std::string light : { "DiningCandles", "HallLamp", "KitchenHearthLight", "FireplaceLight", "BackStairsLamp", "BathLamp", "CorridorLamp1",
				 "CorridorLamp2", "LibraryLamp", "BedsideCandle", "MaidCandle", "KitchenDoorLamp", "FrontDoorLamp1", "FrontDoorLamp2", "GateLamp1", "GateLamp2" })
		{
			INFO(light);
			Penumbra::Entity lamp = manor.SceneInstance.FindEntityByName(light);
			REQUIRE(lamp);
			const glm::vec3 at = manor.SceneInstance.GetWorldPosition(lamp);
			float nearest = 1e9f;
			for (auto [handle, flame] : registry.view<FlameComponent>().each())
				nearest = std::min(nearest, glm::distance(at, manor.SceneInstance.GetWorldPosition(Penumbra::Entity(handle, &manor.SceneInstance))));
			for (auto [handle, mesh] : registry.view<MeshComponent>().each())
				if (mesh.Mesh.find("lantern") != std::string::npos)
					nearest = std::min(nearest, glm::distance(at, manor.SceneInstance.GetWorldPosition(Penumbra::Entity(handle, &manor.SceneInstance))));
			CHECK(nearest < 1.05f);
		}
		CHECK(!manor.SceneInstance.FindEntityByName("Glow").HasComponent<MeshComponent>());
		CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("The leftovers cart: with the ledger and the loot he hides in it, the bell brings a guard, and he is pushed out of the gate")
	{
		MissionOne manor("", "Scenes/MayorsManor.pscene");
		manor.Run(0.2f);
		manor.Lua("scene.find('Player'):set_position(vec3(60, 0.05, 14.2))");
		manor.Run(0.2f);
		// Too early: he is told what is missing and stays outside.
		manor.Lua("scene.find('LeftoversCart'):script():on_use(scene.find('Player'))");
		CHECK(manor.Holds("scene.find('LeftoversCart'):script().rider == nil and scene.find('LeftoversCart'):script().notice ~= nil"));

		manor.Lua("local M = require('Scripts/Mission/Mission'); M.take(400, 'Ledger')");
		manor.Lua("scene.find('CartBell'):script():on_use(scene.find('Player'))");
		manor.Lua("scene.find('LeftoversCart'):script():on_use(scene.find('Player'))");
		CHECK(manor.Holds("scene.find('Player'):script().hidden_in ~= nil"));
		CHECK_FALSE(manor.Entity("Player").HasComponent<PerceptionTargetComponent>());
		CHECK_FALSE(manor.Entity("Player").HasComponent<CharacterControllerComponent>());

		const glm::vec3 start = manor.Position("LeftoversCart");
		float seconds = 0.0f, gap = 0.0f;
		bool calm = true;
		while (seconds < 150.0f && !manor.Holds("M.over()"))
		{
			manor.Run(0.5f);
			seconds += 0.5f;
			calm = calm && manor.Holds("M.current.stats.alerts == 0");
			// Whoever pushes it keeps to its handles.
			if (manor.Holds("(function() local c = scene.find('LeftoversCart'):script(); return c.hauler ~= nil and c.hauler.haul_job.phase == 'push' end)()"))
				gap = std::max(gap, std::stof(manor.Lua("local c = scene.find('LeftoversCart'):script(); "
													"return c.hauler.entity:get_position():distance(c:standing_point())")));
		}
		MESSAGE("out after ", seconds, " s, the guard at most ", gap, " m from the handles");
		CHECK(manor.Holds("M.current.state == 'complete'"));
		CHECK(calm);
		CHECK(gap > 0.0f);
		CHECK(gap < 0.8f);
		CHECK(glm::distance(manor.Position("LeftoversCart"), start) > 15.0f);
		CHECK(manor.Holds("scene.find('GateLeft'):script().target ~= 0"));
		CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Hidden in the cart nobody makes the thief out, unless he saw him climb in: that guard pulls him out")
	{
		const std::string point = "vec3(60, 0.05, 14.3)";
		for (const bool watched : { false, true })
		{
			CAPTURE(watched);
			MissionOne manor("", "Scenes/MayorsManor.pscene");
			manor.Entity("Player").GetComponent<PerceptionTargetComponent>() = PerceptionTargetComponent{};
			manor.Lua("local M = require('Scripts/Mission/Mission'); M.take(400, 'Ledger'); scene.find('Player'):set_position(" + point + ")");
			manor.Lua("local l = scene.create('TestLamp'); l:set_position(vec3(60, 2.6, 15.2)); l:add('PointLight', { Intensity = 30, Range = 8, CastShadows = false })");
			// The yard guard three metres off, looking at him, or his back turned.
			manor.Lua("local g = scene.find('YardGuard'); g:script().points = {}; g:set_position(vec3(60, 0.05, 17.5)); g:look_at(vec3(60, 0, " +
				std::string(watched ? "0" : "40") + "), true)");
			manor.Run(0.1f);
			CHECK(manor.Holds("(ai.visibility(scene.find('YardGuard'), scene.find('Player')).stimulus >= 1) == " + std::string(watched ? "true" : "false")));
			// What is seen of him, counted over his whole model.
			const std::string seen = "(function() local function n(e) local c = (e:has('Mesh') and e:get('Mesh').Visible) and 1 or 0; "
									 "for _, k in ipairs(e:children()) do c = c + n(k) end return c end return n(scene.find('Player'):script().model) end)()";
			const std::string parts = manor.Lua("return " + seen);
			CHECK(parts != "0");
			manor.Lua("scene.find('LeftoversCart'):script():on_use(scene.find('Player'))");
			CHECK(manor.Lua("return " + seen) == "0");
			CHECK(manor.Holds("scene.find('LeftoversCart'):script():gave_away_to(scene.find('YardGuard')) == " + std::string(watched ? "true" : "false")));
			manor.Run(5.0f);
			CHECK(manor.Holds("(scene.find('YardGuard'):script().caught_timer ~= nil or scene.find('Player'):script().hidden_in == nil) == " +
							  std::string(watched ? "true" : "false")));
			if (!watched)
			{
				CHECK(manor.Holds("ai.state(scene.find('YardGuard')) == 'Unaware'"));
				// Out again he is somebody to see and to bump into, beside the cart.
				CHECK(manor.Lua("return scene.find('Player'):script():unhide()") == "true");
				manor.Run(0.1f);
				CHECK(manor.Lua("return " + seen) == parts);
				CHECK(manor.Entity("Player").HasComponent<PerceptionTargetComponent>());
				CHECK(manor.Entity("Player").HasComponent<CharacterControllerComponent>());
				CHECK(manor.Entity("Player").GetComponent<PerceptionTargetComponent>().SilhouettePoints.size() == 7);
				CHECK(manor.Holds("scene.find('LeftoversCart'):script().rider == nil"));
			}
			CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
		}
	}

	TEST_CASE("The cart without the thief is left at the shut gate; with every guard down nobody comes, and the tunnel still lets him out")
	{
		{
			MissionOne manor("", "Scenes/MayorsManor.pscene");
			manor.Lua("scene.find('CartBell'):script():on_use(scene.find('Player'))");
			for (int second = 0; second < 150 && manor.Holds("scene.find('LeftoversCart'):script().called"); ++second)
				manor.Run(1.0f);
			CHECK_FALSE(manor.Holds("scene.find('LeftoversCart'):script().called"));
			CHECK(manor.Position("LeftoversCart").z > 28.5f);
			CHECK(manor.Holds("scene.find('GateLeft'):script().target == 0"));
			CHECK(manor.Holds("M.current.state == 'running'"));
			CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
		}
		MissionOne manor("", "Scenes/MayorsManor.pscene");
		manor.Lua("for _, n in ipairs({'YardGuard','HallGuard','UpperGuard','TerraceWatch','CryptWatch'}) do ai.knock_out(scene.find(n)) end");
		manor.Lua("scene.find('CartBell'):script():on_use(scene.find('Player'))");
		manor.Run(10.0f);
		CHECK(manor.Holds("scene.find('LeftoversCart'):script().hauler == nil"));
		manor.Lua("local M = require('Scripts/Mission/Mission'); M.take(400, 'Ledger')");
		CHECK(manor.Lua("return scene.find('Goal'):script():reach()") == "true");
		CHECK(manor.Holds("M.current.state == 'complete'"));
		CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("A noise calls the guard away from the cart; calm again, someone takes it up where it stands")
	{
		MissionOne manor("", "Scenes/MayorsManor.pscene");
		manor.Lua("scene.find('CartBell'):script():on_use(scene.find('Player'))");
		const std::string pushing = "(function() local c = scene.find('LeftoversCart'):script(); return c.hauler ~= nil and c.hauler.haul_job.phase == 'push' end)()";
		for (int second = 0; second < 90 && !manor.Holds(pushing); ++second)
			manor.Run(1.0f);
		REQUIRE(manor.Holds(pushing));
		manor.Run(4.0f);
		manor.Lua("local g = scene.find('LeftoversCart'):script().hauler; g.entity:set_name('Hauler'); "
				  "ai.notify(g.entity, g.entity:get_position() + vec3(3, 0, 0), 4.0, 'Noise')");
		manor.Run(0.5f);
		CHECK(manor.Holds("scene.find('Hauler'):script().haul_job == nil"));
		const glm::vec3 left = manor.Position("LeftoversCart");
		for (int second = 0; second < 90 && glm::distance(manor.Position("LeftoversCart"), left) < 1.0f; ++second)
			manor.Run(1.0f);
		CHECK(glm::distance(manor.Position("LeftoversCart"), left) >= 1.0f);
		CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("The manor's keys open their doors at once; without them the thief has to pick the lock")
	{
		MissionOne manor("", "Scenes/MayorsManor.pscene");
		manor.Run(0.1f);
		for (const auto& [door, key] : { std::pair<std::string, std::string>{ "GardenDoor", "GardenKey" }, { "BedroomDoor", "BedroomKey" } })
		{
			CAPTURE(door);
			CHECK(manor.Holds("string.find(scene.find('" + door + "'):script().use_prompt, 'pick the lock') ~= nil"));
			manor.Lua("scene.find('" + key + "'):script():take()");
			CHECK(manor.Holds("M.has('" + key + "')"));
			manor.Lua("scene.find('" + door + "'):script():on_use(scene.find('Player'))");
			CHECK(manor.Holds("scene.find('" + door + "'):script():is_open() and scene.find('Player'):script().busy == nil"));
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

	// ------------------------------------------------------------------ checkpoints

	namespace {
		const std::string Manor = "Scenes/MayorsManor.pscene";
		const std::string CP = "local C, M = require('Scripts/Mission/Checkpoint'), require('Scripts/Mission/Mission'); ";
		const std::string Player = "local p = scene.find('Player'); ";

		// Every difference between two states, numbers and places within `eps`.
		const std::string Compare = R"(
			local function same(a, b, path, eps, out)
				if type(a) == 'number' and type(b) == 'number' then
					if math.abs(a - b) > eps then out[#out + 1] = path .. ': ' .. a .. ' / ' .. b end
				elseif type(a) == 'userdata' and type(b) == 'userdata' then
					if a:distance(b) > eps then out[#out + 1] = path .. ': ' .. tostring(a) .. ' / ' .. tostring(b) end
				elseif type(a) == 'table' and type(b) == 'table' then
					for k, v in pairs(a) do same(v, b[k], path .. '.' .. tostring(k), eps, out) end
					for k, v in pairs(b) do if a[k] == nil then out[#out + 1] = path .. '.' .. tostring(k) .. ': new' end end
				elseif a ~= b then out[#out + 1] = path .. ': ' .. tostring(a) .. ' / ' .. tostring(b) end
				return out
			end
		)";
	}

	TEST_CASE("Checkpoints: the garden, the house and the ledger each take one, once; before them a caught thief starts from the crypt")
	{
		MissionOne manor("", Manor);
		manor.Run(0.5f);
		CHECK(manor.Lua("return game.get('checkpoint_scene', nil) == nil") == "true");
		const auto label = [&] { return manor.Lua("return game.get('checkpoint_label', '')"); };
		manor.Lua(Player + "p:set_position(vec3(38.9, 0.05, 6))");
		manor.Run(0.5f);
		CHECK(label() == "\"the garden\"");
		CHECK(manor.Lua("return game.get('checkpoint_scene', '')") == "\"" + Manor + "\"");
		manor.Lua(Player + "p:set_position(vec3(60, 0.05, -2))");
		manor.Run(0.5f);
		CHECK(label() == "\"inside the manor\"");
		const auto before = std::chrono::steady_clock::now();
		manor.Lua(CP + "C.capture('')");
		MESSAGE("a snapshot takes ", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - before).count(), " ms");
		// Back out and in again: nothing new is taken.
		const std::string taken = manor.Lua("return game.get('checkpoint', '')");
		manor.Lua(Player + "p:set_position(vec3(38.9, 0.05, 6))");
		manor.Run(0.5f);
		CHECK(manor.Lua("return game.get('checkpoint', '')") == taken);
		manor.Lua(Player + "p:set_position(vec3(58, 4.05, -2)); scene.find('Ledger'):script():take()");
		manor.Run(0.5f);
		CHECK(label() == "\"the ledger\"");
		CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Checkpoints: none is taken while a guard is after the thief; it waits until he is calm")
	{
		MissionOne manor("", Manor);
		manor.Run(0.2f);
		manor.Lua(Player + "p:set_position(vec3(38.9, 0.05, 6)); ai.notify(scene.find('YardGuard'), vec3(70, 0, 24), 9.5, 'Test')");
		manor.Run(0.5f);
		CHECK(manor.Lua(CP + "return C.waiting() and game.get('checkpoint_scene', nil) == nil") == "true");
		manor.Lua("for _, n in ipairs(scene.entities_with('Perception')) do ai.calm(n) end");
		manor.Run(0.3f);
		CHECK(manor.Lua(CP + "return not C.waiting() and game.get('checkpoint_scene', nil) ~= nil") == "true");
		CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Checkpoints: caught, the thief comes back to the world as he left it: loot, doors, lamps, the cart, the fallen")
	{
		GameState carried;
		std::string state;
		{
			MissionOne manor("", Manor);
			manor.Run(0.3f);
			// He robs, unlocks, puts out a lamp, knocks one guard out in the garden and kills another in the yard.
			manor.Lua(Player + "for _, n in ipairs({ 'GardenKey', 'GraveRing', 'SilverPlate1' }) do scene.find(n):script():on_use(p) end "
							   "scene.find('GardenDoor'):script():on_use(p); stim.set_lights(scene.find('DiningCandles'), false) "
							   "local s = p:script(); s.arrow = 3; s.yaw = 35; s.want_crouch = true "
							   "local c = scene.find('LeftoversCart'); c:set_position(c:get_position() + vec3(1.5, 0, 0)) "
							   "for _, k in ipairs(scene.find('UpperGuard'):children()) do if k:get_name() == 'BedroomKey' then k:script():take() end end "
							   "ai.knock_out(scene.find('CryptWatch')); ai.knock_out(scene.find('YardGuard'), true)");
			manor.Run(4.0f); // the bodies come to rest
			// The terrace's watchman has found one of them and calmed down since.
			manor.Lua("ai.remember(scene.find('TerraceWatch'), scene.find('YardGuard')); "
					  "for _, n in ipairs(scene.entities_with('Perception')) do ai.calm(n) end");
			manor.Lua(Player + "p:set_position(vec3(60, 0.05, -2))");
			manor.Run(0.6f);
			REQUIRE(manor.Lua("return game.get('checkpoint_label', '')") == "\"inside the manor\"");
			CHECK(manor.Holds("M.current.stats.knockouts == 1 and M.current.stats.kills == 1"));
			// Then he takes more, opens more and is caught: none of that lasts.
			manor.Lua(Player + "scene.find('FeastGoblet'):script():on_use(p); scene.find('PantryDoor'):script():on_use(p); "
							   "scene.find('HallGuard'):script():catch()");
			manor.Run(2.0f);
			CHECK(manor.Holds("M.current.state == 'failed'"));
			CHECK_FALSE(manor.SceneInstance.GetRequestedScene()); // the summary asks him first
			CHECK(manor.Lua("return scene.find('Mission'):script():continue()") == "\"retry\"");
			CHECK(manor.SceneInstance.GetRequestedScene().value_or("") == Manor);
			CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
			carried = manor.SceneInstance.GetGameState();
		}
		MissionOne manor("", Manor, carried);
		Test::Simulate(manor.SceneInstance, 1.0f / 60.0f);
		// The same snapshot taken again right away is the one he came back to.
		CHECK(manor.Lua(CP + Compare + "return table.concat(same(C.saved(), C.capture(C.saved().label), '', 0.15, {}), '; ')") == "\"\"");
		CHECK(manor.Holds("M.current.loot == 200 and M.has('GardenKey') and M.has('BedroomKey') and not M.has('Ledger')"));
		CHECK(manor.Lua("return scene.find('SilverPlate1') == nil and scene.find('BedroomKey') == nil and scene.find('FeastGoblet') ~= nil") == "true");
		CHECK(manor.Lua("return scene.find('GardenDoor'):script():is_open() and not scene.find('PantryDoor'):script():is_open()") == "true");
		CHECK(manor.Lua("return ai.vital_state(scene.find('CryptWatch')) .. ' ' .. ai.vital_state(scene.find('YardGuard')) .. ' ' .. "
						"ai.vital_state(scene.find('HallGuard'))") == "\"Unconscious Dead Awake\"");
		CHECK(manor.Lua("return ai.knows(scene.find('TerraceWatch'), scene.find('YardGuard'))") == "true");

		// A while later: the bodies lie where they lay, limp, nobody was counted twice and nobody is alarmed.
		manor.Run(3.0f);
		CHECK(manor.Lua(CP + Compare + "local now, was, out = C.capture('').scripts, C.saved().scripts, {} "
						"for _, n in ipairs({ 'CryptWatch', 'YardGuard' }) do local id = scene.find(n).id; "
						"same(was[id].position, now[id].position, n, 0.6, out) "
						"if not physics.ragdoll_active(scene.find(n)) then out[#out + 1] = n .. ' is stiff' end end "
						"return table.concat(out, '; ')") == "\"\"");
		CHECK(manor.Holds("M.current.stats.knockouts == 1 and M.current.stats.kills == 1 and M.current.stats.alerts == 0 and M.current.stats.bodies_found == 0"));
		CHECK(manor.Lua("local out = {} for _, n in ipairs(scene.entities_with('Perception')) do if ai.state(n) ~= 'Unaware' then "
						"out[#out + 1] = n:get_name() .. ' ' .. ai.reaction(n).cause end end return table.concat(out, '; ')") == "\"\"");
		CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Checkpoints: a body carried into the house lies behind the thief when he comes back")
	{
		GameState carried;
		{
			MissionOne manor("", Manor);
			manor.Run(0.2f);
			manor.Lua(Player + "local g = scene.find('TerraceWatch'); ai.knock_out(g)");
			manor.Run(2.0f);
			manor.Lua(Player + "p:script():pick_up(scene.find('TerraceWatch')); p:set_position(vec3(58, 0.05, -8)); p:look_at(vec3(40, 0, -8), true)");
			manor.Run(0.5f);
			REQUIRE(manor.Lua("return game.get('checkpoint_label', '')") == "\"inside the manor\"");
			carried = manor.SceneInstance.GetGameState();
		}
		MissionOne manor("", Manor, carried);
		manor.Run(2.0f);
		const glm::vec3 body = manor.Position("TerraceWatch");
		CHECK(glm::distance(body, manor.Position("Player")) < 1.8f);
		CHECK(body.y < 0.5f);
		CHECK(body.y > -0.3f);
		CHECK(manor.Lua(Player + "return p:script().carrying == nil") == "true");
		CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Checkpoints: R on the failure's summary starts the whole mission over; a snapshot that cannot be read is dropped")
	{
		{
			MissionOne manor("", Manor);
			manor.Run(0.2f);
			CHECK(manor.Lua("return scene.find('Mission'):script():can_start_over()") == "false"); // still running
			manor.Lua(Player + "p:set_position(vec3(38.9, 0.05, 6))");
			manor.Run(0.5f);
			manor.Lua("require('Scripts/Mission/Mission').fail('Seen.')");
			manor.Run(0.1f);
			Input::SetKeyState(Key::R, true);
			manor.Run(0.05f);
			Input::SetKeyState(Key::R, false);
			CHECK(manor.SceneInstance.GetRequestedScene().value_or("") == "Scenes/Tavern.pscene");
			const GameState& values = manor.SceneInstance.GetGameState();
			CHECK(values.count("checkpoint") == 0);
			CHECK(values.count("checkpoint_scene") == 0);
			CHECK(std::get<std::string>(values.at("mission")) == "Scripts/Missions/Leftovers");
			CHECK(manor.SceneInstance.GetScriptEngine()->GetErrors().empty());
		}

		GameState broken;
		broken["checkpoint"] = std::string("{ nonsense");
		broken["checkpoint_scene"] = Manor;
		MissionOne again("", Manor, broken);
		again.Run(0.2f);
		CHECK(again.Holds("M.current.state == 'running' and M.current.loot == 0"));
		CHECK(again.Position("Player").y < -3.5f); // the crypt
		CHECK(again.SceneInstance.GetGameState().count("checkpoint") == 0);
		CHECK(again.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}
}
