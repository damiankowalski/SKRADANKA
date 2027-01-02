#include "TestHelpers.h"

#include "Penumbra/Asset/AssetManager.h"
#include "Penumbra/Core/Input.h"
#include "Penumbra/Core/CommandLine.h"
#include "Penumbra/Net/MatchCode.h"
#include "Penumbra/Net/NetSession.h"
#include "Penumbra/Physics/PhysicsWorld.h"
#include "Penumbra/Scene/SceneSerializer.h"
#include "Penumbra/Scripting/ScriptEngine.h"
#include "Penumbra/UI/Overlay.h"

#include <enet/enet.h>

#include <chrono>
#include <filesystem>
#include <fstream>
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

	// A socket of our own, for datagrams no client of ours would send.
	class RawSocket
	{
	public:
		RawSocket()
			: m_Socket(enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM))
		{
			REQUIRE(m_Socket != ENET_SOCKET_NULL);
			ENetAddress address{};
			enet_address_set_host_ip(&address, NetSession::LocalAddress);
			REQUIRE(enet_socket_bind(m_Socket, &address) == 0);
			enet_socket_set_option(m_Socket, ENET_SOCKOPT_NONBLOCK, 1);
			enet_socket_get_address(m_Socket, &address);
			Port = address.port;
		}
		~RawSocket() { enet_socket_destroy(m_Socket); }
		RawSocket(const RawSocket&) = delete;
		RawSocket& operator=(const RawSocket&) = delete;

		void Send(uint16_t port, std::string data)
		{
			ENetAddress address{};
			enet_address_set_host_ip(&address, NetSession::LocalAddress);
			address.port = port;
			ENetBuffer buffer{};
			buffer.data = data.data();
			buffer.dataLength = data.size();
			enet_socket_send(m_Socket, &address, &buffer, 1);
		}

		// The next datagram, and the port it came from; empty: none.
		std::string Receive(uint16_t* from = nullptr)
		{
			std::string data(4096, '\0');
			ENetAddress address{};
			ENetBuffer buffer{};
			buffer.data = data.data();
			buffer.dataLength = data.size();
			const int length = enet_socket_receive(m_Socket, &address, &buffer, 1);
			if (from)
				*from = address.port;
			data.resize(static_cast<size_t>(std::max(length, 0)));
			return data;
		}

		uint16_t Port = 0;

	private:
		ENetSocket m_Socket;
	};

	// What a client sends first, as it goes over the wire.
	std::string FirstDatagram()
	{
		RawSocket listener;
		std::string error;
		Scope<NetSession> client = NetSession::Connect(NetSession::LocalAddress, listener.Port, {}, error);
		REQUIRE_MESSAGE(client, error);
		for (int i = 0; i < 1000; i++)
		{
			client->Poll();
			if (std::string data = listener.Receive(); !data.empty())
				return data;
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		FAIL("the client sends nothing");
		return {};
	}

	// The duel's map in a running scene: the server's, a client's, or nobody's (no session).
	struct DuelScene
	{
		Scene SceneInstance;
		std::vector<std::string> Records;

		explicit DuelScene(Ref<NetSession> session = nullptr, const GameState& values = {}, const char* map = "Scenes/DuelLab.pscene")
		{
			std::string error;
			SceneInstance.SetAudioDeviceEnabled(false);
			REQUIRE_MESSAGE(SceneSerializer::Deserialize(SceneInstance, Project::GetAssetDirectory() / map, error), error);
			SceneInstance.GetGameState() = values;
			const bool connects = session != nullptr;
			SceneInstance.SetNetSession(std::move(session));
			SceneInstance.SetRecordSink([this](const std::string& line) { Records.push_back(line); });
			SceneInstance.OnRuntimeStart();
			// The three of a match share this thread. A door's light takes a debug build over a second: were it traced a door a
			// frame, as in the game, nobody would answer the others in time and the connection would be given up.
			if (connects)
				REQUIRE(Lua("local D = scene.find('Duel'):script().world.doors while not D:prepare() do end return D.list[1].glow ~= nil") == "true");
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

	// A server without a network: who is told what is in `sent`, and the tests press both players' buttons.
	constexpr const char* BoutLua = R"(
		local d = scene.find('Duel'):script()
		local Move, P, R, Server = require('Scripts/Pvp/Move'), require('Scripts/Pvp/Protocol'), require('Scripts/Pvp/Rules'), require('Scripts/Pvp/Server')
		local sent, seq, s = {}, 0, nil
		local function kinds(name, peer)
			local found = {}
			for _, m in ipairs(sent) do if P.kind(m.data) == name and (not peer or m.peer == peer) then found[#found + 1] = m.data end end
			return found
		end
		local function heard(name, peer)
			local count = 0
			for _, data in ipairs(kinds('event', peer)) do if P.decode_event(data).name == name then count = count + 1 end end
			for _, data in ipairs(kinds('sound', peer)) do if P.decode_sound(data).name == name then count = count + 1 end end
			return count
		end
		-- n ticks with these buttons held; `seen` as an input says it. Views stay where they are.
		local function ticks(n, guard, thief, seen)
			for i = 1, n do
				seq = seq + 1
				for role, buttons in pairs({ guard = guard or 0, thief = thief or 0 }) do
					local p = s.players[role]
					if p then
						p.next, p.newest = seq, seq
						p.inputs = { [seq] = { buttons = buttons, yaw = p.state.yaw, pitch = p.state.pitch, seen = seen and P.seen(s.tick + 1 - seen) } }
					end
				end
				s:step()
			end
		end
		-- The guard is peer 1, the thief peer 2; the first round has begun with targets 1 and 2 ordered.
		-- Hands are empty but where a test is about the guard's lamp or the thief's crossbow, and no door is locked but where it is about that.
		local function match(order, hands, locks)
			sent, seq = {}, 0
			R.guard_lamp = hands ~= nil
			game.set('bolts', hands and 4 or 0)
			game.set('locks', locks or 0)
			s = Server.new(d.world, function(peer, data) sent[#sent + 1] = { peer = peer, data = data } end)
			for id, role in ipairs({ 'guard', 'thief' }) do
				s.peers[id] = { id = id, bad = 0, age = 0 }
				s:join(s.peers[id], { version = P.VERSION, role = role })
			end
			ticks(1)
			assert(s.phase == 'choosing', s.phase)
			s:on_message(s.peers[2], P.choose(order or 3))
			assert(s.phase == 'playing' and s.thief.order == (order or 3))
			s.frozen_until = 0
			d.world.light.floor = 0 -- nothing is too dark to be seen, but where a test is about that (night)
			return s
		end
		-- For a test that compares every byte of two matches: the token is chance, and says nothing.
		local function same_tokens() net.token = function() return string.rep('t', 16) end end
		local floor = d.world.light.floor
		local function night() d.world.light.floor = floor end
		local function last(peer) local told = kinds('snapshot', peer) return P.decode_snapshot(told[#told]) end
		local function put(role, x, z, yaw)
			local hands = s.players[role].state.hands
			s.players[role].state = Move.spawn(vec3(x, 0, z), yaw or 0)
			s.players[role].state.hands = hands
		end
		-- In the open of the courtyard, the guard looking north; the thief so far in front of him (or behind).
		local function face(gap, thief_yaw)
			put('guard', 0, 4, 0)
			put('thief', 0, 4 - gap, thief_yaw or 0)
		end
		-- For a test in several parts with frames between them, in which the engine takes in what the lights do now.
		local function keep() T = { s = s, d = d, P = P, R = R, ticks = ticks, put = put, last = last, heard = heard, kinds = kinds, clear = function() sent = {} end } end
	)";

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

	TEST_CASE("The gate: so much at once and so much a second, each for himself")
	{
		NetLimits limits;
		limits.CallsPerAddress = { 2.0f, 3.0f };
		limits.Calls = { 10.0f, 10.0f };
		limits.Datagrams = { 100.0f, 50.0f };
		limits.Bytes = { 1000.0f, 2000.0f };
		NetGate gate(limits);
		auto calls = [&](uint32_t address, int count, double now) {
			int in = 0;
			for (int i = 0; i < count; i++)
				in += gate.AdmitCall(address, now);
			return in;
		};
		CHECK(calls(1, 100, 0.0) == 3);
		CHECK(calls(2, 1, 0.0) == 1); // what the first was refused has cost the second nothing
		CHECK(calls(1, 100, 1.0) == 2);
		// A thousand addresses, as somebody who makes them up would send: all together get what there is for all.
		int in = 0;
		for (uint32_t address = 100; address < 1100; address++)
			in += calls(address, 1, 10.0);
		CHECK(in == 10);
		// For an hour: the memory does not grow with them.
		for (uint32_t i = 0; i < 72000; i++)
			gate.AdmitCall(10000 + i, 20.0 + i * 0.05);
		CHECK(gate.GetAddressCount() <= 300);

		int datagrams = 0;
		for (int i = 0; i < 200; i++)
			datagrams += gate.AdmitDatagram(0, 1, 0.0);
		CHECK(datagrams == 50);
		CHECK(gate.AdmitDatagram(1, 2000, 0.0));
		CHECK_FALSE(gate.AdmitDatagram(1, 1000, 0.5));
		CHECK(gate.AdmitDatagram(1, 1000, 1.5));
		gate.Forget(0);
		CHECK(gate.AdmitDatagram(0, 1, 0.0));
	}

	TEST_CASE("Whoever has not proved his address gets no more than he sent, and takes nobody's place for long")
	{
		std::string error;
		NetLimits limits;
		limits.CallsPerAddress = { 1000.0f, 1000.0f };
		limits.Calls = { 1000.0f, 1000.0f };
		limits.HalfOpen = 3;
		limits.HalfOpenMs = 700;
		limits.PeersPerAddress = 8;
		Scope<NetSession> server = NetSession::Listen(NetSession::LocalAddress, 0, 8, error, limits);
		REQUIRE_MESSAGE(server, error);
		const std::string question = FirstDatagram();
		size_t told = 0;
		auto listen = [&](RawSocket& socket, int ms) {
			size_t bytes = 0;
			for (int i = 0; i < ms; i++)
			{
				told += server->Poll().size();
				server->Flush();
				bytes += socket.Receive().size();
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}
			return bytes;
		};

		RawSocket stranger;
		stranger.Send(server->GetPort(), question);
		const size_t first = listen(stranger, 50);
		CHECK(first > 0);
		CHECK(first <= question.size());
		CHECK(listen(stranger, 550) == 0); // ENet by itself asks again after half a second
		stranger.Send(server->GetPort(), question); // an answer got lost: he asks again and is answered again, once
		const size_t second = listen(stranger, 60);
		CHECK(second > 0);
		CHECK(second <= question.size());
		// Too short to be a question, and what is none: no word.
		listen(stranger, 300);
		const uint64_t refused = server->GetStatistics().DatagramsRefused;
		stranger.Send(server->GetPort(), question.substr(0, 20));
		stranger.Send(server->GetPort(), question + std::string(1, '\0'));
		stranger.Send(server->GetPort(), std::string(1390, 'x'));
		stranger.Send(server->GetPort(), std::string(2000, '\xFF'));
		stranger.Send(server->GetPort(), "GET / HTTP/1.1\r\n\r\n");
		CHECK(listen(stranger, 50) == 0);
		CHECK(server->GetStatistics().DatagramsRefused == refused + 5);

		// Three who never answer take the three places for a moment, not for good.
		RawSocket crowd[4];
		for (RawSocket& one : crowd)
			one.Send(server->GetPort(), question);
		listen(crowd[3], 30);
		int answered = 0;
		for (RawSocket& one : crowd)
			answered += !one.Receive().empty();
		CHECK(answered == 3);
		CHECK(told == 0); // the scripts have heard of none of them
		Scope<NetSession> client = ConnectTo(*server);
		std::vector<NetEvent> atServer, atClient;
		CHECK(Exchange(*server, *client, atServer, atClient, [&]() { return CountOf(atServer, NetEventType::Connected) == 1; }));
		CHECK(CountOf(atServer, NetEventType::Disconnected) == 0);
		REQUIRE_FALSE(atServer.empty());
		CHECK(atServer[0].Address != 0);
	}

	TEST_CASE("A connected peer who floods is slowed down, and closed when it is messages")
	{
		std::string error;
		NetLimits limits;
		limits.Messages = { 10.0f, 100.0f };
		Scope<NetSession> server = NetSession::Listen(NetSession::LocalAddress, 0, 4, error, limits);
		REQUIRE_MESSAGE(server, error);
		Scope<NetSession> good = ConnectTo(*server), bad = ConnectTo(*server);
		std::vector<NetEvent> atServer, atGood, atBad;
		REQUIRE(Exchange(*server, *good, atServer, atGood, [&]() { bad->Poll(); return CountOf(atServer, NetEventType::Connected) == 2; }));
		atServer.clear();
		for (int i = 0; i < 50; i++)
		{
			for (int k = 0; k < 20; k++)
				bad->Send(NetSession::ServerPeer, "flood", true);
			bad->Flush();
			Exchange(*server, *good, atServer, atGood, []() { return true; });
		}
		CHECK(Exchange(*server, *good, atServer, atGood, [&]() { bad->Poll(); return CountOf(atServer, NetEventType::Disconnected) == 1; }));
		CHECK(CountOf(atServer, NetEventType::Message) <= 110);
		atServer.clear();
		good->Send(NetSession::ServerPeer, "still here", true);
		CHECK(Exchange(*server, *good, atServer, atGood, [&]() { return CountOf(atServer, NetEventType::Message) == 1; }));
	}

	TEST_CASE("Fuzz: damaged and made-up datagrams neither stop the server nor stay in it")
	{
		std::string error;
		NetLimits limits;
		limits.CallsPerAddress = { 1e6f, 1e6f };
		limits.Calls = { 1e6f, 1e6f };
		limits.HalfOpenMs = 20;
		limits.PeersPerAddress = 16;
		Scope<NetSession> server = NetSession::Listen(NetSession::LocalAddress, 0, 16, error, limits);
		REQUIRE_MESSAGE(server, error);
		std::mt19937 random(11);
		const std::string question = FirstDatagram();
		auto damage = [&](std::string data) {
			for (uint32_t n = 1 + random() % 4; n > 0 && !data.empty(); n--)
				data[random() % data.size()] = static_cast<char>(random());
			if (random() % 4 == 0)
				data.resize(random() % (data.size() + 40), static_cast<char>(random()));
			return data;
		};
		// A client behind a line that damages every third datagram on its way to the server: so they are damaged in every state of a
		// connection, and its numbers are right.
		for (int round = 0; round < 12; round++)
		{
			RawSocket line;
			Scope<NetSession> client = NetSession::Connect(NetSession::LocalAddress, line.Port, {}, error);
			REQUIRE(client);
			uint16_t clientPort = 0;
			for (int i = 0; i < 250; i++)
			{
				for (const NetEvent& event : server->Poll())
				{
					if (event.Type == NetEventType::Message)
					{
						CHECK(event.Data.size() <= NetSession::MaxMessageBytes);
						server->Send(event.Peer, event.Data, random() % 2 == 0);
					}
				}
				server->Flush();
				client->Poll();
				client->Send(NetSession::ServerPeer, std::string(1 + random() % NetSession::MaxMessageBytes, 'm'), random() % 2 == 0);
				client->Flush();
				uint16_t from = 0;
				for (std::string data = line.Receive(&from); !data.empty(); data = line.Receive(&from))
				{
					if (from == server->GetPort())
					{
						if (clientPort != 0)
							line.Send(clientPort, data);
						continue;
					}
					clientPort = from;
					line.Send(server->GetPort(), random() % 3 == 0 ? damage(data) : data);
				}
				std::string noise(random() % 1400, '\0');
				for (char& byte : noise)
					byte = static_cast<char>(random());
				line.Send(server->GetPort(), noise);
				line.Send(server->GetPort(), damage(question));
				if (i % 10 == 0)
					std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}
		}
		// Afterwards an honest client is served as ever. The places of the others come free with time.
		Scope<NetSession> client = ConnectTo(*server);
		std::vector<NetEvent> atServer, atClient;
		REQUIRE(Exchange(*server, *client, atServer, atClient, [&]() { return CountOf(atClient, NetEventType::Connected) == 1; }, 20.0f));
		client->Send(NetSession::ServerPeer, "honest", true);
		CHECK(Exchange(*server, *client, atServer, atClient, [&]() {
			return std::any_of(atServer.begin(), atServer.end(), [](const NetEvent& event) { return event.Data == "honest"; });
		}));
	}

	TEST_CASE("Both ends give up one who has gone silent, and nobody else")
	{
		std::string error;
		NetLimits limits;
		limits.SilentMs = 400;
		NetConditions conditions;
		conditions.SilentMs = 400;
		Scope<NetSession> server = NetSession::Listen(NetSession::LocalAddress, 0, 4, error, limits);
		REQUIRE_MESSAGE(server, error);
		Scope<NetSession> lively = ConnectTo(*server, conditions), silent = ConnectTo(*server, conditions);
		std::vector<NetEvent> atServer, atLively, atSilent;
		REQUIRE(Exchange(*server, *lively, atServer, atLively, [&]() { silent->Poll(); return CountOf(atServer, NetEventType::Connected) == 2; }));
		const Clock::time_point from = Clock::now();
		REQUIRE(Exchange(*server, *lively, atServer, atLively, [&]() {
			lively->Send(NetSession::ServerPeer, "x", false);
			for (const NetEvent& event : atServer)
				server->Send(event.Peer, "y", false);
			return CountOf(atServer, NetEventType::Disconnected) == 1;
		}));
		CHECK(Clock::now() - from > std::chrono::milliseconds(300));
		CHECK(Clock::now() - from < std::chrono::milliseconds(2000));
		CHECK(CountOf(atLively, NetEventType::Disconnected) == 0);
		// The server says nothing more: the client notices.
		bool gone = false;
		for (int i = 0; i < 2000 && !gone; i++)
		{
			for (const NetEvent& event : lively->Poll())
				gone |= event.Type == NetEventType::Disconnected;
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		CHECK(gone);
	}

	TEST_CASE("A client whose connection was closed gets another")
	{
		Scope<NetSession> server = ListenLocal();
		Scope<NetSession> client = ConnectTo(*server);
		std::vector<NetEvent> atServer, atClient;
		REQUIRE(Exchange(*server, *client, atServer, atClient, [&]() { return CountOf(atServer, NetEventType::Connected) == 1 && CountOf(atClient, NetEventType::Connected) == 1; }));
		CHECK_FALSE(client->Reconnect()); // it has one
		CHECK_FALSE(server->Reconnect());
		server->Disconnect(atServer[0].Peer);
		REQUIRE(Exchange(*server, *client, atServer, atClient, [&]() { return CountOf(atClient, NetEventType::Disconnected) == 1; }));
		REQUIRE(client->Reconnect());
		REQUIRE(Exchange(*server, *client, atServer, atClient, [&]() { return CountOf(atServer, NetEventType::Connected) == 2 && CountOf(atClient, NetEventType::Connected) == 2; }));
		client->Send(NetSession::ServerPeer, "again", true);
		CHECK(Exchange(*server, *client, atServer, atClient, [&]() { return CountOf(atServer, NetEventType::Message) == 1; }));
	}

	TEST_CASE("The match code: where it comes from, what it may be, and no door to other machines without it")
	{
		std::string code, error;
		auto read = [&](std::vector<std::string> arguments) { error.clear(); return ReadMatchCode(CommandLine(std::move(arguments)), code, error); };
		CHECK(read({ "--code", "blue-lamp-77" }));
		CHECK(code == "blue-lamp-77");
		CHECK(read({}));
		CHECK(code.empty());
		for (const char* bad : { "short", "with a space", "ends\nhere-it" })
		{
			CHECK_FALSE(read({ "--code", bad }));
			CHECK(code.empty());
			CHECK_FALSE(error.empty());
			CHECK(error.find(bad) == std::string::npos); // it goes to the log
		}
		const std::filesystem::path file = std::filesystem::temp_directory_path() / "penumbra-test-code.txt";
		std::ofstream(file) << "from-a-file\r\nand more\n";
		CHECK(read({ "--code-file", file.string() }));
		CHECK(code == "from-a-file");
		std::filesystem::remove(file);
		CHECK_FALSE(read({ "--code-file", file.string() }));

		CHECK(CheckListenAddress("127.0.0.1", "", error));
		CHECK_FALSE(CheckListenAddress("0.0.0.0", "", error));
		CHECK_FALSE(CheckListenAddress("192.168.1.2", "", error));
		CHECK(CheckListenAddress("0.0.0.0", "blue-lamp-77", error));
		CHECK(MakeNetToken().size() == 16);
		CHECK(MakeNetToken() != MakeNetToken());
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
			local s = { tick = 100000, role = 'thief', phase = 'playing', round = 2, time_left = 12.5, frozen_until = 0xFFFFFFFF, gone = 0x7FFFFF,
				ack = 99, margin = -4, pause = 0.5, blows = 7, effects = { stop_until = 1, slow_until = 2, slow = 50, pace = 85, stun_until = 3, blind_until = 4 },
				own = { hands = { bolts = 3, reload = 150, flashes = 2 }, position = vec3(1.25, 0, -3), fall = -0.5, grounded = false, height = 1.5, lean = -0.25, yaw = 65535, pitch = -12743 },
				rival = { position = vec3(4, 5, 6), height = 1, lean = 0.5, grounded = true, yaw = 65537, pose = 'stunned', blows = 9 },
				private = { wounds = 2, order = 5, open = 9, used = 1, carried = 3, stashed = 1, loot = 390, stashing = 200 } }
			local d = P.decode_snapshot(P.snapshot(s))
			assert(d.tick == 100000 and d.role == 'thief' and d.phase == 'playing' and d.round == 2 and d.time_left == 12.5)
			assert(d.frozen_until == 0xFFFFFFFF and d.gone == 0x7FFFFF and d.ack == 99 and d.margin == -4 and d.pause == 0.5 and d.blows == 7)
			for key, value in pairs(s.effects) do assert(d.effects[key] == value, key) end
			for key, value in pairs(s.private) do assert(d.private[key] == value, key) end
			assert(d.own.position == vec3(1.25, 0, -3) and d.own.fall == -0.5 and d.own.height == 1.5 and d.own.yaw == 65535 and d.own.pitch == -12743)
			assert(d.own.lean == -0.25 and d.own.grounded == false and d.rival.lean == 0.5 and d.rival.grounded == true)
			assert(d.rival.position == vec3(4, 5, 6) and d.rival.height == 1 and d.rival.yaw == 1 and d.rival.pose == 'stunned' and d.rival.blows == 9)
			-- The guard's has no room for the thief's own part, and one that comes with it is not a message of ours.
			local private = #P.snapshot(s)
			assert(d.own.hands.bolts == 3 and d.own.hands.reload == 150 and d.own.hands.flashes == 2 and d.lamp == nil)
			s.lamp = { at = vec3(1.5, 0.25, -2), held = true, level = 0.5, fuel = 0.75 }
			local told = P.decode_snapshot(P.snapshot(s)).lamp
			assert(told.at == s.lamp.at and told.held and math.abs(told.level - 0.5) < 0.01 and told.fuel == nil, 'the thief learns how much oil is left')
			s.role, s.rival = 'guard', nil
			s.own.hands = { lamp = false, lay = 0, at = vec3(1.5, 0.25, -2), spent = true }
			s.lamp.held = false
			local mine = P.decode_snapshot(P.snapshot(s))
			assert(mine.own.hands.at == s.own.hands.at and not mine.own.hands.lamp and mine.own.hands.spent and mine.own.hands.bolts == nil)
			assert(math.abs(mine.lamp.fuel - 0.75) < 0.001 and not mine.lamp.held)
			-- The doors he knows to be locked; the guard's key.
			s.locks, s.own.turn = 41, { door = 6, left = 29, opens = true }
			mine = P.decode_snapshot(P.snapshot(s)).own
			assert(mine.locks == 41 and mine.turn.door == 6 and mine.turn.left == 29 and mine.turn.opens)
			s.own.turn.opens = false
			assert(not P.decode_snapshot(P.snapshot(s)).own.turn.opens)
			s.own.turn = { door = 7, left = 1 }
			assert(P.decode_snapshot(P.snapshot(s)) == nil, 'there is no seventh door')
			s.own.turn = nil
			assert(P.decode_snapshot(P.snapshot(s)).own.turn == nil)
			s.own.hands = { lamp = true, lay = 17, spent = false }
			s.lamp.held = true
			mine = P.decode_snapshot(P.snapshot(s))
			assert(mine.own.hands.lamp and mine.own.hands.lay == 17 and mine.own.hands.at == nil)
			local bolt = P.decode_bolt(P.bolt(vec3(1, 2, 3), vec3(0, -1, 32)))
			assert(bolt.at == vec3(1, 2, 3) and bolt.velocity == vec3(0, -1, 32) and P.decode_bolt(P.bolt(vec3(0 / 0, 0, 0), vec3(0, 0, 0))) == nil)
			local guards = P.snapshot(s)
			assert(#guards < private and P.decode_snapshot(guards).private == nil and P.decode_snapshot(guards).rival == nil)
			assert(P.decode_snapshot(guards .. string.rep('\0', private - #guards)) == nil)
			local first, inputs = P.decode_inputs(P.inputs(7, { { buttons = 511, yaw = 50000, pitch = -9, seen = 65535 }, { buttons = 0, yaw = 1, pitch = 2 } }))
			assert(first == 7 and #inputs == 2 and inputs[1].buttons == 511 and inputs[1].yaw == 50000 and inputs[1].pitch == -9 and inputs[2].yaw == 1)
			assert(inputs[1].seen == 65535 and inputs[2].seen == 0)
			-- The moment seen, in parts of a tick, also over the end of its numbers.
			assert(P.seen_age(100000, P.seen(100000 - 7.5)) == 7.5 and P.seen_age(100000, P.seen(100000 + 3)) == -3)
			assert(P.seen_age(4100, P.seen(4090)) == 10 and P.seen_age(4096, P.seen(4095.5)) == 0.5)
			local token = string.rep('t', 16)
			local hello = P.decode_hello(P.hello('thief', 'blue-lamp', token))
			assert(hello.role == 'thief' and hello.code == 'blue-lamp' and hello.token == token)
			hello = P.decode_hello(P.hello())
			assert(hello.role == nil and hello.code == '' and hello.token == nil)
			assert(P.decode_hello(string.pack('<BI2B', 1, 19, 1)).version == 19, 'a game of another version is told so')
			assert(P.decode_answer(P.welcome('guard', 2, token)).token == token and P.decode_answer(P.refused('code')).refused == 'code')
			local welcome = P.decode_answer(P.welcome('guard', 2))
			assert(welcome.role == 'guard' and welcome.seat == 2 and P.decode_answer(P.refused('taken')).refused == 'taken')
			for order, good in pairs({ [3] = true, [5] = true, [6] = true, [0] = false, [1] = false, [7] = false, [9] = false }) do
				assert((P.decode_choose(P.choose(order), 2) == order) == good, 'order ' .. order)
			end
			local event = P.decode_event(P.event('blood', vec3(1, 2, 3)))
			assert(event.name == 'blood' and event.position == vec3(1, 2, 3) and P.decode_event(P.event('blood', vec3(0 / 0, 0, 0))) == nil)
			local sound = P.decode_sound(P.sound('stepWood', { level = 3.2, direction = vec3(-1, 0, 0), muffling = 4 }, false, 65536 + 77))
			assert(sound.tick == 77)
			assert(sound.name == 'stepWood' and not sound.own and sound.direction == vec3(-1, 0, 0) and sound.level == 3.2 and sound.muffling == 4)
			assert(P.decode_sound(P.sound('hit', { level = 8, direction = vec3(1, 0, 0), muffling = 0 }, true)).own)
			assert(P.decode_sound(P.sound('hit', sound) .. 'x') == nil and P.decode_sound('\10\99aaaaaaa') == nil)
			local loot = {}
			for i = 1, P.LOOT do loot[i] = { spot = i + 3, value = 20 } end
			local round, back = P.decode_layout(P.layout(2, loot))
			assert(round == 2 and #back == P.LOOT and back[20].spot == 23 and back[1].value == 20)
			local result = P.decode_result(P.result(2, { { seat = 2, score = 640, targets = 2, time = 12.5, ending = 'escaped' }, { seat = 1, score = 0, targets = 0, time = 3, ending = 'killed' } }))
			assert(result.winner == 2 and #result.rounds == 2 and result.rounds[1].score == 640 and result.rounds[2].ending == 'killed')
			-- NaN in a snapshot, half a message, too much of one, noise.
			s.time_left = 0 / 0
			assert(P.decode_snapshot(P.snapshot(s)) == nil)
			assert(P.decode_inputs(P.inputs(7, { { buttons = 1, yaw = 1, pitch = 1 } }):sub(1, -2)) == nil)
			assert(P.decode_hello(P.hello() .. 'x') == nil)
			for i = 1, 30000 do
				local bytes = {}
				for j = 1, math.random(1, 130) do bytes[j] = string.char(math.random(0, j == 1 and 13 or 255)) end
				local data = table.concat(bytes)
				P.kind(data) P.decode_shop(data) P.decode_hello(data) P.decode_inputs(data) P.decode_answer(data) P.decode_snapshot(data)
				P.decode_choose(data, 2) P.decode_event(data) P.decode_sound(data) P.decode_layout(data) P.decode_result(data) P.decode_bolt(data)
			end
			return 'fine')") == "\"fine\"");
	}

	TEST_CASE("Speeds are those agreed")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(R"(
			local Move, P, R = require('Scripts/Pvp/Move'), require('Scripts/Pvp/Protocol'), require('Scripts/Pvp/Rules')
			local entity, how = scene.find('Thief'), { speed = 1 }
			local function speed(role, buttons)
				local state = Move.spawn(vec3(6.5, 0, 12), 90) -- facing -x, across the entry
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

	TEST_CASE("The mouse turns the view exactly as in the game for one, and the server takes it as it comes")
	{
		DemoProjectLoaded project;
		NetConditions conditions;
		const char* role = "guard";
		SUBCASE("the guard, a good line") {}
		SUBCASE("the thief, 120 ms and 2% lost")
		{
			role = "thief";
			conditions.PingMs = 120.0f;
			conditions.JitterMs = 10.0f;
			conditions.LossPercent = 2.0f;
		}
		const bool guards = std::string(role) == "guard";
		// The game for one: its own scene, player and script. Both read the same Input, as the window would fill it.
		Scene alone;
		std::string error, output;
		alone.SetAudioDeviceEnabled(false);
		REQUIRE_MESSAGE(SceneSerializer::Deserialize(alone, Project::GetAssetDirectory() / "Scenes/PerceptionLab.pscene", error), error);
		alone.OnRuntimeStart();
		auto aloneLua = [&](const std::string& code) {
			REQUIRE_MESSAGE(alone.GetScriptEngine()->Execute(code, output), output);
			return output;
		};

		Ref<NetSession> session = NetSession::Listen(NetSession::LocalAddress, 0, 4, error);
		REQUIRE_MESSAGE(session, error);
		DuelScene server(session, { { "round_time", 60.0 } });
		DuelScene own(NetSession::Connect(NetSession::LocalAddress, session->GetPort(), conditions, error), BotValues(role, "Dummy", 1.0));
		DuelScene other(NetSession::Connect(NetSession::LocalAddress, session->GetPort(), conditions, error), BotValues(guards ? "thief" : "guard", "Dummy", 2.0));
		const std::string client = std::string(DuelLua) + "local c = d.client ";
		Clock::time_point next = Clock::now();
		auto frame = [&] {
			server.Step();
			own.Step();
			other.Step();
			alone.OnUpdateRuntime(Timestep(1.0f / 60.0f));
			Input::EndFrame();
			next += std::chrono::microseconds(16667);
			std::this_thread::sleep_until(next);
		};
		for (int i = 0; i < 600 && own.Lua(client + "return c.snapshot ~= nil and c.snapshot.phase == 'playing' and not c:is_frozen(c.seq)") != "true"; i++)
			frame();
		for (int i = 0; i < 60; i++) // the clock settles
			frame();
		// Somebody plays it from now on, and both look the same way to begin with.
		own.Lua(client + "c.controls.source, c.yaw, c.pitch, c.stats.max_error, corrected = input, 30, -10, 0, c.stats.corrections return true");
		other.Lua(client + "local k = c.controls.source k.think = function() k.stand() end return true"); // he keeps away: a stun would hold the view
		aloneLua("player = scene.find('Player'):script() player.yaw, player.pitch = 30, -10 return true");

		server.Lua(std::string(DuelLua) + "starved = d.server.players." + role + ".starved return true");

		// Flicks, slow aiming, stops, trembles, turning back; several moves to a frame, as a mouse reports them.
		std::mt19937 random(7);
		auto between = [&](int from, int to) { return std::uniform_int_distribution<int>(from, to)(random); };
		glm::vec2 mouse(500.0f, 400.0f), speed(0.0f);
		Input::SetMousePosition(mouse);
		int left = 0, different = 0;
		float farthest = 0.0f;
		for (int i = 0; i < 420; i++)
		{
			if (--left <= 0)
			{
				left = between(2, 25);
				const int kind = between(0, 3);
				speed = kind == 0 ? glm::vec2(0.0f) : kind == 1 ? glm::vec2(between(-3, 3), between(-2, 2)) : glm::vec2(between(-250, 250), between(-60, 60));
			}
			for (int move = between(1, 8); move > 0; move--)
			{
				mouse += speed / 4.0f + glm::vec2(between(-1, 1), between(-1, 1)) * 0.5f;
				Input::SetMousePosition(mouse);
			}
			Input::SetKeyState(Key::W, i % 90 < 60);
			frame();
			// To the last digit, in the frame the mouse moved.
			const std::string look = own.Lua(client + "return string.format('%.17g %.17g', c.yaw, c.pitch)");
			different += look != aloneLua("return string.format('%.17g %.17g', player.yaw, player.pitch)");
			farthest = std::max(farthest, std::abs(std::stof(look.substr(1)) - 30.0f));
			CHECK(own.Lua(client + "local s = c:shown() return s.yaw == c.yaw and s.pitch == c.pitch") == "true"); // the picture too
		}
		CHECK(different == 0);
		CHECK(farthest > 90.0f);
		// He is only put right where an input did not reach the server in time (its last one stood in for it): never without that,
		// and by no more than he walks meanwhile, there and back.
		const int late = std::stoi(server.Lua(std::string(DuelLua) + "return d.server.players." + role + ".starved - starved"));
		const int corrections = std::stoi(own.Lua(client + "return c.stats.corrections - corrected"));
		const float off = std::stof(own.Lua(client + "return c.stats.max_error"));
		MESSAGE(std::string(role) << ": " << late << " inputs late, " << corrections << " corrections, the largest " << off << " m");
		CHECK(corrections <= late);
		CHECK(off < 0.001f + 2.0f * 1.84f / 60.0f * static_cast<float>(late));
		Input::Reset();
		for (int i = 0; i < 60; i++)
			frame();
		CHECK(server.Lua(std::string(DuelLua) + "local s = d.server.players." + role + ".state return s.yaw .. ' ' .. s.pitch") ==
			own.Lua(client + "local R = require('Scripts/Pvp/Rules') return R.units(c.yaw) % R.UNITS .. ' ' .. R.units(c.pitch)"));
		CHECK(server.Errors() == "");
		CHECK(own.Errors() == "");
		alone.OnRuntimeStop();
	}

	TEST_CASE("The view holds through a correction, a stun and a new round's start")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(R"(
			local Client, P, R = require('Scripts/Pvp/Client'), require('Scripts/Pvp/Protocol'), require('Scripts/Pvp/Rules')
			local d = scene.find('Duel'):script()
			local dx, dy, none = 0, 0, function() return false end
			local c = Client.new(d.world, { mouse_delta = function() return dx, dy end, key = none, key_pressed = none, mouse_pressed = none, mouse_button = none }, 'guard')
			c.role, c.status, c.poll = 'guard', 'playing', function() end
			local function told(tick, ack, more)
				local s = { tick = tick, role = 'guard', phase = 'playing', round = 1, time_left = 60, frozen_until = 0, gone = 0, ack = ack, margin = 2, pause = 0, blows = 0,
					effects = { stop_until = 0, slow_until = 0, slow = 100, pace = 100, stun_until = 0 },
					own = { position = vec3(0, 0, 4), fall = 0, height = 1.8, yaw = R.units(90), pitch = 0 } }
				for key, value in pairs(more or {}) do s[key] = value end
				c:on_snapshot(P.decode_snapshot(P.snapshot(s)))
			end
			told(100, 0)
			assert(math.abs(c.yaw - 90) < 0.01 and math.abs(c.pitch) < 0.01, 'the start')
			local function frame(x, y) dx, dy = x, y c:update(1 / 60) return c:shown() end
			assert(math.abs(frame(100, 50).yaw - 78) < 0.01 and math.abs(c.pitch + 6) < 0.01, '0.12 degrees a count, in the same frame')
			frame(0, 10000) assert(c.pitch == -70) frame(0, -10000) assert(c.pitch == 45)
			-- The server puts him half a metre aside: the body eases there, the view does not notice.
			local yaw = c.yaw
			told(101, c.seq - 1, { own = { position = vec3(0.5, 0, 4), fall = 0, height = 1.8, yaw = R.units(10), pitch = 0 } })
			assert(c.stats.corrections == 1 and c:shown().yaw == yaw and c:shown().pitch == 45, 'a correction')
			-- Without his senses the hand does nothing, and nothing of it is left when he wakes.
			told(102, c.seq, { effects = { stop_until = 0, slow_until = 0, slow = 100, pace = 100, stun_until = 110 } })
			frame(500, 0) assert(c.yaw == yaw, 'asleep')
			told(120, c.seq) frame(0, 0) assert(c.yaw == yaw, 'awake')
			-- The next round, the other role: he looks as he is put, and what the hand did before does not come after him.
			told(130, c.seq, { round = 2, own = { position = vec3(0, 0, 4), fall = 0, height = 1.8, yaw = R.units(200), pitch = R.units(-10) } })
			assert(math.abs(c.yaw - 200) < 0.01 and math.abs(c.pitch + 10) < 0.01)
			assert(frame(0, 0).yaw == c.yaw and math.abs(c.yaw - 200) < 0.01, 'and stays so')
			return 'fine')") == "\"fine\"");
	}

	TEST_CASE("Held keys outlast a silence on the line: what was begun waits, and is neither started over nor pressed again")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step(); // the navmesh is there from the first frame
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match()
			local light = d.world.light
			local torch, lamp = 3, 7 + 4
			local at, plate = light.list[torch].position, light.list[lamp].switch_position
			local function silence(n) for i = 1, n do s:step() end end
			put('guard', -18, -14) put('thief', at.x + 0.9, at.z, 0)
			-- 0.4 s without a word, again and again; the first quarter of a second of each still counts as held.
			for i = 1, 4 do ticks(14, 0, P.USE) silence(24) end
			assert(light:lit(torch), 'the silence itself does the work')
			ticks(10, 0, P.USE)
			assert(not light:lit(torch), 'started over')
			-- Let go for real, it starts from nothing.
			match()
			put('guard', -18, -14) put('thief', at.x + 0.9, at.z, 0)
			ticks(100, 0, P.USE) silence(24) ticks(1) ticks(100, 0, P.USE)
			assert(light:lit(torch))
			-- At a stash the same.
			s.thief.open, s.thief.loot = 1, 50
			local stash = d.world.stashes[1]
			for _, way in ipairs({ vec3(0, 0, 0.9), vec3(0, 0, -0.9), vec3(0.9, 0, 0), vec3(-0.9, 0, 0) }) do
				local spot = nav.closest_point(vec3(stash.position.x, 0, stash.position.z) + way, 0.5)
				if spot and d.world:reaches(spot, stash) then put('thief', spot.x, spot.z) break end
			end
			assert(d.world:reaches(s.players.thief.state.position, stash))
			ticks(100, 0, P.USE) silence(24) ticks(90, 0, P.USE)
			assert(s.thief.bank == 50, 'the stash started over')
			-- A switch held through it was pressed once.
			put('thief', plate.x, plate.z + 0.8)
			ticks(1)
			ticks(20, 0, P.USE)
			assert(not light:lit(lamp), 'not pressed')
			silence(24) ticks(20, 0, P.USE)
			assert(not light:lit(lamp), 'pressed twice')
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("After a frame too long to be played the client's next input is for now, not for the time it lost")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(R"(
			local Client, P, R = require('Scripts/Pvp/Client'), require('Scripts/Pvp/Protocol'), require('Scripts/Pvp/Rules')
			local d = scene.find('Duel'):script()
			local none = function() return false end
			local c = Client.new(d.world, { mouse_delta = function() return 0, 0 end, key = none, key_pressed = none, mouse_pressed = none, mouse_button = none }, 'guard')
			c.role, c.status, c.poll = 'guard', 'playing', function() end
			local s = { tick = 100, role = 'guard', phase = 'playing', round = 1, time_left = 60, frozen_until = 0, gone = 0, ack = 0, margin = 2, pause = 0, blows = 0,
				effects = { stop_until = 0, slow_until = 0, slow = 100, pace = 100, stun_until = 0 },
				own = { position = vec3(0, 0, 4), fall = 0, height = 1.8, yaw = 0, pitch = 0 } }
			c:on_snapshot(P.decode_snapshot(P.snapshot(s)))
			for i = 1, 30 do c:update(1 / 60) end
			local before, clock = c.seq, c.clock
			c:update(0.1, 0.3) -- 0.4 s went by: 24 ticks of the server's
			assert(math.abs(c.seq - before - 24) <= 2, 'inputs ' .. c.seq - before)
			assert(math.abs(c.clock - clock - 0.4) < 1e-4 and c.stats.skipped == 18)
			before = c.seq
			for i = 1, 60 do c:update(1 / 60) end
			assert(math.abs(c.seq - before - 60) <= 1 and c.stats.skipped == 18, 'and no more after it')
			return 'fine')") == "\"fine\"");
	}

	TEST_CASE("A bot turns no faster than its own limit")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(R"(
			local Keys = require('Scripts/Pvp/Bots/Keys')
			local keys = Keys.new(1)
			assert(math.abs(keys.look({ own = { yaw = 0 } }, 90) - 90) < 0.01)
			assert(math.abs(keys.mouse_delta() * -0.12 - 3) < 1e-9 and keys.mouse_delta() == 0, '180 degrees a second')
			keys.look({ own = { yaw = 0 } }, -1)
			assert(math.abs(keys.mouse_delta() * -0.12 + 1) < 0.01)
			return 'fine')") == "\"fine\"");
	}

	TEST_CASE("The sword wounds only when it strikes; the third wound kills and ends the round")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match()
			face(1.0)
			ticks(120)
			assert(s.thief.wounds == 0, 'wounded by a touch')

			-- The first: a sound for both, blood, and a second in which the guard stands and nothing can wound.
			ticks(1, P.STRIKE)
			assert(s.thief.wounds == 1 and heard('hit', 1) == 1 and heard('hit', 2) == 1)
			ticks(2)
			assert(heard('blood', 1) == 1 and heard('blood', 2) == 1)
			local at = s.players.guard.state.position
			assert(s:sword(s.players.guard, s.players.thief.state) == 'safe', 'wounded again at once')
			ticks(56, P.FORWARD | P.RUN)
			assert(s.players.guard.state.position:distance(at) < 0.01, 'he walks on after a hit')
			ticks(10, P.BACK)
			assert(s.players.guard.state.position:distance(at) > 0.05, 'and stands too long')
			assert(s.players.thief.effects.pace == 100, 'slowed by the first')

			-- The button held is one blow; wounds do not heal.
			face(1.0)
			ticks(60)
			ticks(200, P.STRIKE)
			assert(s.thief.wounds == 2, s.thief.wounds)
			ticks(1300)
			assert(s.thief.wounds == 2, 'healed')
			put('thief', 6.5, 14, 90)
			ticks(30, 0, P.FORWARD | P.RUN | P.SPRINT)
			local from = s.players.thief.state.position
			ticks(60, 0, P.FORWARD | P.RUN | P.SPRINT)
			local pace = (s.players.thief.state.position - from):length()
			assert(math.abs(pace - 5 * 0.85) < 0.03, 'the second slows him by 15%: ' .. pace)

			face(1.0)
			ticks(1, P.STRIKE)
			assert(s.phase == 'over' and s.scores[1].ending == 'killed' and s.scores[1].score == 0)
			ticks(2)
			local told = kinds('snapshot', 1)
			assert(P.decode_snapshot(told[#told]).rival.pose == 'dead')
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("A click whose input comes after its turn still counts, once")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match() face(1)
			ticks(5)
			local guard = s.players.guard
			-- His computer stuttered: the server went on without him, and the click arrives behind, and again with the next packets.
			guard.inputs, guard.newest = {}, guard.next - 1
			for i = 1, 6 do s:step() end
			local first = guard.newest + 1
			local late = {}
			for i = 1, 4 do late[i] = { buttons = i == 2 and P.STRIKE or 0, yaw = guard.state.yaw, pitch = 0, seen = P.seen(s.tick) } end
			assert(first + 3 < guard.next)
			local before = guard.blows
			for i = 1, 3 do s:take_inputs(guard, first, late) end
			s:step()
			assert(guard.blows == before + 1 and s.thief.wounds == 1, 'the click counts')
			for i = 1, 100 do s:take_inputs(guard, first, late) s:step() end
			assert(guard.blows == before + 1, 'once')
			-- After a stutter so many wait that the server passes over some: not over the click among them.
			match() face(1) ticks(5)
			guard = s.players.guard
			for i = 1, 40 do
				guard.newest = guard.next + i - 1
				guard.inputs[guard.newest] = { buttons = i == 3 and P.STRIKE or 0, yaw = guard.state.yaw, pitch = 0, seen = P.seen(s.tick) }
			end
			local first_next = guard.next
			s:step()
			assert(guard.next > first_next + 10, 'some were passed over')
			assert(guard.blows == 1 and s.thief.wounds == 1, 'the click among them counts')
			return 'fine')") == "\"fine\"");
	}

	TEST_CASE("A miss is heard and slows the guard; blood marks where the wounded thief goes for twenty seconds")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match()
			local guard = s.players.guard
			for _, case in ipairs({ { 'far', 0, 2.7 }, { 'aside', 0, 5 } }) do
				put('guard', 0, 4, 0)
				put('thief', case[2], case[3])
				assert(s:sword(guard, s.players.thief.state) == case[1], case[1])
			end
			put('guard', 5, 6.0, 0) put('thief', 5, 5.0) -- the wall between the entry and the courtyard
			assert(s:sword(guard, s.players.thief.state) == 'wall', 'through a wall')

			put('guard', 6.5, 14, 90) put('thief', 3.5, 10.5)
			ticks(1, P.STRIKE)
			assert(s.thief.wounds == 0 and heard('miss', 1) == 1 and heard('miss', 2) == 1)
			local from = guard.state.position
			ticks(60, P.FORWARD | P.RUN)
			local slow = (guard.state.position - from):length()
			assert(math.abs(slow - 3 * 1.15 / 2) < 0.1, 'slowed to half: ' .. slow)
			from = guard.state.position
			ticks(60, P.FORWARD | P.RUN)
			assert(math.abs((guard.state.position - from):length() - 3 * 1.15) < 0.05, 'for a second only')

			face(1.0)
			ticks(1, P.STRIKE)
			put('guard', -20, -10)
			ticks(2)
			-- To and fro along the south wall: a mark every metre.
			local function pace(seconds)
				local before = heard('blood', 2)
				for i = 1, seconds do
					if i % 2 == 1 then put('thief', 6.5, 14, 90) end
					ticks(60, 0, P.FORWARD | P.RUN)
				end
				return heard('blood', 2) - before
			end
			local marks = pace(8)
			assert(marks >= 20 and marks <= 30, marks)
			assert(heard('blood', 1) <= 1, 'the guard sees none of it from three rooms away')
			put('guard', 2, 14) ticks(120)
			assert(heard('blood', 1) >= marks - 1, 'he finds it when he comes')
			put('guard', -20, -10)
			pace(12)
			assert(pace(4) == 0, 'bleeds for longer than twenty seconds')
			-- A second wound starts the twenty seconds again.
			face(1.0)
			ticks(1, P.STRIKE)
			put('guard', -20, -10)
			assert(pace(4) > 8)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("The blackjack stuns from outside the guard's front, and from the front throws the thief off balance")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match()
			local guard, thief = s.players.guard, s.players.thief
			-- The arc in front of him is 120 degrees; the thief faces him from everywhere.
			for _, case in ipairs({ { 0, 'front' }, { 55, 'front' }, { -55, 'front' }, { 65, nil }, { -65, nil }, { 180, nil } }) do
				put('guard', 0, 4, 0)
				local a = math.rad(case[1])
				put('thief', -math.sin(a), 4 - math.cos(a), case[1] + 180)
				assert(s:blackjack(thief, guard.state) == case[2], case[1])
			end
			put('guard', 0, 3) put('thief', 0, 4.4, 0)
			assert(s:blackjack(thief, guard.state) == 'far')

			-- From the front: nothing for the guard, a second at 40% for the thief.
			face(1.0, 180)
			ticks(1, 0, P.STRIKE)
			assert(guard.effects.stun_until == 0 and heard('blocked', 1) == 1)
			put('thief', 6.5, 14, 90)
			local from = thief.state.position
			ticks(60, 0, P.FORWARD | P.RUN)
			assert(math.abs((thief.state.position - from):length() - 3 * 0.4) < 0.1, 'off balance')
			ticks(10)

			-- From behind: eight seconds without sight, hearing, or a hand to move.
			put('guard', 0, 3) put('thief', 0, 4, 0)
			sent = {}
			ticks(1, 0, P.STRIKE)
			assert(s.players.guard.effects.stun_until > s.tick)
			assert(heard('stun', 2) == 1)
			local at, yaw = guard.state.position, guard.state.yaw
			sent = {}
			for i = 1, 470 do
				guard.last = { buttons = 0, yaw = 0, pitch = 0 }
				seq = seq + 1
				guard.next, guard.newest, guard.inputs = seq, seq, { [seq] = { buttons = P.FORWARD | P.STRIKE, yaw = yaw + 9000, pitch = 500 } }
				s:step()
			end
			assert(guard.state.position:distance(at) < 0.01 and guard.state.yaw == yaw and s.thief.wounds == 0, 'he acts in his sleep')
			s:sound('hit', at)
			s:mark(at)
			ticks(2)
			for _, data in ipairs(kinds('snapshot', 1)) do assert(P.decode_snapshot(data).rival == nil, 'he sees the thief') end
			assert(#kinds('event', 1) == 0 and #kinds('sound', 1) == 0 and #kinds('event', 2) == 1 and #kinds('sound', 2) == 1, 'he hears')
			assert(s:blackjack(thief, guard.state) == 'immune', 'again while he lies')
			ticks(12)
			local told = kinds('snapshot', 1)
			assert(P.decode_snapshot(told[#told]).rival ~= nil, 'awake after eight seconds')
			assert(heard('blood', 1) == 1, 'the blood is there when he wakes')
			assert(guard.effects.stun_until <= s.tick)

			-- Proof against it for ten seconds, then not; no limit on uses.
			ticks(560)
			put('guard', 0, 3) put('thief', 0, 4, 0)
			ticks(1, 0, P.STRIKE)
			assert(guard.effects.stun_until <= s.tick, 'stunned too soon')
			ticks(70)
			put('guard', 0, 3) put('thief', 0, 4, 0)
			ticks(1, 0, P.STRIKE)
			assert(guard.effects.stun_until > s.tick, 'once more')
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Blows are judged by what the striker saw, never further back than the rule, and by the present when that is switched off")
	{
		DemoProjectLoaded project;
		GameState values;
		bool rewinds = true;
		SUBCASE("rewound, as it is by default") {}
		SUBCASE("asking for more than the rule allows gets the rule") { values["blow_rewind"] = 5.0; }
		SUBCASE("switched off")
		{
			values["blow_rewind"] = 0.0;
			rewinds = false;
		}
		DuelScene duel(nullptr, values);
		CHECK(duel.Lua(std::string(BoutLua) + "local rewinds = " + (rewinds ? "true" : "false") + R"(
			-- The other one runs from the striker's nose at a sprint for `ran` ticks; then the striker, who has not moved, strikes at
			-- him as he was `seen` ticks ago (nil: an input that does not say).
			local function strike(by, ran, seen, start)
				match()
				assert(s.rewind == (rewinds and 0.2 or 0))
				local other = by == 'guard' and 'thief' or 'guard'
				put(by, 6.5, 14, 90)
				put(other, 6.5 - (start or 0.8), 14, 90)
				local run, blow = { [other] = P.FORWARD | P.RUN | P.SPRINT }, { [other] = P.FORWARD | P.RUN | P.SPRINT, [by] = P.STRIKE }
				ticks(ran - 1, run.guard, run.thief)
				ticks(1, blow.guard, blow.thief, seen)
				if by == 'guard' then return s.thief.wounds == 1 end
				return s.players.guard.effects.stun_until > 0
			end
			for _, by in ipairs({ 'guard', 'thief' }) do
				assert(strike(by, 4, 0), by .. ': in reach now and then')
				assert(not strike(by, 12, 0), by .. ': out of reach, and he sees it')
				assert(strike(by, 12, 9) == rewinds, by .. ': was in reach on his screen')
				assert(not strike(by, 12, nil), by .. ': nothing said is the present')
				assert(not strike(by, 12, -20), by .. ': the future is the present')
				-- 24 ticks ago he was in reach, 12 (the most allowed) ago he was not: saying more gains nothing.
				assert(not strike(by, 24, 23), by .. ': older than the rule allows')
				assert(not strike(by, 24, 2000), by .. ': a made-up moment')
			end
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("A jump: as high as in the game for one, only from the ground and with free hands, heard, and no way out or over a wall")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local Move, Steps = require('Scripts/Pvp/Move'), require('Scripts/Pvp/Steps')
			match()
			-- How high, for how long, and whether a second press in the air does anything.
			local function top(role, buttons, n)
				local most, air = 0, 0
				for i = 1, n or 90 do
					local held = i == 1 and buttons | P.JUMP or buttons
					ticks(1, role == 'guard' and held or 0, role == 'thief' and held or 0)
					local state = s.players[role].state
					most = math.max(most, state.position.y)
					if not state.grounded then air = air + 1 end
				end
				return most, air
			end
			face(3) ticks(20)
			local high, air = top('thief', 0)
			assert(high > 0.9 and high < 1.1 and air > 45 and air < 65, high .. ' m, ' .. air .. ' ticks')
			assert(math.abs(top('guard', 0) - high) < 0.01, 'the guard jumps alike')
			local most = 0
			for i = 1, 50 do ticks(1, 0, i < 40 and P.JUMP or 0) most = math.max(most, s.players.thief.state.position.y) end
			assert(math.abs(most - high) < 0.01, 'twice in the air')
			ticks(30)

			-- Landing is heard, louder than a walk, and told to the other one; whoever hops makes no less noise than whoever runs.
			sent = {}
			top('thief', 0)
			assert(#kinds('sound', 1) == 1 and P.decode_sound(kinds('sound', 1)[1]).name:sub(1, 4) == 'step', 'landing: ' .. #kinds('sound', 1))
			local function loudest(buttons)
				local steps, most = Steps.new(d.world.entities.thief, 'thief'), 0
				put('thief', -5, 3.9, 270) ticks(10)
				for i = 1, 90 do
					ticks(1, 0, buttons | (i % 50 == 20 and P.JUMP or 0))
					local _, loudness = steps:update(s.players.thief.state, 1 / 60)
					most = math.max(most, loudness or 0)
				end
				return most
			end
			local hopping, landing = loudest(P.FORWARD | P.RUN | P.SPRINT), loudest(0)
			assert(hopping >= 6 and landing >= 4 and landing < 5, 'as loud as ' .. hopping .. ' and ' .. landing)

			-- Not without his senses, not while he stands after a hit, not with his hands busy.
			face(3) ticks(20)
			s.players.guard.effects.stun_until = s.tick + 60
			assert(top('guard', 0, 40) < 0.05, 'jumped in his sleep')
			s.players.guard.effects.stun_until, s.players.guard.effects.stop_until = 0, s.tick + 60
			assert(top('guard', 0, 40) < 0.05, 'jumped while he stands')
			ticks(60)
			local light = d.world.light
			local at = light.list[3].position
			put('thief', at.x + 0.9, at.z, 0) ticks(20)
			ticks(20, 0, P.USE)
			assert(top('thief', P.USE, 30) < 0.05 and s.players.thief.working > 40, 'jumped with his hands at a torch')
			-- And in the air he can do nothing with F held.
			ticks(20)
			ticks(1, 0, P.JUMP) ticks(20, 0, P.USE)
			assert(s.players.thief.state.position.y > 0.5 and s.players.thief.working == 0, 'at a torch in the air')
			ticks(60)

			-- Slowed, he gets half as far; asleep in the air he comes straight down.
			local function far(slow)
				put('guard', 0, 4.6, 0) ticks(20)
				s.players.guard.effects.slow, s.players.guard.effects.slow_until = 50, slow and s.tick + 200 or 0
				local from = s.players.guard.state.position
				for i = 1, 40 do ticks(1, P.FORWARD | (i == 1 and P.JUMP or 0)) end
				s.players.guard.effects.slow_until = 0
				return (s.players.guard.state.position - from):length()
			end
			local slowed, free = far(true), far(false)
			assert(math.abs(slowed / free - 0.5) < 0.2, slowed .. ' m slowed, ' .. free .. ' m free')

			-- A sword finds him in the air as on the ground, and a wounded one bleeds on the floor.
			face(1.0) ticks(20)
			ticks(20, 0, P.JUMP)
			assert(s.players.thief.state.position.y > 0.5)
			ticks(1, P.STRIKE)
			assert(s.thief.wounds == 1, 'jumped over the blade')
			put('thief', -5, 3.9, 270) -- with room to run
			for i = 1, 200 do ticks(1, 0, P.FORWARD | P.RUN | (i % 55 == 0 and P.JUMP or 0)) end
			assert(#s.marks >= 3, #s.marks .. ' marks')
			for i = 2, #s.marks do assert(s.marks[i].y < 0.3, 'blood in the air: ' .. s.marks[i].y) end

			-- Hundreds of hops all over the map at a sprint: never out of it, through a wall, or higher than its furniture.
			local random, highest = Move and require('Scripts/Pvp/Bots/Keys').random(5), 0
			local entity = d.world.entities.thief
			for start = 1, 250 do
				local spot = d.world.spots[1 + start % #d.world.spots].position
				local from = nav.closest_point(vec3(spot.x, 0, spot.z), 3)
				local state = Move.spawn(from, random() * 360)
				local yaw = state.yaw
				for i = 1, 240 do
					if i % 50 == 0 then yaw = R.units(random() * 360) % R.UNITS end
					local last = state.position
					state = Move.step(entity, 'thief', state, { buttons = P.FORWARD | P.RUN | P.SPRINT | P.JUMP | (start % 3 == 0 and P.CROUCH or 0), yaw = yaw, pitch = 0 }, { speed = 1 })
					local p = state.position
					highest = math.max(highest, p.y)
					assert(math.abs(p.x) < 21.6 and math.abs(p.z) < 15.6 and p.y > -0.05, 'out of the map: ' .. tostring(p))
					assert(d.world:clear(last + vec3(0, 0.6, 0), p + vec3(0, 0.6, 0)), 'through a wall at ' .. tostring(p))
				end
			end
			assert(highest > 1.5 and highest < 2.15, 'the highest he got: ' .. highest) -- a hop from a table; the covers are 2.2
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Leaning: as in the game for one, and whoever looks round a corner can be seen and struck there")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local Move, Sight = require('Scripts/Pvp/Move'), require('Scripts/Pvp/Sight')
			match()
			local function lean(role) return s.players[role].state.lean end
			put('guard', 0, 4, 0) put('thief', 0, -4, 0)
			ticks(40, P.LEAN_LEFT, P.LEAN_RIGHT)
			assert(math.abs(lean('thief') - 0.45) < 0.01 and math.abs(lean('guard') + 0.45) < 0.01, lean('thief') .. ' ' .. lean('guard'))
			assert(math.abs(last(1).own.lean - lean('guard')) < 0.01 and (Move.eye(s.players.thief.state) - s.players.thief.state.position).x > 0.4)
			ticks(40, P.LEAN_LEFT | P.LEAN_RIGHT, P.LEAN_RIGHT | P.CROUCH)
			assert(lean('guard') == 0 and math.abs(lean('thief') - 0.45 * 1.1 / 1.8) < 0.01)
			ticks(40, P.LEAN_LEFT | P.FORWARD, P.LEAN_RIGHT)
			assert(lean('guard') == 0, 'leans as he walks')
			ticks(20, 0, P.LEAN_RIGHT) ticks(20, 0, P.LEAN_RIGHT | P.JUMP)
			assert(math.abs(lean('thief')) < 0.02, 'leans in the air')
			-- A wall at the side stops his head before it.
			put('thief', 21.4, -2, 0) ticks(40, 0, P.LEAN_RIGHT) -- the wall's face is at 21.8
			assert(lean('thief') > 0.1 and lean('thief') < 0.27, 'into the wall: ' .. lean('thief'))

			-- Behind the pillar in the hall (1.2 m square at 3, -11) he is not to be seen; his head out at its side is, and only then
			-- can the sword find him there.
			local function behind(buttons)
				put('guard', 3.9, -13.7, 180) put('thief', 3.0, -10.0, 0)
				ticks(40, 0, buttons)
				s.sight:forget()
				return s.sight:line(s.players.guard, s.players.thief), s.sight:line(s.players.thief, s.players.guard)
			end
			local seen, sees = behind(0)
			assert(not seen, 'seen through the pillar')
			seen, sees = behind(P.LEAN_RIGHT)
			assert(seen and sees, 'not seen with his head out')
			local outline = d.world.entities.thief:get('PerceptionTarget').SilhouettePoints
			assert(math.abs(outline[1].x - 0.45) < 0.02 and outline[7].x < 0.15, 'the engine sees him upright')
			local function strike(buttons, guard_leans)
				s.thief.wounds, s.thief.safe_until = 0, 0
				s.players.guard.pause, s.players.guard.effects.stop_until, s.players.guard.effects.slow_until = 0, 0, 0
				if guard_leans then put('guard', 3.0, -10.0, 0) put('thief', 4.0, -10.9, 180) else put('guard', 4.0, -10.9, 132) put('thief', 3.0, -10.0, 0) end
				ticks(40, guard_leans and P.LEAN_RIGHT or 0, buttons)
				ticks(1, P.STRIKE | (guard_leans and P.LEAN_RIGHT or 0), buttons)
				return s.thief.wounds
			end
			assert(strike(0) == 0, 'struck through the pillar')
			assert(strike(P.LEAN_RIGHT) == 1, 'he leans out unharmed')
			assert(strike(0, true) == 0, 'his own lean brings the sword round the corner')

			-- The light on him is reckoned where his head is: somewhere on the map the lean alone puts him in the light.
			local L, most = d.world.light, 0
			assert(L.floor == 0)
			L.floor = 0.004 -- some black floor: only the ratio matters
			for _, spot in ipairs(d.world.spots) do
				for x = -2, 2 do for z = -2, 2 do
					local p = vec3(spot.position.x + x, 0, spot.position.z + z)
					local before, out = L:brightness(p, 1.8), L:brightness(p, 1.8, nil, vec3(0.45, 0, 0))
					if before > 0.2 then most = math.max(most, out / before) end
				end end
			end
			L.floor = 0
			assert(most > 1.5, 'the light does not follow him: ' .. most)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Doors: opened and shut by either player, away from him; shut they stop bodies, blows, eyes and light, and muffle sound")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local Doors, D = require('Scripts/Pvp/Doors'), d.world.doors
			match()
			-- Door 2: from the hall (north) to the courtyard, its leaf along x at z -5.5.
			local c = D.list[2].centre
			local function swing() return (Doors.at(s.doors, 2)) end
			local function goes() local _, target = Doors.at(s.doors, 2) return target end
			for _, role in ipairs({ 'guard', 'thief' }) do
				for _, side in ipairs({ -1, 1 }) do
					match()
					local use = function(n) ticks(n, role == 'guard' and P.USE or 0, role == 'thief' and P.USE or 0) end
					put(role, c.x, c.z + side * 1.0, side == 1 and 0 or 180)
					put(role == 'guard' and 'thief' or 'guard', -15, 10, 0)
					ticks(20)
					-- Shut, nobody walks through.
					ticks(60, role == 'guard' and P.FORWARD or 0, role == 'thief' and P.FORWARD or 0)
					assert((s.players[role].state.position.z - c.z) * side > 0.3, 'walked through a shut door')
					local from = s.players[role].state.position + vec3(0, 1.5, 0)
					local beyond = vec3(c.x, 1.5, c.z - side * 2)
					assert(not d.world:clear(from, beyond), 'seen through a shut door')
					sent = {}
					use(1)
					assert(goes() ~= 0 and math.abs(swing()) == 1, 'it answers at once')
					local tip = D:tip(2, 36 * goes())
					assert((tip.z - c.z) * side < -1, 'it opens towards him')
					use(34) assert(math.abs(swing()) == 35) use(1)
					assert(math.abs(swing()) == 36 and s.players[role].spent, 'not open in 0.6 s')
					assert(d.world:clear(from, beyond) and heard('doorOpen', role == 'guard' and 1 or 2) == (role == 'guard' and 0 or 1), 'the guard made his own creak; the thief is told that it opens')
					use(100)
					assert(goes() ~= 0, 'F held works it again and again')
					ticks(60, role == 'guard' and P.FORWARD or 0, role == 'thief' and P.FORWARD or 0)
					assert((s.players[role].state.position.z - c.z) * side < -0.5, 'does not get through an open door')
					-- Shut again from the other side; it falls to with a thud that he hears.
					put(role, c.x, c.z - side * 1.7, side == 1 and 180 or 0) ticks(1)
					use(1) assert(goes() == 0) ticks(40)
					assert(swing() == 0 and heard('doorShut', role == 'guard' and 1 or 2) == 1)
				end
			end

			-- No blow through a shut door; through an open one there is.
			local function strike(open)
				match()
				put('guard', c.x, c.z + 0.5, 0) put('thief', c.x, c.z - 0.5, 0)
				if open then s.doors = D:work(s.doors, 2, vec3(c.x, 0, c.z - 1)) for i = 1, 40 do s.doors = D:step(s.doors, {}) end end
				ticks(3) ticks(1, P.STRIKE)
				return s.thief.wounds
			end
			assert(strike(false) == 0 and strike(true) == 1)

			-- Heard beyond it, but fainter than in the open.
			local function step_beyond(open)
				match()
				put('guard', c.x, c.z + 2.5, 0) put('thief', c.x, c.z - 2.5, 0)
				if open then s.doors = D:work(s.doors, 2, vec3(c.x, 0, c.z - 1)) for i = 1, 40 do s.doors = D:step(s.doors, {}) end end
				ticks(2) sent = {}
				s:sound('stepStone', s.players.thief.state.position, 'thief', 5)
				local told = kinds('sound', 1)
				return told[1] and P.decode_sound(told[1]).level or 0
			end
			local muffled, free = step_beyond(false), step_beyond(true)
			assert(free > muffled + 1, free .. ' and through the door ' .. muffled)

			-- F with a torch at hand: whatever is nearer. By the door it is the door, and holding on does not go over to the torch.
			assert(d.world:door_first(c + vec3(0, 0, 1), 'thief', s:knows(s.players.thief)) == 2)
			assert(d.world:door_first(c + vec3(0, 0, 2.5), 'thief', s:knows(s.players.thief)) == nil, 'from afar')
			for i, door in ipairs(D.list) do
				for _, side in ipairs({ -1, 1 }) do
					for _, role in ipairs({ 'guard', 'thief' }) do
						local at = door.centre + door.facing * side
						assert(d.world:door_first(at, role, s:knows(s.players[role])) == i, 'door ' .. i .. ' cannot be worked by the ' .. role)
					end
				end
			end
			-- Not in the air, asleep or before the round.
			match() put('guard', c.x, c.z + 1, 0) ticks(20)
			ticks(1, P.JUMP) ticks(10, P.USE) assert(goes() == 0) ticks(60)
			s.players.guard.effects.stun_until = s.tick + 20 ticks(10, P.USE) assert(goes() == 0) ticks(30)
			s.frozen_until = s.tick + 20 ticks(10, P.USE) assert(goes() == 0) ticks(30)
			ticks(1, P.USE) assert(goes() ~= 0)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Doors: a leaf waits for whoever is in its way and pushes nobody; two hands on it at once do not undo each other")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local Doors, D = require('Scripts/Pvp/Doors'), d.world.doors
			local c = D.list[2].centre
			local function swing() return (Doors.at(s.doors, 2)) end
			local function goes() local _, target = Doors.at(s.doors, 2) return target end
			match()
			-- The thief stands in the doorway; the guard shuts the door on him.
			put('guard', c.x, c.z + 1.0, 0) put('thief', -15, 10, 0) ticks(5)
			ticks(1, P.USE) ticks(40)
			assert(math.abs(swing()) == 36)
			put('thief', c.x, c.z, 90) ticks(5)
			local at = s.players.thief.state.position
			ticks(1, P.USE) ticks(80)
			assert(goes() == 0 and math.abs(swing()) > 5, 'it shut through him: ' .. swing())
			assert(s.players.thief.state.position:distance(at) < 0.01, 'it pushed him by ' .. s.players.thief.state.position:distance(at))
			-- He walks on, and it falls shut behind him.
			put('thief', c.x, c.z - 3, 0) ticks(40)
			assert(swing() == 0)
			-- Somebody leaning against it from the other side keeps it shut; gone, it opens.
			put('thief', c.x, c.z - 0.4, 0) ticks(3)
			at = s.players.thief.state.position
			ticks(1, P.USE) ticks(60)
			assert(goes() ~= 0 and math.abs(swing()) < 10 and s.players.thief.state.position:distance(at) < 0.01)
			put('thief', c.x, c.z - 3, 0) ticks(40)
			assert(math.abs(swing()) == 36)
			ticks(1, P.USE) ticks(60) assert(swing() == 0)

			-- Both at once, or nearly: it opens, once.
			for gap = 0, 12, 4 do
				put('guard', c.x, c.z + 1.0, 0) put('thief', c.x - 0.6, c.z + 1.2, 0) ticks(5)
				ticks(1, P.USE, gap == 0 and P.USE or 0)
				if gap > 0 then ticks(gap) ticks(1, 0, P.USE) end
				ticks(40)
				assert(math.abs(swing()) == 36, 'undone by the other hand after ' .. gap)
				ticks(1, P.USE) ticks(60) assert(swing() == 0)
			end
			-- After a while the other one shuts it.
			ticks(1, P.USE) ticks(30) ticks(1, 0, P.USE) ticks(60)
			assert(swing() == 0)
			-- Caught on its way shut, it opens again to the same side.
			ticks(1, P.USE) ticks(40) local side = goes()
			ticks(1, P.USE) ticks(10) ticks(1, P.USE)
			assert(goes() == side) ticks(40) assert(swing() == 36 * side)

			-- Hundreds of walks, hops and presses round every door: never out of the map, into a leaf, or stuck in one.
			local random = require('Scripts/Pvp/Bots/Keys').random(11)
			for run = 1, 60 do
				local door = D.list[1 + run % #D.list]
				for k, role in ipairs({ 'guard', 'thief' }) do
					local p = door.centre + door.facing * (k == 1 and 1.2 or -1.2)
					put(role, p.x, p.z, random() * 360)
				end
				local keys = { guard = 0, thief = 0 }
				for i = 1, 240 do
					for role in pairs(keys) do
						if i % 20 == 1 then
							keys[role] = ({ P.FORWARD, P.BACK, P.LEFT, P.RIGHT, P.FORWARD | P.RUN | P.SPRINT })[1 + math.floor(random() * 5)] | (random() < 0.4 and P.USE or 0) | (random() < 0.3 and P.JUMP or 0)
							local p = s.players[role].state
							if random() < 0.6 then p.yaw = R.units(require('Scripts/Pvp/Bots/Keys').yaw_to(p.position, door.centre)) % R.UNITS end
						end
					end
					ticks(1, keys.guard, keys.thief)
					for role in pairs(keys) do
						local p = s.players[role].state.position
						assert(math.abs(p.x) < 21.6 and math.abs(p.z) < 15.6 and p.y > -0.05 and p.y < 2.2, 'out of the map: ' .. tostring(p))
						for n = 1, #D.list do
							local gap = D:gap(n, (Doors.at(s.doors, n)), p)
							assert(gap > 0.31, role .. ' inside leaf ' .. n .. ': ' .. gap)
						end
					end
				end
			end
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Doors: a player is told of one that moved when he can see it or stands by it, and not before")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local Doors, D = require('Scripts/Pvp/Doors'), d.world.doors
			local function told(peer, i) return (Doors.at(last(peer).own.doors, i)) end
			-- The thief works door 4 (library to chapel's row, x -12) with the guard at the other end of the map.
			local c = D.list[4].centre
			local function play(opens)
				match()
				s.loot = {}
				put('guard', 19, -13, 0) put('thief', c.x, c.z + 1, 0) ticks(20)
				sent = {}
				ticks(1, 0, opens and P.USE or 0) ticks(60)
				local all = {}
				for _, m in ipairs(sent) do if m.peer == 1 and P.kind(m.data) == 'snapshot' then
					local got = P.decode_snapshot(m.data)
					all[#all + 1] = got.own.doors
				end end
				return table.concat(all), #kinds('sound', 1)
			end
			local with, noises = play(true)
			assert(math.abs(told(2, 4)) == 36, 'the thief is not told of his own')
			local without = play(false)
			assert(with == without and noises == 0, 'the guard knows of a door he neither saw nor heard')

			play(true)
			-- He comes to where he sees the doorway; and what he then knows is how it stands.
			put('guard', -14, 1, 180) ticks(12)
			assert(told(1, 4) == (Doors.at(s.doors, 4)) and told(1, 4) ~= 0, 'he looks at it and is not told')
			-- He goes away, it is shut: in his mind it stands open until he is back.
			put('guard', 19, -13, 0) ticks(2)
			ticks(1, 0, P.USE) ticks(60)
			assert(told(1, 4) ~= 0 and told(2, 4) == 0, 'told from afar')
			put('guard', -14, 1, 180) ticks(12)
			assert(told(1, 4) == 0)
			-- Nobody asleep is told, but where the leaf could touch him.
			put('guard', 19, -13, 0) ticks(2)
			ticks(1, 0, P.USE) ticks(60)
			s.players.guard.effects.stun_until = s.tick + 100
			put('guard', -14, 1, 180) ticks(12)
			assert(told(1, 4) == 0, 'told in his sleep')
			-- A new round: all shut, and both know it.
			s:start_round() ticks(2)
			assert(s.doors == D.all_shut and last(1).own.doors == D.all_shut and last(2).own.doors == D.all_shut)

			-- A blade or a thief behind a shut door is not given away; with it open he is seen.
			local function sees(open)
				match()
				local c = D.list[2].centre
				put('guard', c.x, c.z + 5, 0) put('thief', c.x, c.z - 3, 0)
				if open then s.doors = D:work(s.doors, 2, vec3(c.x, 0, c.z + 1)) for i = 1, 40 do s.doors = D:step(s.doors, {}) end end
				ticks(30)
				return last(1).rival ~= nil, last(2).rival ~= nil
			end
			local a, b = sees(false) assert(not a and not b, 'seen through a shut door')
			a, b = sees(true) assert(a and b, 'not seen through an open one')

			-- On the wire: what is no state of a door is no snapshot.
			local good = P.snapshot({ tick = 1, role = 'guard', phase = 'playing', round = 1, time_left = 1, frozen_until = 0, gone = 0, ack = 0, margin = 0, pause = 0, blows = 0,
				effects = { stop_until = 0, slow_until = 0, slow = 100, pace = 100, stun_until = 0 }, own = Move.spawn(vec3(0, 0, 0), 0), doors = s.doors, spent = true })
			assert(P.decode_snapshot(good).own.doors == s.doors and P.decode_snapshot(good).own.spent == true)
			local at = good:find(s.doors, 1, true)
			assert(P.decode_snapshot(good:sub(1, at - 1) .. '\255' .. good:sub(at + 1)) == nil)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Doors, jumps and leaning are predicted: at 120 ms he sees his door move at once, and nothing is put right")
	{
		DemoProjectLoaded project;
		NetConditions conditions;
		conditions.PingMs = 120.0f;
		std::string error;
		Ref<NetSession> session = NetSession::Listen(NetSession::LocalAddress, 0, 4, error);
		REQUIRE_MESSAGE(session, error);
		DuelScene server(session, { { "round_time", 60.0 } });
		DuelScene own(NetSession::Connect(NetSession::LocalAddress, session->GetPort(), conditions, error), BotValues("guard", "Dummy", 1.0));
		DuelScene other(NetSession::Connect(NetSession::LocalAddress, session->GetPort(), conditions, error), BotValues("thief", "Dummy", 2.0));
		const std::string client = std::string(DuelLua) + "local c = d.client ";
		Clock::time_point next = Clock::now();
		auto frame = [&] {
			server.Step();
			own.Step();
			other.Step();
			next += std::chrono::microseconds(16667);
			std::this_thread::sleep_until(next);
		};
		for (int i = 0; i < 900 && own.Lua(client + "return c.snapshot ~= nil and c.snapshot.phase == 'playing' and not c:is_frozen(c.seq)") != "true"; i++)
			frame();
		other.Lua(client + "local k = c.controls.source k.think = function() k.stand() end return true");
		own.Lua(client + "local k = c.controls.source k.think = function() k.stand() end return true");
		server.Lua(std::string(DuelLua) + "local Move, c = require('Scripts/Pvp/Move'), d.world.doors.list[2].centre d.server.players.guard.state = Move.spawn(c + vec3(0, 0, 1.2), 0) return true");
		for (int i = 0; i < 90; i++)
			frame();
		// Through the door and back, hopping, leaning, opening and shutting; the view stays north.
		own.Lua(client + R"(
			local k = c.controls.source
			c.yaw, c.pitch, corrected, c.stats.max_error, began, slowest, presses = 0, -10, c.stats.corrections, 0, c.seq, 0, 0
			local Doors = require('Scripts/Pvp/Doors')
			k.think = function(view)
				local t = (c.seq - began) % 240
				k.held = {}
				if t == 5 or t == 200 then k.press('F') pressed, was = c.seq, view.doors:byte(2) presses = presses + 1 end
				if pressed and view.doors:byte(2) ~= was then slowest, pressed = math.max(slowest, c.seq - pressed), nil end
				if t > 30 and t < 95 then k.held.W = true elseif t > 110 and t < 175 then k.held.S = true elseif t > 205 then k.held.E = true end
				if t == 60 or t == 130 then k.press('Space') end
			end
			return true)");
		server.Lua(std::string(DuelLua) + "starved = d.server.players.guard.starved return true");
		for (int i = 0; i < 720; i++)
			frame();
		const int late = std::stoi(server.Lua(std::string(DuelLua) + "return d.server.players.guard.starved - starved"));
		const int corrections = std::stoi(own.Lua(client + "return c.stats.corrections - corrected"));
		MESSAGE(late << " inputs late, " << corrections << " corrections, the largest " << own.Lua(client + "return c.stats.max_error") << " m; the door answered in "
					 << own.Lua(client + "return slowest") << " ticks");
		CHECK(corrections <= late);
		CHECK(own.Lua(client + "return presses >= 5 and slowest <= 2 and not pressed") == "true");
		CHECK(server.Lua(std::string(DuelLua) + "local by = d.server.door_by[2] return by and by.role or 'nobody, ' .. d.server.phase .. ' ' .. d.server.round .. ' ' .. d.server.time_left") == "\"guard\"");
		CHECK(server.Errors() == "");
		CHECK(own.Errors() == "");
		CHECK(other.Errors() == "");
	}

	TEST_CASE("A player whose count of inputs has run far ahead is taken up again, not left standing")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match() face(3) ticks(5)
			local p = s.players.guard
			local input = { buttons = P.FORWARD, yaw = p.state.yaw, pitch = 0 }
			local from, at = p.next, p.state.position
			for i = 0, 200 do
				s:take_inputs(p, from + 500 + i, { input })
				s:step()
			end
			assert(p.silent == 0 and p.ack > from + 600, 'he stands: silent for ' .. p.silent)
			assert(p.state.position:distance(at) > 1)
			-- But nobody who is being heard gains by numbers from the future.
			ticks(5)
			local turn = p.next
			s:take_inputs(p, turn + 500, { input })
			assert(p.next == turn and not p.inputs[turn + 500])
			return 'fine')") == "\"fine\"");
	}

	TEST_CASE("Server and client a hair apart take the same step, also round a wall's corner")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(R"(
			local d = scene.find('Duel'):script()
			local Move, P, R = require('Scripts/Pvp/Move'), require('Scripts/Pvp/Protocol'), require('Scripts/Pvp/Rules')
			local body, how = d.world.entities.guard, { speed = 1 }
			-- Taken from a match: a guard slides round a corner; the last figures of his height made 2 to 4 cm of difference.
			local places = {
				{ vec3(13.0887861, 4.84288876e-08, 6.04128695), vec3(13.0887861, 7.823121e-08, 6.04128695), 51, 32272 },
				{ vec3(13.3566055, -9.84512738e-09, 6.28053284), vec3(13.3566055, -1.29054413e-07, 6.28053284), 49, 34457 },
				{ vec3(14.3160019, 4.75272621e-08, -6.5786562), vec3(14.3160019, 9.15902163e-08, -6.5786562), 49, 16938 },
			}
			for i, place in ipairs(places) do
				local ends = {}
				for side = 1, 2 do
					local state = { position = place[side], fall = -0.163500011, grounded = true, height = R.stand_height, lean = 0, yaw = place[4], pitch = 0 }
					for _ = 1, 20 do state = Move.step(body, 'guard', state, { buttons = place[3], yaw = place[4], pitch = 0 }, how) end
					ends[side] = state.position
				end
				assert(ends[1] == ends[2], i .. ': ' .. tostring(ends[1]) .. ' and ' .. tostring(ends[2]))
			end
			return 'fine')") == "\"fine\"");
	}

	TEST_CASE("The server judges a crouching thief by a crouching man's outline")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match()
			local function top() return d.world.entities.thief:get('PerceptionTarget').SilhouettePoints[1].y end
			face(5) ticks(10)
			assert(math.abs(top() - 1.7) < 0.01)
			ticks(30, 0, P.CROUCH)
			assert(math.abs(top() - 1.7 * 1.1 / 1.8) < 0.01, 'as tall as ever: ' .. top())
			ticks(30)
			assert(math.abs(top() - 1.7) < 0.01)
			return 'fine')") == "\"fine\"");
	}

	TEST_CASE("Going down and up takes its time, turns back half way without a jump, and waits under a low ceiling")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local Stance, Move = require('Scripts/Shared/Stance'), require('Scripts/Pvp/Move')
			local tall, low = R.stand_height, R.crouch_height
			for _, rate in ipairs({ 30, 60, 120 }) do
				for _, down in ipairs({ true, false }) do
					local h, n, most, first = down and tall or low, 0, 0, nil
					while h ~= (down and low or tall) do
						local next = Stance.next(h, down, 1 / rate, tall, low)
						assert(down and next < h or not down and next > h, 'the wrong way at ' .. h)
						first = first or math.abs(next - h)
						most, h, n = math.max(most, math.abs(next - h)), next, n + 1
						assert(n < 200)
					end
					local takes = down and Stance.DOWN or Stance.UP
					assert(math.abs(n / rate - takes) < 1.5 / rate, n .. ' frames at ' .. rate)
					assert(most * rate < 1.6 * (tall - low) / takes and first < most / 2, 'not soft')
				end
			end
			-- Half way he thinks again: from there back, in the time the rest of the way takes.
			local h = tall
			for _ = 1, 12 do h = Stance.next(h, true, 1 / 60, tall, low) end
			assert(math.abs(h - (tall + low) / 2) < 0.01 and math.abs(Stance.left(h, false, tall, low) - Stance.UP / 2) < 0.01)
			local back = Stance.next(h, false, 1 / 60, tall, low)
			assert(back > h and back - h < 0.05)

			-- The server's own: the same way, on the way down he is as tall as he looks.
			match() put('thief', 0, 4, 0) put('guard', 15, -10, 0) ticks(5)
			local last, steps = s.players.thief.state.height, 0
			for _ = 1, 40 do
				ticks(1, 0, P.CROUCH)
				local now = s.players.thief.state.height
				assert(last - now < 0.05 and now <= last + 1e-6, 'a jump of ' .. last - now)
				if now < last - 1e-4 then steps = steps + 1 end
				last = now
			end
			assert(math.abs(last - low) < 0.002 and steps >= 22 and steps <= 26, steps .. ' ticks')
			-- Something over his head: he stays down, and comes up when it is gone.
			local roof = scene.create('Roof')
			roof:set_position(s.players.thief.state.position + vec3(0, 1.45, 0))
			roof:add('BoxCollider', { HalfExtents = vec3(1, 0.1, 1) })
			return 'fine')") == "\"fine\"");
		duel.Step(); // the roof is there from the next frame
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local tall, roof = R.stand_height, scene.find('Roof')
			match() put('thief', 0, 4, 0) put('guard', 15, -10, 0)
			s.players.thief.state.height = R.crouch_height
			ticks(5, 0, P.CROUCH) ticks(60)
			assert(s.players.thief.state.height < 1.36, 'through the roof: ' .. s.players.thief.state.height)
			put('thief', 3, 4, 0) ticks(60)
			assert(math.abs(s.players.thief.state.height - tall) < 0.002)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("The shop: a hundred coins each, nobody waits who is ready, and nobody learns what the other one bought")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local Shop = require('Scripts/Pvp/Shop')
			for role, sets in pairs(Shop.SETS) do
				for _, set in ipairs(sets) do assert(Shop.valid(role, set.basket) and Shop.cost(role, set.basket) > 80, set.name) end
				assert(Shop.valid(role, {}) and not Shop.valid(role, { -1 }))
			end
			assert(not Shop.valid('thief', { 0, 0, 0, 4 }) and not Shop.valid('guard', { 0, 0, 2 }) and not Shop.valid('guard', { 0, 0, 0, 1 }))
			assert(Shop.add('thief', { 0, 0, 0, 3 }, 1)[1] == 1 and Shop.add('thief', { 1, 0, 0, 3 }, 1) == nil and Shop.add('guard', {}, 4) == nil)
			local basket, ready = P.decode_shop(P.shop({ 3, 1 }, true))
			assert(basket[1] == 3 and basket[2] == 1 and basket[3] == 0 and basket[4] == 0 and ready)
			assert(P.decode_shop(P.shop({}, true) .. 'x') == nil)
			-- Bought before the round, by both at once; over as soon as both are ready.
			match(3, true)
			s.shops = true
			s.phase = 'choosing' s:on_message(s.peers[2], P.choose(3))
			assert(s.phase == 'shopping' and last == last)
			sent = {} ticks(4)
			assert(last(1).phase == 'shopping' and last(2).phase == 'shopping' and last(2).private.order == 3)
			local told = kinds('snapshot', 1)[1]
			s:on_message(s.peers[2], P.shop({ 2, 1, 1, 1 }, false)) -- 100
			s:on_message(s.peers[2], P.shop({ 2, 1, 1, 2 }, true)) -- too dear: he keeps the first
			assert(s.players.thief.basket[4] == 1 and not s.players.thief.ready and s.peers[2].bad == 1)
			s:on_message(s.peers[2], P.shop({ 2, 1, 1, 1 }, true))
			s:on_message(s.peers[2], P.shop({ 0, 0, 0, 0 }, true)) -- done is done
			sent = {} ticks(30)
			assert(s.phase == 'shopping', 'he waits for the other one')
			assert(last(1).own.hands.bells == 0 and #kinds('shop', 1) == 0 and last(1).private == nil)
			s:on_message(s.peers[1], P.shop({ 2, 1, 1 }, true))
			ticks(4)
			assert(s.phase == 'playing')
			local thief, guard = last(2).own.hands, last(1).own.hands
			assert(thief.bolts == 2 and thief.bombs == 1 and thief.bandages == 1 and thief.flashes == 1)
			assert(guard.bells == 2 and guard.braces == 1 and guard.helmet == 1 and guard.lamp)
			s:on_message(s.peers[1], P.shop({ 6 }, true)) ticks(4) assert(last(1).own.hands.bells == 2, 'the shop is shut')
			-- Time up: a basket as it stands, or the first ready set. Nothing is kept for the next round.
			s.frozen_until = 0 s:end_round('time') ticks(R.ticks(R.over_time) + 20)
			if s.phase == 'choosing' then s:on_message({ id = 9, bad = 0, player = s.players.thief }, P.choose(3)) end
			assert(s.phase == 'shopping' and s.players.thief.basket == nil)
			s:on_message({ id = 9, bad = 0, player = s.players.guard }, P.shop({ 1 }, false))
			ticks(R.ticks(R.shop_time) + 10)
			assert(s.phase == 'playing' and s.players.guard.state.hands.bells == 1 and s.players.guard.state.hands.helmet == 0)
			assert(s.players.thief.state.hands.bolts == Shop.SETS.thief[1].basket[1] and s.players.thief.state.hands.flashes == 0)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("What the shop sells does what it says")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local Hands, Locks = require('Scripts/Pvp/Hands'), require('Scripts/Pvp/Locks')
			local function give(role, what) local p = s.players[role].state p.hands = Hands.with(p.hands, what) end
			local function hands(role) return s.players[role].state.hands end
			-- The helmet takes one blow from behind, with a clang; the next one stuns.
			match(3, true)
			give('guard', { helmet = 1 })
			put('guard', 0, 4, 0) put('thief', 0, 5, 0) sent = {}
			ticks(2) ticks(1, 0, P.STRIKE)
			assert(s.players.guard.effects.stun_until == 0 and hands('guard').helmet == 0 and heard('blocked', 1) == 1)
			assert(s.players.thief.effects.slow_until == 0, 'from behind he keeps his balance')
			ticks(70) ticks(1, 0, P.STRIKE)
			assert(s.players.guard.effects.stun_until > s.tick)

			-- The bandage: four seconds of standing, one wound less, no more blood, his speed again.
			match(3, true)
			give('thief', { bandages = 2 })
			put('guard', 20, 12, 0) put('thief', 0, 4, 0)
			ticks(10, 0, P.GEAR) assert(hands('thief').bandages == 2, 'he has no wound')
			s.thief.wounds, s.thief.bleed_until, s.players.thief.effects.pace, s.thief.marked_at = 2, s.tick + 3000, R.hurt_pace, vec3(0, 0, 4)
			local at = s.players.thief.state.position
			ticks(R.ticks(R.bandage_time) - 2, 0, P.GEAR | P.FORWARD) assert(s.thief.wounds == 2 and s.players.thief.state.position:distance(at) < 0.05)
			ticks(1) ticks(R.ticks(R.bandage_time) - 2, 0, P.GEAR) assert(s.thief.wounds == 2, 'let go of, he begins again')
			ticks(3, 0, P.GEAR)
			assert(s.thief.wounds == 1 and hands('thief').bandages == 1 and s.thief.bleed_until <= s.tick and s.players.thief.effects.pace == 100)

			-- A bell on a shut door rings for both, whoever opens it. The thief knows of it only once he could see it.
			match(3, true)
			give('guard', { bells = 1, braces = 1 })
			local door, bit = d.world.doors.list[1], Locks.bit(1)
			local front, back = door.centre + door.facing * 1.1, door.centre - door.facing * 1.1
			put('thief', -20, 12, 0) put('guard', front.x, front.z, 0)
			ticks(R.ticks(R.bell_time) - 2, P.GEAR) assert(s.bells == 0)
			ticks(4, P.GEAR)
			assert(s.bells == bit and hands('guard').bells == 0 and last(1).bells == bit)
			ticks(R.ticks(R.bell_time) + 5, P.GEAR) assert(s.bells == bit, 'the same press takes it down again')
			ticks(20) assert(last(2).bells == 0, 'he learns of a bell he cannot see')
			put('thief', back.x, back.z, 0) put('guard', front.x + door.facing.x * 2, front.z + door.facing.z * 2, 0)
			ticks(20) assert(last(2).bells == bit)
			sent = {} ticks(1) ticks(2, 0, P.USE)
			assert(heard('bell', 1) == 1 and heard('bell', 2) == 1, 'bells ' .. heard('bell', 1) .. ' ' .. heard('bell', 2))
			ticks(60) sent = {} ticks(2, 0, P.USE) ticks(80) assert(heard('bell', 1) == 0, 'it rings as the door is shut')
			-- He takes it down again: it is his once more, and the thief goes on reckoning with it till he sees the door without one.
			put('guard', front.x, front.z, 0) put('thief', -20, 12, 0) ticks(1)
			ticks(R.ticks(R.bell_time) - 2, P.GEAR) assert(s.bells == bit)
			sent = {} ticks(4, P.GEAR)
			assert(s.bells == 0 and hands('guard').bells == 1 and last(1).bells == 0 and heard('hang', 1) == 1)
			ticks(R.ticks(R.bell_time) + 5, P.GEAR) assert(s.bells == 0, 'the same press hangs it again')
			assert(last(2).bells == bit, 'he is told of what he cannot see')
			put('thief', back.x, back.z, 0) put('guard', front.x + door.facing.x * 2, front.z + door.facing.z * 2, 0)
			ticks(20) assert(last(2).bells == 0)

			-- The stronger lock locks the door, and takes twice as long to pick; he learns what it is by trying it.
			put('guard', front.x, front.z, 0)
			ticks(R.ticks(R.brace_time) + 4, P.ITEM)
			assert(s.strong == bit and s.locks == bit and hands('guard').braces == 0 and last(1).own.locks == bit and last(2).strong == 0,
				s.strong .. ' ' .. s.locks .. ' ' .. hands('guard').braces .. ' ' .. last(1).own.locks .. ' ' .. last(2).strong .. ' ' .. require('Scripts/Pvp/Doors').at(s.doors, 1) .. ' ' .. s.players.guard.working)
			put('guard', 20, 12, 0)
			ticks(2) ticks(2, 0, P.USE) ticks(3)
			assert(last(2).strong == bit and last(2).own.locks == bit)
			ticks(R.ticks(R.pick_time) + 5, 0, P.USE) assert(s.locks == bit, 'as quick as any lock')
			ticks(R.ticks(R.brace_pick_time - R.pick_time), 0, P.USE) assert(s.locks == 0)

			-- A water bomb bursts where it lands, and puts out what burns there.
			match(3, true)
			give('thief', { bombs = 2, flashes = 0 })
			put('guard', 20, 12, 0)
			local i, torch = nil, nil
			for k, light in ipairs(d.world.light.list) do if light.kind == 'torch' and not i then i, torch = k, light end end
			local flame = torch.source:get_position()
			local open = nil
			for k = 0, 15 do
				local from = nav.closest_point(vec3(flame.x + 3 * math.sin(k * math.pi / 8), 0, flame.z + 3 * math.cos(k * math.pi / 8)), 0.5)
				if from and not open and d.world:clear(from + vec3(0, 1.5, 0), flame, torch.entity) then open = from end
			end
			put('thief', open.x, open.z, math.deg(math.atan(open.x - flame.x, open.z - flame.z)))
			sent = {} ticks(1) ticks(1, 0, P.ITEM)
			assert(hands('thief').bombs == 1 and #s.flashes == 1 and s.flashes[1].water)
			assert(d.world.light:lit(i))
			ticks(R.ticks(R.bomb_lasts))
			assert(#s.flashes == 0 and not d.world.light:lit(i) and s.players.guard.effects.blind_until == 0)
			assert(heard('flash', 1) == 0)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("The flash grenade: thrown once, goes off after a second, and blinds whoever has it before his eyes")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local Flash = require('Scripts/Pvp/Flash')
			local function blind(role) return math.max(0, s.players[role].effects.blind_until - s.tick) end
			local function clean() s.players.guard.effects.blind_until, s.players.thief.effects.blind_until = 0, 0 end
			match(3, true)
			-- Between the two: the guard looks at it, the thief has his back to it.
			put('guard', 0, 4, 0) put('thief', 0, -4, 0) ticks(2)
			s:go_off(vec3(0, 0.05, 0))
			assert(blind('guard') == R.ticks(R.flash_time) and blind('thief') == R.ticks(R.flash_aside), blind('guard') .. ' and ' .. blind('thief'))
			assert(heard('flash', 1) == 2 and heard('flash', 2) == 2) -- seen and heard, by both
			-- The thief too, when he looks at it; the guard turned away has a moment's glare.
			clean() put('guard', 0, 4, 180) put('thief', 0, -4, 180)
			s:go_off(vec3(0, 0.05, 0))
			assert(blind('guard') == R.ticks(R.flash_aside) and blind('thief') == R.ticks(R.flash_time))
			-- At the edge of his view, out of it, and too far away.
			for _, case in ipairs({ { 55, R.flash_time }, { -55, R.flash_time }, { 75, R.flash_aside } }) do
				put('guard', 0, 4, case[1])
				assert(Flash.blinds(d.world, s.players.guard.state, vec3(0, 1.4, 0)) == case[2], case[1])
			end
			put('guard', -8, 4, 270) assert(Flash.blinds(d.world, s.players.guard.state, vec3(5, 1.4, 4)) == 0, 'from ' .. R.flash_range .. ' m and more')

			-- Through a doorway, and not through the door when it is shut.
			local door = d.world.doors.list[1]
			for _, side in ipairs({ 1, -1 }) do
				local from, to = door.centre + door.facing * (side * 2), door.centre - door.facing * (side * 2)
				put('guard', from.x, from.z, math.deg(math.atan(from.x - to.x, from.z - to.z)))
				d.world.doors:pose(d.world.doors.all_shut)
				assert(Flash.blinds(d.world, s.players.guard.state, vec3(to.x, 0.05, to.z)) == 0, 'through a shut door')
			end
			return 'fine')") == "\"fine\"");
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match(3, true)
			put('guard', 0, 4.5, 0) put('thief', 0, -2.5, 180) s.players.thief.state.pitch = R.units(-40)
			ticks(5)
			assert(s.players.thief.state.hands.flashes == 1 and last(2).own.hands.flashes == 1)
			ticks(1, 0, P.LAMP)
			assert(#s.flashes == 1 and s.players.thief.state.hands.flashes == 0 and heard('throw', 2) == 1)
			local told = kinds('grenade', 1)
			assert(#told == 1 and #kinds('grenade', 2) == 0) -- his own client draws it by itself
			local grenade = P.decode_grenade(told[1])
			assert(grenade.age < 0.05 and grenade.at:distance(s.players.thief.state.position) < 2.5 and not P.decode_grenade(told[1] .. 'x'))
			ticks(56, 0, 0)
			assert(#s.flashes == 1 and s.flashes[1].at.y > 0.02 and s.flashes[1].at.y < 0.4, 'it lies on the floor, not at ' .. tostring(s.flashes[1].at))
			assert(s.players.guard.effects.blind_until == 0)
			ticks(5)
			assert(#s.flashes == 0 and s.players.guard.effects.blind_until > s.tick + 150, 'the guard sees it go off')
			-- While he sees nothing he is told of nothing: not where the thief is, not of a torch that goes out.
			sent = {}
			ticks(20) assert(not last(1).rival and last(1).effects.blind_until > last(1).tick)
			local lights = last(1).lights
			d.world.light:set(0) ticks(20) assert(last(1).lights == lights)
			ticks(100) assert(last(1).rival and last(1).lights ~= lights, 'he sees again as it clears')
			-- He has no second one; and it is thrown by a press, not by holding the key.
			ticks(5, 0, P.LAMP) assert(#s.flashes == 0 and heard('throw', 2) == 0)
			s.players.thief.state.hands = { bolts = 0, reload = 0, flashes = 2 }
			ticks(1) ticks(10, 0, P.LAMP) assert(#s.flashes == 1)
			-- Without his senses he has nothing to lose by it.
			s.players.guard.effects.stun_until, s.players.guard.effects.blind_until = s.tick + 300, 0
			ticks(70) assert(s.players.guard.effects.blind_until == 0)
			-- A new round: a new one.
			s:end_round('time') ticks(R.ticks(R.over_time) + 20)
			assert(s.round == 2 and s.players.thief.state.hands.flashes == 1 and #s.flashes == 0 and s.players.guard.effects.blind_until == 0)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Loot, stashes and exits: what is taken, handed in, and counted")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step(); // the navmesh is there from the first frame
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			-- Small loot is always worth 400, on twenty different places of a larger set; two of the four stashes are open.
			local layouts = {}
			for i = 1, 20 do
				match()
				local total, count, places = 0, {}, {}
				for _, thing in ipairs(s.loot) do
					total = total + thing.value
					count[thing.value] = (count[thing.value] or 0) + 1
					assert(not places[thing.spot] and s.world.spots[thing.spot])
					places[thing.spot] = true
				end
				assert(total == 400 and count[10] == 8 and count[20] == 6 and count[30] == 4 and count[40] == 2)
				assert(P.count(s.thief.open, 4) == 2)
				layouts[kinds('layout', 2)[1]] = true
			end
			local different = 0
			for _ in pairs(layouts) do different = different + 1 end
			assert(different > 15 and #d.world.spots > 20)

			local function stand_by(place) -- south of a thing, or on whichever side there is room
				for _, way in ipairs({ vec3(0, 0, 0.9), vec3(0, 0, -0.9), vec3(0.9, 0, 0), vec3(-0.9, 0, 0) }) do
					local at = nav.closest_point(vec3(place.position.x, 0, place.position.z) + way, 0.5)
					if at and s.world:reaches(at, place) then s.players.thief.state = Move.spawn(at, 0) return end
				end
				error('nowhere to stand for ' .. place.entity:get_name())
			end
			local function use(n) ticks(1) ticks(n or 1, 0, P.USE) end
			local function open_stash(n)
				for i, stash in ipairs(s.world.stashes) do
					if s.thief.open & 1 << (i - 1) ~= 0 then n = n - 1 if n == 0 then return stash, i end end
				end
			end
			local function closed_stash()
				for i, stash in ipairs(s.world.stashes) do if s.thief.open & 1 << (i - 1) == 0 then return stash end end
			end

			match(3) -- targets 1 and 2 ordered
			s.loot = { { spot = 1, value = 40 }, { spot = 2, value = 30 } }
			ticks(1, 0, P.USE)
			assert(s.gone == 0, 'took something from nowhere')
			stand_by(s.world.targets[1]) use()
			assert(s.thief.carried == 1 and s.gone == 1)
			stand_by(s.world.targets[2]) use()
			assert(s.thief.carried == 1 and s.gone == 1, 'two main targets at once')
			stand_by(s.world.spots[1]) use()
			assert(s.thief.loot == 40 and s.gone == 1 | 1 << 3, 'small loot goes with it')

			-- A closed stash does nothing; an open one takes three seconds, standing, and is told to nobody.
			stand_by(closed_stash()) use(200)
			assert(s.thief.carried == 1 and s.thief.used == 0)
			stand_by(open_stash(1)) use(100)
			ticks(1)
			use(100)
			assert(s.thief.carried == 1, 'let go: he starts again')
			ticks(1)
			local at = s.players.thief.state.position
			sent = {}
			ticks(179, 0, P.USE | P.FORWARD | P.RUN)
			assert(s.thief.carried == 1 and s.players.thief.state.position:distance(at) < 0.01, 'he walks while he hides it')
			ticks(2, 0, P.USE)
			assert(s.thief.carried == 0 and s.thief.loot == 0 and s.thief.stashed == 1 and s.thief.bank == 40)
			assert(#kinds('event', 1) == 0, 'the guard is told')
			stand_by(s.world.targets[2]) use()
			stand_by(open_stash(1)) use(200)
			assert(s.thief.carried == 2, 'a stash used twice')
			-- Nothing carried: nothing to hand in, so F does not hold him.
			stand_by(open_stash(2)) use(200)
			assert(s.thief.stashed == 3 and s.thief.bank_targets == 2)
			stand_by(s.world.targets[3]) use()
			assert(s.thief.carried == 3)

			-- Leaving: two ordered targets stashed, one nobody ordered in his arms, 40 stashed.
			stand_by(s.world.exits[1]) use()
			assert(s.phase == 'over')
			local score = s.scores[1]
			assert(score.ending == 'escaped' and score.targets == 2 and score.score == 2 * 200 + 40 + 200, score.score)

			-- What it is worth in every other way it can end.
			local function round(order, target, loot, stash, ending)
				match(order)
				s.loot = { { spot = 1, value = loot } }
				if target then stand_by(s.world.targets[target]) use() end
				if loot > 0 then stand_by(s.world.spots[1]) use() end
				if stash then stand_by(open_stash(1)) use(195) end -- three seconds, once his feet are down
				if ending == 'escaped' then
					stand_by(s.world.exits[2]) use()
				elseif ending == 'time' then
					s.time_left = 0.05
					ticks(5)
				else
					s.thief.wounds, s.thief.safe_until = 2, 0
					face(1.0)
					ticks(1, P.STRIKE)
				end
				assert(s.phase == 'over' and s.scores[1].ending == ending, ending)
				return s.scores[1].score
			end
			assert(round(3, 1, 30, false, 'escaped') == 430)
			assert(round(6, 1, 30, false, 'escaped') == 30, 'the target nobody ordered is worth nothing, and brings no bonus')
			assert(round(3, nil, 30, false, 'escaped') == 30)
			assert(round(3, nil, 0, false, 'escaped') == 0)
			assert(round(3, 1, 30, false, 'killed') == 0, 'the dead lose what they carry')
			assert(round(3, 1, 30, false, 'time') == 0, 'so do the late')
			assert(round(3, 1, 30, true, 'killed') == 230, 'what is stashed counts, without the bonus')
			assert(round(3, 1, 30, true, 'time') == 230)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("The guard is not told what the thief knows, and nobody the first round's score")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			same_tokens()
			-- The same round twice, with everything the thief alone may know different. What the guard is sent, all of it, must be
			-- the same to the byte.
			local function play(secret)
				math.randomseed(7)
				match(secret and 6 or 3)
				put('guard', 0, 4, 180) put('thief', 0, -14)
				ticks(1) -- they are there, out of each other's hearing
				s.thief.open = secret and 12 or 3
				if secret then
					s:take(2) s:take(9) s:take(20)
					s.thief.used, s.thief.stashed, s.thief.bank, s.thief.bank_targets = 4, 1, 90, 1
				end
				ticks(30)
				local guard, thief = {}, {}
				for _, m in ipairs(sent) do table.insert(m.peer == 1 and guard or thief, m.data) end
				return guard, thief
			end
			local plain, plain_thief = play(false)
			local secret, secret_thief = play(true)
			assert(#plain == #secret and #plain > 10)
			for i = 1, #plain do assert(plain[i] == secret[i], 'the guard could tell from message ' .. i .. ', a ' .. P.kind(plain[i])) end
			assert(table.concat(plain_thief) ~= table.concat(secret_thief), 'the thief is told')
			local last = P.decode_snapshot(secret_thief[#secret_thief])
			assert(last.private.carried == 2 and last.private.order == 6 and last.private.open == 12 and last.gone ~= 0)
			-- A thing that is gone he learns by looking at its place, and only then.
			s.players.guard.state = Move.spawn(d.world.targets[2].position + vec3(-2, -0.9, 0), -90)
			ticks(8)
			local told = kinds('snapshot', 1)
			assert(P.decode_snapshot(told[#told]).gone == 2, P.decode_snapshot(told[#told]).gone)

			-- Between the rounds: the same end with another score says the same, to both.
			local function finish(rich)
				math.randomseed(7)
				match(3)
				put('guard', 0, 4, 180) put('thief', 0, -14)
				if rich then s.thief.bank, s.thief.bank_targets, s.thief.carried, s.thief.loot = 90, 1, 2, 50 end
				s.time_left = 0.01
				ticks(1)
				assert(s.phase == 'over')
				sent = {}
				ticks(300)
				assert(s.phase == 'over')
				return sent, s.scores[1].score
			end
			local poor, none = finish(false)
			local rich, some = finish(true)
			assert(none == 0 and some == 290 and #poor == #rich, some)
			for i = 1, #poor do assert(poor[i].data == rich[i].data, 'the score could be told from message ' .. i) end

			-- And the result itself is sent once, to both, when the second round is over.
			ticks(100)
			assert(s.round == 2 and s.phase == 'choosing')
			s:on_message(s.peers[1], P.choose(3))
			ticks(200)
			s.time_left = 0.01
			ticks(200)
			assert(s.phase == 'over' and #kinds('result') == 0, 'told too early')
			ticks(200)
			assert(s.phase == 'final' and #kinds('result', 1) == 1 and #kinds('result', 2) == 1)
			local result = P.decode_result(kinds('result', 1)[1])
			assert(result.winner == 2 and result.rounds[1].score == 290 and result.rounds[1].seat == 2 and result.rounds[2].seat == 1)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Torches are put out and lit by holding F, lamps switched and smashed, and both are told the one truth")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step(); // the navmesh is there from the first frame
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match() night() -- what a light shows is judged against the black
			local light = d.world.light
			assert(#light.list == 22 and light.on == light.all and s.players.guard.lights == light.all)
			local torch, lamp = 3, 7 + 4 -- by the hall's west wall; the entry's lamp, its switch across the wall's end
			assert(light.list[torch].kind == 'torch' and light.list[lamp].kind == 'lamp')
			local at, plate = light.list[torch].position, light.list[lamp].switch_position
			local function lit(i, mask) return light:lit(i, mask) end

			-- Two seconds beside it, standing still; let go too soon and nothing has happened.
			put('guard', -12, -14) put('thief', at.x + 0.9, at.z, 0)
			ticks(100, 0, P.USE) ticks(1) ticks(100, 0, P.USE)
			assert(lit(torch) and last(2).working > 0 and last(1).working == 0 and s:pose('thief') == 'stashing')
			local from = s.players.thief.state.position
			ticks(20, 0, P.USE | P.FORWARD)
			assert(not lit(torch) and s.players.thief.state.position:distance(from) < 0.02, 'out, and he stood')
			ticks(2)
			assert(not lit(torch, last(2).lights) and heard('douse', 2) == 1 and heard('douse', 1) == 0)
			ticks(200, 0, P.USE) assert(not lit(torch), 'the thief lights nothing')
			-- The guard, who is not told till he comes, lights it again, as often as he likes; he puts nothing out.
			put('thief', 5, 14)
			assert(lit(torch, last(1).lights), 'he knows of it from three rooms away')
			put('guard', at.x + 0.9, at.z) ticks(14)
			assert(not lit(torch, last(1).lights), 'and not when he stands beside it')
			ticks(119, P.USE) assert(not lit(torch))
			ticks(3, P.USE) assert(lit(torch) and lit(torch, last(1).lights))
			ticks(200, P.USE) assert(lit(torch), 'the guard puts nothing out')

			-- The switch: a press each way, for both.
			put('guard', -18, -14) put('thief', plate.x, plate.z + 0.8)
			ticks(1, 0, P.USE) assert(not lit(lamp) and heard('switch', 2) == 1 and heard('switch', 1) == 0)
			ticks(60, 0, P.USE) assert(not lit(lamp), 'held is one press')
			put('thief', 20, -10) put('guard', plate.x, plate.z + 0.8) ticks(14)
			ticks(1, P.USE) assert(lit(lamp), 'the guard turns it on again')
			ticks(1) ticks(1, P.USE) assert(not lit(lamp), 'and off')
			put('guard', -18, -14) put('thief', plate.x, plate.z + 0.8) ticks(14)
			ticks(1, 0, P.USE) assert(lit(lamp), 'the thief turns it on')

			-- Smashed: heard through the walls, though not at the other end of the map, and dark for good.
			local bulb = light.list[lamp].position
			put('guard', -3, -1) put('thief', bulb.x, bulb.z + 1.1, 0)
			ticks(1, 0, P.STRIKE)
			assert(not lit(lamp) and s.broken == 1 << (lamp - 1))
			assert(heard('smash', 1) == 1 and heard('smash', 2) == 1)
			ticks(2) assert(last(2).broken == s.broken)
			put('guard', plate.x, plate.z + 0.8) ticks(14)
			assert(last(1).broken == s.broken)
			ticks(1, P.USE) ticks(1) assert(not lit(lamp), 'a smashed lamp comes on')
			-- A new round: all as it was.
			s:start_round()
			assert(light.on == light.all and s.broken == 0 and s.players.guard.lights == light.all and s.players.guard.broken == 0)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("The guard's lamp takes a hand: no sword till it stands, half a second and heard; it stands burning, and F takes it up")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match(3, true)
			local guard, thief = s.players.guard, s.players.thief
			assert(guard.state.hands.lamp and s.lamp.lit and s.lamp.fuel <= R.ticks(90) and s.lamp.fuel > R.ticks(90) - 10, 'full and lit at the start')
			face(1.2) ticks(8)
			-- A click with the lamp in his hand is no blow, and he stands while he sets it down.
			ticks(1, P.STRIKE)
			local from = guard.state.position
			ticks(28, P.FORWARD) assert(guard.state.hands.lamp and guard.state.position:distance(from) < 0.02, 'half a second, standing')
			ticks(3, P.FORWARD) assert(not guard.state.hands.lamp and guard.state.hands.at, 'it stands')
			assert(guard.blows == 0 and s.thief.wounds == 0 and heard('lampDown', 1) == 1 and heard('lampDown', 2) == 1, 'set down is heard, and wounds nobody')
			-- It goes on burning there, and lights the place.
			local at, fuel = guard.state.hands.at, s.lamp.fuel
			ticks(60)
			assert(s.lamp.lit and s.lamp.fuel == fuel - 60 and d.world.lamp.foot == at and guard.state.hands.at == at)
			-- The sword now, and no lamp from afar.
			face(1.2) ticks(1, P.STRIKE) ticks(60)
			assert(guard.blows == 1 and s.thief.wounds == 1)
			put('guard', at.x + 4, at.z) ticks(1, P.USE) ticks(1) assert(guard.state.hands.at == at, 'out of reach')
			put('guard', at.x + 0.6, at.z) ticks(1, P.USE)
			assert(guard.state.hands.lamp and not guard.state.hands.at and heard('lampUp', 2) == 1)
			ticks(20) face(1.2) ticks(1, P.STRIKE) ticks(20)
			assert(guard.blows == 1, 'the sword is out of reach again')
			-- Stunned with it in his hand: it comes to stand, burning, and he has to fetch it.
			s:start_round() s.phase = 'playing' s.frozen_until = 0
			guard, thief = s.players.guard, s.players.thief -- they have changed places
			face(-1.1) ticks(4) ticks(1, 0, P.STRIKE) ticks(40)
			assert(s:pose('guard') == 'stunned' and not guard.state.hands.lamp and guard.state.hands.at and s.lamp.lit)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("The guard's lamp burns its oil and only that, is put out and lit again, and is filled where there is oil")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match(3, true)
			local guard, thief = s.players.guard, s.players.thief
			put('guard', 0, 4) put('thief', 20, -10)
			-- G is at once; to light it takes the flint and two seconds. Out it burns nothing.
			ticks(1, P.LAMP) assert(not s.lamp.lit and heard('lampOut', 1) == 1)
			local fuel = s.lamp.fuel
			ticks(200, P.LAMP) assert(not s.lamp.lit and s.lamp.fuel == fuel, 'the press that put it out does not light it')
			ticks(1) ticks(110, P.LAMP) assert(not s.lamp.lit and last(1).working > 0)
			ticks(1) ticks(121, P.LAMP) assert(s.lamp.lit and heard('flint', 1) == 1, 'begun again, and two seconds')
			-- The last quarter of a minute dims; empty it is out, and no flint helps.
			s.lamp.fuel = R.ticks(R.lamp_low) ticks(1)
			local bright, dim = d.world.lamp.level, 1
			assert(bright > 0.5, bright)
			s.lamp.fuel = R.ticks(2)
			for i = 1, 60 do ticks(1) dim = math.min(dim, d.world.lamp.level) end
			assert(dim < 0.4 and dim > 0, dim)
			ticks(70) assert(not s.lamp.lit and s.lamp.fuel == 0 and d.world.lamp.level == 0 and heard('lampOut', 1) == 2)
			ticks(200, P.LAMP) assert(not s.lamp.lit, 'without oil')
			-- Oil: three places, none near what the thief is after; three seconds standing, heard, for him alone.
			assert(#d.world.fuel == 3)
			for _, place in ipairs(d.world.fuel) do
				for _, target in ipairs(d.world.targets) do assert(target.position:distance(place.position) > 8) end
				put('guard', place.position.x, place.position.z) ticks(1)
				s.lamp.fuel = 0
				ticks(170, P.USE) assert(s.lamp.fuel == 0 and guard.state.position:distance(vec3(place.position.x, 0, place.position.z)) < 0.15, 'he stood')
				ticks(1) assert(last(1).working == 0) ticks(182, P.USE)
				assert(s.lamp.fuel == R.ticks(90) and not s.lamp.lit, 'full, and still out')
			end
			assert(heard('pour', 1) >= 3)
			local place = d.world.fuel[1].position
			put('guard', 20, 10) put('thief', place.x, place.z) ticks(200, 0, P.USE)
			assert(thief.working == 0 and last(2).working == 0, 'the thief has no use for it')
			-- Nobody else is told how much is left.
			assert(last(1).lamp.fuel > 0.99 and (last(2).lamp == nil or last(2).lamp.fuel == nil))
			s:start_round() assert(s.lamp.lit and s.lamp.fuel == R.ticks(90) and s.players.guard.state.hands.lamp)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("The thief puts a standing lamp out by hand, not one that is held; he is told of it when he can see it or its light")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match(3, true) night()
			local guard, thief = s.players.guard, s.players.thief
			d.world.light:set(0)
			face(0.9, 180) ticks(130, 0, P.USE) assert(s.lamp.lit, 'out of his hand')
			face(3) ticks(1, P.STRIKE) ticks(31)
			local at = guard.state.hands.at
			put('guard', 20, -10) put('thief', at.x + 0.6, at.z) ticks(14)
			assert(last(2).lamp and not last(2).lamp.held and last(2).lamp.at == at and last(2).lamp.level > 0.9)
			ticks(110, 0, P.USE) assert(s.lamp.lit) ticks(14, 0, P.USE)
			assert(not s.lamp.lit and heard('douse', 2) == 1)
			-- The guard is not told that it is out till he sees it.
			ticks(30) assert(last(1).lamp.level > 0, 'he knows it in the dark, four rooms away')
			put('guard', at.x, at.z + 1.2) ticks(30) assert(last(1).lamp.level == 0)
			ticks(122, P.LAMP) assert(s.lamp.lit, 'lit where it stands')
			-- From behind walls the thief knows nothing of a lamp.
			ticks(20) put('thief', 20, -10) ticks(60) assert(last(2).lamp == nil, 'a lamp four rooms away')
			-- It shows him and it shows the guard.
			put('guard', at.x + 0.7, at.z) ticks(1, P.USE) assert(guard.state.hands.lamp)
			put('guard', 0, 4, 0) put('thief', 0, 2.2, 0) ticks(2)
			keep()
			return 'fine')") == "\"fine\"");
		const std::string shine = "return T.d.world.light:brightness(T.s.players.thief.state.position, 1.8, T.d.world.entities.thief) ";
		duel.Step();
		CHECK(duel.Lua("T.ticks(1) " + shine + "> 2") == "true"); // the lamp lights him
		duel.Lua("T.ticks(1, T.P.LAMP) T.ticks(1) return 1");
		duel.Step();
		CHECK(duel.Lua(shine + "< 1") == "true");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("The crossbow: water for flames alone, four bolts, two and a half seconds between them, and no wound")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match(3, true)
			local guard, thief, light = s.players.guard, s.players.thief, d.world.light
			local Aim = require('Scripts/Shared/ShoulderCamera')
			local function aim(at)
				for i = 1, 4 do
					local t = thief.state
					local from = Aim.aim(d.world.entities.thief, t.position, t.height, R.degrees(t.yaw), R.degrees(t.pitch), 0)
					local to = at - from
					t.yaw, t.pitch = R.units(math.deg(math.atan(-to.x, -to.z))), R.units(math.deg(math.asin(to.y / to:length())))
				end
			end
			put('guard', 20, -10)
			local torch = nil
			for i, one in ipairs(light.list) do if one.kind == 'torch' and d.world:room_at(one.position) == 'Courtyard' then torch = i end end
			local flame = light.list[torch].source:get_position()
			local from = nil -- where nothing is in the way
			for x = -8, 8 do
				for z = -6, 6 do
					local at = vec3(x, 1.6, z)
					local far = at:distance(flame)
					local hit = far > 4 and far < 6 and d.world:room_at(at) == 'Courtyard' and physics.raycast(at, (flame - at):normalized(), far - 0.3)
					if hit == nil then from = from or at end
				end
			end
			put('thief', from.x, from.z) ticks(1)
			-- A click without the crossbow up is no shot.
			aim(flame) ticks(1, 0, P.STRIKE) ticks(60) assert(thief.state.hands.bolts == 4)
			aim(flame) ticks(1, 0, P.AIM) ticks(1, 0, P.AIM | P.STRIKE)
			assert(thief.state.hands.bolts == 3 and light:lit(torch), 'it has yet to get there')
			ticks(20, 0, P.AIM) assert(not light:lit(torch) and s:pose('guard') == 'normal', 'out')
			assert(heard('shot', 2) == 0 and heard('splash', 2) == 0, 'his own he hears at once, by himself')
			-- Loading: a click too soon is lost.
			ticks(60, 0, P.AIM) ticks(1, 0, P.AIM | P.STRIKE) assert(thief.state.hands.bolts == 3)
			ticks(90, 0, P.AIM) ticks(1, 0, P.AIM | P.STRIKE) assert(thief.state.hands.bolts == 2)
			-- With it up he walks, whatever he presses, and has no blackjack.
			ticks(40)
			put('thief', 0, 4, 0) ticks(1)
			from = thief.state.position ticks(30, 0, P.AIM | P.FORWARD | P.RUN)
			local walked = thief.state.position:distance(from)
			put('thief', 0, 4, 0) from = thief.state.position ticks(30, 0, P.FORWARD)
			assert(math.abs(walked - thief.state.position:distance(from)) < 0.02, walked)
			-- An electric lamp does not mind.
			local bulb = nil
			for i, one in ipairs(light.list) do if one.switch then bulb = i break end end
			assert(bulb and #light:flames_by(light.list[bulb].source:get_position(), 0.5, d.world) == 0)
			for _, data in ipairs(kinds('snapshot', 1)) do assert(P.decode_snapshot(data).own.hands.bolts == nil, 'the guard counts his bolts') end
			-- On the guard it is wet and no more; his lamp goes out by it while the rule says so, and not otherwise.
			for _, wet in ipairs({ true, false }) do
				s:start_round() s.phase, s.frozen_until = 'playing', 0
				guard, thief = s.players.guard, s.players.thief -- they have changed places
				R.bolt_lamp = wet
				put('guard', 0, 4, 0) put('thief', 0, 0, 180) ticks(4)
				aim(d.world.lamp.at) ticks(1, 0, P.AIM) ticks(1, 0, P.AIM | P.STRIKE) ticks(20, 0, P.AIM)
				assert(s.lamp.lit == not wet and s:pose('guard') == 'normal' and guard.blows == 0, 'lamp, ' .. tostring(wet))
				ticks(150) aim(guard.state.position + vec3(-0.1, 1.2, 0)) ticks(1, 0, P.AIM) ticks(1, 0, P.AIM | P.STRIKE) ticks(20, 0, P.AIM)
				assert(s:pose('guard') == 'normal' and guard.effects.slow_until <= s.tick and thief.state.hands.bolts == 2, 'wet, and nothing else')
			end
			R.bolt_lamp = true
			-- The fourth is the last.
			ticks(160) ticks(1, 0, P.AIM | P.STRIKE) ticks(160) ticks(1, 0, P.AIM | P.STRIKE) ticks(160) ticks(1, 0, P.AIM | P.STRIKE)
			assert(thief.state.hands.bolts == 0)
			s:start_round() assert(s.players.thief.state.hands.bolts == 4)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Hands are predicted: at 120 ms the lamp is set down and the bolt shot at once, nothing is put right, and the other one sees it")
	{
		DemoProjectLoaded project;
		NetConditions conditions;
		conditions.PingMs = 120.0f;
		std::string error;
		Ref<NetSession> session = NetSession::Listen(NetSession::LocalAddress, 0, 4, error);
		REQUIRE_MESSAGE(session, error);
		DuelScene server(session, { { "round_time", 60.0 }, { "spawn_guard", std::string("0 4 0") }, { "spawn_thief", std::string("0 0 180") } });
		DuelScene guard(NetSession::Connect(NetSession::LocalAddress, session->GetPort(), conditions, error), BotValues("guard", "Dummy", 1.0));
		DuelScene thief(NetSession::Connect(NetSession::LocalAddress, session->GetPort(), conditions, error), BotValues("thief", "Dummy", 2.0));
		const std::string client = std::string(DuelLua) + "local c = d.client ";
		Clock::time_point next = Clock::now();
		auto frames = [&](int count) {
			for (int i = 0; i < count; i++)
			{
				server.Step();
				guard.Step();
				thief.Step();
				next += std::chrono::microseconds(16667);
				std::this_thread::sleep_until(next);
			}
		};
		for (DuelScene* one : { &guard, &thief })
			for (int i = 0; i < 900 && one->Lua(client + "return c.snapshot ~= nil and c.snapshot.phase == 'playing' and not c:is_frozen(c.seq)") != "true"; i++)
				frames(1);
		server.Lua(std::string(DuelLua) + "starved = d.server.players.guard.starved + d.server.players.thief.starved return true");
		guard.Lua(client + R"(
			local k, began, pressed, was = c.controls.source, c.seq, nil, c.state.hands
			corrected, slowest, seen = c.stats.corrections, 0, {}
			k.think = function(view)
				local t = c.seq - began
				k.held = {}
				if t == 10 or t == 120 then k.clicked = true end        -- sets it down
				if t == 70 then k.press('F') end                       -- takes it up
				if t == 170 then k.press('G') end                      -- puts it out where it stands
				if t == 10 or t == 120 or t == 70 or t == 170 then pressed, was = c.seq, c.state.hands end
				if pressed and c.state.hands ~= was then slowest, pressed = math.max(slowest, c.seq - pressed), nil end
				seen[#seen + 1] = c.state.hands.at and 'stands' or 'held'
			end
			return true)");
		thief.Lua(client + R"(
			local k, began, pressed = c.controls.source, c.seq, nil
			corrected, slowest = c.stats.corrections, 0
			k.think = function(view)
				local t = c.seq - began
				k.held, k.aims = {}, t > 20
				if t == 40 or t == 215 then k.clicked, pressed = true, c.seq end
				if pressed and c.state.hands.reload > 0 and c.seq - pressed < 30 then slowest, pressed = math.max(slowest, c.seq - pressed), nil end
			end
			return true)");
		frames(60);
		const std::string told = thief.Lua(client + "local l = c.snapshot.lamp return l and not l.held and l.level > 0.5 and l.fuel == nil and tostring(l.at) or 'not told'");
		CHECK(told == server.Lua(std::string(DuelLua) + "return tostring(d.server.players.guard.state.hands.at)"));
		CHECK(thief.Lua(std::string(DuelLua) + "return (d.falls or 0) > 0.2") == "true"); // his gauge glows by it
		frames(190);
		const int late = std::stoi(server.Lua(std::string(DuelLua) + "return d.server.players.guard.starved + d.server.players.thief.starved - starved"));
		const int corrections = std::stoi(guard.Lua(client + "return c.stats.corrections - corrected")) + std::stoi(thief.Lua(client + "return c.stats.corrections - corrected"));
		MESSAGE(late << " inputs late, " << corrections << " corrections; the hands answered in " << guard.Lua("return slowest") << " and " << thief.Lua("return slowest") << " ticks");
		CHECK(corrections <= late);
		CHECK(guard.Lua("return slowest <= 2") == "true");
		CHECK(thief.Lua("return slowest <= 2") == "true");
		CHECK(guard.Lua(client + "return c.state.hands.at ~= nil and c.snapshot.lamp.level == 0 and c.snapshot.lamp.fuel > 0.9") == "true");
		CHECK(thief.Lua(client + "return c.state.hands.bolts == 2 and c.snapshot.private.bolts == nil and c.snapshot.own.hands.bolts == 2") == "true");
		CHECK(thief.Lua(client + "return c.snapshot.lamp == nil or c.snapshot.lamp.level == 0") == "true");
		CHECK(server.Errors() == "");
		CHECK(guard.Errors() == "");
		CHECK(thief.Errors() == "");
	}

	TEST_CASE("Locks: a locked door is found by trying it, and four seconds of picking open it, begun again when he lets go, and heard near by")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local Doors, D = require('Scripts/Pvp/Doors'), d.world.doors
			match(3, nil, 6)
			local guard, thief, door = s.players.guard, s.players.thief, D.list[2] -- between the hall and the courtyard
			local function at(role, out) put(role, door.centre.x + door.facing.x * out, door.centre.z + door.facing.z * out) end
			assert(s.locks == 63 and guard.locks == 63 and thief.locks == 0, 'only the guard knows')
			at('thief', 1) put('guard', 20, 10) ticks(8)
			assert(last(2).own.locks == 0, 'standing by it tells him nothing')
			-- Tried: it stays shut, it is heard, and he knows. Held on, that press does no more.
			ticks(300, 0, P.USE)
			assert(s.doors == D.all_shut and s.locks == 63 and thief.locks == 2 and thief.working == 0 and heard('locked', 2) == 1 and heard('doorOpen', 2) == 0)
			assert(last(2).own.locks == 2 and last(1).own.locks == 63)
			-- Held again he picks it, standing, whatever else he presses; let go of, it is begun again.
			ticks(1) local from = thief.state.position
			ticks(230, 0, P.USE | P.FORWARD) assert(thief.working > 200 and thief.state.position:distance(from) < 0.02 and s.locks == 63 and last(2).working > 200)
			assert(heard('pick', 2) == 5, heard('pick', 2))
			ticks(1) ticks(1) assert(thief.working == 0)
			ticks(230, 0, P.USE) assert(s.locks == 63)
			assert(s:pose('thief') == 'stashing', 'whoever sees him sees him at it')
			ticks(12, 0, P.USE)
			assert(s.locks == 61 and thief.locks == 0 and heard('key', 2) == 1 and heard('doorOpen', 2) == 1, 'the last pin opens it')
			local swing, target = Doors.at(s.doors, 2) assert(target == -1, 'away from him')
			-- Nobody far away hears any of it, and the guard is not told: it is still locked for him.
			assert(heard('pick', 1) == 0 and heard('locked', 1) == 0 and heard('key', 1) == 0 and guard.locks == 63 and last(1).own.locks == 63)
			-- Shut, it is not locked again: that is the trace.
			ticks(60) ticks(1, 0, P.USE) ticks(60) assert(s.doors == D.all_shut and s.locks == 61)
			ticks(1, 0, P.USE) ticks(40) assert(Doors.at(s.doors, 2) ~= 0, 'and opens at once')

			-- Near by the guard hears the pick through the door, and a wound or the guard's opening it ends the picking.
			match(3, nil, 6) guard, thief = s.players.guard, s.players.thief
			at('thief', 0.7) at('guard', -0.9) thief.locks = 2 ticks(1)
			ticks(100, 0, P.USE) assert(heard('pick', 1) == 2, heard('pick', 1))
			s:apply_sword(guard, thief, nil) assert(thief.working == 0) guard.effects.stop_until = 0 ticks(1, 0, P.USE) assert(thief.working == 1, 'a wound: from the beginning')
			ticks(1, P.USE, P.USE) ticks(1, 0, P.USE) assert(guard.state.turn and heard('key', 2) == 1, 'he hears the key')
			ticks(32, 0, P.USE) assert(Doors.at(s.doors, 2) ~= 0 and thief.working == 0 and s.locks == 61 and thief.locks == 0)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Locks: the guard's key takes half a second either way, is heard, and finds no bolt where the thief has been")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local Doors, D = require('Scripts/Pvp/Doors'), d.world.doors
			match(3, true, 6)
			local guard, thief, door = s.players.guard, s.players.thief, D.list[2]
			local function at(role, out) put(role, door.centre.x + door.facing.x * out, door.centre.z + door.facing.z * out) end
			at('guard', 1) put('thief', 20, 10) ticks(2)
			-- F: unlocked and open, standing and without a blow meanwhile.
			local from = guard.state.position
			ticks(1, P.USE) assert(guard.state.turn and heard('key', 1) == 1 and last(1).own.turn)
			ticks(28, P.USE | P.FORWARD | P.STRIKE) assert(guard.state.position:distance(from) < 0.02 and s.doors == D.all_shut and guard.state.hands.lay == 0)
			ticks(4, P.USE) assert(s.locks == 61 and guard.locks == 61 and Doors.at(s.doors, 2) ~= 0 and not guard.state.turn and guard.state.hands.lamp, 'lamp in hand')
			assert(heard('key', 2) == 0, 'far away nobody hears it')
			-- R at an open door is nothing; shut, it locks it, and unlocks it again.
			ticks(60) ticks(1, P.KEY) assert(not guard.state.turn)
			ticks(1, P.USE) ticks(60) assert(s.doors == D.all_shut)
			ticks(1, P.KEY) ticks(28, P.KEY) assert(s.locks == 61) ticks(3, P.KEY) assert(s.locks == 63 and guard.locks == 63 and s.doors == D.all_shut)
			ticks(100, P.KEY) assert(s.locks == 63 and not guard.state.turn, 'a press is one turn')
			ticks(1) ticks(1, P.KEY) ticks(40) assert(s.locks == 61)
			ticks(1, P.USE) ticks(3) assert(Doors.at(s.doors, 2) ~= 0, 'an unlocked one opens at once')
			ticks(60) ticks(1, P.USE) ticks(60)
			-- Picked meanwhile: his key finds no bolt, it sounds so, and now he knows.
			s.locks, guard.locks = 61, 63
			ticks(1, P.KEY) assert(heard('keyLoose', 1) == 1) ticks(40) assert(s.locks == 61 and guard.locks == 61)
			-- Out of his senses he lets the key be.
			guard.locks, s.locks = 63, 63 ticks(1)
			ticks(1, P.USE) ticks(5) guard.effects.stun_until = s.tick + 60 ticks(1) assert(not guard.state.turn) ticks(50) assert(s.locks == 63)
			-- The thief has no key.
			match(3, nil, 0) at('thief', 1) put('guard', 20, 10) ticks(2) ticks(60, 0, P.KEY) assert(s.locks == 0)
			-- A door the thief knew to be locked, unlocked since: he finds that out with the next press. One he sees open is not locked.
			s.players.thief.locks = 2 ticks(1, 0, P.USE) ticks(3) assert(Doors.at(s.doors, 2) ~= 0 and s.players.thief.locks == 0)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Locks: as many as the rule says, drawn for the match and the same in both rounds, and the thief is told of none")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local drawn = {}
			for i = 1, 40 do
				match(3, nil, 3)
				local first = s.locks
				assert(P.count(first, 6) == 3)
				drawn[first] = true
				s.locks = 0
				local seat = s.players.thief.seat
				s:start_round()
				assert(s.locks == first and s.players.guard.locks == first and s.players.thief.locks == 0 and s.players.thief.seat ~= seat)
			end
			local count = 0
			for _ in pairs(drawn) do count = count + 1 end
			assert(count > 8, 'always the same ones')
			-- To the byte: the thief is told the same whichever doors are locked, wherever he stands.
			match(3, nil, 3) put('guard', -20, -14) ticks(8)
			for i, door in ipairs(d.world.doors.list) do
				put('thief', door.centre.x + door.facing.x, door.centre.z + door.facing.z)
				local told = {}
				for _, locks in ipairs({ 0, 63, 21 }) do
					s.locks = locks
					s.players.thief.ack = 7
					local was, tick = sent, s.tick
					sent = {} s:send_snapshots()
					told[#told + 1] = kinds('snapshot', 2)[1]
					sent = was
				end
				assert(told[1] == told[2] and told[2] == told[3], 'door ' .. i)
			end
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Locks: whichever doors the guard locks, every target, stash and exit keeps a way without a door")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		const std::string ways = duel.Lua(std::string(BoutLua) + R"(
			match()
			local W, D = d.world, d.world.doors
			-- The doorways between the rooms, by the scene: open ones have nothing in them with every leaf shut.
			D:pose(D.all_shut)
			local open, doors = {}, {}
			for _, doorway in ipairs(W.doorways) do
				local middle, across = vec3(doorway.position.x, 1.2, doorway.position.z), doorway.entity:forward()
				local a, b = W:room_of(middle + across), W:room_of(middle - across)
				assert(a ~= b, 'a doorway leads from a room to itself')
				local number = nil
				for i, door in ipairs(D.list) do if vec3(door.centre.x, 1.2, door.centre.z):distance(middle) < 0.5 then number = i end end
				assert(W:clear(middle + across * 0.5, middle - across * 0.5) == (number == nil), 'a doorway is not what it seems: ' .. tostring(middle) .. ' door ' .. tostring(number))
				if number then doors[number] = { a, b } else open[#open + 1] = { a, b } end
			end
			assert(#doors == P.DOORS, #doors)
			local places = { W:room_of(W.spawns.thief.position), W:room_of(W.spawns.guard.position) }
			for _, list in ipairs({ W.targets, W.stashes, W.exits, W.spots }) do for _, place in ipairs(list) do places[#places + 1] = W:room_of(place.position) end end
			local function reached(from, ways)
				local seen, again = { [from] = true }, true
				while again do
					again = false
					for _, w in ipairs(ways) do
						if (seen[w[1]] or seen[w[2]]) and not (seen[w[1]] and seen[w[2]]) then seen[w[1]], seen[w[2]], again = true, true, true end
					end
				end
				return seen
			end
			local sets = 0
			for locked = 0, 63 do
				local ways = {}
				for _, w in ipairs(open) do ways[#ways + 1] = w end
				for i, w in ipairs(doors) do if locked & 1 << (i - 1) == 0 then ways[#ways + 1] = w end end
				local seen = reached(places[1], ways)
				for _, room in ipairs(places) do assert(seen[room], 'room ' .. room .. ' is cut off by the locks ' .. locked) end
				sets = sets + 1
			end
			-- How many ways in each target's room has with everything locked, and with nothing.
			local told = {}
			for i, target in ipairs(W.targets) do
				local room, without, with = W:room_of(target.position), 0, 0
				for _, w in ipairs(open) do if w[1] == room or w[2] == room then without = without + 1 end end
				for _, w in ipairs(doors) do if w[1] == room or w[2] == room then with = with + 1 end end
				told[i] = string.format('target %d: %d open, %d with a door', i, without, with)
			end
			return sets .. ' sets; ' .. table.concat(told, '; '))");
		MESSAGE(ways);
		CHECK(ways.find("64 sets") != std::string::npos);
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("The house: loops, three ways to everything worth stealing, whatever is locked, and nobody watches two at once")
	{
		DemoProjectLoaded project;
		DuelScene duel(nullptr, {}, "Scenes/DuelHouse.pscene");
		duel.Step();
		const std::string told = duel.Lua(std::string(BoutLua) + R"(
			local W, D, floor = d.world, d.world.doors, require('Scripts/Pvp/Bots/Keys').floor
			assert(P.DOORS == 18 and #W.light.list == 24 and #W.spots == 60 and #W.fuel == 3 and #W.exits == 2)
			-- The ways between the rooms: what has nothing in it with every leaf shut, and the doors. Two in the walls the thief alone uses.
			D:pose(D.all_shut)
			local open, doors, rooms = {}, {}, {}
			for _, doorway in ipairs(W.doorways) do
				local middle, across = vec3(doorway.position.x, 1.2, doorway.position.z), doorway.entity:forward()
				local a, b = W:room_of(middle + across), W:room_of(middle - across)
				assert(a ~= b, 'a doorway leads from a room to itself: ' .. tostring(middle))
				local number = nil
				for i, door in ipairs(D.list) do if vec3(door.centre.x, 1.2, door.centre.z):distance(middle) < 0.5 then number = i end end
				assert(W:clear(middle + across * 0.5, middle - across * 0.5) == (number == nil), 'not what it seems: ' .. tostring(middle))
				if number then doors[number] = { a, b } else open[#open + 1] = { a, b } end
				for _, room in ipairs({ a, b }) do rooms[room] = (rooms[room] or 0) + 1 end
			end
			assert(#doors == P.DOORS, #doors)
			for i, room in ipairs(W.rooms) do assert((rooms[i] or 0) >= 2, room.name .. ' is a trap') end
			local climbs = {}
			for _, at in ipairs({ vec3(-5, 1.7, -16), vec3(8, 1.7, -16), vec3(22, 1.7, -12), vec3(22, 1.7, 0), vec3(22, 1.7, 12), vec3(-22, 0.6, 10) }) do
				local across = math.abs(at.x) > 21 and vec3(1, 0, 0) or vec3(0, 0, 1)
				assert(W:clear(at + across * 0.6, at - across * 0.6), 'no hole in the wall at ' .. tostring(at))
				climbs[#climbs + 1] = { W:room_of(at + across), W:room_of(at - across) }
			end
			local function ways(room, lists)
				local count = 0
				for _, list in ipairs(lists) do for _, w in ipairs(list) do if w[1] == room or w[2] == room then count = count + 1 end end end
				return count
			end
			for i, target in ipairs(W.targets) do
				local room = W:room_of(target.position)
				assert(ways(room, { open, doors, climbs }) >= 3, W.rooms[room].name .. ' has too few ways in')
				assert(ways(room, { climbs }) >= 1, 'locks can seal the ' .. W.rooms[room].name)
			end
			-- From the garden nobody sees two of the three, with every door open.
			D:pose(string.char(D.all_shut:byte(1) * 2 - 1):rep(#D.list))
			local most = 0
			for x = -45, 45, 1.5 do for z = -31, 31, 1.5 do
				if W.rooms[W:room_of(vec3(x, 0, z))].name == 'Garden' then
					local seen = 0
					for _, target in ipairs(W.targets) do if W:clear(vec3(x, 1.6, z), target.position + vec3(0, 0.3, 0), target.entity) then seen = seen + 1 end end
					most = math.max(most, seen)
				end
			end end
			assert(most <= 1, 'two targets from one place')
			D:pose(D.all_shut)
			-- How far it is: the guard is everywhere in time, the stashes are not beside what goes into them.
			local across = nav.distance(vec3(-34, 0, -4), vec3(34, 0, 6.5)) / (R.sprint_speed * R.guard_factor)
			assert(across > 10 and across < 22, 'the guard crosses the map in ' .. across)
			local least = math.huge
			for _, stash in ipairs(W.stashes) do for _, target in ipairs(W.targets) do
				least = math.min(least, nav.distance(floor(stash.position), floor(target.position)) / R.run_speed)
			end end
			assert(least >= 10, 'a stash is ' .. least .. ' s from a target')
			-- The two exits: far from the stashes, never seen both from one place, and not one of them the nearest to every target (by the windows too).
			local Keys, nearest, told_exits = require('Scripts/Pvp/Bots/Keys'), {}, {}
			for i, exit in ipairs(W.exits) do
				for k, stash in ipairs(W.stashes) do
					local far = nav.distance(floor(stash.position), floor(exit.position)) / R.run_speed
					assert(far >= 10, 'stash ' .. k .. ' is ' .. far .. ' s from exit ' .. i)
				end
			end
			for i, target in ipairs(W.targets) do
				local a, b = Keys.distance(W, floor(target.position), floor(W.exits[1].position)), Keys.distance(W, floor(target.position), floor(W.exits[2].position))
				nearest[a < b and 1 or 2] = true
				told_exits[i] = string.format('%.0f/%.0f', a, b)
			end
			assert(nearest[1] and nearest[2], 'one exit is the nearest to everything: ' .. table.concat(told_exits, ' '))
			for x = -45, 45, 1.5 do for z = -31, 31, 1.5 do
				local eye = vec3(x, 1.6, z)
				assert(not (W:clear(eye, W.exits[1].position + vec3(0, 1.2, 0)) and W:clear(eye, W.exits[2].position + vec3(0, 1.2, 0))), 'both exits from ' .. tostring(eye))
			end end
			-- The thief's bot leaves by the nearest, unless he knows the guard to be there.
			local Burglar, bed = require('Scripts/Pvp/Bots/Burglar'), floor(W.targets[2].position)
			assert(Burglar.exit(W, bed, nil) == W.exits[1] and Burglar.exit(W, floor(W.targets[3].position), nil) == W.exits[2])
			assert(Burglar.exit(W, bed, floor(W.exits[1].position)) == W.exits[2] and Burglar.exit(W, bed, floor(W.exits[2].position)) == W.exits[1])
			told_exits = 'to the exits ' .. table.concat(told_exits, ' ')
			local stands = W.spawns.guard.position
			for name, list in pairs({ target = W.targets, stash = W.stashes, exit = W.exits, loot = W.spots, fuel = W.fuel }) do
				for i, place in ipairs(list) do
					local there = floor(place.position)
					assert(nav.distance(stands, there), name .. i .. ' cannot be walked to')
					assert(vec3(there.x - place.position.x, 0, there.z - place.position.z):length() < R.use_reach - 0.3 and W:reaches(there, place), name .. i .. ' cannot be reached: ' .. tostring(place.position))
				end
			end
			-- How much of the ways between all of these is dark.
			local dark, low, all, inside, lit_inside = 0, 0, 0, 0, 0
			local ends = {}
			for _, list in ipairs({ W.targets, W.stashes, W.exits }) do for _, place in ipairs(list) do ends[#ends + 1] = floor(place.position) end end
			for i, a in ipairs(ends) do for k = i + 1, #ends do
				local at = a
				for _, point in ipairs(nav.path(a, ends[k]).points) do
					local far = at:distance(point)
					for s = 0, far, 1.0 do
						local here = at + (point - at) * (s / math.max(far, 0.01))
						local black = W.light:brightness(vec3(here.x, 0, here.z), R.stand_height, W.entities.thief) < 1
						all, dark = all + 1, dark + (black and 1 or 0)
						low = low + (W.light:brightness(vec3(here.x, 0, here.z), R.crouch_height, W.entities.thief) < 1 and 1 or 0)
						if W.rooms[W:room_of(here)].name ~= 'Garden' then inside, lit_inside = inside + 1, lit_inside + (black and 0 or 1) end
					end
					at = point
				end
			end end
			local share = dark / all
			assert(share > 0.38 and share < 0.6, 'dark: ' .. share)
			return told_exits .. string.format(', across in %.1f s, nearest stash %.1f s, dark %.0f%% of the ways (crouched %.0f%%), indoors %.0f%%', across, least, share * 100, low / all * 100, 100 - 100 * lit_inside / inside))");
		MESSAGE(told);
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("The house: the bots climb through its windows, both ways, when that is shorter")
	{
		DemoProjectLoaded project;
		DuelScene duel(nullptr, {}, "Scenes/DuelHouse.pscene");
		duel.Step();
		const std::string told = duel.Lua(std::string(BoutLua) + R"(
			local Keys, W = require('Scripts/Pvp/Bots/Keys'), d.world
			local Controls = require('Scripts/Pvp/Controls')
			assert(#W.casements == 5, #W.casements)
			local out = {}
			local function walk(role, seed, from, to, most)
				match(3, nil, nil) s.loot = {}
				put('guard', -40, -28, 0) put('thief', -40, 28, 0)
				put(role, from.x, from.z, 70 * seed)
				local keys = Keys.new(seed)
				local controls = Controls.new(keys)
				for i = 1, most do
					local p = s.players[role]
					keys.walk({ role = role, own = p.state, doors = p.doors, knows = s:knows(p), phase = 'playing', tick = i, pause = p.pause, lights = p.lights, broken = p.broken,
						heard = {}, world = W, private = role == 'thief' and s.thief or nil, gone = s.gone, loot = s.loot, time_left = s.time_left }, to, 'run')
					controls:frame()
					p.state.yaw = R.units(R.degrees(p.state.yaw) - keys.mouse_delta() * 0.12) % R.UNITS
					local buttons = controls:take()
					ticks(1, role == 'guard' and buttons or 0, role == 'thief' and buttons or 0)
					if p.state.position:distance(to) < 0.6 then return i end
				end
				error(role .. ' ' .. tostring(from) .. ' to ' .. tostring(to) .. ' is at ' .. tostring(s.players[role].state.position))
			end
			for n, window in ipairs(W.casements) do
				local across = Keys.flat(window.entity:forward())
				for side = -1, 1, 2 do
					local from, to = nav.closest_point(window.position + across * (2.2 * side), 2), nav.closest_point(window.position - across * (2.2 * side), 2)
					assert(Keys.distance(W, from, to) < 12 and nav.distance(from, to) > 15, 'window ' .. n)
					for _, role in ipairs({ 'guard', 'thief' }) do out[#out + 1] = walk(role, n, from, to, 400) end
				end
			end
			-- From the office to the stash in the north-east: by its window, not round the whole house.
			local office, stash = Keys.floor(W.targets[3].position), Keys.floor(W.stashes[2].position)
			local foot, far = nav.distance(office, stash), Keys.distance(W, office, stash)
			assert(far < foot / 2, far .. ' of ' .. foot)
			out[#out + 1] = string.format('%.0f m instead of %.0f: %d', far, foot, walk('thief', 3, office, stash, 1500))
			return table.concat(out, ' '))");
		MESSAGE(told);
		CHECK(told.find(" m instead of ") != std::string::npos);
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("The house: the thief climbs in by a window and creeps through the duct, where the guard does not fit")
	{
		DemoProjectLoaded project;
		DuelScene duel(nullptr, {}, "Scenes/DuelHouse.pscene");
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local W = d.world
			W.doors:pose(W.doors.all_shut)
			local function go(role, x, z, yaw, buttons, n, jumps)
				local state, entity = Move.spawn(vec3(x, 0, z), yaw), W.entities[role]
				entity:set_position(vec3(x, 0, z))
				if buttons & P.CROUCH ~= 0 then for _ = 1, 40 do state = Move.step(entity, role, state, { buttons = P.CROUCH, yaw = state.yaw, pitch = 0 }, { speed = 1 }) end end
				local most = 0
				for i = 1, n do
					local was = state.position
					state = Move.step(entity, role, state, { buttons = buttons | (jumps and i % 30 == 20 and P.JUMP or 0), yaw = state.yaw, pitch = 0 }, { speed = 1 })
					if Move.in_duct(was, 0) then most = math.max(most, vec3(state.position.x - was.x, 0, state.position.z - was.z):length() * 60) end
				end
				return W.rooms[W:room_of(state.position)].name, state, most
			end
			W.entities.guard:set_position(vec3(40, 0, 25)) W.entities.thief:set_position(vec3(40, 0, 20))
			for _, window in ipairs({ { -5, -18, 180, 'Dining room' }, { 8, -18, 180, 'Library' }, { 24, -12, 90, 'Office' }, { 24, 0, 90, 'Wardrobe' }, { 24, 12, 90, 'Bedroom' } }) do
				for _, role in ipairs({ 'thief', 'guard' }) do
					local room, state = go(role, window[1], window[2], window[3], P.FORWARD | P.RUN, 100, true)
					assert(room == window[4], role .. ' wanted into the ' .. window[4] .. ' and is at ' .. tostring(state.position))
					W.entities[role]:set_position(vec3(40, 0, role == 'guard' and 25 or 20))
				end
			end
			-- West of the duct, facing east.
			local room, state, fast = go('thief', -26.5, 10, -90, P.FORWARD | P.CROUCH, 700)
			assert(room == 'Vault' and Move.is_crouched(state), 'the thief stuck in the duct: ' .. tostring(state.position))
			assert(not Move.in_duct(state.position, 0) and fast > 0 and fast < R.crouch_speed * 0.6, tostring(state.position) .. ' ' .. fast)
			W.entities.thief:set_position(vec3(40, 0, 20))
			room, state = go('thief', -26.5, 10, -90, P.FORWARD, 200)
			assert(room == 'Garden', 'he walked in upright')
			W.entities.thief:set_position(vec3(40, 0, 20))
			room, state = go('guard', -26.5, 10, -90, P.FORWARD | P.CROUCH, 400)
			assert(room == 'Garden' and not Move.in_duct(state.position, 0), 'the guard is in the duct: ' .. tostring(state.position))
			W.entities.guard:set_position(vec3(40, 0, 25))
			room, state = go('guard', -20, 10, 90, P.FORWARD | P.CROUCH, 400)
			assert(room == 'Vault', 'the guard left by the duct')
			-- Small loot: so much in each part of the map, 400 in all, other places each time; and half of the doors locked.
			match(3, nil, nil)
			local first = nil
			for _ = 1, 20 do
				local parts, sum, key = { 0, 0, 0 }, 0, {}
				s:start_round()
				for _, thing in ipairs(s.loot) do
					local part = thing.spot <= 24 and 1 or thing.spot <= 48 and 2 or 3
					parts[part], sum = parts[part] + 1, sum + thing.value
					key[#key + 1] = thing.spot
				end
				assert(parts[1] == 8 and parts[2] == 8 and parts[3] == 4 and sum == 400, table.concat(parts, ' ') .. ' ' .. sum)
				assert(table.concat(key, ' ') ~= first)
				first = first or table.concat(key, ' ')
			end
			game.set('locks', nil)
			s.round = 0 s.locked_first = 0 s:start_round()
			assert(P.count(s.locks, 32) == 9, P.count(s.locks, 32))
			-- Beside the boiler soft steps are not heard, loud ones are.
			local hum = W.hum[1].position
			s.players.guard.state.position = vec3(hum.x + 3, 0, hum.z) W.entities.guard:set_position(s.players.guard.state.position)
			s.tick, sent = s.tick + 1000, {}
			s:sound('stepStone', vec3(hum.x + 3.5, 0.1, hum.z + 2), 'thief', 2) assert(#kinds('sound', s.players.guard.peer) == 0, 'heard over the boiler')
			s:sound('stepStone', vec3(hum.x + 3.5, 0.1, hum.z + 2), 'thief', 6) assert(#kinds('sound', s.players.guard.peer) == 1)
			return true)") == "true");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Locks are predicted: the key turns at once at 60 and 120 ms, nothing is put right, and a locked door never moves on the thief's screen")
	{
		float ping = 60.0f;
		SUBCASE("60 ms") {}
		SUBCASE("120 ms") { ping = 120.0f; }
		DemoProjectLoaded project;
		NetConditions conditions;
		conditions.PingMs = ping;
		std::string error;
		Ref<NetSession> session = NetSession::Listen(NetSession::LocalAddress, 0, 4, error);
		REQUIRE_MESSAGE(session, error);
		DuelScene server(session, { { "round_time", 120.0 }, { "locks", 6.0 } });
		DuelScene guard(NetSession::Connect(NetSession::LocalAddress, session->GetPort(), conditions, error), BotValues("guard", "Dummy", 1.0));
		DuelScene thief(NetSession::Connect(NetSession::LocalAddress, session->GetPort(), conditions, error), BotValues("thief", "Dummy", 2.0));
		const std::string client = std::string(DuelLua) + "local c = d.client ";
		Clock::time_point next = Clock::now();
		auto frame = [&] {
			server.Step();
			guard.Step();
			thief.Step();
			next += std::chrono::microseconds(16667);
			std::this_thread::sleep_until(next);
		};
		for (int i = 0; i < 900 && guard.Lua(client + "return c.snapshot ~= nil and c.snapshot.phase == 'playing' and not c:is_frozen(c.seq)") != "true"; i++)
			frame();
		for (DuelScene* one : { &guard, &thief })
			one->Lua(client + "local k = c.controls.source k.think = function() k.stand() end return true");
		server.Lua(std::string(DuelLua) + R"(
			local Move, D = require('Scripts/Pvp/Move'), d.world.doors.list
			d.server.players.guard.state = Move.spawn(D[2].centre + vec3(0, 0, 1.2), 0)
			d.server.players.thief.state = Move.spawn(D[4].centre + vec3(0, 0, 1.0), 0)
			return true)");
		for (int i = 0; i < 90; i++)
			frame();
		const char* begin = "c.yaw, c.pitch, corrected, began = 0, -10, c.stats.corrections, c.seq local k = c.controls.source local Doors = require('Scripts/Pvp/Doors') ";
		// Unlocks and opens, goes through and back, shuts, locks, unlocks, locks; running into the leaf and pressing on all the while.
		guard.Lua(client + begin + R"(
			slowest, turns = 0, 0
			k.think = function(view)
				local t = c.seq - began
				k.held = {}
				if t == 5 or t == 190 then k.press('F') end
				if t == 250 or t == 300 or t == 350 then k.press('R') end
				if t == 5 or t == 250 or t == 300 or t == 350 then pressed = c.seq end
				if pressed and view.own.turn then slowest, pressed, turns = math.max(slowest, c.seq - pressed), nil, turns + 1 end
				if t > 8 and t < 95 then k.held.W = true elseif t > 110 and t < 175 then k.held.S = true elseif t > 252 and t < 270 then k.held.D = true end
			end
			return true)");
		// Tries the door, picks it, runs at it meanwhile, goes through, comes back, shuts it and opens it again.
		thief.Lua(client + begin + R"(
			moved, opened, asked = 0, nil, nil
			k.think = function(view)
				local t = c.seq - began
				k.held = {}
				if t == 5 then k.press('F') end
				if t > 30 and not opened then k.held.F, k.held.W = true, t > 60 end
				if t < 200 and view.doors:byte(4) ~= d.world.doors.all_shut:byte(4) then moved = moved + 1 end
				if t > 200 and not opened and view.doors:byte(4) ~= d.world.doors.all_shut:byte(4) then opened = t end
				if opened then
					local u = t - opened
					if u > 45 and u < 100 then k.held.W = true elseif u > 110 and u < 180 then k.held.S = true end
					if u == 190 then k.press('F') end
					if u == 260 then k.press('F') asked = c.seq end
					if asked and not waited and view.doors:byte(4) ~= d.world.doors.all_shut:byte(4) then waited = c.seq - asked end
				end
			end
			return true)");
		server.Lua(std::string(DuelLua) + "starved = { guard = d.server.players.guard.starved, thief = d.server.players.thief.starved } return true");
		for (int i = 0; i < 660; i++)
			frame();
		const std::string guardWrong = guard.Lua(client + "return c.stats.corrections - corrected"), thiefWrong = thief.Lua(client + "return c.stats.corrections - corrected");
		const int guardLate = std::stoi(server.Lua(std::string(DuelLua) + "return d.server.players.guard.starved - starved.guard"));
		const int thiefLate = std::stoi(server.Lua(std::string(DuelLua) + "return d.server.players.thief.starved - starved.thief"));
		MESSAGE(ping << " ms: the guard " << guardWrong << " corrections (" << guardLate << " inputs late), his key turns " << guard.Lua(client + "return slowest")
					 << " ticks after the press; the thief " << thiefWrong << " corrections (" << thiefLate << " late), largest " << thief.Lua(client + "return c.stats.max_error")
					 << " m, picked after " << thief.Lua(client + "return tostring(opened)") << " ticks, an unlocked door answers after "
					 << thief.Lua(client + "return tostring(waited)") << " ticks");
		CHECK(std::stoi(guardWrong) <= guardLate);
		CHECK(guard.Lua(client + "return turns == 4 and slowest <= 1") == "true");
		CHECK(std::stoi(thiefWrong) <= thiefLate + 3); // when the picking ends and when a door opens is the server's word
		CHECK(thief.Lua(client + "return c.stats.max_error < 0.5") == "true");
		CHECK(thief.Lua(client + "return moved == 0 and opened ~= nil and waited ~= nil and waited > 1 and waited <= 14") == "true");
		CHECK(server.Lua(std::string(DuelLua) + "return d.server.locks & 2 ~= 0 and d.server.locks & 8 == 0") == "true");
		CHECK(guard.Lua(client + "return c.state.locks == 63") == "true"); // he is not told that the thief has picked one
		CHECK(server.Errors() == "");
		CHECK(guard.Errors() == "");
		CHECK(thief.Errors() == "");
	}

	TEST_CASE("Controls: a click while aiming shoots, even when both buttons are up again before the tick")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(R"(
			local P, left, right = require('Scripts/Pvp/Protocol'), false, false
			local function up() return false end
			local controls = require('Scripts/Pvp/Controls').new({ key = up, key_pressed = up, mouse_pressed = function() return left end, mouse_button = function() return right end })
			left, right = true, true controls:frame()
			left, right = false, false controls:frame()
			assert(controls:take() == P.STRIKE | P.AIM, 'the aim is lost')
			assert(controls:take() == 0, 'it stays')
			left = true controls:frame()
			left = false controls:frame()
			assert(controls:take() == P.STRIKE, 'a blow is not a shot')
			right = true controls:frame()
			assert(controls:take() == P.AIM)
			return true)") == "true");
	}

	TEST_CASE("Locks: the bots unlock, pick, go round and lock again")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local Doors, Keys, D = require('Scripts/Pvp/Doors'), require('Scripts/Pvp/Bots/Keys'), d.world.doors
			local Controls = require('Scripts/Pvp/Controls')
			local function walk(role, keys, to, pace, most, done)
				local controls = Controls.new(keys)
				for i = 1, most do
					local p = s.players[role]
					local view = { role = role, own = p.state, doors = p.doors, knows = s:knows(p), phase = 'playing', tick = i, pause = p.pause, lights = p.lights, broken = p.broken,
						heard = {}, world = d.world, private = role == 'thief' and s.thief or nil, gone = s.gone, loot = s.loot, time_left = s.time_left }
					p.state.spent = p.spent -- as the client's state says it
					keys.walk(view, to, pace)
					controls:frame()
					local dx = keys.mouse_delta()
					p.state.yaw = R.units(R.degrees(p.state.yaw) - dx * 0.12) % R.UNITS
					local buttons = controls:take()
					ticks(1, role == 'guard' and buttons or 0, role == 'thief' and buttons or 0)
					if p.state.position:distance(to) < 0.6 and (not done or done()) then return i end
				end
				return nil
			end
			for i, door in ipairs(D.list) do
				for _, side in ipairs({ 1, -1 }) do
					-- Each through every locked door, when that is the short way.
					for _, role in ipairs({ 'guard', 'thief' }) do
						match(3, nil, 6) s.loot = {}
						put('guard', 0, -13.5, 0) put('thief', 0, 13.5, 0)
						local from, to = Keys.floor(door.centre + door.facing * (side * 2)), Keys.floor(door.centre - door.facing * (side * 2))
						put(role, from.x, from.z, 45 * i)
						local keys = Keys.new(i)
						local took = walk(role, keys, to, 'run', 1500)
						assert(took, role .. ' does not get through the locked door ' .. i .. ' from side ' .. side .. ': ' .. tostring(s.players[role].state.position))
						if role == 'guard' then assert(took < 300 and s.door_by[i].role == 'guard') end
					end
					-- A thief in a hurry goes round one he knows, and gets there.
					match(3, nil, 6) s.loot = {}
					local from, to = Keys.floor(door.centre + door.facing * (side * 2)), Keys.floor(door.centre - door.facing * (side * 2))
					put('guard', 0, 0, 0) put('thief', from.x, from.z, 0)
					s.players.thief.locks = 63
					assert(walk('thief', Keys.new(i), to, true, 2400), 'he finds no way round door ' .. i)
					assert(s.locks == 63 and s.doors == D.all_shut, 'he picked it after all')
				end
			end
			-- The guard locks again what he unlocked, and only that; one who locks everything locks the rest too.
			for _, case in ipairs({ { 6, nil, 63 }, { 0, nil, 0 }, { 0, 'all', 2 } }) do
				match(3, nil, case[1]) s.loot = {}
				local c = D.list[2].centre
				put('guard', c.x, c.z + 2, 0) put('thief', 0, 13.5, 0)
				local keys = Keys.new(3)
				keys.locks = case[2]
				assert(walk('guard', keys, Keys.floor(vec3(c.x, 0, c.z - 6)), false, 900), 'he does not get there')
				assert(s.doors == D.all_shut and s.locks == case[3], 'locks ' .. s.locks .. ', not ' .. case[3])
			end
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Locks: a thief bot in a hurry with every other way locked picks the lock before him, and does not stand there for ever")
	{
		DemoProjectLoaded project;
		DuelScene duel(nullptr, {}, "Scenes/DuelHouse.pscene");
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local Keys, Controls = require('Scripts/Pvp/Bots/Keys'), require('Scripts/Pvp/Controls')
			local every = (1 << #d.world.doors.list) - 1
			match(3, nil, 18) s.loot = {}
			s.locks = every
			-- From the wardrobe into the office; he knows each door to be locked.
			put('guard', -3, 12.5, 0) put('thief', 18, -3, 0)
			local p, to, keys = s.players.thief, Keys.floor(vec3(18, 0, -8)), Keys.new(3)
			p.locks = every
			local controls = Controls.new(keys)
			for i = 1, 1500 do
				local view = { role = 'thief', own = p.state, doors = p.doors, knows = s:knows(p), phase = 'playing', tick = i, pause = p.pause, lights = p.lights,
					broken = p.broken, heard = {}, world = d.world, private = s.thief, gone = s.gone, loot = s.loot, time_left = s.time_left }
				p.state.spent = p.spent
				keys.walk(view, to, true)
				controls:frame()
				p.state.yaw = R.units(R.degrees(p.state.yaw) - keys.mouse_delta() * 0.12) % R.UNITS
				ticks(1, 0, controls:take())
				if p.state.position:distance(to) < 0.6 then return 'through' end
			end
			return 'he stands at ' .. tostring(p.state.position))") == "\"through\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("The fires in the hearths and the candles are lights like the torches, and one rule turns them all off")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step(); // the navmesh is there from the first frame
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match() night()
			local light, kinds_of = d.world.light, {}
			for i, one in ipairs(light.list) do
				kinds_of[one.kind] = (kinds_of[one.kind] or 0) + 1
				if one.glow and not one.high then
					-- From somewhere on the floor beside it both ends reach it, each in his way, and nobody is told before he could see it.
					local spot = nil
					for a = 0, 330, 30 do
						for _, far in ipairs({ 0.5, 0.9, 1.2, 1.5 }) do
							local p = one.glow + vec3(math.cos(math.rad(a)) * far, 0, math.sin(math.rad(a)) * far)
							local c = nav.closest_point(vec3(p.x, 0, p.z), 0.1)
							local kind, which = d.world:light_for(vec3(p.x, 0, p.z), 'thief', light.all, 0)
							if c and c.y < 0.3 and kind == 'torch' and which == i then spot = spot or p end
						end
					end
					assert(spot, one.kind .. ' ' .. i .. ' is out of reach')
					local far = spot.x < 0 and 20 or -20
					put('guard', far, spot.z > 0 and -7 or 7) put('thief', spot.x, spot.z)
					ticks(125, 0, P.USE)
					assert(not light:lit(i) and not light:lit(i, last(2).lights), one.kind .. ' ' .. i .. ' still burns')
					assert(light:lit(i, last(1).lights), 'the guard knows of it from the other end of the map')
					put('thief', far, -7) put('guard', spot.x, spot.z) ticks(14)
					assert(not light:lit(i, last(1).lights))
					ticks(125, P.USE) assert(light:lit(i) and light:lit(i, last(1).lights), 'the guard lights it again')
				end
			end
			assert(kinds_of.torch == 7 and kinds_of.lamp == 5 and kinds_of.fire == 3 and kinds_of.candle == 7)
			beside = {} -- and how light it is before each hearth and by each candle, seen from the next frame on
			for _, one in ipairs(light.list) do if one.glow then beside[#beside + 1] = one.glow + one.entity:forward() * 0.6 end end
			function around() local sum = {} for i, p in ipairs(beside) do sum[i] = ai.luminance(p) end return sum end
			return 'fine')") == "\"fine\"");
		duel.Step();
		CHECK(duel.Lua("burning = around() local light = scene.find('Duel'):script().world.light light:set(light.all & 0xfff) return 0") == "0");
		duel.Step();
		CHECK(duel.Lua("for i, now in ipairs(around()) do assert(now < burning[i] * 0.7, i .. ': ' .. now .. ' of ' .. burning[i]) end return 'darker'") == "\"darker\"");
		CHECK(duel.Lua(R"(
			local d = scene.find('Duel'):script()
			local light = d.world.light
			light:set(light.all)
			-- Off: they are cold and no lights of the game's.
			local Rules, Light = require('Scripts/Pvp/Rules'), require('Scripts/Pvp/Light')
			Rules.fires = false
			local without = Light.new(d.world.doors)
			Rules.fires = true
			assert(#without.list == 12)
			for _, one in ipairs(light.list) do assert(one.source:get('PointLight').Enabled == (one.glow == nil), one.kind) end
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("The rival is in the messages only when the character could see him; near, always")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		const auto frames = [&](int count) {
			for (int i = 0; i < count; i++)
				duel.Step();
		};
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match() night()
			-- A wall between: neither is told of the other.
			put('guard', -14, -11) put('thief', 14, 10)
			ticks(40) assert(last(1).rival == nil and last(2).rival == nil, 'through walls')
			-- Near, always: behind his back, in the dark, round the corner.
			face(1.5) s.players.guard.state.yaw = 32768
			ticks(2) assert(last(1).rival and last(2).rival, 'near')
			-- Out of sight he goes from the messages, a moment later, and the bytes where he would be are nothing.
			put('thief', 14, 10) ticks(40)
			local told = last(1) assert(told.rival == nil)
			local a = P.snapshot(told)
			s.players.thief.state = Move.spawn(vec3(15, 0, 11), 40) ticks(2)
			local b = last(1) b.tick, b.ack, b.margin, b.time_left = told.tick, told.ack, told.margin, told.time_left
			assert(P.snapshot(b) == a, 'where he is could be told from a message without him')
			keep() return 'fine')") == "\"fine\"");

		// In the light, and in the dark: the courtyard's floor.
		frames(5);
		CHECK(duel.Lua("T.dark, T.lit = nil, nil local W = T.d.world local L = W.light for x = -6.5, 6.5, 0.5 do for z = -4.5, 4.5, 0.5 do local p = vec3(x, 0, z) "
					   "if nav.closest_point(p, 0.3) then local v = L:brightness(p, 1.8, W.entities.thief) if v < 3 then T.dark = T.dark or {} table.insert(T.dark, p) elseif v > 10 then T.lit = T.lit or {} table.insert(T.lit, p) end end end end "
					   "return T.dark ~= nil and T.lit ~= nil and #T.dark > 5 and #T.lit > 5") == "true");
		// Every lit place in the hall is seen from every other place with a free line; a dark one with the dark behind it is not.
		CHECK(duel.Lua(R"(local W, s = T.d.world, T.s
			for i, p in ipairs(T.lit) do
				T.put('thief', p.x, p.z) W.entities.thief:set_position(p)
				local from = T.dark[1 + i % #T.dark]
				T.put('guard', from.x, from.z) W.entities.guard:set_position(from)
				if W:clear(from + vec3(0, 1.65, 0), p + vec3(0, 1.1, 0)) then
					s.sight:forget()
					assert(s.sight:sees('guard', s.players.guard, s.players.thief, 1000), 'a thief in the light is missing at ' .. tostring(p))
				end
			end return 'fine')") == "\"fine\"");
		CHECK(duel.Lua("local L = T.d.world.light L:set(0) return 'dark'") == "\"dark\"");
		frames(20);
		CHECK(duel.Lua(R"(local s = T.s
			s.sight:forget()
			T.put('guard', 0, 4.5) T.put('thief', 0, -2.5) T.ticks(40)
			return 'fine')") == "\"fine\"");
		frames(20);
		CHECK(duel.Lua(R"(local s, W = T.s, T.d.world
			assert(W:clear(vec3(0, 1.65, 4.5), vec3(0, 1.1, -2.5)), 'nothing between them')
			T.ticks(40)
			assert(T.last(1).rival == nil, 'black before black, and yet sent')
			assert(T.last(2).rival ~= nil, 'the guard is told of by a free line alone')
			T.put('thief', 0, 1.5) T.ticks(4)
			assert(T.last(1).rival ~= nil, 'three metres away he is always told of')
			-- Before a pane with the night in it he stands out, however black he is; a window behind a wall gives nobody away.
			local eye, before, behind = s.players.guard, 0, 0
			for _, window in ipairs(W.windows) do
				local inward = vec3(-window.along.z, 0, window.along.x)
				if (window.position + inward * 3 - window.position):dot(window.position) > 0 then inward = -inward end
				local function floor(far) local p = window.position + inward * far return vec3(p.x, 0, p.z) end
				local at, from = floor(1), floor(6)
				if W:clear(from + vec3(0, 1.65, 0), window.position) then
					T.put('thief', at.x, at.z) T.put('guard', from.x, from.z)
					assert(s.sight:before_a_light(eye, s.players.thief), 'not before the window at ' .. tostring(window.position))
					before = before + 1
				end
				assert(not s.sight:pane(floor(-3) + vec3(0, 1.65, 0), window), 'a pane seen from out of doors')
				for _, other in ipairs(T.dark) do
					local seen = other + vec3(0, 1.65, 0)
					if not W:clear(seen, window.position) and not s.sight:pane(seen, window) then behind = behind + 1 end
				end
			end
			assert(before >= 6 and behind > 0, before .. ' windows, ' .. behind .. ' places behind walls')
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Neither blood in the dark, nor a light out of sight, nor a sound too far says where the thief has been")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			same_tokens()
			-- The same half minute twice: in one the thief bleeds, puts out a torch and switches a lamp off in rooms the guard cannot
			-- see. All the guard is sent must be the same to the byte.
			local function play(busy)
				math.randomseed(7)
				match() night()
				put('guard', -14, -11, 0)
				local light = d.world.light
				local torch, plate = light.list[7].position, light.list[10].switch_position
				put('thief', torch.x + 0.9, torch.z)
				ticks(130, 0, busy and P.USE or 0)
				if busy then for i = 1, 8 do s:mark(vec3(10 + i, 0, 9)) end end
				put('thief', plate.x + 0.9, plate.z)
				ticks(1)
				ticks(60, 0, busy and P.USE or 0)
				if busy then assert(light.on ~= light.all and not light:lit(7) and not light:lit(10), 'nothing done') end
				ticks(60)
				local told = {}
				for _, m in ipairs(sent) do if m.peer == 1 then told[#told + 1] = m.data end end
				return told
			end
			local idle, busy = play(false), play(true)
			assert(#idle == #busy, #idle .. ' ' .. #busy)
			for i = 1, #idle do assert(idle[i] == busy[i], 'the guard could tell from message ' .. i .. ', a ' .. P.kind(idle[i])) end
			keep() return 'fine')") == "\"fine\"");
		CHECK(duel.Lua("local s, L = T.s, T.d.world.light L:set(0) s.marks, s.thief.marked_at = {}, vec3(0, 0, 0) return 'dark'") == "\"dark\"");
		for (int i = 0; i < 10; i++)
			duel.Step();
		CHECK(duel.Lua(R"(local s, L = T.s, T.d.world.light
			T.clear() T.put('guard', 0, 4) T.put('thief', 14, 10)
			s:mark(vec3(0, 0, 2)) T.ticks(20)
			assert(T.heard('blood', 1) == 0, 'blood in the dark')
			L:set(L.all) return 'light')") == "\"light\"");
		for (int i = 0; i < 10; i++)
			duel.Step();
		CHECK(duel.Lua(R"(local s = T.s
			s.marks = {} T.clear()
			s:mark(vec3(-5, 0, 1)) T.ticks(20)
			assert(T.heard('blood', 1) == 1, 'and blood by a torch is found')
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Feet are heard by floor and gait, the guard's louder than the thief's, however often they are looked at")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(R"(
			local d = scene.find('Duel'):script()
			local Steps, R, Move = require('Scripts/Pvp/Steps'), require('Scripts/Pvp/Rules'), require('Scripts/Pvp/Move')
			-- Six metres over the open floor from x, z eastwards: how many steps, and how loud.
			local function walk(role, speed, height, dt, x, z)
				local entity = d.world.entities[role]
				local steps, count, loud, floor = Steps.new(entity, role), 0, nil, nil
				for i = 0, math.floor(2.5 / speed / dt) do
					local state = { position = vec3(x + i * dt * speed, 0, z), height = height }
					entity:set_position(state.position)
					local material, loudness = steps:update(state, dt)
					if material then count, loud, floor = count + 1, loudness, material end
				end
				return count, loud, floor
			end
			local tall, low = R.stand_height, R.crouch_height
			local gaits = { { R.crouch_speed, low, 1 }, { R.walk_speed, tall, 3 }, { R.run_speed, tall, 5 }, { R.sprint_speed, tall, 6 } }
			for i, gait in ipairs(gaits) do
				local n, thief, stone = walk('thief', gait[1], gait[2], 1 / 60, -1, 5)
				local _, guard = walk('guard', gait[1] * R.guard_factor, gait[2], 1 / 60, -1, 5)
				assert(n > 0 and stone == 'Stone' and thief == gait[3] and guard == gait[3] + R.guard_noise, i .. ': ' .. tostring(thief) .. ' ' .. tostring(guard))
			end
			local often, seldom = walk('thief', R.run_speed, tall, 1 / 60, -1, 5), walk('thief', R.run_speed, tall, 1 / 20, -1, 5)
			assert(math.abs(often - seldom) <= 1, often .. ' ' .. seldom)
			local _, carpet, soft = walk('thief', R.walk_speed, tall, 1 / 60, -13.2, -13.8)
			local _, metal, grate = walk('thief', R.walk_speed, tall, 1 / 60, 11.8, 0)
			assert(soft == 'Carpet' and carpet == 1 and grate == 'Metal' and metal == 5.5, tostring(carpet) .. ' ' .. tostring(metal))
			-- On a carpet a crouched thief makes no sound at all; and somebody put elsewhere has not walked there.
			assert(walk('thief', R.crouch_speed, low, 1 / 60, -13.2, -13.8) == 0)
			local steps = Steps.new(d.world.entities.thief, 'thief')
			steps:update({ position = vec3(0, 0, 5), height = tall }, 1 / 60)
			assert(steps:update({ position = vec3(5, 0, 5), height = tall }, 1 / 60) == nil)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("The feet seen fall on the steps heard, and do not slide, at every pace of both; the rival's too, a tenth of a second late")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		duel.Lua(R"(
			local Avatar, Steps, Client = require('Scripts/Pvp/Avatar'), require('Scripts/Pvp/Steps'), require('Scripts/Pvp/Client')
			local P, R, Clips = require('Scripts/Pvp/Protocol'), require('Scripts/Pvp/Rules'), require('Scripts/AI/Clips')
			local d = scene.find('Duel'):script()
			local tall, low, g = R.stand_height, R.crouch_height, R.guard_factor
			local hurt, off_balance, slowed = R.hurt_pace / 100, R.unbalance_slow / 100, R.miss_slow / 100
			cases = {}
			for role, paces in pairs({ thief = { 1, hurt, off_balance }, guard = { g, g * slowed } }) do
				for _, pace in ipairs(paces) do
					for _, gait in ipairs({ { R.crouch_speed, low }, { R.walk_speed, tall }, { R.run_speed, tall }, { R.sprint_speed, tall } }) do
						cases[#cases + 1] = { role = role, speed = gait[1] * pace, height = gait[2] }
					end
				end
			end
			avatars, bodies = {}, {}
			for _, role in ipairs(P.ROLES) do
				avatars[role] = Avatar.new(d.world.entities[role], role)
				bodies[role] = d.world.entities[role]:get('CharacterController')
			end
			local none = function() return false end
			-- delayed: he is the rival, shown by the client from snapshots; else drawn where he is.
			function begin(i, delayed)
				c, feet, sounds, worst, slid, frame, tick = cases[i], {}, 0, 0, 0, 0, 100
				entity = d.world.entities[c.role]
				c.steps, c.avatar = Steps.new(entity, c.role), avatars[c.role]
				c.avatar.last = nil
				for role, body in pairs(bodies) do -- no wall on his way is to push him
					local who = d.world.entities[role]
					if who:has('CharacterController') ~= (role ~= c.role) then
						if role == c.role then who:remove('CharacterController') else who:add('CharacterController', body) end
					end
				end
				client = nil
				if delayed then
					local own = c.role == 'guard' and 'thief' or 'guard'
					client = Client.new(d.world, { mouse_delta = function() return 0, 0 end, key = none, key_pressed = none, mouse_pressed = none, mouse_button = none }, own)
					client.role, client.status, client.poll = own, 'playing', function() end
				end
			end
			local function heard()
				c.avatar:step_heard()
				sounds = sounds + 1
				local off = (anim.phase(c.avatar.model) * 2 + 0.5) % 1 - 0.5
				if sounds > 3 then worst = math.max(worst, math.abs(off)) end
			end
			function advance()
				frame, tick = frame + 1, tick + 1
				-- He stands a moment first. Back and forth over the yard would turn him: straight on.
				local way = math.max(0, frame - 20) / 60 * c.speed
				local state = { position = vec3(-5 + way, 0, 4), height = c.height, lean = 0, yaw = R.units(-90) % R.UNITS, pitch = 0, fall = 0, grounded = true }
				local material = c.steps:update(state, 1 / 60)
				local shown = state
				if client then
					if material then
						client:on_message(P.sound('stepStone', { level = 5, direction = vec3(1, 0, 0), muffling = 0 }, false, tick))
					end
					if tick % 2 == 0 then
						client:on_snapshot(P.decode_snapshot(P.snapshot({ tick = tick, role = client.role, phase = 'playing', round = 1, time_left = 60, frozen_until = 0, gone = 0,
							lights = 0, broken = 0, working = 0, ack = math.max(0, client.seq - 2), margin = 2, pause = 0, blows = 0,
							effects = { stop_until = 0, slow_until = 0, slow = 100, pace = 100, stun_until = 0 },
							own = client.state or { position = vec3(0, 0, 0), fall = 0, height = 1.8, yaw = 0, pitch = 0 },
							rival = { position = state.position, height = state.height, yaw = state.yaw, pose = 'normal', blows = 0, grounded = true },
							private = client.role == 'thief' and { wounds = 0, order = 3, open = 3, used = 0, carried = 0, stashed = 0, loot = 0, stashing = 0 } or nil })))
					end
					client:update(1 / 60)
					shown = client.rival
					for _, event in ipairs(client.events) do if event.name == 'stepStone' then heard() end end
				elseif material then
					heard()
				end
				if shown then c.avatar:update(1 / 60, shown, -90, 'normal') end
			end
			-- After the engine has moved his bones: how fast a foot that is down moves over the floor.
			function look()
				local model = c.avatar.model
				local gait, phase = Clips[c.avatar.legs.clip], anim.phase(model)
				for foot, name in ipairs({ 'ball_l', 'ball_r' }) do
					local at = anim.bone_transform(model, name)
					local into = (phase + (foot - 1) * 0.5) % 1
					local down = gait and gait.contact and into > 0.04 and into < gait.contact - 0.04
					if down and feet[foot] and frame > 90 then local v = vec3(at.x - feet[foot].x, 0, at.z - feet[foot].z):length() * 60 if v > slid then slid, where = v, string.format(' (frame %d, phase %.2f, x %.1f)', frame, phase, c.avatar.entity:get_position().x) end end
					feet[foot] = down and at or nil
				end
			end
			function verdict() return string.format('%s %.2f m/s %s: %d steps, off by %.2f, slid %.2f m/s%s', c.role, c.speed, c.avatar.legs.clip, sounds, worst, slid, where or '') end
			return 0)");
		const int count = std::stoi(duel.Lua("return #cases"));
		REQUIRE(count == 20);
		for (const char* delayed : { "false", "true" })
		{
			for (int i = 1; i <= count; i++)
			{
				duel.Lua(std::format("begin({}, {}) return 0", i, delayed));
				for (int frame = 0; frame < 260; frame++)
				{
					duel.Lua("advance() return 0");
					duel.Step();
					duel.Lua("look() return 0");
				}
				const std::string verdict = duel.Lua("return verdict()");
				const std::string line = (std::string(delayed) == "true" ? "the rival: " : "himself: ") + verdict;
				CAPTURE(line);
				if (std::getenv("PENUMBRA_TEST_VERBOSE"))
					std::puts(line.c_str());
				CHECK(duel.Lua("return sounds >= 4") == "true");
				CHECK(duel.Lua("return worst < 0.15") == "true"); // of a step
				CHECK(duel.Lua("return slid < 0.3") == "true");
			}
		}
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Nobody walks unheard by stopping after every half step, and no step is heard twice")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(R"(
			local Steps, R, Locomotion = require('Scripts/Pvp/Steps'), require('Scripts/Pvp/Rules'), require('Scripts/Shared/Locomotion')
			local thief = scene.find('Duel'):script().world.entities.thief
			local length = Locomotion.cycle('Walk', R.walk_speed) / 2
			for _, go in ipairs({ 2, 5, 9, 14, 25 }) do -- ticks he walks, then half a second of standing
				local steps, x, since, longest, shortest, count = Steps.new(thief, 'thief'), 0, 0, 0, 99, 0
				while x < 12 do
					for tick = 1, go + 30 do
						local way = tick <= go and R.walk_speed / 60 or 0
						x, since = x + way, since + way
						if steps:update({ position = vec3(-6 + x, 0, 4), height = R.stand_height }, 1 / 60) then
							if count > 0 then longest, shortest = math.max(longest, since), math.min(shortest, since) end
							since, count = 0, count + 1
						end
					end
				end
				assert(longest < length * 1.1 and shortest > length * 0.34, string.format('%d ticks: %.2f to %.2f m of %.2f', go, shortest, longest, length))
			end
			return 'fine')") == "\"fine\"");
	}

	TEST_CASE("Both are told how a sound reaches them and from which opening, never where it was made; own steps drown the faint")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step(); // the navmesh is there from the first frame
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match()
			local function sounds(peer)
				local found = {}
				for _, data in ipairs(kinds('sound', peer)) do found[#found + 1] = P.decode_sound(data) end
				sent = {}
				return found
			end
			local function flat(v) return vec3(v.x, 0, v.z):normalized() end
			-- In the open: from where it is, whoever makes it, and he who makes it is told it is his.
			for peer, role in ipairs({ 'guard', 'thief' }) do
				local other = role == 'guard' and 'thief' or 'guard'
				put(role, 0, 4) put(other, 3, 4) ticks(1) sounds()
				s:sound('stun', vec3(3, 1.2, 4), other)
				local all = {}
				for _, m in ipairs(sent) do if P.kind(m.data) == 'sound' then all[m.peer] = P.decode_sound(m.data) end end
				assert(all[peer].direction.x > 0.95 and all[peer].muffling == 0 and not all[peer].own and all[3 - peer].own, role)
				assert(all[peer].level > 2 and all[peer].level < 4)
			end
			-- All over the map: behind something it is muffled, and mostly seems to come from elsewhere than it does.
			local hidden, elsewhere, muffled = 0, 0, 0
			for x = -18, 18, 3 do
				for z = -12, 12, 3 do
					for _, off in ipairs({ vec3(5, 0, 0), vec3(0, 0, 5) }) do
						local a, b = nav.closest_point(vec3(x, 0, z), 0.4), nav.closest_point(vec3(x, 0, z) + off, 0.4)
						if a and b and not d.world:clear(a + vec3(0, 1.65, 0), b + vec3(0, 0.15, 0)) then
							put('guard', a.x, a.z) put('thief', b.x, b.z) ticks(1) sent = {}
							s:sound('smash', b, 'thief')
							local told = sounds(1)[1]
							assert(told, 'nine levels, five metres, and nothing heard')
							hidden = hidden + 1
							if told.muffling >= 1 then muffled = muffled + 1 end
							if flat(told.direction):dot(flat(b - a)) < 0.94 then elsewhere = elsewhere + 1 end
						end
					end
				end
			end
			assert(hidden > 20 and muffled > hidden * 0.8 and elsewhere > hidden * 0.6, hidden .. ' ' .. muffled .. ' ' .. elsewhere)
			-- Own steps hide a part of it, and only for a moment; without his senses he hears nothing.
			put('guard', 0, 4) put('thief', 5, 4) ticks(1) sent = {}
			local guard = s.players.guard
			local function level() sent = {} s:sound('switch', vec3(1.5, 0.2, 4), 'thief') local told = sounds(1)[1] return told and told.level or 0 end
			local still = level()
			guard.steps_until, guard.step_noise = s.tick + 10, 4
			local walking = level()
			assert(still > 0.2 and walking < still, still .. ' ' .. walking)
			ticks(12)
			assert(level() == still)
			guard.effects.stun_until = s.tick + 60
			assert(level() == 0)
			-- Running by, the thief is heard, and is not told of his own feet, which he hears without the server.
			match()
			put('guard', 0, 4, 0) put('thief', -3, 2, -90) sent = {}
			ticks(60, 0, P.FORWARD | P.RUN)
			local steps = 0
			for _, sound in ipairs(sounds(1)) do if sound.name:sub(1, 4) == 'step' then steps = steps + 1 end end
			assert(steps >= 2 and steps <= 4, steps)
			match()
			put('guard', 0, 4, 0) put('thief', -3, 2, -90) ticks(60, 0, P.FORWARD | P.RUN)
			assert(#sounds(2) == 0)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("The bots go by what a player would see and hear: a lit rival, and a sound's side and loudness")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step(); // the navmesh is there from the first frame
		CHECK(duel.Lua(R"(
			local d = scene.find('Duel'):script()
			local Keys, Patrol = require('Scripts/Pvp/Bots/Keys'), require('Scripts/Pvp/Bots/Patrol')
			local light = d.world.light
			local function view(role, rival, heard)
				return { role = role, phase = 'playing', tick = 1, pause = 0, lights = light.all, broken = 0, world = d.world, heard = heard or {}, doors = d.world.doors.all_shut,
					knows = { doors = d.world.doors.all_shut, lights = light.all, broken = 0, gone = 0, loot = {} },
					own = { position = vec3(0, 0, 4), height = 1.8, yaw = 0, pitch = 0 }, rival = rival and { position = rival, height = 1.8 } }
			end
			local floor = light.floor
			light.floor = 1e6 -- everything is black
			assert(not Keys.shows(view('guard', vec3(0, 0, 1))), 'sent because he is near, and black')
			assert(Keys.shows(view('guard', vec3(0, 0, -3))), 'sent from afar: seen against the light')
			assert(not Keys.shows(view('thief', vec3(0, 0, 1))) and not Keys.shows(view('guard')))
			light.floor = 0
			assert(Keys.shows(view('guard', vec3(0, 0, 1))))
			light.floor = floor
			-- Fainter is farther, muffled is not; and it is from that side.
			local loud, faint, wall = { level = 4, muffling = 0 }, { level = 1, muffling = 0 }, { level = 1, muffling = 3 }
			for _, sound in ipairs({ loud, faint, wall }) do sound.name, sound.direction = 'stepStone', vec3(1, 0, 0) end
			local function far(sound) return Keys.guess(view('guard'), sound, 5).x end
			assert(far(faint) > far(loud) and math.abs(far(wall) - far(loud)) < 0.01 and far(loud) > 1)
			local keys = Keys.new(1)
			Patrol.new(keys)(view('guard', nil, { faint, loud }))
			assert(keys.held.LeftShift and keys.path[#keys.path].x > 1, 'he does not go to see')
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("The bots open the doors in their way, shut them behind them, go round open leaves and look behind a door somebody moved")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local Doors, Keys, Patrol, D = require('Scripts/Pvp/Doors'), require('Scripts/Pvp/Bots/Keys'), require('Scripts/Pvp/Bots/Patrol'), d.world.doors
			local Controls = require('Scripts/Pvp/Controls')
			-- A bot at one player's controls, with what his client would show him; the other one stands far off.
			local function bot(role, keys, think, most, done)
				local controls = Controls.new(keys)
				for i = 1, most do
					local p = s.players[role]
					think({ role = role, own = p.state, doors = p.doors, knows = s:knows(p), phase = 'playing', tick = i, pause = p.pause, lights = p.lights, broken = p.broken,
						heard = {}, world = d.world, private = role == 'thief' and s.thief or nil, gone = s.gone, loot = s.loot, time_left = s.time_left })
					controls:frame()
					local dx = keys.mouse_delta()
					p.state.yaw = R.units(R.degrees(p.state.yaw) - dx * 0.12) % R.UNITS
					local buttons = controls:take()
					ticks(1, role == 'guard' and buttons or 0, role == 'thief' and buttons or 0)
					if done() then return i end
				end
				return nil
			end
			for i, door in ipairs(D.list) do
				for _, side in ipairs({ 1, -1 }) do
					for _, role in ipairs({ 'guard', 'thief' }) do
						for _, open in ipairs({ 0, 1, -1 }) do -- shut, or left open to either side
							match() s.loot = {}
							put('guard', 0, -13.5, 0) put('thief', 0, 13.5, 0)
							local from = Keys.floor(door.centre + door.facing * (side * 2.5))
							local to = Keys.floor(door.centre - door.facing * (side * 2.5))
							put(role, from.x, from.z, 45 * i)
							s.players[role].doors = s.doors
							if open ~= 0 then
								s.doors = D:work(s.doors, i, door.centre - door.facing * open)
								for _ = 1, 40 do s.doors = D:step(s.doors, {}) end
								s.players[role].doors = s.doors
							end
							local keys = Keys.new(i)
							local walked = bot(role, keys, function(view) keys.walk(view, to, 'run') end, 420, function()
								return s.players[role].state.position:distance(to) < 0.6
							end)
							assert(walked, role .. ' does not get through door ' .. i .. ' from side ' .. side .. ', open ' .. open .. ': ' .. tostring(s.players[role].state.position))
						end
					end
				end
			end
			-- Walking on, he shuts the door he opened.
			match() s.loot = {}
			local c = D.list[2].centre
			put('guard', c.x, c.z + 2, 0) put('thief', 0, 13.5, 0)
			local keys = Keys.new(3)
			local to = Keys.floor(vec3(c.x, 0, c.z - 6))
			assert(bot('guard', keys, function(view) keys.walk(view, to, false) end, 600, function() return s.door_by[2] and s.doors == D.all_shut end), 'left open')

			-- A door that stands otherwise than he left it: he goes and looks behind it.
			match() s.loot = {}
			put('guard', c.x, c.z + 4, 0) put('thief', c.x, 13.5, 0)
			keys = Keys.new(4)
			local think, moved = Patrol.new(keys), nil
			assert(bot('guard', keys, function(view)
				if view.tick == 2 then
					keys.door_wait = -100
					s.doors = D:work(s.doors, 2, vec3(c.x, 0, c.z - 1))
				end
				think(view)
			end, 600, function() return s.players.guard.state.position.z < c.z - 1 end), 'he does not look behind it: ' .. tostring(s.players.guard.state.position))
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("A player sees as in the game for one: walls hide the rival, and what changes shows when his eye falls on it")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		const auto frames = [&](int count) {
			for (int i = 0; i < count; i++)
				duel.Step();
		};
		// The guard's client beside the west doorway of the courtyard, his camera behind him; the rival where the test puts him.
		CHECK(duel.Lua(R"(
			local d = scene.find('Duel'):script()
			d.controllers = {} for role, e in pairs(d.world.entities) do d.controllers[role] = e:get('CharacterController') end
			local Stage = require('Scripts/Pvp/Stage')
			d.client, d.update_client, d.server = { role = 'guard' }, function() end, nil
			d:take_role('guard')
			local guard, thief = d.world.entities.guard, d.world.entities.thief
			T = { d = d, guard = guard, thief = thief, L = d.world.light, stage = Stage.new(d.world) }
			assert(guard:has('FogOfWar') and not guard:has('Perception') and not thief:has('FogOfWar') and thief:has('Perception'))
			-- With the settings of the game for one: nothing here says otherwise.
			local alone = scene.create('Alone') alone:add('FogOfWar', {})
			local a, b = guard:get('FogOfWar'), alone:get('FogOfWar')
			for _, field in ipairs({ 'EyeHeight', 'ViewDistance', 'AwarenessRadius', 'ConeFromCamera', 'SeeOverHeight', 'Brightness', 'Saturation', 'HideActors', 'MemoryTime' }) do
				assert(a[field] == b[field], field)
			end
			scene.destroy(alone)
			function T.look(x, z, yaw)
				guard:set_position(vec3(x, 0, z))
				local r = math.rad(yaw)
				local way = vec3(-math.sin(r), 0, -math.cos(r))
				scene.find('Camera'):set_position(vec3(x, 2, z) - way * 2.5)
				scene.find('Camera'):look_at(vec3(x, 1.8, z) + way * 10)
			end
			T.look(0, 4, 0) thief:set_position(vec3(0, 0, -4))
			return 'fine')") == "\"fine\"");
		frames(30);
		CHECK(duel.Lua("return fog.active() and not fog.hidden(T.thief)") == "true");
		CHECK(duel.Lua("T.thief:set_position(vec3(0, 0, -8)) return 'behind the wall'") == "\"behind the wall\"");
		frames(30); // longer than MemoryTime
		CHECK(duel.Lua("return fog.hidden(T.thief)") == "true");
		// Turned away: behind the camera he is not seen either.
		CHECK(duel.Lua("T.thief:set_position(vec3(0, 0, -4)) T.look(0, 0, 180) return 1") == "1");
		frames(30);
		CHECK(duel.Lua("return fog.hidden(T.thief)") == "true");
		CHECK(duel.Lua("T.look(0, 4, 180) return 1") == "1");
		frames(5);

		// Told of a thing gone, blood and a light out behind the wall, he sees none of it until he goes there; loot he has not come
		// upon is not there for him.
		CHECK(duel.Lua(R"(
			local W, stage = T.d.world, T.stage
			T.spots = {}
			for i, spot in ipairs(W.spots) do T.spots[i] = { spot = i, value = 10 } end
			T.client = { role = 'guard', clock = 0, events = { { name = 'layout' } }, loot = T.spots, snapshot = { lights = T.L.all, broken = 0, gone = 0 } }
			stage:update(T.client)
			return 'fine')") == "\"fine\"");
		frames(5);
		CHECK(duel.Lua(R"(
			local W, stage, c = T.d.world, T.stage, T.client
			c.events = {} stage:update(c)
			local shown, seen = 0, 0
			for i, entity in ipairs(stage.loot) do
				local there = entity:get('Mesh').Visible
				if there then shown = shown + 1 end
				assert(there == fog.can_see(entity:get_position() + vec3(0, 0.12, 0)), 'loot ' .. i)
			end
			assert(shown < #stage.loot / 2, 'most of the map is out of his sight: ' .. shown)
			c.events = { { name = 'blood', position = vec3(-15, 0, -10) } }
			c.snapshot = { lights = T.L.all & ~1, broken = 0, gone = 1 }
			stage:update(c)
			assert(#stage.blood == 0 and #stage.unseen == 1 and c.blood == nil, 'blood behind a wall')
			assert(T.L:lit(1), 'the hall\'s torch goes out before his eyes, three walls away')
			assert(stage.shown[1] == nil, 'nor does he know the candelabrum is gone')
			T.look(-15, -8, 0)
			return 'fine')") == "\"fine\"");
		frames(15);
		CHECK(duel.Lua("local c = T.client c.events = {} T.stage:update(c) return #T.stage.blood == 1 and c.blood ~= nil and #T.stage.unseen == 0") == "true");
		CHECK(duel.Lua("T.look(3.6, -11, 0) return 1") == "1");
		frames(15);
		CHECK(duel.Lua("T.stage:update(T.client) return not T.L:lit(1)") == "true");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Whom the player's view shows lit, the server tells him of: no gap at the edges")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match() night()
			math.randomseed(11)
			local g, t = d.world.entities.guard, d.world.entities.thief
			if not g:has('FogOfWar') then g:add('FogOfWar', { ConeFromCamera = false, ViewAngle = 360 }) end -- all round: every way he may turn
			keep() T.tried, T.shown, T.missing = 0, 0, {}
			function T.place()
				local function spot() while true do
					local p = nav.closest_point(vec3(math.random() * 42 - 21, 0, math.random() * 30 - 15), 1)
					if p and p.y < 0.3 then return vec3(p.x, 0, p.z) end
				end end
				T.a, T.b = spot(), spot()
				-- Half of them near a corner of sight: a step or two apart in the same or the next room.
				if math.random() < 0.7 then T.b = nav.closest_point(T.a + vec3(math.random() * 16 - 8, 0, math.random() * 16 - 8), 2) or T.b T.b = vec3(T.b.x, 0, T.b.z) end
				put('guard', T.a.x, T.a.z) put('thief', T.b.x, T.b.z) g:set_position(T.a) t:set_position(T.b)
			end
			function T.judge()
				T.tried = T.tried + 1
				local lit = d.world.light:brightness(T.b, 1.8, t) > 1
				if lit and fog.can_see(t) then
					T.shown = T.shown + 1
					s.sight:forget()
					if not s.sight:sees('guard', s.players.guard, s.players.thief, 5000) then T.missing[#T.missing + 1] = tostring(T.a) .. ' to ' .. tostring(T.b) end
				end
				T.place()
			end
			T.place()
			return 'fine')") == "\"fine\"");
		for (int i = 0; i < 400; i++)
		{
			duel.Step();
			duel.Step();
			duel.Lua("T.judge() return 1");
		}
		CHECK(duel.Lua("return table.concat(T.missing, '; ')") == "\"\"");
		CHECK(duel.Lua("return T.shown > 60 or T.shown") == "true");
	}

	TEST_CASE("Light spreads between the rooms and leaves dark places; the gauge tells them apart and goes out only in the black")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		for (int i = 0; i < 3; i++)
			duel.Step();
		const char* floor = "W = scene.find('Duel'):script().world L = W.light all = {} for x = -21, 21 do for z = -15, 15 do local p = vec3(x, 0, z) local c = nav.closest_point(p, 0.3) "
							"if c and c.y < 0.3 then all[#all + 1] = p end end end ";
		CHECK(duel.Lua(std::string(floor) + R"(
			local black, half, bright = 0, 0, 0
			for _, p in ipairs(all) do
				local g, times = L:falls_on(p, 1.8, W.entities.thief), L:brightness(p, 1.8, W.entities.thief)
				assert((g == 0) == (times <= 1), 'out, and yet to be seen')
				local b = L:blackness(p, 1.8, W.entities.thief)
				assert((b == 1) == (times <= 1) and (b == 0) == (times >= 2), 'drawn as black as he is taken to be')
				if g == 0 then black = black + 1 elseif g < 0.5 then half = half + 1 else bright = bright + 1 end
			end
			-- A part of each, so that a walk through the map turns the gauge up and down.
			return black > #all * 0.1 and black < #all * 0.4 and half > #all * 0.25 and bright > #all * 0.2 or black .. ' ' .. half .. ' ' .. bright .. ' of ' .. #all)") == "true");
		// The treasury's lamp alone shows in the guardroom beyond the open door, more of it than when that is shut.
		CHECK(duel.Lua(R"(
			D = W.doors
			while not D:prepare() do end
			L:set(1 << 8)
			beyond = {} -- the guardroom's floor before the treasury's door
			for x = 14, 20, 0.5 do for z = -4.5, -1, 0.5 do beyond[#beyond + 1] = vec3(x, 0, z) end end
			return #D.list)") == "6");
		for (int i = 0; i < 3; i++)
			duel.Step();
		CHECK(duel.Lua(R"(
			shut = {}
			for i, p in ipairs(beyond) do shut[i] = L:brightness(p, 1.8) end
			local open = D.all_shut
			for i = 1, #D.list do open = D:work(open, i, D.list[i].centre - D.list[i].facing) end
			for i = 1, 40 do open = D:step(open, {}) end
			D:pose(open) D:light()
			return 0)") == "0");
		for (int i = 0; i < 3; i++)
			duel.Step();
		{
			const std::string more = duel.Lua("local n = 0 for i, p in ipairs(beyond) do if L:brightness(p, 1.8) > 1.2 * shut[i] then n = n + 1 end end return n >= 10 and 'more' or n");
			CHECK(more == "\"more\"");
		}
		CHECK(duel.Lua("L:set(L.all) return 0") == "0");
		for (int i = 0; i < 3; i++)
			duel.Step();
		// Put out, it takes that light along.
		CHECK(duel.Lua("before = {} for i, p in ipairs(all) do before[i] = L:brightness(p, 1.8) end L:set(L.all & ~(1 << 8)) return L.list[9].kind") == "\"lamp\"");
		for (int i = 0; i < 3; i++)
			duel.Step();
		CHECK(duel.Lua(R"(
			local other, least = 0, 0
			for i, p in ipairs(all) do
				local now, alone = L:brightness(p, 1.8), L:alone(9, p + vec3(0, 0.9, 0))
				if before[i] > now * 1.2 and before[i] > 0.5 and W:room_at(p) ~= 'Treasury' then other = other + 1 assert(alone > 0) end
			end
			return other >= 4 or other)") == "true");
		CHECK(duel.Lua("L:set(0) return 0") == "0");
		for (int i = 0; i < 3; i++)
			duel.Step();
		// Every flame and bulb out: only the moon is left, in the rooms whose windows it comes through, and it leaves most of them black.
		CHECK(duel.Lua(R"(
			local rooms, lit = {}, 0
			for i = 1, 99 do
				local moon = scene.find('Moon' .. i)
				if not moon then break end
				rooms[W:room_at(moon:get_position())] = 0
			end
			for _, p in ipairs(all) do
				if L:brightness(p, 1.8) > 1 then
					local room = W:room_at(p)
					assert(rooms[room], 'the moon shines in at no window here: ' .. tostring(p))
					rooms[room], lit = rooms[room] + 1, lit + 1
				end
			end
			for room, n in pairs(rooms) do assert(n > 0, 'no moonlight in the ' .. room) end
			return lit < #all * 0.2 or lit .. ' of ' .. #all)") == "true");
		CHECK(duel.Lua("for i = 1, 99 do local moon = scene.find('Moon' .. i) if not moon then break end moon:set('SpotLight', { Enabled = false }) end return 0") == "0");
		for (int i = 0; i < 3; i++)
			duel.Step();
		CHECK(duel.Lua("for _, p in ipairs(all) do if L:brightness(p, 1.8) > 0 then return tostring(p) end end return 'black'") == "\"black\"");
	}

	TEST_CASE("The guard wears the helmet he has bought till a blow has used it up, and the thief sees it on him")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local Avatar, Hands = require('Scripts/Pvp/Avatar'), require('Scripts/Pvp/Hands')
			local avatar = Avatar.new(d.world.entities.guard, 'guard')
			local function hides(part)
				for _, name in ipairs(avatar.model:get('Mesh').HiddenNodes) do if name == part then return true end end
				return false
			end
			local many = #avatar.model:get('Mesh').HiddenNodes
			avatar:wear(false)
			assert(hides('Helmet_Kettle') and hides('Hair_Under_SimpleParted') and not hides('Hair_SimpleParted') and hides('Hat_Felt'))
			avatar:wear(true)
			assert(not hides('Helmet_Kettle') and not hides('Hair_Under_SimpleParted') and hides('Hair_SimpleParted') and #avatar.model:get('Mesh').HiddenNodes == many)

			match(3, true)
			put('guard', 0, 4, 0) put('thief', 0, 5, 0) ticks(3)
			assert(last(2).rival and not last(2).rival.helmet)
			s.players.guard.state.hands = Hands.with(s.players.guard.state.hands, { helmet = 1 })
			ticks(3) assert(last(2).rival.helmet and not last(1).rival.helmet)
			ticks(1, 0, P.STRIKE) ticks(1)
			assert(not last(2).rival.helmet, 'it has done its work')
			put('thief', -20, 12, 0) s.players.guard.state.hands = Hands.with(s.players.guard.state.hands, { helmet = 1 })
			ticks(60) assert(last(2).rival == nil, 'of one he does not see he is told nothing')
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("A bot told what to buy buys that")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(R"(
			local Player, Values = require('Scripts/Pvp/Bots/Player'), { { 1, '5,Enter' }, { 2, '6,Enter' }, { 3, '1,1,2,Enter' } }
			for _, case in ipairs(Values) do
				game.set('bot_guard_buys', case[1] + 0.0) -- as --set gives it
				local keys, pressed = Player.new(1), {}
				for tick = 1, 60 do
					keys.think({ role = 'guard', phase = 'shopping', round = 1, tick = tick })
					for name in pairs(keys.pressed) do pressed[#pressed + 1] = name keys.key_pressed(name) end
				end
				assert(table.concat(pressed, ',') == case[2], table.concat(pressed, ','))
			end
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("The thief's bot puts a torch out with a water bomb when it has no bolt")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			local Burglar, Keys, Hands, Controls = require('Scripts/Pvp/Bots/Burglar'), require('Scripts/Pvp/Bots/Keys'), require('Scripts/Pvp/Hands'), require('Scripts/Pvp/Controls')
			match(3, true) s.loot = {}
			put('guard', 20, 12, 0)
			local i, torch = nil, nil
			for k, light in ipairs(d.world.light.list) do if light.kind == 'torch' and not i then i, torch = k, light end end
			local flame, from = torch.source:get_position(), nil
			for k = 0, 15 do
				local at = nav.closest_point(vec3(flame.x + 3.5 * math.sin(k * math.pi / 8), 0, flame.z + 3.5 * math.cos(k * math.pi / 8)), 0.5)
				if at and not from and d.world:clear(at + vec3(0, 1.5, 0), flame, torch.entity) then from = at end
			end
			put('thief', from.x, from.z, 0)
			local p = s.players.thief
			p.state.hands = Hands.with(p.state.hands, { bolts = 0, bombs = 1, flashes = 0 })
			local keys = Keys.new(1)
			local think, controls, out = Burglar.new(keys, true), Controls.new(keys), nil
			for tick = 1, 400 do
				think({ role = 'thief', own = p.state, doors = p.doors, knows = s:knows(p), phase = 'playing', round = 1, tick = tick, pause = p.pause, lights = p.lights, broken = p.broken,
					heard = {}, world = d.world, private = s.thief, gone = s.gone, loot = s.loot, time_left = s.time_left, hands = p.state.hands })
				controls:frame()
				local dx, dy = keys.mouse_delta()
				p.state.yaw = R.units(R.degrees(p.state.yaw) - dx * 0.12) % R.UNITS
				p.state.pitch = R.units(R.degrees(p.state.pitch) - dy * 0.12)
				ticks(1, 0, controls:take())
				if not d.world.light:lit(i) then out = tick break end
			end
			assert(out and p.state.hands.bombs == 0 and p.working == 0 and p.state.position:distance(torch.position) > 1.5, tostring(out) .. ', bombs ' .. p.state.hands.bombs)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("The dark takes all of a character alike, what is in his hands too, and gives him back in the light")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		duel.Step();
		CHECK(duel.Lua(R"(
			local Avatar = require('Scripts/Pvp/Avatar')
			local thief = scene.find('Duel'):script().world.entities.thief
			local avatar = Avatar.new(thief, 'thief')
			local function meshes(entity, blackness)
				local n = 0
				if entity:has('Mesh') then n = 1 assert(math.abs(entity:get('Mesh').Blackness - blackness) < 0.011) end
				for _, child in ipairs(entity:children()) do n = n + meshes(child, blackness) end
				return n
			end
			for _, blackness in ipairs({ 1, 0.5, 0 }) do avatar:darken(blackness) assert(meshes(thief, blackness) > 1) end
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("A touchpad will do: a tap shorter than a frame is a blow, and the view turns by parts of a pixel while F is held")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(R"(
			local Client, P = require('Scripts/Pvp/Client'), require('Scripts/Pvp/Protocol')
			local d = scene.find('Duel'):script()
			local tapped, taken = false, {}
			local source = {
				mouse_delta = function() return 0.3, 0.1 end, -- a finger that hardly moves
				key = function(name) return name == 'F' end,
				key_pressed = function() return false end,
				mouse_pressed = function(button) return tapped and button == 'Left' end,
				mouse_button = function() return false end,
			}
			local c = Client.new(d.world, source, 'guard')
			c.role, c.status, c.poll = 'guard', 'playing', function() end
			local take = c.controls.take
			c.controls.take = function(self) local buttons = take(self) taken[#taken + 1] = buttons return buttons end
			c:on_snapshot(P.decode_snapshot(P.snapshot({ tick = 100, role = 'guard', phase = 'playing', round = 1, time_left = 60, frozen_until = 0, gone = 0,
				lights = 5, broken = 0, working = 9, ack = 0, margin = 2, pause = 0, blows = 0,
				effects = { stop_until = 0, slow_until = 0, slow = 100, pace = 100, stun_until = 0 },
				own = { position = vec3(0, 0, 4), fall = 0, height = 1.8, yaw = 0, pitch = 0 } })))
			c:update(1 / 60)
			local yaw, pitch = c.yaw, c.pitch
			for i = 1, 60 do
				tapped = i == 30 -- down and up again within the one frame
				c:update(1 / 60)
			end
			local way = (c.yaw - yaw) / (c.pitch - pitch)
			assert(math.abs(way - 3) < 0.01 and yaw - c.yaw > 1, 'turned ' .. yaw - c.yaw .. ' and ' .. pitch - c.pitch)
			local blows, held = 0, 0
			for _, buttons in ipairs(taken) do
				if buttons & P.STRIKE ~= 0 then blows = blows + 1 end
				if buttons & P.USE ~= 0 then held = held + 1 end
			end
			assert(blows == 1, blows .. ' blows of one tap')
			assert(held == #taken and held > 50, held .. ' of ' .. #taken)
			return 'fine')") == "\"fine\"");
	}

	TEST_CASE("On the screen the rival goes when the server says so, and comes back where he is")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(R"(
			local Client, P = require('Scripts/Pvp/Client'), require('Scripts/Pvp/Protocol')
			local d = scene.find('Duel'):script()
			local none = function() return false end
			local c = Client.new(d.world, { mouse_delta = function() return 0, 0 end, key = none, key_pressed = none, mouse_pressed = none, mouse_button = none }, 'guard')
			c.role, c.status, c.poll = 'guard', 'playing', function() end
			local tick = 100
			local function frames(n, x)
				for i = 1, n do
					tick = tick + 1
					if tick % 2 == 0 then
						c:on_snapshot(P.decode_snapshot(P.snapshot({ tick = tick, role = 'guard', phase = 'playing', round = 1, time_left = 60, frozen_until = 0, gone = 0,
							lights = 5, broken = 2, working = 9, ack = math.max(0, c.seq - 2), margin = 2, pause = 0, blows = 0,
							effects = { stop_until = 0, slow_until = 0, slow = 100, pace = 100, stun_until = 0 },
							own = c.state or { position = vec3(0, 0, 4), fall = 0, height = 1.8, yaw = 0, pitch = 0 },
							rival = x and { position = vec3(x, 0, 0), height = 1.8, yaw = 0, pose = 'normal', blows = 0 } or nil })))
					end
					c:update(1 / 60)
					if c.rival then assert(c.rival.position.x == 1 or c.rival.position.x == 5, 'he slides: ' .. c.rival.position.x) end
				end
			end
			frames(40, 1) assert(c.rival and c.rival.position.x == 1)
			assert(c.snapshot.lights == 5 and c.snapshot.broken == 2 and c.snapshot.working == 9)
			frames(20) assert(c.rival == nil, 'still there')
			frames(20, 5) assert(c.rival and c.rival.position.x == 5, 'back')
			frames(3) assert(c.rival, 'gone before his last moments were shown')
			frames(3, 5) frames(20) assert(c.rival == nil)
			return 'fine')") == "\"fine\"");
	}

	TEST_CASE("A match is two rounds with the roles swapped; the order is the thief's, and in time; ties are broken")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match()
			local first_guard, first_thief = s.players.guard, s.players.thief
			s:end_round('time')
			ticks(R.ticks(R.over_time) + 2)
			assert(s.round == 2 and s.phase == 'choosing' and s.players.guard == first_thief and s.players.thief == first_guard)
			assert(first_guard.role == 'thief' and first_guard.seat == 1 and s.thief.wounds == 0 and s.gone == 0)
			-- Nobody moves, the guard cannot choose, an order of one is none.
			local at = first_guard.state.position
			ticks(30, P.FORWARD, P.FORWARD)
			assert(first_guard.state.position:distance(at) < 0.01)
			s:on_message(s.peers[2], P.choose(3))
			s:on_message(s.peers[1], P.choose(1))
			assert(s.phase == 'choosing')
			-- He takes too long: chance chooses two.
			ticks(R.ticks(R.choose_time))
			assert(s.phase == 'playing' and P.count(s.thief.order, 3) == 2)
			local order = s.thief.order
			s:on_message(s.peers[1], P.choose(order == 3 and 5 or 3))
			assert(s.thief.order == order, 'changed his mind')
			-- Three seconds in which both stand, then eight minutes.
			at = first_guard.state.position
			ticks(s.frozen_until - s.tick - 2, 0, P.FORWARD)
			assert(first_guard.state.position:distance(at) < 0.01 and s.time_left == 480)
			ticks(30, 0, P.FORWARD)
			assert(first_guard.state.position:distance(at) > 0.3 and s.time_left < 480)
			-- Without the countdown he may still choose: the round runs from the moment his order is there, or by itself.
			s.timed = false
			s.round = 1
			s:end_round('time')
			ticks(R.ticks(R.quick_over_time) + 2)
			assert(s.round == 2 and s.phase == 'choosing' and s.time_left > 0)
			at = s.players.guard.state.position
			s:on_message(s.peers[s.players.thief.peer], P.choose(3))
			ticks(30, P.FORWARD, P.FORWARD)
			assert(s.phase == 'playing' and s.players.guard.state.position:distance(at) > 0.3, 'and nobody waits')
			s:start_round()
			ticks(R.ticks(R.choose_time) + 2)
			assert(s.phase == 'playing' and P.count(s.thief.order, 3) == 2, 'he never answers, and is not left standing')
			-- One leaves and does not come back: the match is the other one's, and then he waits, in the role he came for.
			s:leave(s.peers[1])
			ticks(R.ticks(R.rejoin_time) - 2)
			assert(s.phase == 'playing' and s.paused)
			ticks(3)
			assert(s.phase == 'final' and s.players.guard == nil and s.players.thief == first_thief and first_thief.role == 'thief')
			local result = P.decode_result(kinds('result', 2)[#kinds('result', 2)])
			assert(result.winner == first_thief.seat and #result.rounds == #s.scores)
			ticks(R.ticks(R.final_time) + 2)
			assert(s.phase == 'waiting' and s.players.thief == first_thief)
			ticks(60)
			assert(s.phase == 'waiting')

			local function winner(a, b)
				return Server.winner({ { seat = 2, score = a[1], targets = a[2], time = a[3] }, { seat = 1, score = b[1], targets = b[2], time = b[3] } })
			end
			assert(winner({ 300, 0, 400 }, { 290, 1, 10 }) == 2, 'points first')
			assert(winner({ 300, 0, 10 }, { 300, 1, 400 }) == 1, 'then ordered targets')
			assert(winner({ 300, 1, 100 }, { 300, 1, 99 }) == 1, 'then the shorter time as the thief')
			assert(winner({ 0, 0, 480 }, { 0, 0, 480 }) == 0, 'then nobody')
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Test play: both rounds begin by themselves, with nobody pressing a key")
	{
		DemoProjectLoaded project;
		DuelScene duel(nullptr, { { "timed", 0.0 } });
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			s = Server.new(d.world, function(peer, data) sent[#sent + 1] = { peer = peer, data = data } end)
			for id, role in ipairs({ 'guard', 'thief' }) do
				s.peers[id] = { id = id, bad = 0, age = 0 }
				s:join(s.peers[id], { version = P.VERSION, role = role })
			end
			for round = 1, 2 do
				ticks(3)
				assert(s.phase == 'playing' and s.round == round, s.phase .. ' ' .. s.round)
				assert(P.count(s.thief.order, 3) == 2 and s.time_left > 479)
				local guard, thief = s.players.guard.state.position, s.players.thief.state.position
				ticks(30, P.FORWARD, P.FORWARD)
				assert(s.players.guard.state.position:distance(guard) > 0.3 and s.players.thief.state.position:distance(thief) > 0.3, 'both move')
				s:end_round('time')
				ticks(R.ticks(R.quick_over_time) - 1)
			end
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
		CHECK(KeyCodeFromName("KeypadEnter") == Key::KeypadEnter);
		CHECK(KeyCodeFromName("Keypad3") == Key::Keypad3);
	}

	TEST_CASE("The thief's gauge shows what the server reckons with: walking, crouching, leaning, and when a torch goes out")
	{
		DemoProjectLoaded project;
		std::string error;
		Ref<NetSession> session = NetSession::Listen(NetSession::LocalAddress, 0, 4, error);
		REQUIRE_MESSAGE(session, error);
		DuelScene server(session, { { "timed", 0.0 }, { "spawn_thief", std::string("-3.4 -13.6 90") },
			{ "spawn_guard", std::string("20 -4 0") } }); // far off: his shadow is the one thing the gauge does not know of
		DuelScene guard(NetSession::Connect(NetSession::LocalAddress, session->GetPort(), {}, error), BotValues("guard", "Dummy", 1.0));
		DuelScene thief(NetSession::Connect(NetSession::LocalAddress, session->GetPort(), {}, error), BotValues("thief", "Dummy", 2.0));
		const std::string start = std::string(DuelLua) + R"(
			C, W = d.client, d.world
			local Keys = require('Scripts/Pvp/Bots/Keys')
			local k, n, stage = Keys.new(1), 0, 1
			local ways = { vec3(-1.5, 0, -11), vec3(3.4, 0, -13.9) }
			seen = {}
			k.think = function(view)
				if view.phase == 'choosing' then k.press('1') k.press('2') k.press('Enter') return end
				if view.phase ~= 'playing' then return end
				n = n + 1
				k.held = {}
				if stage == 1 then if k.walk(view, ways[1]) then stage, n = 2, 0 end
				elseif stage == 2 then k.stand() if n == 1 then k.press('C') elseif n == 40 then stage, n = 3, 0 end
				elseif stage == 3 then k.stand() k.held = { E = true } if n == 60 then stage, n = 4, 0 k.press('C') end
				elseif stage == 4 then if k.walk(view, ways[2]) then stage, n = 5, 0 end
				elseif stage == 5 then k.stand() if n > 20 then k.held = { F = true } end if n > 170 then stage, n = 6, 0 end
				else k.stand() end
				at_stage = stage
			end
			C.controls.source = k
			return 'ready')";
		bool ready = false;
		// What the server reckons of him on every tick, by the lights as they are.
		server.Lua(std::string(DuelLua) + "S, L, T, told = d.server, d.world.light, d.world.entities.thief, {}");
		const char* reckon = R"(
			local p = S.players.thief
			if p and S.phase == 'playing' then
				table.insert(told, L:falls_on(p.state.position, p.state.height, T, require('Scripts/Pvp/Move').aside(p.state)))
				if #told > 20 then table.remove(told, 1) end
				return string.format('%.4f %.4f', math.min(table.unpack(told)), math.max(table.unpack(told)))
			end
			return '')";
		float low = 1.0f, high = 0.0f, worst = 0.0f, last = 1.0f;
		int compared = 0, stages = 0;
		std::vector<float> earlier; // his own screen is ahead of the server
		for (int frame = 0; frame < 60 * 40 && stages < 6; frame++)
		{
			server.Step();
			guard.Step();
			thief.Step();
			std::this_thread::sleep_for(std::chrono::microseconds(500));
			if (!ready)
				ready = thief.Lua("local d = scene.find('Duel'):script() return d.client ~= nil and d.client.snapshot ~= nil") == "true" && thief.Lua(start) == "\"ready\"";
			const std::string span = server.Lua(reckon);
			const std::string shown = thief.Lua("local d = scene.find('Duel'):script() return d.client and d.client.snapshot and d.client.snapshot.phase == 'playing' and d.falls and string.format('%.4f %d', d.falls, at_stage or 0) or ''");
			if (span.size() < 5 || shown.size() < 5)
				continue;
			float least = 0.0f, most = 0.0f, falls = 0.0f;
			REQUIRE(std::sscanf(span.c_str(), "\"%f %f", &least, &most) == 2);
			REQUIRE(std::sscanf(shown.c_str(), "\"%f %d", &falls, &stages) == 2);
			earlier.push_back(falls);
			if (++compared < 30)
				continue;
			const float then = earlier[earlier.size() - 10];
			if (std::max(least - then, then - most) > worst)
			{
				worst = std::max(least - then, then - most);
				MESSAGE("tick " << compared << ", stage " << stages << ": " << then << " against " << least << " to " << most);
			}
			low = std::min(low, falls);
			high = std::max(high, falls);
			last = falls;
		}
		CHECK(stages == 6);
		for (int i = 0; i < 40; i++)
		{
			server.Step();
			guard.Step();
			thief.Step();
			std::this_thread::sleep_for(std::chrono::microseconds(500));
		}
		// The torch is out for both, and the gauge has come down with it.
		CHECK(server.Lua("return L:lit(1)") == "false");
		const std::string end = thief.Lua("local d = scene.find('Duel'):script() return string.format('%.4f %.4f', d.falls, d.client.glow)");
		float falls = 0.0f, glow = 0.0f;
		REQUIRE(std::sscanf(end.c_str(), "\"%f %f", &falls, &glow) == 2);
		MESSAGE("compared " << compared << ", gauge from " << low << " to " << high << ", at most " << worst << " off; by the torch " << last << ", out: " << falls);
		CHECK(compared > 300);
		CHECK(worst < 0.03f);
		CHECK(high > low + 0.3f);
		CHECK(falls < high - 0.3f);
		CHECK(std::abs(glow - falls) < 0.03f);
		CHECK(server.Errors() == "");
		CHECK(thief.Errors() == "");
	}

	TEST_CASE("The gauge's pictures: out is out, every one after it is brighter, and all of its inside takes part")
	{
		DemoProjectLoaded project;
		const std::shared_ptr<const TextureData> sheet = AssetManager::GetTexture("Hud/LightGauge.png");
		REQUIRE(sheet);
		REQUIRE(AssetManager::GetTexture("Hud/LightGaugeGlow.png"));
		DuelScene duel;
		const std::string layout = duel.Lua("local B = require('Scripts/LightGem').BRIGHT return B.frames .. ' ' .. B.columns");
		int frames = 0, columns = 0;
		REQUIRE(std::sscanf(layout.c_str(), "\"%d %d", &frames, &columns) == 2);
		const int wide = static_cast<int>(sheet->Width) / columns, high = static_cast<int>(sheet->Height) / (frames / columns);
		// The mean of a part of a picture (shares of its size), red and blue.
		const auto mean = [&](int frame, float x0, float y0, float x1, float y1) {
			glm::vec2 sum(0.0f);
			int count = 0;
			for (int y = int(y0 * high); y < int(y1 * high); y++)
				for (int x = int(x0 * wide); x < int(x1 * wide); x++, count++)
				{
					const uint8_t* pixel = sheet->Pixels.data() + ((frame / columns * high + y) * int(sheet->Width) + frame % columns * wide + x) * 4;
					sum += glm::vec2(pixel[0], pixel[2]) / 255.0f;
				}
			return sum / float(count);
		};
		glm::vec2 coil(0.0f), corner(0.0f);
		for (int frame = 0; frame < frames; frame++)
		{
			CAPTURE(frame);
			const glm::vec2 middle = mean(frame, 0.3f, 0.35f, 0.7f, 0.65f), inside = mean(frame, 0.1f, 0.14f, 0.2f, 0.26f);
			if (frame == 0)
			{
				CHECK(middle.r < 0.2f);
				CHECK(middle.r < middle.g + 0.06f); // no red in it
			}
			else
			{
				CHECK(middle.r > coil.r);
				CHECK(inside.r > corner.r); // the case's far corner too
			}
			coil = middle, corner = inside;
		}
		CHECK(corner.r > 0.8f);
		// Drawn: the two pictures either side of the value, the second as strong as it is near; at nought only the first and no glow.
		const auto drawn = [&](const char* value) {
			const OverlayList& overlay = duel.SceneInstance.GetOverlay();
			const size_t before = overlay.GetImages().size();
			duel.Lua(std::string("local G = require('Scripts/LightGem') G.draw(") + value + ", 400, 300, G.BRIGHT)");
			return std::vector<OverlayImage>(overlay.GetImages().begin() + before, overlay.GetImages().end());
		};
		CHECK(drawn("0").size() == 1);
		CHECK(drawn("0")[0].UvMin == glm::vec2(0.0f));
		const std::vector<OverlayImage> half = drawn("0.5");
		REQUIRE(half.size() == 3);
		CHECK(half[1].UvMin == glm::vec2(0.75f, 0.25f));
		CHECK(half[2].UvMin == glm::vec2(0.0f, 0.5f));
		CHECK(half[2].Color.a == doctest::Approx(0.5f));
		CHECK(drawn("1").back().UvMax == glm::vec2(1.0f));
		// It warms up fast, cools more slowly, and then is out.
		CHECK(duel.Lua(R"(
			local G = require('Scripts/LightGem')
			local up, down, n = 0, 1, 0
			for i = 1, 6 do up, down = G.follow(up, 1, 1 / 60), G.follow(down, 0, 1 / 60) end
			assert(up > 0.8 and down > 0.3 and down < 0.5, up .. ' ' .. down)
			while down > 0 do down, n = G.follow(down, 0, 1 / 60), n + 1 end
			return n < 30)") == "true");
	}

	TEST_CASE("Two bots play a whole match over the network, and both see what the server decides")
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
		DuelScene server(session, { { "round_time", 8.0 }, { "choose_time", 3.0 }, { "matches", 1.0 } });
		DuelScene first(NetSession::Connect(NetSession::LocalAddress, session->GetPort(), conditions, error), BotValues("guard", "Player", 1.0));
		DuelScene second(NetSession::Connect(NetSession::LocalAddress, session->GetPort(), conditions, error), BotValues("thief", "Player", 2.0));

		// In real time: on a bad line the delays are real. A clean one needs only a moment for the datagrams.
		Clock::time_point next = Clock::now();
		for (int frame = 0; frame < 60 * 60 && !server.SceneInstance.GetRequestedQuit(); frame++)
		{
			server.Step();
			first.Step();
			second.Step();
			next += std::chrono::microseconds(clean ? 2000 : 16667);
			std::this_thread::sleep_until(next);
		}
		for (int i = 0; i < 20; i++)
		{
			first.Step();
			second.Step();
		}
		CHECK(server.Errors() == "");
		CHECK(first.Errors() == "");
		CHECK(second.Errors() == "");
		REQUIRE(server.SceneInstance.GetRequestedQuit());
		CHECK(*server.SceneInstance.GetRequestedQuit() == 0);
		CHECK(server.Lua(std::string(DuelLua) + "return #d.server.scores == 2 and d.server.scores[1].seat == 2 and d.server.scores[2].seat == 1") == "true");
		const std::string winner = server.Lua(std::string(DuelLua) + "return d.server.winner(d.server.scores)");
		CHECK(first.Lua(std::string(DuelLua) + "return d.client.last_result") == winner);
		CHECK(second.Lua(std::string(DuelLua) + "return d.client.last_result") == winner);
		// The roles were swapped on both screens, and each moves his own body only.
		CHECK(first.Lua(std::string(DuelLua) + "return d.client.role == 'thief' and d.client.seat == 1 and scene.find('Thief'):has('CharacterController') and not scene.find('Guard'):has('CharacterController')") == "true");
		CHECK(second.Lua(std::string(DuelLua) + "return d.client.role == 'guard' and d.client.seat == 2 and scene.find('Guard'):has('CharacterController') and not scene.find('Thief'):has('CharacterController')") == "true");
		CHECK(second.Lua(std::string(DuelLua) + "return d.client.state.position:distance(d.world.spawns.guard.position) > 0.5") == "true");
	}

	TEST_CASE("The match's code: both have to give it, five wrong ones from an address are enough, and no log has it")
	{
		DemoProjectLoaded project;
		std::vector<std::string> log;
		const Log::SinkHandle sink = Log::AddSink([&log](const LogMessage& message) { log.push_back(message.Text); });
		DuelScene duel(nullptr, { { "match_code", std::string("blue-lamp-77") } });
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			s = Server.new(d.world, function(peer, data) sent[#sent + 1] = { peer = peer, data = data } end)
			local peers = 0
			local function try(code, address, role)
				peers, sent = peers + 1, {}
				s.peers[peers] = { id = peers, bad = 0, age = 0, address = address }
				s:on_message(s.peers[peers], P.hello(role, code))
				local answer = P.decode_answer(sent[1].data)
				return answer.refused or 'in'
			end
			assert(try('blue-lamp-77', 1, 'guard') == 'in')
			assert(try('', 2) == 'code' and try('blue-lamp-7', 2) == 'code' and try('blue-lamp-777', 2) == 'code' and try('BLUE-LAMP-77', 2) == 'code')
			assert(try('xlue-lamp-77', 2) == 'code')
			assert(try('blue-lamp-77', 2) == 'guesses', 'he guesses on')
			assert(s.players.thief == nil)
			assert(try('blue-lamp-77', 3, 'guard') == 'taken')
			s.age = s.age + 61
			assert(try('blue-lamp-77', 2, 'thief') == 'in')
			assert(s.players.guard.token ~= s.players.thief.token and #s.players.guard.token == 16)
			for i = 1, 500 do try('wrong-' .. i, 1000 + i) end
			s.age = s.age + 61
			try('wrong', 7)
			local kept = 0
			for _ in pairs(s.guesses) do kept = kept + 1 end
			assert(kept == 1, 'old guesses are kept')
			return 'fine')") == "\"fine\"");
		Log::RemoveSink(sink);
		size_t strangers = 0;
		for (const std::string& line : log)
		{
			CHECK(line.find("blue-lamp") == std::string::npos);
			CHECK(line.find("wrong-") == std::string::npos);
			strangers += line.find("strangers:") != std::string::npos;
		}
		CHECK(strangers >= 1);
		CHECK(strangers <= 4); // five hundred of them: counted, not listed
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Who loses his connection comes back to his place: all stands still meanwhile, for both")
	{
		DemoProjectLoaded project;
		DuelScene duel;
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			match(3, {})
			put('guard', 0, 4, 0) put('thief', 10, 12, 0)
			ticks(30, P.FORWARD)
			local guard, thief = s.players.guard, s.players.thief
			s.thief.wounds, s.thief.loot = 1, 40
			thief.effects.stun_until, guard.effects.blind_until = s.tick + 100, s.tick + 80
			local left, at, fuel, stun = s.time_left, guard.state.position, s.lamp.fuel, thief.effects.stun_until - s.tick
			s:leave(s.peers[2])
			sent = {}
			ticks(300, P.FORWARD | P.STRIKE)
			assert(s.phase == 'playing' and s.time_left == left and s.lamp.fuel == fuel, 'time runs')
			assert(guard.state.position:distance(at) < 0.01 and s.thief.wounds == 1, 'the one who stayed goes on')
			assert(thief.effects.stun_until - s.tick == stun)
			assert(math.abs(last(1).waits - (R.rejoin_time - 5)) <= 1 and #kinds('snapshot', 2) == 0)
			-- Somebody else has to wait or comes too late; he himself, with a game started anew and another role asked for, is let in.
			s.peers[3] = { id = 3, bad = 0, age = 0 }
			s:on_message(s.peers[3], P.hello('guard'))
			assert(s.players.thief == thief and thief.peer == 3)
			local told = P.decode_answer(sent[#sent - 1].data)
			assert(told.role == 'thief' and told.seat == 2 and P.kind(sent[#sent].data) == 'layout')
			s.peers[4] = { id = 4, bad = 0, age = 0 }
			s:on_message(s.peers[4], P.hello('thief'))
			assert(P.decode_answer(sent[#sent].data).refused == 'taken')
			-- Three seconds to find himself again, then it goes on where it was.
			ticks(2)
			assert(last(3).waits == 0 and last(3).private.loot == 40 and last(3).private.wounds == 1)
			ticks(R.ticks(R.countdown) - 4, P.FORWARD)
			assert(guard.state.position:distance(at) < 0.01 and s.time_left == left)
			ticks(30, P.FORWARD)
			assert(guard.state.position:distance(at) > 0.3 and s.time_left < left)
			-- The line changed and the server has not noticed: the token is enough, and the old connection counts no more.
			s.peers[5] = { id = 5, bad = 0, age = 0 }
			s:on_message(s.peers[5], P.hello('thief', '', guard.token))
			assert(guard.peer == 5 and s.peers[1].player == nil and not s.paused)
			s:leave(s.peers[1])
			ticks(3)
			assert(s.players.guard == guard and not s.paused, 'the old connection takes him along')
			-- All his absences together: there is no end to it otherwise.
			s:leave(s.peers[3])
			ticks(R.ticks(R.rejoin_time) - 300 - 5)
			assert(s.phase == 'playing')
			ticks(10)
			assert(s.phase == 'final' and P.decode_result(kinds('result', 5)[1]).winner == 1)
			-- The next two find the server as the first did.
			ticks(R.ticks(R.final_time) + 2)
			assert(s.phase == 'waiting')
			s:leave(s.peers[5])
			for id, role in ipairs({ 'guard', 'thief' }) do
				s.peers[10 + id] = { id = 10 + id, bad = 0, age = 0 }
				s:on_message(s.peers[10 + id], P.hello(role))
			end
			ticks(2)
			assert(s.phase == 'choosing' and s.round == 1 and #s.scores == 0 and s.players.thief.away_left == R.ticks(R.rejoin_time))
			-- Both gone: it ends by itself too.
			s:leave(s.peers[11]) s:leave(s.peers[12])
			ticks(R.ticks(R.rejoin_time) + 2)
			assert(s.phase == 'waiting' and next(s.players) == nil)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Fuzz: whatever a player sends, in every phase, the server goes on")
	{
		DemoProjectLoaded project;
		DuelScene duel(nullptr, { { "shop", 1.0 } });
		CHECK(duel.Lua(std::string(BoutLua) + R"(
			s = Server.new(d.world, function() end)
			local function enter(id, role)
				s.peers[id] = { id = id, bad = 0, age = 0 }
				s:on_message(s.peers[id], P.hello(role))
			end
			enter(1, 'guard') enter(2, 'thief')
			local first = { P.hello('thief', 'code', string.rep('x', 16)), P.choose(3), P.shop({ 1, 0, 2, 0 }, true), P.welcome('guard', 1), P.result(1, {}),
				P.inputs(1, { { buttons = 511, yaw = 9, pitch = -9, seen = 7 }, { buttons = 131071, yaw = 65535, pitch = -32768, seen = 65535 } }) }
			local phases = {}
			for i = 1, 12000 do
				local data = first[math.random(#first)]
				if math.random() < 0.3 then data = P.inputs(math.random(0, 0xFFFFFFFF), { { buttons = math.random(0, 0xFFFFFF), yaw = math.random(0, 65535), pitch = math.random(-32768, 32767), seen = math.random(0, 65535) } }) end
				if math.random() < 0.5 then
					local at = math.random(#data)
					data = data:sub(1, at - 1) .. string.char(math.random(0, 255)) .. data:sub(at + 1)
				end
				if math.random() < 0.1 then data = data:sub(1, math.random(#data)) end
				local peer = s.peers[math.random(2)]
				peer.bad = 0
				s:on_message(peer, data)
				if i % 8 == 0 then s:step() end
				if i % 2500 == 0 and s.phase == 'playing' then s:end_round('time') end
				phases[s.phase] = true
			end
			for role, player in pairs(s.players) do
				local p = player.state.position
				assert(p.x == p.x and math.abs(p.x) < 100 and math.abs(p.z) < 100, role)
				local kept = 0
				for _ in pairs(player.inputs) do kept = kept + 1 end
				assert(kept < 100, 'inputs pile up')
			end
			assert(phases.choosing and phases.shopping and phases.playing and phases.over)
			return 'fine')") == "\"fine\"");
		CHECK(duel.Errors() == "");
	}

	TEST_CASE("Over the network: a player thrown out of the match gets back into it by himself and plays on")
	{
		DemoProjectLoaded project;
		std::string error;
		Ref<NetSession> session = NetSession::Listen(NetSession::LocalAddress, 0, 8, error);
		REQUIRE_MESSAGE(session, error);
		GameState values{ { "timed", 0.0 }, { "match_code", std::string("blue-lamp-77") } };
		DuelScene server(session, values);
		GameState guard = BotValues("guard", "Player", 1.0), thief = BotValues("thief", "Player", 2.0);
		guard["match_code"] = thief["match_code"] = std::string("blue-lamp-77");
		DuelScene first(NetSession::Connect(NetSession::LocalAddress, session->GetPort(), {}, error), guard);
		DuelScene second(NetSession::Connect(NetSession::LocalAddress, session->GetPort(), {}, error), thief);
		auto until = [&](const char* condition, int frames) {
			for (int i = 0; i < frames; i++)
			{
				server.Step();
				first.Step();
				second.Step();
				std::this_thread::sleep_for(std::chrono::milliseconds(2));
				if (i % 5 == 0 && server.Lua(std::string(DuelLua) + "return " + condition) == "true")
					return true;
			}
			return false;
		};
		REQUIRE(until("d.server.phase == 'playing' and d.server.time_left < 478", 2000));
		server.Lua(std::string(DuelLua) + "old, left = d.server.players.thief.peer, d.server.time_left net.disconnect(old)");
		REQUIRE(until("d.server.players.thief.peer ~= nil and d.server.players.thief.peer ~= old and not d.server.paused", 1000));
		CHECK(server.Lua(std::string(DuelLua) + "return d.server.time_left > left - 0.5") == "true"); // it stood still meanwhile
		REQUIRE(until("d.server.time_left < left - 2", 1000));
		CHECK(second.Lua(std::string(DuelLua) + "return d.client.status == 'playing' and d.client.role == 'thief' and d.client.gone_since == nil") == "true");
		// What he sees of himself is where the server has him.
		const std::string there = server.Lua(std::string(DuelLua) + "return d.server.players.thief.ack > 60 and d.server.players.thief.starved < 200");
		CHECK(there == "true");
		CHECK(second.Lua(std::string(DuelLua) + "return d.client.snapshot.ack > 60 and d.client.stats.max_error < 0.8") == "true");
		CHECK(server.Errors() == "");
		CHECK(first.Errors() == "");
		CHECK(second.Errors() == "");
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
			cheat->Send(NetSession::ServerPeer, std::string{ '\x01', version, '\0', '\x02' } + std::string(17, '\0'), true); // hello, the thief, no token and no code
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
					data.append(8, '\0'); // the buttons' other two thirds, yaw, pitch, the moment seen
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
