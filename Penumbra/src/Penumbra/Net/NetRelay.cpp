#include "pnpch.h"
#include "Penumbra/Net/NetRelay.h"

#include <enet/enet.h>

#include <chrono>
#include <queue>
#include <random>

namespace Penumbra {

	namespace {

		using Clock = std::chrono::steady_clock;

		struct DelayedDatagram
		{
			Clock::time_point Due;
			uint64_t Order = 0; // equal times leave in the order they came
			bool ToServer = false;
			std::string Data;

			bool operator>(const DelayedDatagram& other) const { return Due != other.Due ? Due > other.Due : Order > other.Order; }
		};

		constexpr size_t MaxDatagramBytes = 4096;
		constexpr auto PollInterval = std::chrono::microseconds(500);

		ENetSocket OpenSocket(uint32_t host, std::string& error)
		{
			const ENetSocket socket = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
			if (socket == ENET_SOCKET_NULL)
			{
				error = "cannot create a UDP socket";
				return socket;
			}
			ENetAddress address{};
			address.host = host;
			address.port = 0;
			if (enet_socket_bind(socket, &address) < 0 || enet_socket_set_option(socket, ENET_SOCKOPT_NONBLOCK, 1) < 0)
			{
				error = "cannot bind a UDP socket";
				enet_socket_destroy(socket);
				return ENET_SOCKET_NULL;
			}
			return socket;
		}

	}

	struct NetRelay::Sockets
	{
		ENetSocket Client = ENET_SOCKET_NULL; // the client's side
		ENetSocket Server = ENET_SOCKET_NULL; // the server's side
		ENetAddress ServerAddress{};

		~Sockets()
		{
			if (Client != ENET_SOCKET_NULL)
				enet_socket_destroy(Client);
			if (Server != ENET_SOCKET_NULL)
				enet_socket_destroy(Server);
		}
	};

	Scope<NetRelay> NetRelay::Start(const std::string& serverHost, uint16_t serverPort, const NetConditions& conditions, std::string& error)
	{
		Scope<NetRelay> relay(new NetRelay()); // private constructor
		relay->m_Sockets = CreateScope<Sockets>();
		relay->m_Conditions = conditions;
		Sockets& sockets = *relay->m_Sockets;
		if (enet_address_set_host(&sockets.ServerAddress, serverHost.c_str()) < 0)
		{
			error = std::format("cannot find the host '{}'", serverHost);
			return nullptr;
		}
		sockets.ServerAddress.port = serverPort;

		ENetAddress local{};
		enet_address_set_host_ip(&local, NetSession::LocalAddress);
		sockets.Client = OpenSocket(local.host, error);
		if (sockets.Client == ENET_SOCKET_NULL)
			return nullptr;
		sockets.Server = OpenSocket(ENET_HOST_ANY, error);
		if (sockets.Server == ENET_SOCKET_NULL)
			return nullptr;
		ENetAddress bound{};
		if (enet_socket_get_address(sockets.Client, &bound) < 0)
		{
			error = "cannot read the relay's port";
			return nullptr;
		}
		relay->m_Port = bound.port;
		relay->m_Thread = std::thread([raw = relay.get()]() { raw->Run(); });
		return relay;
	}

	NetRelay::~NetRelay()
	{
		m_Stop = true;
		if (m_Thread.joinable())
			m_Thread.join();
	}

	void NetRelay::Run()
	{
		std::mt19937_64 random(m_Conditions.Seed);
		std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
		std::priority_queue<DelayedDatagram, std::vector<DelayedDatagram>, std::greater<>> queue;
		std::vector<char> bytes(MaxDatagramBytes);
		ENetAddress clientAddress{};
		bool hasClient = false;
		uint64_t order = 0;

		auto receive = [&](ENetSocket socket, bool toServer) {
			while (true)
			{
				ENetBuffer buffer{};
				buffer.data = bytes.data();
				buffer.dataLength = bytes.size();
				ENetAddress from{};
				const int length = enet_socket_receive(socket, &from, &buffer, 1);
				if (length <= 0)
					return; // nothing (more) there; a refused port is an error of the moment, ENet's timeout deals with it
				if (toServer)
				{
					clientAddress = from;
					hasClient = true;
				}
				else if (from.host != m_Sockets->ServerAddress.host || from.port != m_Sockets->ServerAddress.port)
					continue; // a stranger
				if (uniform(random) * 100.0f < m_Conditions.LossPercent)
					continue;
				const float delayMs = m_Conditions.PingMs * 0.5f + uniform(random) * m_Conditions.JitterMs;
				queue.push({ Clock::now() + std::chrono::microseconds(static_cast<int64_t>(delayMs * 1000.0f)), order++, toServer,
					std::string(bytes.data(), static_cast<size_t>(length)) });
			}
		};

		while (!m_Stop)
		{
			receive(m_Sockets->Client, true);
			receive(m_Sockets->Server, false);
			const Clock::time_point now = Clock::now();
			while (!queue.empty() && queue.top().Due <= now)
			{
				DelayedDatagram datagram = queue.top();
				queue.pop();
				if (!datagram.ToServer && !hasClient)
					continue;
				ENetBuffer buffer{};
				buffer.data = datagram.Data.data();
				buffer.dataLength = datagram.Data.size();
				enet_socket_send(datagram.ToServer ? m_Sockets->Server : m_Sockets->Client,
					datagram.ToServer ? &m_Sockets->ServerAddress : &clientAddress, &buffer, 1);
			}
			std::this_thread::sleep_for(PollInterval);
		}
	}

}
