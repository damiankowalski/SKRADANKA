#include "Penumbra/Core/CommandLine.h"
#include "Penumbra/Core/CrashHandler.h"
#include "Penumbra/Core/FileSystem.h"
#include "Penumbra/Core/Log.h"
#include "Penumbra/Net/MatchCode.h"
#include "Penumbra/Net/NetSession.h"
#include "Penumbra/Physics/PhysicsWorld.h"
#include "Penumbra/Project/Project.h"
#include "Penumbra/Scene/Scene.h"
#include "Penumbra/Scene/SceneSerializer.h"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <thread>

using namespace Penumbra;

// A match's server without a window, a graphics card or a sound device (docs/Multiplayer.md, "The server alone"): the same
// simulation as `PenumbraRuntime --server <port> --headless --no-render`, which needs a graphics card all the same.
namespace {

	// More than the two who play: the rest is told so and let go (NetLimits).
	constexpr size_t MaxPeers = 32;
	constexpr int LogMegabytes = 5;

	volatile std::sig_atomic_t s_Stop = 0;

	void OnSignal(int) { s_Stop = 1; }

	void PrintUsage()
	{
		std::puts(
			"PenumbraServer - runs a match for two players over the network\n"
			"\n"
			"  --project <dir>        project directory (default: next to the executable)\n"
			"  --scene <path>         scene to run (default: the project's start scene)\n"
			"  --server <port>        UDP port (0: a free one, in the log)\n"
			"  --bind <address>       the address it listens on (default 127.0.0.1: this machine only)\n"
			"  --code <text>          the match's code: who does not give the same one is not let in. Needed with a --bind that\n"
			"                         other machines reach. Others on this machine can read a command line, so better:\n"
			"  --code-file <file>     its first line is the code; or the environment variable PENUMBRA_MATCH_CODE\n"
			"  --log <file>           write the log there too; when it is full it becomes <file>.1\n"
			"  --log-megabytes <n>    how much is full (default 5)\n"
			"  --set <k=v,k=v>        values of the match (game.get)\n"
			"  --seed <n>             random seed (default: a new one)\n"
			"  --playtest-out <file>  write scripts' playtest.record lines there (JSONL)\n"
			"\n"
			"SIGINT or SIGTERM ends it in order.");
	}

	struct ServerOptions
	{
		std::string ScenePath;
		std::string BindAddress = NetSession::LocalAddress;
		uint16_t Port = 0;
		uint64_t Seed = 0;
		GameState GameValues;
		std::optional<std::filesystem::path> PlaytestOut;
	};

	bool ParseOptions(const CommandLine& args, ServerOptions& options, std::string& error)
	{
		const std::optional<int> port = args.GetInt("server");
		if (!port || *port < 0 || *port > 65535)
		{
			error = "--server <port> is needed, 0 to 65535";
			return false;
		}
		options.Port = static_cast<uint16_t>(*port);
		options.BindAddress = args.GetValue("bind").value_or(NetSession::LocalAddress);
		options.ScenePath = args.GetValue("scene").value_or(Project::GetConfig().StartScene);
		if (const std::optional<int> seed = args.GetInt("seed"))
			options.Seed = static_cast<uint64_t>(static_cast<uint32_t>(*seed));
		else
			options.Seed = static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
		if (const std::optional<std::string> out = args.GetValue("playtest-out"))
			options.PlaytestOut = *out;
		const std::optional<std::string> values = args.GetValue("set");
		if (values && !ParseGameValues(*values, options.GameValues, error))
			return false;
		std::string code;
		if (!ReadMatchCode(args, code, error) || !CheckListenAddress(options.BindAddress, code, error))
			return false;
		if (!code.empty())
			options.GameValues[MatchCodeValue] = code;
		return true;
	}

	// Ticks by the clock until the scene quits or a signal comes. Returns the exit code.
	int RunScene(Scene& scene)
	{
		using Clock = std::chrono::steady_clock;
		constexpr auto pace = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(PhysicsWorld::FixedTimestep));
		constexpr auto maxCatchUp = std::chrono::milliseconds(250);
		Clock::time_point next = Clock::now();
		while (!s_Stop)
		{
			const Clock::time_point now = Clock::now();
			if (now - next > maxCatchUp)
			{
				PN_CORE_WARN("The simulation stalled for {} ms", std::chrono::duration_cast<std::chrono::milliseconds>(now - next).count());
				next = now;
			}
			std::this_thread::sleep_until(next);
			next += pace;
			scene.OnUpdateRuntime(Timestep(PhysicsWorld::FixedTimestep));
			if (const std::optional<int> quit = scene.GetRequestedQuit())
				return *quit;
		}
		PN_CORE_INFO("Stopped by a signal");
		return 0;
	}

	bool Start(const ServerOptions& options, std::ofstream& record, Ref<Scene>& scene, std::string& error)
	{
		if (options.PlaytestOut)
		{
			record.open(*options.PlaytestOut, std::ios::binary | std::ios::trunc);
			if (!record)
			{
				error = std::format("Cannot write {}", options.PlaytestOut->string());
				return false;
			}
		}
		Ref<NetSession> session = NetSession::Listen(options.BindAddress, options.Port, MaxPeers, error, NetLimits());
		if (!session)
			return false;
		PN_CORE_INFO("Server listening on {}:{}{}", options.BindAddress, session->GetPort(), options.GameValues.contains(MatchCodeValue) ? ", for those who know the code" : "");

		scene = CreateRef<Scene>();
		if (!SceneSerializer::Deserialize(*scene, Project::ResolveAssetPath(options.ScenePath), error))
		{
			error = "Cannot load scene: " + error;
			return false;
		}
		scene->GetGameState() = options.GameValues;
		scene->SetAudioDeviceEnabled(false);
		if (record.is_open())
			scene->SetRecordSink([&record](const std::string& line) { record << line << '\n'; });
		scene->SetRandomSeed(options.Seed);
		scene->SetNetSession(session);
		scene->OnRuntimeStart();
		PN_CORE_INFO("Playing scene '{}' (seed {})", options.ScenePath, options.Seed);
		return true;
	}

	int Run(const CommandLine& args)
	{
		const std::filesystem::path projectDirectory =
			args.GetValue("project") ? Project::Resolve(*args.GetValue("project")) : FileSystem::GetExecutableDirectory();
		std::string error;
		ServerOptions options;
		if (!Project::Load(projectDirectory, error) || !ParseOptions(args, options, error))
		{
			PN_CORE_CRITICAL("{}", error);
			return 1;
		}

		std::signal(SIGINT, OnSignal);
		std::signal(SIGTERM, OnSignal);
		std::ofstream record; // outlives the scene, which writes to it
		Ref<Scene> scene;
		if (!Start(options, record, scene, error))
		{
			PN_CORE_CRITICAL("{}", error);
			return 1;
		}
		const int exitCode = RunScene(*scene);
		scene->OnRuntimeStop();
		return exitCode;
	}

}

int main(int argc, char** argv)
{
	const CommandLine args(argc, argv);
	if (args.HasFlag("help"))
	{
		PrintUsage();
		return 0;
	}
	Log::Init(args.GetValue("log").value_or(""), static_cast<uint64_t>(std::clamp(args.GetInt("log-megabytes").value_or(LogMegabytes), 1, 1000)) * 1024 * 1024);
	CrashHandler::Install(FileSystem::GetExecutableDirectory() / "CrashDumps", "PenumbraServer");
	const int exitCode = Run(args);
	Log::Shutdown();
	return exitCode;
}
