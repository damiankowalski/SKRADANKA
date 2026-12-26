#include "TestHelpers.h"

#include "Penumbra/Automation/CommandProcessor.h"
#include "Penumbra/Automation/InputScript.h"
#include "Penumbra/Core/Input.h"
#include "Penumbra/Core/Platform.h"
#include "Penumbra/Project/ProjectExporter.h"
#include "Penumbra/Scripting/ScriptEngine.h"
#include "Penumbra/UI/Overlay.h"

using namespace Penumbra;
using json = nlohmann::json;

namespace {

	struct AutomationFixture
	{
		std::filesystem::path Directory = std::filesystem::temp_directory_path() / "PenumbraTests" / std::to_string(static_cast<uint64_t>(UUID()));
		HeadlessAutomationHost Host;
		CommandProcessor Commands{ Host };

		AutomationFixture()
		{
			Host.SetUseWarp(true);
			Ok({ { "cmd", "project.new" }, { "path", (Directory / "Game").string() }, { "name", "Test Game" } });
		}

		~AutomationFixture()
		{
			Host.StopPlay();
			Project::Unload();
			std::error_code ignored;
			std::filesystem::remove_all(Directory, ignored);
		}

		json Ok(const json& request)
		{
			const json response = Commands.Execute(request);
			INFO(request.dump());
			INFO(response.dump());
			REQUIRE(response.value("ok", false));
			return response["result"];
		}

		std::string Fail(const json& request)
		{
			const json response = Commands.Execute(request);
			INFO(response.dump());
			REQUIRE_FALSE(response.value("ok", true));
			return response.value("error", std::string());
		}
	};

}

TEST_SUITE("Automation")
{
	TEST_CASE("Requests are validated")
	{
		AutomationFixture f;
		CHECK(f.Commands.Execute(json::array()).value("ok", true) == false);
		CHECK(f.Commands.Execute(json{ { "nope", 1 } }).value("ok", true) == false);
		CHECK(f.Fail({ { "cmd", "does.not.exist" } }).find("unknown command") != std::string::npos);
		CHECK(f.Fail({ { "cmd", "entity.get" } }).find("missing argument") != std::string::npos);
		CHECK(f.Ok({ { "cmd", "help" } }).size() == f.Commands.GetCommands().size());
		CHECK(f.Ok({ { "cmd", "component.list" } }).contains("Perception"));
	}

	TEST_CASE("Environment presets: listed, applied to the scene's Environment (made when missing), an unknown one refused")
	{
		AutomationFixture f;
		const json presets = f.Ok({ { "cmd", "environment.presets" } });
		std::vector<std::string> names;
		for (const json& preset : presets)
		{
			names.push_back(preset["name"].get<std::string>());
			CHECK_FALSE(preset["description"].get<std::string>().empty());
			CHECK(preset["environment"].is_object());
		}
		CHECK(names == std::vector<std::string>{ "NightStreetAfterRain", "CandleLitInterior", "Cellar", "Church" });

		const json applied = f.Ok({ { "cmd", "environment.apply_preset" }, { "preset", "Cellar" } });
		CHECK(applied["components"]["Environment"]["SSAORadius"].get<float>() == doctest::Approx(0.9f));
		f.Ok({ { "cmd", "entity.set" }, { "name", "Environment" }, { "components", { { "Environment", { { "EnvironmentMap", "Sky.hdr" } } } } } });
		const json street = f.Ok({ { "cmd", "environment.apply_preset" }, { "name", "Environment" }, { "preset", "NightStreetAfterRain" } });
		CHECK(street["components"]["Environment"]["Wetness"].get<float>() == doctest::Approx(0.85f));
		CHECK(street["components"]["Environment"]["EnvironmentMap"] == "Sky.hdr");
		CHECK(f.Ok({ { "cmd", "scene.list" }, { "component", "Environment" } }).size() == 1); // the same one, not another
		CHECK(f.Fail({ { "cmd", "environment.apply_preset" }, { "preset", "Moonbase" } }).find("no environment preset 'Moonbase'") != std::string::npos);
	}

	TEST_CASE("An agent builds, saves, reloads and plays a scene")
	{
		AutomationFixture f;
		const json ground = f.Ok({ { "cmd", "entity.create" }, { "name", "Ground" },
			{ "components", { { "Transform", { { "Translation", { 0, -0.5, 0 } }, { "Scale", { 20, 1, 20 } } } }, { "Mesh", { { "Mesh", "builtin:cube" } } },
								{ "BoxCollider", json::object() } } } });
		const json ball = f.Ok({ { "cmd", "entity.create" }, { "name", "Ball" },
			{ "components", { { "Transform", { { "Translation", { 0, 4, 0 } } } }, { "Mesh", { { "Mesh", "builtin:sphere" } } },
								{ "SphereCollider", json::object() }, { "RigidBody", { { "Type", "Dynamic" } } }, { "Script", { { "Script", "Scripts/Ball.lua" } } } } } });
		f.Ok({ { "cmd", "asset.write" }, { "path", "Scripts/Ball.lua" },
			{ "content", "local Ball = {}\nfunction Ball:on_create() self.ticks = 0 end\nfunction Ball:on_update(dt) self.ticks = self.ticks + 1 end\nreturn Ball\n" } });

		CHECK(f.Fail({ { "cmd", "entity.create" }, { "components", { { "Mesh", { { "Msh", "x" } } } } } }).find("unknown field") != std::string::npos);
		CHECK(f.Ok({ { "cmd", "scene.list" } }).size() == 2);

		f.Ok({ { "cmd", "entity.set" }, { "name", "Ball" }, { "components", { { "Material", { { "BaseColor", { 1, 0, 0, 1 } } } } } } });
		CHECK(f.Ok({ { "cmd", "entity.get" }, { "id", ball["id"] } })["components"]["Material"]["BaseColor"][0] == 1.0);

		f.Ok({ { "cmd", "entity.set_parent" }, { "name", "Ball" }, { "parent", ground["id"] } });
		CHECK(f.Ok({ { "cmd", "entity.get" }, { "name", "Ball" } })["parent"] == ground["id"]);
		f.Ok({ { "cmd", "entity.set_parent" }, { "name", "Ball" }, { "parent", nullptr } });

		f.Ok({ { "cmd", "scene.save" }, { "path", "Scenes/Main.pscene" } });
		CHECK(f.Fail({ { "cmd", "scene.save" }, { "path", "../../outside.pscene" } }).find("outside") != std::string::npos);
		f.Ok({ { "cmd", "scene.new" } });
		CHECK(f.Ok({ { "cmd", "scene.list" } }).empty());
		f.Ok({ { "cmd", "scene.open" }, { "path", "Scenes/Main.pscene" } });
		CHECK(f.Ok({ { "cmd", "scene.list" } }).size() == 2);

		f.Ok({ { "cmd", "play" } });
		CHECK(f.Fail({ { "cmd", "play" } }).find("already") != std::string::npos);
		const json simulated = f.Ok({ { "cmd", "simulate" }, { "seconds", 2.0 } });
		CHECK(simulated["frames"] == 120);
		CHECK(simulated["scriptErrors"] == 0);
		CHECK(f.Ok({ { "cmd", "entity.get" }, { "name", "Ball" } })["worldPosition"][1].get<float>() < 1.0f);
		CHECK(f.Ok({ { "cmd", "script.exec" }, { "code", "return scene.find('Ball'):script().ticks" } }) == 120);
		f.Ok({ { "cmd", "input.key" }, { "key", "W" }, { "down", true } });
		CHECK(Input::IsKeyDown(Key::W));
		f.Ok({ { "cmd", "stop" } });
		CHECK_FALSE(Input::IsKeyDown(Key::W));
		// The edit scene is untouched by play mode.
		CHECK(f.Ok({ { "cmd", "entity.get" }, { "name", "Ball" } })["worldPosition"][1] == 4.0);
		CHECK(f.Fail({ { "cmd", "simulate" } }).find("not playing") != std::string::npos);
	}

	TEST_CASE("Prefabs, assets, batches and scripted tests")
	{
		AutomationFixture f;
		f.Ok({ { "cmd", "entity.create" }, { "name", "Torch" }, { "components", { { "PointLight", { { "Intensity", 5 } } } } } });
		f.Ok({ { "cmd", "prefab.save" }, { "name", "Torch" }, { "path", "Prefabs/Torch.pprefab" } });
		const json instance = f.Ok({ { "cmd", "prefab.instantiate" }, { "path", "Prefabs/Torch.pprefab" }, { "position", { 3, 0, 0 } } });
		CHECK(f.Ok({ { "cmd", "entity.get" }, { "id", instance["id"] } })["components"]["PointLight"]["Intensity"] == 5.0);
		const json files = f.Ok({ { "cmd", "asset.list" } });
		CHECK(std::find(files.begin(), files.end(), "Prefabs/Torch.pprefab") != files.end());
		CHECK(f.Ok({ { "cmd", "asset.read" }, { "path", "Prefabs/Torch.pprefab" } }).get<std::string>().find("PenumbraPrefab") != std::string::npos);

		const json batch = f.Commands.ExecuteBatch("# comment\n{\"cmd\":\"scene.new\"}\n{\"cmd\":\"entity.create\",\"name\":\"A\"}\n{\"cmd\":\"bad\"}\n{\"cmd\":\"entity.create\"}\n");
		REQUIRE(batch.size() == 3); // stops at the first failure
		CHECK(batch[2]["ok"] == false);

		f.Ok({ { "cmd", "asset.write" }, { "path", "Scripts/Check.lua" },
			{ "content", "local T = {}\nfunction T:on_update(dt)\n if time.elapsed() > 0.5 then test.check(1 + 1 == 2, 'math'); test.complete() end\nend\nreturn T\n" } });
		f.Ok({ { "cmd", "scene.new" } });
		f.Ok({ { "cmd", "entity.create" }, { "name", "Runner" }, { "components", { { "Script", { { "Script", "Scripts/Check.lua" } } } } } });
		f.Ok({ { "cmd", "scene.save" }, { "path", "Scenes/Check.pscene" } });
		const json report = f.Ok({ { "cmd", "test.run" }, { "scene", "Scenes/Check.pscene" }, { "seconds", 5 } });
		CHECK(report["completed"] == true);
		CHECK(report["passed"] == true);
		CHECK(report["assertions"] == 1);
	}

	TEST_CASE("Export produces a self-contained game folder")
	{
		AutomationFixture f;
		f.Ok({ { "cmd", "scene.save" }, { "path", "Scenes/Main.pscene" } });
		const std::filesystem::path fakeRuntime = f.Directory / "PenumbraRuntime.exe";
		REQUIRE(FileSystem::WriteTextFile(fakeRuntime, "MZ"));
		f.Host.SetRuntimeExecutable(fakeRuntime);
		// The compressed textures travel with the game; other files in the cache do not.
		const std::filesystem::path cache = Project::GetProjectDirectory() / ".cache" / "Textures";
		REQUIRE(FileSystem::WriteTextFile(cache / "0123456789abcdef.pntex", "blocks"));
		REQUIRE(FileSystem::WriteTextFile(cache / "notes.txt", "x"));

		const json result = f.Ok({ { "cmd", "project.export" }, { "output", (f.Directory / "Out").string() } });
		CHECK(std::filesystem::exists(f.Directory / "Out" / ".cache" / "Textures" / "0123456789abcdef.pntex"));
		CHECK_FALSE(std::filesystem::exists(f.Directory / "Out" / ".cache" / "Textures" / "notes.txt"));
		CHECK(std::filesystem::exists(f.Directory / "Out" / Platform::ExecutableName("Test Game")));
		CHECK(std::filesystem::exists(f.Directory / "Out" / "project.json"));
		CHECK(std::filesystem::exists(f.Directory / "Out" / "Assets" / "Scenes" / "Main.pscene"));

		const ExportResult missing = ProjectExporter::Export(Project::GetProjectDirectory(), f.Directory / "Out2", f.Directory / "missing.exe");
		CHECK_FALSE(missing.Success);
		CHECK(missing.Error.find("runtime executable") != std::string::npos);
		const ExportResult inside = ProjectExporter::Export(Project::GetProjectDirectory(), Project::GetAssetDirectory() / "Export", fakeRuntime);
		CHECK_FALSE(inside.Success);
	}

	TEST_CASE("Screenshots render through the headless host")
	{
		AutomationFixture f;
		f.Ok({ { "cmd", "entity.create" }, { "name", "Sun" }, { "components", { { "DirectionalLight", json::object() } } } });
		f.Ok({ { "cmd", "entity.create" }, { "name", "Box" }, { "components", { { "Mesh", json::object() } } } });
		const std::filesystem::path path = f.Directory / "shot.png";
		f.Ok({ { "cmd", "render.screenshot" }, { "path", path.string() }, { "width", 160 }, { "height", 90 },
			{ "camera", { { "position", { 3, 2, 3 } }, { "target", { 0, 0, 0 } } } } });
		CHECK(std::filesystem::file_size(path) > 100);
	}
}

TEST_SUITE("InputScript")
{
	TEST_CASE("A drive script is read line by line; a bad line is refused with its number")
	{
		std::string error;
		const std::optional<InputScript> script = InputScript::Parse(
			"# a comment\n\n{\"wait\": 0.5}\n{\"press\": \"Tab\"}\n{\"hold\": \"W\", \"seconds\": 1}\n{\"click\": [10, 20]}\n"
			"{\"click_ui\": \"Effects\"}\n{\"expect\": \"return true\", \"message\": \"m\"}\n{\"screenshot\": \"a.png\"}\n{\"frames\": 2}\n",
			error);
		REQUIRE_MESSAGE(script, error);
		REQUIRE(script->GetSteps().size() == 8);
		CHECK(script->GetSteps()[0].Line == 3);
		CHECK(script->GetSteps()[3].Point == glm::vec2(10.0f, 20.0f));
		CHECK(script->GetSteps()[5].Message == "m");

		CHECK_FALSE(InputScript::Parse("{\"wait\": 1}\n{\"press\": \"NoSuchKey\"}\n", error));
		CHECK(error.starts_with("line 2:"));
		CHECK_FALSE(InputScript::Parse("not json\n", error));
		CHECK(error.starts_with("line 1:"));
		CHECK_FALSE(InputScript::Parse("{\"dance\": 1}\n", error));
		CHECK_FALSE(InputScript::Parse("{\"click\": [1]}\n", error));
		CHECK_FALSE(InputScript::Load("no/such/drive.jsonl", error));
		CHECK_FALSE(InputScript::Parse("{\"hold\": \"LeftShift+Nope\"}\n", error));
		CHECK_FALSE(InputScript::Parse("{\"hold\": \"LeftShift+\"}\n", error));
		CHECK_FALSE(InputScript::Parse("{\"until\": \"return true\", \"seconds\": 0}\n", error));
	}

	TEST_CASE("A drive waits until something is so, and fails when it does not come in time")
	{
		Scene scene;
		scene.OnRuntimeStart();
		std::string error;
		std::optional<InputScript> script = InputScript::Parse(
			"{\"until\": \"calls = (calls or 0) + 1 return calls == 5\", \"seconds\": 2, \"message\": \"the fifth time\"}\n"
			"{\"until\": \"return false\", \"seconds\": 0.5, \"message\": \"never\"}\n"
			"{\"until\": \"error('no')\", \"message\": \"broken\"}\n",
			error);
		REQUIRE_MESSAGE(script, error);
		int frames = 0;
		for (; frames < 100 && !script->IsDone(); frames++)
			script->Update(0.1f, scene, {});
		CHECK(frames < 15); // the first took five frames, the second half a second, the third none
		REQUIRE(script->GetReport().size() == 3);
		CHECK(script->GetFailures() == 2);
		CHECK(script->GetReport()[0].starts_with("PASS line 1: the fifth time (after 0.4 s)"));
		CHECK(script->GetReport()[1].starts_with("FAIL line 2: never (still false"));
		CHECK(script->GetReport()[2].starts_with("FAIL line 3: broken (Lua error"));
		scene.OnRuntimeStop();
	}

	TEST_CASE("A drive's budget checks the median frame time, GPU time and draws; times only count on a real GPU in a window")
	{
		// The owner approved a frame budget per scene (2026-12-17, Roadmap): a drive fails when its scene grows over it.
		Scene scene;
		scene.OnRuntimeStart();
		std::string error;
		auto run = [&](const std::string& text, std::function<std::optional<InputScriptFrame>(int)> frames) {
			std::optional<InputScript> script = InputScript::Parse(text, error);
			REQUIRE_MESSAGE(script, error);
			InputScriptView view;
			int index = 0;
			if (frames)
				view.LastFrame = [&]() { return frames(index); };
			for (; index < 100 && !script->IsDone(); index++)
				script->Update(0.1f, scene, view);
			CHECK(script->IsDone());
			return std::pair(script->GetFailures(), script->GetReport().empty() ? std::string() : script->GetReport().back());
		};
		const std::string budget = "{\"budget\": {\"frame_ms\": 16, \"gpu_ms\": 14, \"draws\": 900}, \"seconds\": 0.5, \"message\": \"b\"}\n";
		// Steady frames within it; one slow frame (a hitch) does not move the median.
		auto within = [](int index) {
			return InputScriptFrame{ index == 3 ? 80.0f : 12.0f, 11.0f, 800u, true };
		};
		auto [failures, line] = run(budget, within);
		CHECK(failures == 0);
		CHECK(line.find("frame_ms 12.0 of 16.0") != std::string::npos);
		CHECK(line.find("draws 800.0 of 900.0") != std::string::npos);

		// Over: the GPU's median is over its limit.
		std::tie(failures, line) = run(budget, [](int) { return InputScriptFrame{ 12.0f, 15.0f, 800u, true }; });
		CHECK(failures == 1);
		CHECK(line.find("over budget") != std::string::npos);

		// Headless or software: the times are not judged, the draws still are.
		std::tie(failures, line) = run(budget, [](int) { return InputScriptFrame{ 90.0f, 90.0f, 800u, false }; });
		CHECK(failures == 0);
		CHECK(line.find("frame_ms not timed here") != std::string::npos);
		std::tie(failures, line) = run(budget, [](int) { return InputScriptFrame{ 90.0f, 90.0f, 1000u, false }; });
		CHECK(failures == 1);
		// Untimed, a long budget ends after a few frames: they settle the draws, and the rest would only slow CI.
		const std::string longBudget = "{\"budget\": {\"draws\": 900}, \"seconds\": 3, \"message\": \"b\"}\n";
		std::tie(failures, line) = run(longBudget, [](int) { return InputScriptFrame{ 90.0f, 90.0f, 800u, false }; });
		CHECK(failures == 0);
		CHECK(line.find(std::format("({} frames", InputScript::UntimedBudgetFrames)) != std::string::npos);
		std::tie(failures, line) = run(longBudget, [](int) { return InputScriptFrame{ 12.0f, 11.0f, 800u, true }; });
		CHECK(failures == 0);
		CHECK(line.find(std::format("({} frames", InputScript::UntimedBudgetFrames)) == std::string::npos); // timed: all 3 seconds

		// Nothing rendered: nothing to measure is a failure, not a pass.
		std::tie(failures, line) = run(budget, nullptr);
		CHECK(failures == 1);

		// By quality level: the running level's limits, none for a level without them.
		const std::string byLevel = "{\"budget\": {\"medium\": {\"draws\": 900}, \"high\": {\"gpu_ms\": 23}}, \"seconds\": 0.5, \"message\": \"b\"}\n";
		auto runAt = [&](const std::string& quality, InputScriptFrame frame) {
			std::optional<InputScript> script = InputScript::Parse(byLevel, error);
			REQUIRE_MESSAGE(script, error);
			InputScriptView view;
			view.Quality = quality;
			view.LastFrame = [&]() { return std::optional<InputScriptFrame>(frame); };
			for (int i = 0; i < 100 && !script->IsDone(); i++)
				script->Update(0.1f, scene, view);
			return std::pair(script->GetFailures(), script->GetReport().back());
		};
		CHECK(runAt("medium", InputScriptFrame{ 30.0f, 30.0f, 800u, true }).first == 0); // Medium judges the draws only
		CHECK(runAt("medium", InputScriptFrame{ 10.0f, 10.0f, 1000u, true }).first == 1);
		CHECK(runAt("high", InputScriptFrame{ 10.0f, 25.0f, 1000u, true }).first == 1); // High judges the GPU only
		CHECK(runAt("high", InputScriptFrame{ 10.0f, 20.0f, 5000u, true }).first == 0);
		const auto [ultraFailures, ultraLine] = runAt("ultra", InputScriptFrame{ 99.0f, 99.0f, 9999u, true });
		CHECK(ultraFailures == 0);
		CHECK(ultraLine.find("no budget for the ultra quality level") != std::string::npos);
		CHECK_FALSE(InputScript::Parse("{\"budget\": {\"best\": {\"draws\": 1}}}\n", error));
		CHECK_FALSE(InputScript::Parse("{\"budget\": {\"medium\": {\"fps\": 60}}}\n", error));

		CHECK_FALSE(InputScript::Parse("{\"budget\": {}}\n", error));
		CHECK_FALSE(InputScript::Parse("{\"budget\": {\"draws\": -1}}\n", error));
		CHECK_FALSE(InputScript::Parse("{\"budget\": {\"draws\": 10}, \"seconds\": 0}\n", error));
		scene.OnRuntimeStop();
	}

	TEST_CASE("A drive holds keys together: Shift and W for a run")
	{
		Input::Reset();
		Scene scene;
		scene.OnRuntimeStart();
		InputScriptView view;
		std::string error;
		std::optional<InputScript> script = InputScript::Parse("{\"hold\": \"LeftShift+W\", \"seconds\": 0.1}\n", error);
		REQUIRE_MESSAGE(script, error);
		script->Update(0.05f, scene, view);
		CHECK(Input::IsKeyDown(Key::LeftShift));
		CHECK(Input::IsKeyDown(Key::W));
		Input::EndFrame();
		for (int i = 0; i < 4 && !script->IsDone(); i++)
		{
			script->Update(0.05f, scene, view);
			Input::EndFrame();
		}
		CHECK(script->IsDone());
		CHECK_FALSE(Input::IsKeyDown(Key::LeftShift));
		CHECK_FALSE(Input::IsKeyDown(Key::W));

		// Mouse buttons too: the right one held to aim, the left one pressed to shoot.
		script = InputScript::Parse("{\"hold\": \"MouseRight\", \"seconds\": 0.1}\n{\"press\": \"MouseRight+MouseLeft\"}\n", error);
		REQUIRE_MESSAGE(script, error);
		script->Update(0.05f, scene, view);
		CHECK(Input::IsMouseButtonDown(Mouse::ButtonRight));
		CHECK_FALSE(Input::IsMouseButtonDown(Mouse::ButtonLeft));
		Input::EndFrame();
		bool shot = false;
		for (int i = 0; i < 6 && !script->IsDone(); i++)
		{
			script->Update(0.05f, scene, view);
			shot = shot || (Input::IsMouseButtonDown(Mouse::ButtonLeft) && Input::IsMouseButtonDown(Mouse::ButtonRight));
			Input::EndFrame();
		}
		CHECK(shot);
		CHECK_FALSE(InputScript::Parse("{\"hold\": \"MouseNope\"}\n", error));
		scene.OnRuntimeStop();
		Input::Reset();
	}

	TEST_CASE("A drive presses and holds keys, clicks marked widgets in window units, checks Lua and counts failures")
	{
		Input::Reset();
		Scene scene;
		scene.OnRuntimeStart();
		std::vector<std::filesystem::path> shots;
		InputScriptView view;
		view.WindowUnitsPerLogicalPixel = 0.5f; // a HUD pixel is half a window unit (a 2160-line viewport in a 1080-unit window)
		view.Screenshot = [&shots](const std::filesystem::path& path) { shots.push_back(path); };
		std::string error;
		std::optional<InputScript> script = InputScript::Parse(
			"{\"press\": \"Tab\"}\n{\"hold\": \"W\", \"seconds\": 0.1}\n{\"click_ui\": \"Effects\"}\n{\"click_ui\": \"Nothing\"}\n"
			"{\"expect\": \"return 1 + 1 == 2\", \"message\": \"sums\"}\n{\"expect\": \"return false\", \"message\": \"fails\"}\n"
			"{\"screenshot\": \"shot.png\"}\n",
			error);
		REQUIRE_MESSAGE(script, error);
		auto frame = [&]() {
			scene.GetOverlay().AddMark(OverlayMark{ .Name = "Effects", .Position = { 100.0f, 40.0f }, .Size = { 80.0f, 20.0f } });
			script->Update(0.05f, scene, view);
		};

		frame(); // Tab down
		CHECK(Input::IsKeyPressed(Key::Tab));
		Input::EndFrame();
		frame(); // Tab up
		CHECK_FALSE(Input::IsKeyDown(Key::Tab));
		Input::EndFrame();
		frame(); // W held 0.1 s: two frames of 0.05 s
		CHECK(Input::IsKeyDown(Key::W));
		Input::EndFrame();
		frame();
		CHECK(Input::IsKeyDown(Key::W));
		Input::EndFrame();
		frame(); // the hold's last frame: W stays down, so the scripts of this frame still see it
		CHECK(Input::IsKeyDown(Key::W));
		Input::EndFrame();
		frame(); // W up; the pointer goes to the middle of "Effects", in window units
		CHECK_FALSE(Input::IsKeyDown(Key::W));
		CHECK(Input::GetMousePosition() == glm::vec2(70.0f, 25.0f));
		Input::EndFrame();
		frame(); // the button goes down and up in one frame (a tap), and still counts as pressed
		CHECK(Input::IsMouseButtonPressed(Mouse::ButtonLeft));
		CHECK_FALSE(Input::IsMouseButtonDown(Mouse::ButtonLeft));
		Input::EndFrame();
		for (int i = 0; i < 8 && !script->IsDone(); i++)
		{
			frame();
			Input::EndFrame();
		}
		CHECK_FALSE(Input::IsMouseButtonDown(Mouse::ButtonLeft));
		CHECK(script->IsDone());
		CHECK(script->GetFailures() == 2); // no widget "Nothing", and "return false"
		REQUIRE(shots.size() == 1);
		CHECK(shots[0] == "shot.png");
		const std::vector<std::string>& report = script->GetReport();
		REQUIRE(report.size() == 5);
		CHECK(report[0] == "PASS line 3: clicked 'Effects'");
		CHECK(report[1].starts_with("FAIL line 4: no widget marked 'Nothing'"));
		CHECK(report[2] == "PASS line 5: sums");
		CHECK(report[3].starts_with("FAIL line 6: fails (got false)"));
		scene.OnRuntimeStop();
		Input::Reset();
	}
}
