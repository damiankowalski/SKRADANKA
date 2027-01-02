#include "TestHelpers.h"

#include "Penumbra/Core/CommandLine.h"
#include "Penumbra/Core/Input.h"
#include "Penumbra/UI/HudFont.h"
#include "Penumbra/Core/KeyCodes.h"
#include "Penumbra/Core/Log.h"
#include "Penumbra/Core/Platform.h"
#include "Penumbra/Core/UserSettings.h"
#include "Penumbra/Math/Math.h"
#include "Penumbra/Project/Project.h"
#include "Penumbra/Renderer/RenderDevice.h"

#include <filesystem>
#include <fstream>
#include <unordered_set>

using namespace Penumbra;

TEST_SUITE("Core")
{
	TEST_CASE("UUIDs are non-zero and unique")
	{
		std::unordered_set<uint64_t> seen;
		for (int i = 0; i < 10000; i++)
		{
			const UUID uuid;
			CHECK(uuid.IsValid());
			CHECK(seen.insert(uuid).second);
		}
		CHECK_FALSE(UUID(UUID::Invalid).IsValid());
	}

	TEST_CASE("CommandLine parses flags and values")
	{
		const CommandLine args({ "--headless", "--frames", "120", "--scene=Scenes/Test.pscene", "--bad=x1", "--last" });
		CHECK(args.HasFlag("headless"));
		CHECK(args.HasFlag("scene"));
		CHECK_FALSE(args.HasFlag("head"));
		CHECK(args.GetValue("frames") == "120");
		CHECK(args.GetInt("frames") == 120);
		CHECK(args.GetValue("scene") == "Scenes/Test.pscene");
		CHECK_FALSE(args.GetInt("bad").has_value());
		CHECK_FALSE(args.GetValue("last").has_value());
		CHECK_FALSE(args.GetValue("missing").has_value());
	}

	TEST_CASE("Key names round-trip")
	{
		for (const char* name : { "A", "Z", "0", "9", "F1", "F12", "Space", "LeftShift", "Escape", "Enter" })
		{
			const std::optional<KeyCode> key = KeyCodeFromName(name);
			REQUIRE_MESSAGE(key.has_value(), name);
			CHECK(KeyCodeToName(*key) == name);
		}
		CHECK(KeyCodeFromName("w") == Key::W);
		CHECK_FALSE(KeyCodeFromName("F13").has_value());
		CHECK_FALSE(KeyCodeFromName("NotAKey").has_value());
		CHECK(MouseCodeFromName("Right") == Mouse::ButtonRight);
	}

	TEST_CASE("Input tracks edges per frame")
	{
		Input::Reset();
		Input::SetKeyState(Key::W, true);
		CHECK(Input::IsKeyDown(Key::W));
		CHECK(Input::IsKeyPressed(Key::W));
		Input::EndFrame();
		CHECK(Input::IsKeyDown(Key::W));
		CHECK_FALSE(Input::IsKeyPressed(Key::W));
		Input::SetKeyState(Key::W, false);
		CHECK(Input::IsKeyReleased(Key::W));
		Input::EndFrame();
		CHECK_FALSE(Input::IsKeyReleased(Key::W));

		Input::SetMousePosition({ 10.0f, 10.0f });
		Input::EndFrame();
		Input::SetMousePosition({ 15.0f, 7.0f });
		CHECK(Input::GetMouseDelta() == glm::vec2(5.0f, -3.0f));
		// Locked, let go, back in front: the pointer is elsewhere, but nobody moved it.
		Input::EndFrame();
		Input::ForgetMousePosition();
		CHECK(Input::GetMouseDelta() == glm::vec2(0.0f));
		Input::SetMousePosition({ 900.0f, 500.0f });
		CHECK(Input::GetMouseDelta() == glm::vec2(0.0f));
		Input::SetMousePosition({ 903.0f, 501.0f });
		CHECK(Input::GetMouseDelta() == glm::vec2(3.0f, 1.0f));
		Input::Reset();
	}

	TEST_CASE("A click or key that goes down and up between two frames still counts as pressed")
	{
		// A trackpad's tap-to-click: the button's down and up both arrive in one poll of the window's events.
		Input::Reset();
		Input::SetMouseButtonState(Mouse::ButtonLeft, true);
		Input::SetMouseButtonState(Mouse::ButtonLeft, false);
		CHECK_FALSE(Input::IsMouseButtonDown(Mouse::ButtonLeft));
		CHECK(Input::IsMouseButtonPressed(Mouse::ButtonLeft));
		Input::SetKeyState(Key::Tab, true);
		Input::SetKeyState(Key::Tab, false);
		CHECK(Input::IsKeyPressed(Key::Tab));
		CHECK(Input::IsKeyReleased(Key::Tab));
		Input::EndFrame();
		CHECK_FALSE(Input::IsMouseButtonPressed(Mouse::ButtonLeft));
		CHECK_FALSE(Input::IsKeyPressed(Key::Tab));
		CHECK_FALSE(Input::IsKeyReleased(Key::Tab));

		// A key held down repeats (GLFW_REPEAT reports it down again): not a new press.
		Input::SetKeyState(Key::W, true);
		Input::EndFrame();
		Input::SetKeyState(Key::W, true);
		CHECK_FALSE(Input::IsKeyPressed(Key::W));
		Input::Reset();
	}

	TEST_CASE("The HUD font: sharp letters from a distance field, proportional, Polish included")
	{
		const HudFont& font = HudFont::Get();
		REQUIRE(font.IsValid());
		const std::shared_ptr<const TextureData>& atlas = font.GetAtlas();
		REQUIRE(atlas);
		CHECK(atlas->IsValid());
		CHECK(atlas->Pixels.size() == static_cast<size_t>(atlas->Width) * atlas->Height * 4);

		// A capital stands on the baseline 7 units down, its top at 0 (the distance field pads it).
		const std::vector<HudFont::Quad> h = font.Layout("H");
		REQUIRE(h.size() == 1);
		CHECK(h[0].Min.y < 0.0f);
		CHECK(h[0].Max.y > HudFont::CapHeight);
		CHECK((h[0].Min.y + h[0].Max.y) * 0.5f == doctest::Approx(HudFont::CapHeight * 0.5f).epsilon(0.05));
		CHECK(h[0].UvMin.x >= 0.0f);
		CHECK(h[0].UvMax.x <= 1.0f);
		CHECK(h[0].UvMin.x < h[0].UvMax.x);

		CHECK(font.Width("") == 0.0f);
		CHECK(font.Width("WWW") > font.Width("iii") * 2.0f);
		CHECK(font.Layout("a b").size() == 2); // a space advances but draws nothing
		CHECK(font.Width("a b") > font.Width("ab"));

		// Polish letters are in the font; what is not (or broken UTF-8) prints as '?'.
		CHECK(font.Layout("\xC5\x82\xC4\x85\xC5\xBC").size() == 3); // łąż
		CHECK(font.Width("\xE2\x82\xAC") == doctest::Approx(font.Width("?"))); // € is not baked
		CHECK(font.Width("\xC5") == doctest::Approx(font.Width("?")));           // a cut sequence
	}

	TEST_CASE("FileSystem writes atomically and reads back")
	{
		const std::filesystem::path path = std::filesystem::temp_directory_path() / "PenumbraTests" / "fs" / "file.txt";
		REQUIRE(FileSystem::WriteTextFile(path, "hello\nworld"));
		CHECK(FileSystem::ReadTextFile(path) == "hello\nworld");
		CHECK_FALSE(std::filesystem::exists(path.string() + ".tmp"));
		REQUIRE(FileSystem::WriteTextFile(path, "replaced"));
		CHECK(FileSystem::ReadTextFile(path) == "replaced");
		CHECK_FALSE(FileSystem::ReadTextFile(path.parent_path() / "missing.txt").has_value());
		std::filesystem::remove_all(path.parent_path());
	}

	TEST_CASE("A log with a limit goes on where it was and never takes more than twice as much")
	{
		const std::filesystem::path folder = std::filesystem::temp_directory_path() / "penumbra-test-log";
		std::filesystem::remove_all(folder);
		std::filesystem::create_directories(folder);
		const std::filesystem::path file = folder / "server.log", old = folder / "server.log.1";
		auto read = [](const std::filesystem::path& path) {
			std::ifstream stream(path);
			return std::string(std::istreambuf_iterator<char>(stream), {});
		};
		Log::SetConsoleOutputEnabled(false);
		Log::Init(file.string(), 4000);
		Log::Write(LogLevel::Error, "Test", std::string_view("the first run"));
		Log::Init(file.string(), 4000); // started again
		Log::Write(LogLevel::Error, "Test", std::string_view("the second run"));
		CHECK(read(file).find("the first run") != std::string::npos);
		CHECK(read(file).find("the second run") != std::string::npos);
		for (int i = 0; i < 1000; i++)
		{
			Log::Write(LogLevel::Error, "Test", "line {}", i);
			REQUIRE(std::filesystem::file_size(file) <= 4000);
		}
		CHECK(std::filesystem::file_size(old) <= 4000);
		CHECK(read(file).find("line 999") != std::string::npos);
		CHECK(std::distance(std::filesystem::directory_iterator(folder), {}) == 2);
		Log::Init((folder / "other.log").string()); // lets go of it
		Log::Shutdown();
		Log::SetConsoleOutputEnabled(true);
		std::filesystem::remove_all(folder);
	}

	TEST_CASE("Log sinks receive messages at or above the minimum level")
	{
		const LogLevel previous = Log::GetMinimumLevel();
		Log::SetMinimumLevel(LogLevel::Info);
		Log::SetConsoleOutputEnabled(false);
		std::vector<LogMessage> received;
		const Log::SinkHandle sink = Log::AddSink([&](const LogMessage& message) { received.push_back(message); });
		PN_CORE_TRACE("hidden");
		PN_CORE_WARN("value {}", 42);
		Log::RemoveSink(sink);
		PN_CORE_ERROR("not received");
		Log::SetConsoleOutputEnabled(true);
		Log::SetMinimumLevel(previous);

		REQUIRE(received.size() == 1);
		CHECK(received[0].Level == LogLevel::Warn);
		CHECK(received[0].Text == "value 42");
	}

	TEST_CASE("Math helpers")
	{
		const glm::vec3 euler(10.0f, 45.0f, -20.0f);
		CHECK(Test::Near(Math::EulerDegreesFromQuat(Math::QuatFromEulerDegrees(euler)), euler, 1e-3f));

		const glm::vec3 direction = glm::normalize(glm::vec3(1.0f, 0.2f, -3.0f));
		CHECK(Test::Near(Math::Forward(Math::LookRotation(direction)), direction, 1e-4f));
		CHECK(Test::Near(Math::Forward(Math::LookRotation(glm::vec3(0.0f, -1.0f, 0.0f))), glm::vec3(0.0f, -1.0f, 0.0f), 1e-4f));
		CHECK(Test::Near(Math::Forward(glm::quat(1.0f, 0.0f, 0.0f, 0.0f)), glm::vec3(0.0f, 0.0f, -1.0f)));

		glm::vec3 t, s;
		glm::quat r;
		const glm::mat4 m = Math::ComposeTransform({ 1.0f, 2.0f, 3.0f }, Math::QuatFromEulerDegrees({ 0.0f, 90.0f, 0.0f }), { 2.0f, 2.0f, 2.0f });
		REQUIRE(Math::DecomposeTransform(m, t, r, s));
		CHECK(Test::Near(t, { 1.0f, 2.0f, 3.0f }));
		CHECK(Test::Near(s, { 2.0f, 2.0f, 2.0f }));
		// Compare rotations, not Euler triplets: 90 degrees of yaw is a gimbal singularity.
		CHECK(std::abs(glm::dot(r, Math::QuatFromEulerDegrees({ 0.0f, 90.0f, 0.0f }))) > 0.9999f);

		CHECK(Test::Near(Math::SegmentSphereOverlap({ -10.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, 20.0f, glm::vec3(0.0f), 2.0f), 4.0f));
		CHECK(Test::Near(Math::SegmentSphereOverlap({ -10.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, 9.0f, glm::vec3(0.0f), 2.0f), 1.0f));
		CHECK(Math::SegmentSphereOverlap({ -10.0f, 5.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, 20.0f, glm::vec3(0.0f), 2.0f) == 0.0f);
		CHECK(Test::Near(Math::Luminance(glm::vec3(1.0f)), 1.0f));
	}
}

TEST_SUITE("Core")
{
	TEST_CASE("Project paths resolve from the working directory or any ancestor of the executable")
	{
		const std::filesystem::path root = std::filesystem::temp_directory_path() / "PenumbraTests" / std::to_string(static_cast<uint64_t>(UUID()));
		const std::filesystem::path bin = root / "build" / "debug" / "bin";
		std::filesystem::create_directories(bin);
		REQUIRE(FileSystem::WriteTextFile(root / "Demo" / "project.json", "{}"));

		// Relative to an ancestor of the search root (the repository from build/debug/bin).
		CHECK(Project::Resolve("Demo", bin) == (root / "Demo").lexically_normal());
		CHECK(Project::Resolve("Demo/project.json", bin) == (root / "Demo" / "project.json").lexically_normal());
		// Absolute paths are returned unchanged; unknown ones fall back to the working directory.
		CHECK(Project::Resolve(root / "Demo", bin) == root / "Demo");
		CHECK(Project::Resolve("NoSuchProject", bin) == std::filesystem::absolute("NoSuchProject").lexically_normal());

		std::string error;
		CHECK_FALSE(Project::Load(root / "Missing", error));
		CHECK(error.find("no project found") != std::string::npos);
		CHECK(error.find("Missing") != std::string::npos);
		std::filesystem::remove_all(root);
	}
}

TEST_SUITE("Core")
{
	TEST_CASE("Platform helpers: executable names, relative paths, graphics API names")
	{
#ifdef _WIN32
		CHECK(Platform::ExecutableName("PenumbraRuntime") == "PenumbraRuntime.exe");
#else
		CHECK(Platform::ExecutableName("PenumbraRuntime") == "PenumbraRuntime");
#endif
		CHECK(std::filesystem::exists(FileSystem::GetExecutableDirectory()));

		const std::filesystem::path base = std::filesystem::temp_directory_path() / "PenumbraTests" / "Base";
		CHECK(FileSystem::MakeRelativeGeneric(base / "Scenes" / "A.pscene", base) == "Scenes/A.pscene");
		const std::filesystem::path outside = std::filesystem::temp_directory_path() / "Elsewhere" / "B.pscene";
		CHECK(FileSystem::MakeRelativeGeneric(outside, base) == outside.generic_string()); // never "../.."

		CHECK(GraphicsApiFromString("Vulkan") == GraphicsApi::Vulkan);
		CHECK(GraphicsApiFromString("d3d12") == GraphicsApi::D3D12);
		CHECK_FALSE(GraphicsApiFromString("metal"));
		CHECK(RenderDevice::IsGraphicsApiAvailable(GraphicsApi::Vulkan));
		CHECK(RenderDevice::IsGraphicsApiAvailable(GetDefaultGraphicsApi()));
		const char* argv[] = { "app", "--vulkan" };
		CHECK(RenderDevice::ChooseGraphicsApi(CommandLine(2, const_cast<char**>(argv))) == GraphicsApi::Vulkan);
	}
}

TEST_SUITE("Core")
{
	TEST_CASE("User settings: defaults without a file, a round trip, clamped values, a bad file reported")
	{
		const std::filesystem::path root = std::filesystem::temp_directory_path() / "PenumbraTests" / std::to_string(static_cast<uint64_t>(UUID()));
		const std::filesystem::path path = root / "Nested" / "Settings.json";
		std::string error;
		UserSettings settings;
		settings.UiScale = 1.7f;
		REQUIRE(UserSettings::Load(path, settings, error)); // missing: the defaults
		CHECK(settings.UiScale == 1.0f);
		CHECK(settings.RenderScale == 0.0f);

		CHECK(settings.Quality == "medium");
		settings.UiScale = 1.25f;
		settings.RenderScale = 0.75f;
		settings.Quality = "high";
		REQUIRE(settings.Save(path, error)); // creates the folder
		UserSettings loaded;
		REQUIRE(UserSettings::Load(path, loaded, error));
		CHECK(loaded.UiScale == 1.25f);
		CHECK(loaded.RenderScale == 0.75f);
		CHECK(loaded.Quality == "high");
		REQUIRE(FileSystem::WriteTextFile(path, R"({ "Quality": 3 })"));
		CHECK_FALSE(UserSettings::Load(path, loaded, error));
		CHECK(error.find("Quality") != std::string::npos);

		REQUIRE(FileSystem::WriteTextFile(path, R"({ "UiScale": 9, "RenderScale": 0.01 })"));
		REQUIRE(UserSettings::Load(path, loaded, error));
		CHECK(loaded.UiScale == UserSettings::MaxUiScale);
		CHECK(loaded.RenderScale == UserSettings::MinRenderScale);

		REQUIRE(FileSystem::WriteTextFile(path, R"({ "UiScale": "big" })"));
		CHECK_FALSE(UserSettings::Load(path, loaded, error));
		CHECK(error.find("UiScale") != std::string::npos);
		CHECK(loaded.UiScale == 1.0f); // defaults, never half-read values
		REQUIRE(FileSystem::WriteTextFile(path, "not json"));
		CHECK_FALSE(UserSettings::Load(path, loaded, error));
		std::filesystem::remove_all(root);
	}

	TEST_CASE("The render scale: automatic is one 3D pixel per window unit, a chosen value wins")
	{
		UserSettings settings;
		CHECK(settings.ResolveRenderScale(1.0f) == 1.0f); // a normal screen: full resolution
		CHECK(settings.ResolveRenderScale(2.0f) == 0.5f); // Retina: today's pixel count
		CHECK(settings.ResolveRenderScale(0.0f) == 1.0f);
		settings.RenderScale = 1.0f;
		CHECK(settings.ResolveRenderScale(2.0f) == 1.0f); // every Retina pixel
		settings.RenderScale = 0.75f;
		CHECK(settings.ResolveRenderScale(1.0f) == 0.75f);
	}

	TEST_CASE("The user's settings folder can be moved with PENUMBRA_USER_DIR")
	{
		const std::filesystem::path folder = std::filesystem::temp_directory_path() / "PenumbraUserDir";
#ifdef _WIN32
		_putenv_s("PENUMBRA_USER_DIR", folder.string().c_str());
#else
		setenv("PENUMBRA_USER_DIR", folder.string().c_str(), 1);
#endif
		CHECK(FileSystem::GetUserDataDirectory() == folder);
		CHECK(UserSettings::GetDefaultPath() == folder / "Settings.json");
#ifdef _WIN32
		_putenv_s("PENUMBRA_USER_DIR", "");
#else
		unsetenv("PENUMBRA_USER_DIR");
#endif
		CHECK(FileSystem::GetUserDataDirectory() != folder);
		CHECK_FALSE(FileSystem::GetUserDataDirectory().empty());
	}
}
