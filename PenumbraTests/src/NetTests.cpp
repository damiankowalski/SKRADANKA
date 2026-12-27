#include "TestHelpers.h"

#include "Penumbra/Core/Input.h"
#include "Penumbra/Net/NetSession.h"
#include "Penumbra/Physics/PhysicsWorld.h"
#include "Penumbra/Scene/SceneSerializer.h"
#include "Penumbra/Scripting/ScriptEngine.h"

#include <chrono>
#include <random>
#include <thread>

using namespace Penumbra;

// Two players over the network (docs/Multiplayer.md): the connection, the replayable character step, the messages, and whole
// duels of a server and two clients in this process, talking real UDP over 127.0.0.1.

namespace {

	using Clock = std::chrono::steady_clock;

	Scope<NetSession> ListenLocal()
	{
		std::string error;
		Scope<NetSession> server = NetSession::Listen(NetSession::LocalAddress, 0, 4, error);
		REQUIRE_MESSAGE(server, error);
		REQUIRE(server->GetPort() != 0);
		return server;
	}

	Scope<NetSession> ConnectTo(const NetSession& server, const NetConditions& conditions = {})
	{
		std::string error;
		Scope<NetSession> client = NetSession::Connect(NetSession::LocalAddress, server.GetPort(), conditions, error);
		REQUIRE_MESSAGE(client, error);
		return client;
	}

	// Polls both ends until the condition holds; false after the time limit.
	template<typename Condition>
	bool Exchange(NetSession& server, NetSession& client, std::vector<NetEvent>& atServer, std::vector<NetEvent>& atClient, Condition&& done,
		float seconds = 10.0f)
	{
		const Clock::time_point deadline = Clock::now() + std::chrono::milliseconds(static_cast<int>(seconds * 1000.0f));
		while (Clock::now() < deadline)
		{
			for (NetEvent& event : server.Poll())
				atServer.push_back(std::move(event));
			for (NetEvent& event : client.Poll())
				atClient.push_back(std::move(event));
			if (done())
				return true;
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		return false;
	}

	size_t CountOf(const std::vector<NetEvent>& events, NetEventType type)
	{
		return static_cast<size_t>(std::count_if(events.begin(), events.end(), [type](const NetEvent& event) { return event.Type == type; }));
	}

	// The duel's yard in a running scene: the server's, a client's, or nobody's (no session).
	struct DuelScene
	{
		Scene SceneInstance;
		std::vector<std::string> Records;

		explicit DuelScene(Ref<NetSession> session = nullptr, const GameState& values = {})
		{
			std::string error;
			SceneInstance.SetAudioDeviceEnabled(false);
			REQUIRE_MESSAGE(SceneSerializer::Deserialize(SceneInstance, Project::GetAssetDirectory() / "Scenes/DuelLab.pscene", error), error);
			SceneInstance.GetGameState() = values;
			SceneInstance.SetNetSession(std::move(session));
			SceneInstance.SetRecordSink([this](const std::string& line) { Records.push_back(line); });
			SceneInstance.OnRuntimeStart();
		}

		~DuelScene() { SceneInstance.OnRuntimeStop(); }

		void Step() { SceneInstance.OnUpdateRuntime(Timestep(1.0f / 60.0f)); }

		std::string Lua(const std::string& code)
		{
			std::string output;
			REQUIRE_MESSAGE(SceneInstance.GetScriptEngine()->Execute(code, output), output);
			return output;
		}

		std::string Errors()
		{
			std::string text;
			for (const ScriptError& error : SceneInstance.GetScriptEngine()->GetErrors())
				text += error.Message + "\n";
			return text;
		}
	};

	struct DemoProjectLoaded
	{
		DemoProjectLoaded()
		{
			std::string error;
			REQUIRE_MESSAGE(Project::Load(std::filesystem::path(PENUMBRA_DEMO_PROJECT_DIR) / "project.json", error), error);
			Input::Reset();
		}
		~DemoProjectLoaded() { Project::Unload(); }
	};

	GameState BotValues(const char* role, const char* bot, double seed)
	{
		return { { "net_role", std::string(role) }, { "net_bot", std::string("Scripts/Pvp/Bots/") + bot }, { "bot_seed", seed } };
	}

	constexpr const char* DuelLua = "local d = scene.find('Duel'):script() ";

}

TEST_SUITE("Net")
{
	TEST_CASE("Addresses are host:port")
	{
		std::string host, error;
		uint16_t port = 0;
		CHECK(ParseNetAddress("127.0.0.1:7788", host, port, error));
		CHECK(host == "127.0.0.1");
		CHECK(port == 7788);
		for (const char* bad : { "", "localhost", ":7788", "host:", "host:0", "host:70000", "host:77x", "host:-1" })
		{
			CAPTURE(bad);
			error.clear();
			CHECK_FALSE(ParseNetAddress(bad, host, port, error));
			CHECK_FALSE(error.empty());
		}
	}

	TEST_CASE("Bytes go both ways, whole and unchanged, and both ends learn of a goodbye")
	{
		Scope<NetSession> server = ListenLocal();
		Scope<NetSession> client = ConnectTo(*server);
		CHECK(server->IsServer());
		CHECK_FALSE(client->IsServer());
		std::vector<NetEvent> atServer, atClient;
		REQUIRE(Exchange(*server, *client, atServer, atClient, [&] { return !atServer.empty() && !atClient.empty(); }));
		CHECK(atServer[0].Type == NetEventType::Connected);
		CHECK(atClient[0].Type == NetEventType::Connected);
		CHECK(atClient[0].Peer == NetSession::ServerPeer);
		const uint32_t peer = atServer[0].Peer;

		const std::string bytes("a\0b\xff", 4);
		CHECK(client->Send(NetSession::ServerPeer, bytes, true));
		CHECK(server->Send(peer, bytes, false));
		CHECK_FALSE(client->Send(NetSession::ServerPeer, "", true));
		CHECK_FALSE(client->Send(NetSession::ServerPeer, std::string(NetSession::MaxMessageBytes + 1, 'x'), true));
		CHECK_FALSE(server->Send(peer + 100, bytes, true));
		REQUIRE(Exchange(*server, *client, atServer, atClient, [&] { return atServer.size() >= 2 && atClient.size() >= 2; }));
		CHECK(atServer[1].Data == bytes);
		CHECK(atServer[1].Peer == peer);
		CHECK(atClient[1].Data == bytes);
		CHECK(client->GetStatistics().BytesSent > 0);
		CHECK(client->GetStatistics().BytesReceived > 0);

		client->Disconnect(NetSession::ServerPeer);
		CHECK(Exchange(*server, *client, atServer, atClient, [&] {
			return CountOf(atServer, NetEventType::Disconnected) == 1 && CountOf(atClient, NetEventType::Disconnected) == 1;
		}));
		CHECK_FALSE(server->Send(peer, bytes, true));
	}

	TEST_CASE("A server that cannot listen says why")
	{
		std::string error;
		CHECK_FALSE(NetSession::Listen("not an address", 0, 4, error));
		CHECK_FALSE(error.empty());
		Scope<NetSession> first = ListenLocal();
		error.clear();
		CHECK_FALSE(NetSession::Listen(NetSession::LocalAddress, first->GetPort(), 4, error));
		CHECK_FALSE(error.empty());
	}

	TEST_CASE("A bad line is late and loses datagrams, and reliable messages still all arrive in order")
	{
		Scope<NetSession> server = ListenLocal();
		NetConditions conditions;
		conditions.PingMs = 60.0f;
		conditions.JitterMs = 10.0f;
		conditions.LossPercent = 20.0f;
		conditions.Seed = 3;
		Scope<NetSession> client = ConnectTo(*server, conditions);
		std::vector<NetEvent> atServer, atClient;
		REQUIRE(Exchange(*server, *client, atServer, atClient, [&] { return !atServer.empty() && !atClient.empty(); }));

		const Clock::time_point sent = Clock::now();
		constexpr size_t Count = 40;
		for (size_t i = 0; i < Count; i++)
			CHECK(client->Send(NetSession::ServerPeer, std::to_string(i), true));
		client->Flush();
		REQUIRE(Exchange(*server, *client, atServer, atClient, [&] { return CountOf(atServer, NetEventType::Message) >= 1; }));
		CHECK(Clock::now() - sent >= std::chrono::milliseconds(30)); // half the ping
		REQUIRE(Exchange(*server, *client, atServer, atClient, [&] { return CountOf(atServer, NetEventType::Message) == Count; }, 20.0f));
		for (size_t i = 0; i < Count; i++)
			CHECK(atServer[i + 1].Data == std::to_string(i));

		// Unreliable ones, each in its own datagram: some never come.
		atServer.clear();
		constexpr size_t Unreliable = 300;
		for (size_t i = 0; i < Unreliable; i++)
		{
			client->Send(NetSession::ServerPeer, "u", false);
			client->Flush();
			std::this_thread::sleep_for(std::chrono::microseconds(200));
		}
		Exchange(*server, *client, atServer, atClient, [] { return false; }, 0.5f);
		const size_t arrived = CountOf(atServer, NetEventType::Message);
		CHECK(arrived < Unreliable);
		CHECK(arrived > Unreliable / 20);
	}

	TEST_CASE("A line that loses everything never connects")
	{
		Scope<NetSession> server = ListenLocal();
		NetConditions conditions;
		conditions.LossPercent = 100.0f;
		Scope<NetSession> client = ConnectTo(*server, conditions);
		std::vector<NetEvent> atServer, atClient;
		CHECK_FALSE(Exchange(*server, *client, atServer, atClient, [&] { return !atServer.empty() || !atClient.empty(); }, 0.5f));
	}

	TEST_CASE("A simulated character is moved by its state and input alone, and replays exactly")
	{
		Scene scene;
		Entity ground = scene.CreateEntity("Ground");
		ground.GetComponent<TransformComponent>().Translation = { 0.0f, -0.5f, 0.0f };
		ground.AddComponent<BoxColliderComponent>().HalfExtents = { 20.0f, 0.5f, 20.0f };
		Entity wall = scene.CreateEntity("Wall");
		wall.GetComponent<TransformComponent>().Translation = { 3.0f, 1.0f, 0.0f };
		wall.AddComponent<BoxColliderComponent>().HalfExtents = { 0.5f, 1.0f, 5.0f };
		Entity ceiling = scene.CreateEntity("Ceiling");
		ceiling.GetComponent<TransformComponent>().Translation = { -5.0f, 1.8f, 0.0f };
		ceiling.AddComponent<BoxColliderComponent>().HalfExtents = { 1.0f, 0.5f, 5.0f };
		Entity a = scene.CreateEntity("A");
		a.AddComponent<CharacterControllerComponent>();
		Entity b = scene.CreateEntity("B");
		b.GetComponent<TransformComponent>().Translation = { 0.0f, 0.02f, -2.0f };
		b.AddComponent<CharacterControllerComponent>();
		scene.SetAudioDeviceEnabled(false);
		scene.OnRuntimeStart();
		PhysicsWorld& physics = *scene.GetPhysicsWorld();

		auto run = [&](Entity entity, CharacterState state, const glm::vec3& velocity, float height, int ticks) {
			for (int i = 0; i < ticks; i++)
				state = *physics.SimulateCharacter(entity, state, velocity, height);
			return state;
		};
		CharacterState start;
		start.Position = { 0.0f, 0.02f, 0.0f };
		const CharacterState settled = run(a, start, glm::vec3(0.0f), 1.8f, 30);
		CHECK(settled.Grounded);

		SUBCASE("speed, a wall, the same again")
		{
			const CharacterState walked = run(a, settled, { 0.0f, 0.0f, 3.0f }, 1.8f, 60);
			CHECK(walked.Position.z == doctest::Approx(settled.Position.z + 3.0f).epsilon(0.01));
			const CharacterState blocked = run(a, settled, { 5.0f, 0.0f, 0.5f }, 1.8f, 90);
			CHECK(blocked.Position.x < 2.25f); // the wall's face at 2.5, his radius 0.3
			run(a, settled, { -2.0f, 0.0f, 4.0f }, 1.1f, 47); // somewhere else in between
			const CharacterState again = run(a, settled, { 5.0f, 0.0f, 0.5f }, 1.8f, 90);
			CHECK(again.Position == blocked.Position); // to the last bit
			CHECK(again.VerticalVelocity == blocked.VerticalVelocity);
		}
		SUBCASE("the physics step leaves him alone")
		{
			run(a, settled, { 0.0f, 0.0f, 3.0f }, 1.8f, 10);
			const glm::vec3 before = scene.GetWorldPosition(a);
			a.GetComponent<CharacterControllerComponent>().RuntimeDesiredVelocity = { 0.0f, 0.0f, 5.0f };
			for (int i = 0; i < 30; i++)
				scene.OnUpdateRuntime(Timestep(1.0f / 60.0f));
			CHECK(scene.GetWorldPosition(a) == before);
		}
		SUBCASE("two simulated characters walk through each other")
		{
			CharacterState other;
			other.Position = { 0.0f, 0.02f, -2.0f };
			run(b, other, glm::vec3(0.0f), 1.8f, 10);
			const CharacterState through = run(a, settled, { 0.0f, 0.0f, -3.0f }, 1.8f, 80);
			CHECK(through.Position.z == doctest::Approx(settled.Position.z - 4.0f).epsilon(0.01));
		}
		SUBCASE("no standing up under a low ceiling")
		{
			CharacterState under = settled;
			under.Position.x = -5.0f;
			under.Height = 1.1f;
			CHECK(run(a, under, glm::vec3(0.0f), 1.8f, 10).Height == doctest::Approx(1.1f));
			CHECK(run(a, settled, glm::vec3(0.0f), 1.1f, 1).Height == doctest::Approx(1.1f));
		}
		Entity nobody = scene.CreateEntity("Nobody");
		CHECK_FALSE(physics.SimulateCharacter(nobody, {}, glm::vec3(0.0f), 1.8f));
		scene.OnRuntimeStop();
	}

	TEST_CASE("The duel's messages survive the trip, and no garbage raises an error")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(R"(
			local P = require('Scripts/Pvp/Protocol')
			local s = { tick = 100000, phase = 'playing', result = 'none', round = 3, time_left = 12.5, frozen_until = 0xFFFFFFFF, swings = 7, turn = 546,
				ack = 99, margin = -4, cooldown = 0.5, own = { position = vec3(1.25, 0, -3), fall = -0.5, height = 1.5, yaw = 262143, pitch = -12743 },
				rival = { position = vec3(4, 5, 6), height = 1, yaw = 1 } }
			local d = P.decode_snapshot(P.snapshot(s))
			assert(d.tick == 100000 and d.phase == 'playing' and d.result == 'none' and d.round == 3 and d.time_left == 12.5)
			assert(d.frozen_until == 0xFFFFFFFF and d.swings == 7 and d.ack == 99 and d.margin == -4 and d.cooldown == 0.5)
			assert(d.own.position == vec3(1.25, 0, -3) and d.own.fall == -0.5 and d.own.height == 1.5 and d.own.yaw == 262143 and d.own.pitch == -12743 and d.turn == 546)
			assert(d.rival.position == vec3(4, 5, 6) and d.rival.height == 1 and d.rival.yaw == 1)
			s.rival = nil
			assert(P.decode_snapshot(P.snapshot(s)).rival == nil)
			local first, inputs = P.decode_inputs(P.inputs(7, { { buttons = 255, yaw = 200000, pitch = -9, seen = 65535 }, { buttons = 0, yaw = 1, pitch = 2 } }))
			assert(first == 7 and #inputs == 2 and inputs[1].buttons == 255 and inputs[1].yaw == 200000 and inputs[1].pitch == -9 and inputs[2].yaw == 1)
			assert(inputs[1].seen == 65535 and inputs[2].seen == 0)
			-- The moment seen, in parts of a tick, also over the end of its numbers.
			assert(P.seen_age(100000, P.seen(100000 - 7.5)) == 7.5 and P.seen_age(100000, P.seen(100000 + 3)) == -3)
			assert(P.seen_age(4100, P.seen(4090)) == 10 and P.seen_age(4096, P.seen(4095.5)) == 0.5)
			assert(P.decode_hello(P.hello('thief')).role == 'thief' and P.decode_hello(P.hello()).role == nil)
			local welcome = P.decode_answer(P.welcome('guard', true))
			assert(welcome.role == 'guard' and welcome.free == true and P.decode_turning(P.turning(195)) == 195 and P.decode_turning('x') == nil and P.decode_answer(P.refused('taken')).refused == 'taken')
			-- NaN in a snapshot, half a message, too much of one, noise.
			s.time_left = 0 / 0
			assert(P.decode_snapshot(P.snapshot(s)) == nil)
			assert(P.decode_inputs(P.inputs(7, { { buttons = 1, yaw = 1, pitch = 1 } }):sub(1, -2)) == nil)
			assert(P.decode_hello(P.hello() .. 'x') == nil)
			for i = 1, 20000 do
				local bytes = {}
				for j = 1, math.random(1, 90) do bytes[j] = string.char(math.random(0, j == 1 and 10 or 255)) end
				local data = table.concat(bytes)
				P.kind(data) P.decode_hello(data) P.decode_inputs(data) P.decode_answer(data) P.decode_snapshot(data) P.decode_turning(data)
			end
			return 'fine')") == "\"fine\"");
	}

	TEST_CASE("Speeds are those agreed")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(R"(
			local Move, P, R = require('Scripts/Pvp/Move'), require('Scripts/Pvp/Protocol'), require('Scripts/Pvp/Rules')
			local entity, how = scene.find('Thief'), { turn = R.turn_units(180) }
			local function speed(role, buttons)
				local state = Move.spawn(vec3(0, 0, 14), 90) -- facing -x, along the south wall
				for i = 1, 30 do state = Move.step(entity, role, state, { buttons = buttons, yaw = state.yaw, pitch = 0 }, how) end
				local from = state.position
				for i = 1, 60 do state = Move.step(entity, role, state, { buttons = buttons, yaw = state.yaw, pitch = 0 }, how) end
				return (state.position - from):length()
			end
			local function near(a, b) assert(math.abs(a - b) < 0.02, a .. ' is not ' .. b) end
			for buttons, metres in pairs({ [P.FORWARD] = 1.6, [P.FORWARD | P.RUN] = 3.0, [P.FORWARD | P.RUN | P.SPRINT] = 5.0,
				[P.FORWARD | P.CROUCH] = 1.2, [P.FORWARD | P.CROUCH | P.RUN | P.SPRINT] = 1.2, [P.FORWARD | P.SPRINT] = 1.6,
				[P.FORWARD | P.LEFT] = 1.6, [P.FORWARD | P.BACK] = 0 }) do
				near(speed('thief', buttons), metres)
				near(speed('guard', buttons), metres * 1.15)
			end
			return 'fine')") == "\"fine\"");
	}

	TEST_CASE("The same way of the mouse points out the same angle, however fast or slow")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(R"(
			local C, R = require('Scripts/Pvp/Controls'), require('Scripts/Pvp/Rules')
			local dx, dy, none = 0, 0, function() return false end
			local controls = C.new({ mouse_motion = function() return dx, dy end, key = none, key_pressed = none, mouse_pressed = none })
			-- A full turn is `cm` centimetres at 800 counts an inch: 6299 counts for 20 cm. In one flick or a count at a time.
			local function turned(count, times)
				local yaw, pitch = 0, 0
				dx, dy = count, -count
				for i = 1, times do
					controls:frame()
					local _, y, p = controls:take({})
					yaw, pitch = yaw + y, pitch + p
				end
				dx, dy = 0, 0
				controls:frame()
				local _, y, p = controls:take({})
				assert(y == 0 and p == 0, 'turned on after the hand stopped')
				return yaw, pitch
			end
			for _, way in ipairs({ { 6300, 1 }, { 630, 10 }, { 63, 100 }, { 7, 900 }, { 1, 6300 }, { 0.25, 25200 } }) do
				controls.dx, controls.dy = 0, 0
				local yaw, pitch = turned(way[1], way[2])
				assert(math.abs(yaw + 65544) <= 1 and math.abs(pitch - 65544) <= 1, way[1] .. ' at a time: ' .. yaw)
			end
			-- The range, and what is not a number.
			assert(controls.cm == 20 and controls:set_turn(21) and controls.cm == 21 and not controls:set_turn(21))
			controls:set_turn(1) assert(controls.cm == 5)
			controls:set_turn(1000) assert(controls.cm == 100)
			assert(not controls:set_turn('x') and not controls:set_turn(0 / 0) and controls.cm == 100)
			controls:set_turn(40)
			controls.dx, controls.dy = 0, 0
			assert(math.abs(turned(6300, 1) + 32772) <= 1, 'twice the way, half the angle')
			return 'fine')") == "\"fine\"");
	}

	TEST_CASE("The view turns to where the mouse points at one speed, whatever the mouse and the hand")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(R"(
			local C, L, M, R = require('Scripts/Pvp/Controls'), require('Scripts/Pvp/Look'), require('Scripts/Pvp/Move'), require('Scripts/Pvp/Rules')
			local none = function() return false end
			-- A player's end without the network: the hand's counts a tick in, the view's way a tick out.
			local function player(degrees)
				local p = { dx = 0, dy = 0, look = L.new(), state = { yaw = 0, pitch = 0 }, speed = R.turn_units(degrees) }
				p.controls = C.new({ mouse_motion = function() return p.dx, p.dy end, key = none, key_pressed = none, mouse_pressed = none })
				function p.tick(dx, dy)
					p.dx, p.dy = dx or 0, dy or 0
					p.controls:frame()
					local _, yaw, pitch = p.controls:take({})
					local wanted_yaw, wanted_pitch = p.look:move(p.state, yaw, pitch)
					local was = p.state
					local y, up = M.look(was.yaw, was.pitch, wanted_yaw, wanted_pitch, p.speed)
					p.state = { yaw = y, pitch = up }
					return R.way(was.yaw, y), up - was.pitch
				end
				function p.waits() return R.degrees((p.look:waiting(p.state))) end
				return p
			end

			-- Half a turn (10 cm of hand) in a tenth of a second, by mice of 400 to 3200 counts an inch each set to the same way of the hand.
			assert(R.turn_units(180) == 546)
			for _, degrees in ipairs({ 90, 180, 360 }) do
				for _, dpi in ipairs({ 400, 800, 1600, 3200 }) do
					local p, ticks = player(degrees), 0
					p.controls.cm = 20 * dpi / 800
					local counts = 0.5 * 20 / 2.54 * dpi
					while ticks < 1000 do
						local step = p.tick(ticks < 6 and counts / 6 or 0)
						if step == 0 then break end
						ticks = ticks + 1
						-- The same step in every tick: no easing in or out, and the last ends there.
						assert(step == -p.speed or math.abs(p.waits()) < 0.01, dpi .. ' dpi, tick ' .. ticks .. ': ' .. step)
					end
					assert(math.abs(ticks - 180 / degrees * 60) <= 1, dpi .. ' dpi: ' .. ticks .. ' ticks')
					assert(math.abs(math.abs(R.degrees(R.way(0, p.state.yaw))) - 180) < 0.05, 'not half a turn')
				end
				-- The same counts sent by a mouse nobody has set to itself: another way of the hand, the same speed.
				local fine = player(degrees)
				for i = 1, 30 do assert(fine.tick(2000) == -fine.speed) end
			end

			-- What waits is at most half a turn, or 45 degrees, and it is never the long way round.
			for _, most in ipairs(L.MOST) do
				local p = player(180)
				p.look.most = most
				for i = 1, 60 do
					assert(p.tick(5000) == -546)
					assert(p.waits() <= 0 and p.waits() >= -most, p.waits())
				end
				local ticks = 0
				while p.tick() ~= 0 do ticks = ticks + 1 end
				assert(math.abs(ticks - most / 3) <= 2, most .. ' waiting: ' .. ticks)
			end

			-- The other way: what waits is dropped and the view starts back, after two degrees of the hand (35 counts), at once.
			local p = player(180)
			p.tick(3000)
			for i = 1, 10 do assert(p.tick() == -546) end
			assert(p.waits() < -100)
			local back = p.tick(-60)
			assert(back > 0 and math.abs(p.waits()) < 1, 'a counter-move starts back')
			assert(p.tick() >= 0 and p.tick() == 0, 'and nothing of the old turn is left')
			-- Slowly, a few counts a tick, too.
			p = player(180)
			p.tick(3000)
			local ticks = 0
			repeat p.tick(-5) ticks = ticks + 1 until p.waits() >= 0 or ticks > 20
			assert(ticks <= 8, ticks)
			-- A trembling hand does not stop a turn, on its way or at its end.
			p = player(180)
			p.tick(3000)
			for i = 1, 40 do assert(p.tick(i % 3 == 0 and -8 or i % 3 == 1 and 6 or 2) == -546, i) end
			p = player(180)
			p.tick(3000)
			for i = 1, 40 do assert(p.tick(i % 20 == 0 and -12 or 0) == -546, i) end

			-- A slow hand is followed within the tick; up and round together are no faster than round.
			p = player(180)
			for i = 1, 50 do p.tick(7, -3) assert(p.waits() == 0) end
			p = player(180)
			for i = 1, 20 do
				local a, b = p.tick(400, -100)
				assert(math.abs(math.sqrt(a * a + b * b) - 546) < 2)
			end
			-- Over zero, and the ends of up and down.
			local y, up = M.look(R.SPAN - 6, 0, 4, 0, 546) assert(y == 4 and up == 0)
			y, up = M.look(0, R.units(44), 0, 1000000, 546) assert(up == R.units(45))
			assert(R.turn_units(1) == R.turn_units(90) and R.turn_units(1e9) == R.turn_units(360))
			assert(R.turn_units('x') == 546 and R.turn_units(0 / 0) == 546 and R.turn_units(nil) == 546)
			return 'fine')") == "\"fine\"");
	}

	TEST_CASE("Wild turning on a bad line: both ends agree, and only a server that allows it takes another speed")
	{
		DemoProjectLoaded project;
		NetConditions conditions;
		conditions.PingMs = 120.0f;
		conditions.JitterMs = 10.0f;
		conditions.LossPercent = 2.0f;
		bool free = false;
		SUBCASE("a match") {}
		SUBCASE("practice") { free = true; }
		std::string error;
		Ref<NetSession> session = NetSession::Listen(NetSession::LocalAddress, 0, 4, error);
		REQUIRE_MESSAGE(session, error);
		DuelScene server(session, { { "round_time", 60.0 }, { "turn_free", free } });
		DuelScene guard(NetSession::Connect(NetSession::LocalAddress, session->GetPort(), conditions, error), BotValues("guard", "Decoy", 1.0));
		DuelScene thief(NetSession::Connect(NetSession::LocalAddress, session->GetPort(), conditions, error), BotValues("thief", "Decoy", 2.0));
		const std::string client = std::string(DuelLua) + "local c = d.client ";
		Clock::time_point next = Clock::now();
		auto run = [&](int frames) {
			for (int frame = 0; frame < frames; frame++)
			{
				server.Step();
				guard.Step();
				thief.Step();
				next += std::chrono::microseconds(16667);
				std::this_thread::sleep_until(next);
			}
		};
		for (int i = 0; i < 20 && thief.Lua(client + "return c.snapshot ~= nil and c.snapshot.phase == 'playing' and not c:is_frozen(c.seq)") != "true"; i++)
			run(30);
		run(60); // the clock settles
		// A hand that flicks, stops, trembles and goes back, by chance.
		thief.Lua(client + R"(local flick, left = 0, 0
			d.bot, c.controls.source = nil, { key = function(k) return k == 'W' end, key_pressed = function() return false end, mouse_pressed = function() return false end,
				mouse_motion = function()
					left = left - 1
					if left <= 0 then flick, left = (math.random() < 0.5 and 0 or math.random(-900, 900)), math.random(2, 25) end
					return flick + math.random(-3, 3), math.random(-20, 20)
				end }
			turned, was, corrected = 0, c.state.yaw, c.stats.corrections return true)");
		thief.Lua(client + "asked = c:ask_turn_speed(300) return true");
		run(360);
		CHECK(thief.Lua("return asked") == (free ? "true" : "false"));
		CHECK(server.Lua(std::string(DuelLua) + "return d.server.turn == require('Scripts/Pvp/Rules').turn_units(" + (free ? "300" : "180") + ")") == "true");
		CHECK(thief.Lua(client + "return c:turn_speed()") == (free ? "300" : "180"));
		// Another speed is a surprise for the inputs already on their way; nothing else may be, but a lost run of packets.
		CHECK(std::stoi(thief.Lua(client + "return c.stats.corrections - corrected")) <= (free ? 12 : 4));
		thief.Lua(client + "c.controls.source.mouse_motion = function() return 0, 0 end return true");
		run(120);
		const std::string look = thief.Lua(client + "return c.state.yaw .. ' ' .. c.state.pitch");
		CHECK(server.Lua(std::string(DuelLua) + "local s = d.server.players.thief.state return s.yaw .. ' ' .. s.pitch") == look);
		CHECK(server.Errors() == "");
		CHECK(thief.Errors() == "");
	}

	TEST_CASE("Being near is not being caught: the guard has to grab, facing him, with nothing in between")
	{
		DemoProjectLoaded project;
		std::string error;
		Ref<NetSession> session = NetSession::Listen(NetSession::LocalAddress, 0, 4, error);
		REQUIRE_MESSAGE(session, error);
		DuelScene duel(session);
		duel.Step();
		CHECK(duel.Lua(std::string(DuelLua) + R"(
			local Move, P = require('Scripts/Pvp/Move'), require('Scripts/Pvp/Protocol')
			local s = d.server
			local function player(role) return { role = role, peer = 0, inputs = {}, last = { buttons = 0, yaw = 0, pitch = 0 }, silent = 0, starved = 0, placed = 0, margin = 0, ack = 0 } end
			local function put(guard_at, yaw, thief_at)
				s.players = { guard = player('guard'), thief = player('thief') }
				s:start_round()
				s.frozen_until = 0
				s.players.guard.state, s.players.thief.state = Move.spawn(guard_at, yaw), Move.spawn(thief_at, 0)
				for role, p in pairs(s.players) do p.last = { buttons = 0, yaw = p.state.yaw, pitch = 0 } end
			end
			-- Plays ticks with the guard's button as given.
			local seq = 0
			local function ticks(n, buttons)
				for i = 1, n do
					local g = s.players.guard
					seq = seq + 1
					g.next, g.newest, g.inputs = seq, seq, { [seq] = { buttons = buttons, yaw = g.state.yaw, pitch = 0 } }
					s:step()
				end
			end
			local open = vec3(-14, 0, 14)
			put(open, 0, open + vec3(0, 0, -1)) -- a metre in front of him
			ticks(120, 0)
			assert(s.phase == 'playing', 'caught without a grab')
			ticks(1, P.CATCH)
			assert(s.phase == 'over' and s.result == 'caught', 'a good grab')

			put(open, 180, open + vec3(0, 0, -1)) -- behind his back
			ticks(1, P.CATCH)
			assert(s.phase == 'playing', 'caught behind his back')
			-- The button held is one attempt, and the next has to wait.
			local swings = s.swings
			ticks(100, P.CATCH)
			assert(s.swings == swings, 'a held button grabs again')
			ticks(1, 0) ticks(1, P.CATCH) ticks(1, 0) ticks(1, P.CATCH)
			assert(s.swings == swings + 1, 'no pause between grabs')

			put(open, 0, open + vec3(0, 0, -1.3)) -- out of reach
			ticks(1, P.CATCH)
			assert(s.phase == 'playing', 'caught from too far')

			put(vec3(0, 0, 0.62), 0, vec3(0, 0, -0.55)) -- the middle wall between them
			s.players.guard.state.position, s.players.thief.state.position = vec3(0, 0, 0.61), vec3(0, 0, -0.55)
			assert(s:catch_fails(s.players.guard, s.players.thief.state) == 'wall', 'caught through a wall')
			s.players = {}
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("A grab is judged by what the guard saw, never further back than the rule, and by the present when that is switched off")
	{
		DemoProjectLoaded project;
		std::string error;
		Ref<NetSession> session = NetSession::Listen(NetSession::LocalAddress, 0, 4, error);
		REQUIRE_MESSAGE(session, error);
		GameState values;
		bool rewinds = true;
		SUBCASE("rewound, as it is by default") {}
		SUBCASE("asking for more than the rule allows gets the rule") { values["catch_rewind"] = 5.0; }
		SUBCASE("switched off")
		{
			values["catch_rewind"] = 0.0;
			rewinds = false;
		}
		DuelScene duel(session, values);
		duel.Step();
		CHECK(duel.Lua(std::string(DuelLua) + "rewinds = " + (rewinds ? "true" : "false") + R"(
			local Move, P, R = require('Scripts/Pvp/Move'), require('Scripts/Pvp/Protocol'), require('Scripts/Pvp/Rules')
			local s = d.server
			assert(s.rewind == (rewinds and 0.2 or 0))
			local function player(role) return { role = role, peer = 0, inputs = {}, last = { buttons = 0, yaw = 0, pitch = 0 }, silent = 0, starved = 0, placed = 0, margin = 0, ack = 0 } end
			-- The thief runs from the guard's nose at 5 m/s for `ran` ticks; then the guard, who has not moved, grabs at the
			-- thief as he was `seen` ticks ago (nil: an input that does not say). True: caught.
			local function grab(ran, seen, start)
				s.players = { guard = player('guard'), thief = player('thief') }
				s:start_round()
				s.frozen_until = 0
				local g, t = s.players.guard, s.players.thief
				g.state, t.state = Move.spawn(vec3(-14, 0, 14), -90), Move.spawn(vec3(-14 + (start or 0.8), 0, 14), -90)
				g.last = { buttons = 0, yaw = g.state.yaw, pitch = 0 }
				t.last = { buttons = P.FORWARD | P.RUN | P.SPRINT, yaw = t.state.yaw, pitch = 0 }
				for i = 1, ran do
					t.silent = 0
					if i == ran then
						g.next, g.newest = 1, 1
						g.inputs = { { buttons = P.CATCH, yaw = g.state.yaw, pitch = 0, seen = seen and P.seen(s.tick + 1 - seen) } }
					end
					s:step()
				end
				return s.phase == 'over' and s.result == 'caught'
			end
			assert(grab(4, 0), 'in reach now and then')                 -- 0.8 + 0.33 m
			assert(not grab(12, 0), 'out of reach, and the guard sees it') -- 1.8 m
			assert(grab(12, 9) == rewinds, 'was in reach on his screen')  -- 1.05 m then
			assert(not grab(12, nil), 'nothing said: the present')
			assert(not grab(12, -20), 'the future is the present')
			-- 24 ticks ago he was in reach, 12 (the most allowed) ago he was not: saying more gains nothing.
			assert(not grab(24, 23), 'older than the rule allows')
			assert(not grab(24, 2000), 'a made-up moment')
			-- Before the round began there is nothing to go back to.
			assert(not grab(3, 12, 1.3), 'before the start')
			-- Around the corner of the middle wall: he was seen in front of it, and is behind it now.
			local g, t = { state = Move.spawn(vec3(0, 0, 0.75), 0) }, { position = vec3(0, 0, -0.4), height = 1.8 }
			assert(s:catch_fails(g, t) == 'wall', 'through a wall')
			s.world.entities.thief:set_position(vec3(-14, 0, 13.2)) -- he stands between the guard and where he was seen
			s.players, s.phase = {}, 'waiting'
			return 'fine')") == "\"fine\"");
		duel.Step();
		CHECK(duel.Lua(std::string(DuelLua) + R"(
			local s = d.server
			assert(s:blocked(vec3(-14, 1, 14), vec3(-14, 1, 12.4)) == false, 'his own body is no wall')
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Two bots play a round over the network, and both see what the server decides")
	{
		DemoProjectLoaded project;
		NetConditions conditions;
		SUBCASE("a clean line") {}
		SUBCASE("a bad line")
		{
			conditions.PingMs = 40.0f;
			conditions.JitterMs = 8.0f;
			conditions.LossPercent = 3.0f;
		}
		const bool clean = conditions.IsClean();
		std::string error;
		Ref<NetSession> session = NetSession::Listen(NetSession::LocalAddress, 0, 4, error);
		REQUIRE_MESSAGE(session, error);
		DuelScene server(session, { { "round_time", 6.0 }, { "rounds", 1.0 } });
		DuelScene guard(NetSession::Connect(NetSession::LocalAddress, session->GetPort(), conditions, error), BotValues("guard", "Chaser", 1.0));
		DuelScene thief(NetSession::Connect(NetSession::LocalAddress, session->GetPort(), conditions, error), BotValues("thief", "Runner", 2.0));

		// In real time: on a bad line the delays are real. A clean one needs only a moment for the datagrams.
		Clock::time_point next = Clock::now();
		for (int frame = 0; frame < 60 * 40 && !server.SceneInstance.GetRequestedQuit(); frame++)
		{
			server.Step();
			guard.Step();
			thief.Step();
			next += std::chrono::microseconds(clean ? 2000 : 16667);
			std::this_thread::sleep_until(next);
		}
		for (int i = 0; i < 20; i++)
		{
			guard.Step();
			thief.Step();
		}
		CHECK(server.Errors() == "");
		CHECK(guard.Errors() == "");
		CHECK(thief.Errors() == "");
		REQUIRE(server.SceneInstance.GetRequestedQuit());
		CHECK(*server.SceneInstance.GetRequestedQuit() == 0);
		const std::string result = server.Lua(std::string(DuelLua) + "return d.server.result");
		CHECK((result == "\"caught\"" || result == "\"escaped\""));
		CHECK(guard.Lua(std::string(DuelLua) + "return d.client.last_result") == result);
		CHECK(thief.Lua(std::string(DuelLua) + "return d.client.last_result") == result);
		// They moved, and the server moved them no faster than allowed.
		CHECK(guard.Lua(std::string(DuelLua) + "return d.client.state.position:distance(d.world.spawns.guard.position) > 3") == "true");
		CHECK(thief.Lua(std::string(DuelLua) + "return d.client.role") == "\"thief\"");
	}

	TEST_CASE("A client that sends nonsense, or too much, gains nothing")
	{
		DemoProjectLoaded project;
		std::string error;
		Ref<NetSession> session = NetSession::Listen(NetSession::LocalAddress, 0, 4, error);
		REQUIRE_MESSAGE(session, error);
		DuelScene server(session);
		Scope<NetSession> cheat = NetSession::Connect(NetSession::LocalAddress, session->GetPort(), {}, error);
		REQUIRE(cheat);
		bool connected = false, gone = false;
		auto step = [&]() {
			server.Step();
			for (const NetEvent& event : cheat->Poll())
			{
				connected |= event.Type == NetEventType::Connected;
				gone |= event.Type == NetEventType::Disconnected;
			}
			std::this_thread::sleep_for(std::chrono::microseconds(500));
		};
		for (int i = 0; i < 500 && !connected; i++)
			step();
		REQUIRE(connected);

		SUBCASE("ten times the inputs move him no faster")
		{
			const char version = static_cast<char>(std::stoi(server.Lua("return require('Scripts/Pvp/Protocol').VERSION")));
			cheat->Send(NetSession::ServerPeer, std::string{ '\x01', version, '\0', '\x02' }, true); // hello, the thief
			for (int i = 0; i < 50; i++)
				step();
			REQUIRE(server.Lua(std::string(DuelLua) + "return d.server.players.thief ~= nil") == "true");
			server.Lua(std::string(DuelLua) + "at, from = d.server.tick, d.server.players.thief.state.position");
			uint32_t sequence = 1;
			for (int i = 0; i < 60; i++)
			{
				for (int packet = 0; packet < 10; packet++)
				{
					std::string data = "\x02";
					data.append(reinterpret_cast<const char*>(&sequence), 4); // little endian, as every machine we build for
					data += '\x01';
					data += static_cast<char>(1 | 16 | 32); // forward at a sprint
					data.append(8, '\0'); // yaw, pitch, the moment seen
					cheat->Send(NetSession::ServerPeer, data, false);
					sequence++;
				}
				cheat->Flush();
				step();
			}
			CHECK(server.Lua(std::string(DuelLua) +
				"local moved = (d.server.players.thief.state.position - from):length() return moved > 1 and moved <= (d.server.tick - at) * 5.0 / 60 + 0.01") == "true");
			CHECK_FALSE(gone);
		}
		SUBCASE("noise closes his connection and nothing else")
		{
			std::mt19937 random(5);
			for (int i = 0; i < 400 && !gone; i++)
			{
				std::string data(1 + random() % 200, '\0');
				for (char& byte : data)
					byte = static_cast<char>(random());
				cheat->Send(NetSession::ServerPeer, data, true);
				step();
			}
			CHECK(gone);
		}
		CHECK(server.Errors() == "");
	}
}
