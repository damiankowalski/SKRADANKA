#include "RuntimeLayer.h"

#include "Penumbra/Core/Log.h"

#include "Penumbra/Core/Application.h"
#include "Penumbra/Core/CrashHandler.h"
#include "Penumbra/Core/FileSystem.h"
#include "Penumbra/Net/MatchCode.h"
#include "Penumbra/Physics/PhysicsWorld.h"
#include "Penumbra/Project/Project.h"

#include <cstdio>

#ifdef _WIN32
	#include <Windows.h>
#endif

using namespace Penumbra;

namespace {

	void PrintUsage()
	{
		std::puts(
			"PenumbraRuntime - plays a Penumbra project\n"
			"\n"
			"  --project <dir>          project directory (default: next to the executable)\n"
			"  --scene <path>           scene to start (default: the project's start scene)\n"
			"  --headless               no window; render offscreen (or not at all with --no-render)\n"
			"  --no-render              skip rendering entirely (pure simulation)\n"
			"  --warp                   use the WARP software rasterizer\n"
			"  --frames <n>             quit after n frames\n"
			"  --fixed-timestep <s>     advance exactly s seconds per frame (deterministic)\n"
			"  --seed <n>               random seed for scripts and AI (default: fixed when headless or\n"
			"                           with --fixed-timestep, otherwise new for every scene load)\n"
			"  --set <k=v,k=v>          initial game values for scripts (game.get), e.g. difficulty=Hard\n"
			"  --exit-on-test           exit with 0/1 when the scene's scripts call test.complete()\n"
			"  --test-timeout <s>       fail the test run after s seconds of simulated time\n"
			"  --screenshot <file.png>  save the last frame before exiting\n"
			"  --playtest-out <file>    write scripts' playtest.record lines there (JSONL; docs/Playtest.md)\n"
			"  --width <px> --height <px>  resolution\n"
			"  --window-position <x,y>  where the window opens, from the main monitor's top left\n"
			"\n"
			"Two players over the network (docs/Multiplayer.md):\n"
			"  --server <port>          run the match and take players on that UDP port (0: a free one, in the log)\n"
			"  --bind <address>         the address --server listens on (default 127.0.0.1: this machine only)\n"
			"  --connect <host:port>    play on that server\n"
			"  --code <text>            the match's code, the same for the server and both players; or --code-file <file>, or\n"
			"                           the environment variable PENUMBRA_MATCH_CODE\n"
			"  --role <guard|thief>     with --connect: the role asked for (default: whichever is free)\n"
			"  --bot <module>           with --connect: this script plays instead of the keyboard, e.g.\n"
			"                           Scripts/Pvp/Bots/Chaser\n"
			"  --net-ping <ms> --net-jitter <ms> --net-loss <percent> --net-seed <n>\n"
			"                           with --connect: a bad line on purpose (ping: added to the round trip; jitter:\n"
			"                           up to that much more each way; loss: each way)\n"
			"\n"
			"  --render-scale <0.25-1>  the 3D picture's resolution as a part of the window's pixels (default:\n"
			"                           the user's setting; automatic = one 3D pixel per window unit)\n"
			"  --quality <level>        the picture's quality: low, medium, high (the target card, an RTX 3060\n"
			"                           at 1080p), ultra (default: the user's setting, else medium)\n"
			"  --window-screenshot <file.png>  with --frames: save the window's last frame, UI included\n"
			"  --drive <file.jsonl>     play the run from a script of keys, clicks, checks and screenshots\n"
			"                           (docs/Automation.md); exit 0 when every check passed\n"
			"  --no-vsync               present without waiting for vertical blank\n"
			"  --debug-layer            enable the D3D12/NVRHI validation layers\n"
			"  --dev                    testing tools in a shipping build (F3 performance, F4 debug panel,\n"
			"                           F5 freelook, F6 pause); development builds always have them\n"
			"  --debug-ui <list>        open testing tools at start: performance,panel,freelook; notarget:\n"
			"                           the guards ignore the thief; noshadowcache: lamps' shadow maps drawn\n"
			"                           in full at any change; noinstancing: one draw call per copy of a mesh;\n"
			"                           nolightculling: every pixel loops over every light; nolod: every model\n"
			"                           at full detail at any distance; nocompress: textures as 8-bit RGBA\n"
			"                           (all to compare)\n"
			"  --perf-out <file>        frame statistics as JSON lines, twice a second (Tools/Playtest/benchmark.py);\n"
			"                           needs a window and the testing tools\n");
	}

	float ParseFloat(const CommandLine& args, std::string_view name, float fallback)
	{
		const std::optional<std::string> value = args.GetValue(name);
		if (!value)
			return fallback;
		try
		{
			return std::stof(*value);
		}
		catch (const std::exception&)
		{
			PN_CORE_WARN("Ignoring invalid --{} value '{}'", name, *value);
			return fallback;
		}
	}

	// The --server / --connect options. False with a message when they make no sense.
	bool ParseNetOptions(const CommandLine& args, RuntimeOptions& options, std::string& error)
	{
		const std::optional<std::string> server = args.GetValue("server");
		const std::optional<std::string> connect = args.GetValue("connect");
		if (server && connect)
		{
			error = "--server and --connect are two programs: start one of each";
			return false;
		}
		if (!connect)
		{
			for (const char* name : { "role", "bot", "net-ping", "net-jitter", "net-loss", "net-seed" })
			{
				if (args.GetValue(name))
				{
					error = std::format("--{} goes with --connect", name);
					return false;
				}
			}
		}
		if (server)
		{
			const std::optional<int> port = args.GetInt("server");
			if (!port || *port < 0 || *port > 65535)
			{
				error = std::format("--server: '{}' is not a port", *server);
				return false;
			}
			options.ServerPort = static_cast<uint16_t>(*port);
			options.BindAddress = args.GetValue("bind").value_or(NetSession::LocalAddress);
		}
		if (connect)
		{
			if (!ParseNetAddress(*connect, options.ConnectHost, options.ConnectPort, error))
			{
				error = "--connect: " + error;
				return false;
			}
			const std::string role = args.GetValue("role").value_or("");
			if (!role.empty() && role != "guard" && role != "thief")
			{
				error = std::format("--role: '{}' is not guard or thief", role);
				return false;
			}
			if (!role.empty())
				options.GameValues["net_role"] = role;
			if (const std::optional<std::string> bot = args.GetValue("bot"))
				options.GameValues["net_bot"] = *bot;
			options.Conditions.PingMs = std::clamp(ParseFloat(args, "net-ping", 0.0f), 0.0f, 2000.0f);
			options.Conditions.JitterMs = std::clamp(ParseFloat(args, "net-jitter", 0.0f), 0.0f, 1000.0f);
			options.Conditions.LossPercent = std::clamp(ParseFloat(args, "net-loss", 0.0f), 0.0f, 100.0f);
			options.Conditions.SilentMs = NetLimits().SilentMs;
			options.Conditions.Seed = static_cast<uint64_t>(static_cast<uint32_t>(args.GetInt("net-seed").value_or(1)));
		}
		if (server || connect)
		{
			std::string code;
			if (!ReadMatchCode(args, code, error) || (server && !CheckListenAddress(options.BindAddress, code, error)))
				return false;
			if (!code.empty())
				options.GameValues[MatchCodeValue] = code;
		}
		return true;
	}

	int Run(int argc, char** argv)
	{
		const CommandLine args(argc, argv);
		if (args.HasFlag("help"))
		{
			PrintUsage();
			return 0;
		}

		Log::Init();
		CrashHandler::Install(FileSystem::GetExecutableDirectory() / "CrashDumps", "PenumbraRuntime");
		const std::filesystem::path projectDirectory =
			args.GetValue("project") ? Project::Resolve(*args.GetValue("project")) : FileSystem::GetExecutableDirectory();
		std::string error;
		if (!Project::Load(projectDirectory, error))
		{
			PN_CORE_CRITICAL("{}", error);
#ifdef _WIN32
			if (!args.HasFlag("headless"))
				MessageBoxA(nullptr, error.c_str(), "Penumbra", MB_ICONERROR | MB_OK);
#endif
			return 1;
		}

		ApplicationSpecification spec;
		spec.Name = Project::GetConfig().Name;
		spec.Width = static_cast<uint32_t>(args.GetInt("width").value_or(static_cast<int>(Project::GetConfig().WindowWidth)));
		spec.Height = static_cast<uint32_t>(args.GetInt("height").value_or(static_cast<int>(Project::GetConfig().WindowHeight)));
		spec.Headless = args.HasFlag("headless");
		spec.UseWarp = args.HasFlag("warp");
		spec.VSync = !args.HasFlag("no-vsync");
		spec.EnableGraphicsDebugLayer = args.HasFlag("debug-layer");
		spec.MaxFrames = static_cast<uint64_t>(std::max(args.GetInt("frames").value_or(0), 0));
		spec.FixedTimestep = ParseFloat(args, "fixed-timestep", 0.0f);
		spec.Arguments = args;

		RuntimeOptions options;
		options.ScenePath = args.GetValue("scene").value_or("");
		options.Render = !args.HasFlag("no-render");
		options.ExitOnTestComplete = args.HasFlag("exit-on-test");
		options.TestTimeout = ParseFloat(args, "test-timeout", 0.0f);
		if (const std::optional<std::string> screenshot = args.GetValue("screenshot"))
			options.ScreenshotPath = *screenshot;
		if (const std::optional<std::string> drive = args.GetValue("drive"))
			options.DrivePath = *drive;
		if (const std::optional<std::string> playtestOut = args.GetValue("playtest-out"))
			options.PlaytestOut = *playtestOut;
		if (const std::optional<std::string> perfOut = args.GetValue("perf-out"))
			options.PerfOut = *perfOut;
		options.Width = spec.Width;
		options.Height = spec.Height;
		if (const std::optional<int> seed = args.GetInt("seed"))
			options.Seed = static_cast<uint64_t>(static_cast<uint32_t>(*seed));
		options.RandomizeSeed = !spec.Headless && spec.FixedTimestep <= 0.0f;
#ifdef PN_DIST
		options.DebugTools = args.HasFlag("dev");
#endif
		options.DebugToolsOpen = args.GetValue("debug-ui").value_or("");
		if (args.GetValue("render-scale"))
			options.RenderScale = std::clamp(ParseFloat(args, "render-scale", 1.0f), UserSettings::MinRenderScale, UserSettings::MaxRenderScale);
		if (const std::optional<std::string> quality = args.GetValue("quality"))
		{
			options.Quality = RenderQualityFromName(*quality);
			if (!options.Quality)
			{
				PN_CORE_CRITICAL("--quality: '{}' is not low, medium, high or ultra", *quality);
				Log::Shutdown();
				return 1;
			}
		}
		if (const std::optional<std::string> values = args.GetValue("set"))
		{
			if (!ParseGameValues(*values, options.GameValues, error))
			{
				PN_CORE_CRITICAL("--set: {}", error);
				Log::Shutdown();
				return 1;
			}
		}

		if (!ParseNetOptions(args, options, error))
		{
			PN_CORE_CRITICAL("{}", error);
			Log::Shutdown();
			return 1;
		}
		// Whoever plays over the network lives by the clock: without a window nothing else would hold the frames back.
		if (spec.Headless && (options.ServerPort || options.ConnectPort != 0))
		{
			spec.RealTime = true;
			if (spec.FixedTimestep <= 0.0f)
				spec.FixedTimestep = PhysicsWorld::FixedTimestep;
		}
		if (const std::optional<std::string> position = args.GetValue("window-position"))
		{
			glm::ivec2 point(0);
			if (std::sscanf(position->c_str(), "%d,%d", &point.x, &point.y) == 2)
				spec.WindowPosition = point;
			else
				PN_CORE_WARN("Ignoring invalid --window-position value '{}' (x,y)", *position);
		}

		int exitCode = 0;
		{
			Application app(spec);
			auto* layer = new RuntimeLayer(options);
			app.PushLayer(layer);
			app.Run();
			exitCode = app.GetExitCode();
			if (options.ExitOnTestComplete && exitCode == 0 && !layer->IsFinished())
			{
				PN_CORE_ERROR("Frame limit reached before the test scene completed");
				exitCode = 1;
			}
			if (options.DrivePath && exitCode == 0 && !layer->IsFinished())
			{
				PN_CORE_ERROR("Frame limit reached before the drive finished");
				exitCode = 1;
			}
		}
		Log::Shutdown();
		return exitCode;
	}

}

int main(int argc, char** argv)
{
	return Run(argc, argv);
}

#ifdef _WIN32
// Shipping builds use the Windows subsystem (no console window).
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
	return Run(__argc, __argv);
}
#endif
