#include "pnpch.h"
#include "Penumbra/Net/NetSession.h"

#include "Penumbra/Net/NetRelay.h"

#include <enet/enet.h>

#include <charconv>

namespace Penumbra {

	namespace {

		constexpr enet_uint8 ReliableChannel = 0;
		constexpr enet_uint8 UnreliableChannel = 1; // its own channel: a lost reliable message does not hold it up
		constexpr size_t ChannelCount = 2;
		constexpr int MaxEventsPerPoll = 1024; // a flood does not stop the frame; the rest waits for the next Poll

		// A peer that has gone silent is given up after 3 to 8 seconds.
		constexpr enet_uint32 TimeoutLimit = 32;
		constexpr enet_uint32 TimeoutMinimumMs = 3000;
		constexpr enet_uint32 TimeoutMaximumMs = 8000;

		// ENet counts nothing itself: initialized with the first session, let go with the last.
		class EnetLibrary
		{
		public:
			EnetLibrary()
			{
				std::scoped_lock lock(s_Mutex);
				if (s_Users == 0 && enet_initialize() != 0)
					return;
				s_Users++;
				m_Ready = true;
			}

			~EnetLibrary()
			{
				std::scoped_lock lock(s_Mutex);
				if (m_Ready && --s_Users == 0)
					enet_deinitialize();
			}

			EnetLibrary(const EnetLibrary&) = delete;
			EnetLibrary& operator=(const EnetLibrary&) = delete;

			bool IsReady() const { return m_Ready; }

		private:
			bool m_Ready = false;

			static inline std::mutex s_Mutex;
			static inline int s_Users = 0;
		};

	}

	struct NetSession::Impl
	{
		EnetLibrary Library; // first: the last to go
		Scope<NetRelay> Relay;
		ENetHost* Host = nullptr;
		bool Server = false;
		uint32_t NextPeer = ServerPeer;
		std::unordered_map<uint32_t, ENetPeer*> Peers; // connected ones
		// ENet's counters are 32 bits and ours to reset: added up at every Poll.
		uint64_t BytesSent = 0, BytesReceived = 0, DatagramsSent = 0, DatagramsReceived = 0;

		~Impl()
		{
			if (!Host)
				return;
			for (const auto& [id, peer] : Peers)
				enet_peer_disconnect_now(peer, 0);
			enet_host_flush(Host);
			enet_host_destroy(Host);
		}

		void CountTraffic()
		{
			BytesSent += std::exchange(Host->totalSentData, 0);
			BytesReceived += std::exchange(Host->totalReceivedData, 0);
			DatagramsSent += std::exchange(Host->totalSentPackets, 0);
			DatagramsReceived += std::exchange(Host->totalReceivedPackets, 0);
		}

		static uint32_t IdOf(const ENetPeer* peer) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(peer->data)); }
	};

	NetSession::NetSession()
		: m_Impl(CreateScope<Impl>())
	{
	}

	NetSession::~NetSession() = default;

	Scope<NetSession> NetSession::Listen(const std::string& bindAddress, uint16_t port, size_t maxPeers, std::string& error)
	{
		Scope<NetSession> session(new NetSession()); // private constructor
		Impl& impl = *session->m_Impl;
		if (!impl.Library.IsReady())
		{
			error = "cannot start the network library";
			return nullptr;
		}
		ENetAddress address{};
		if (enet_address_set_host_ip(&address, bindAddress.c_str()) < 0)
		{
			error = std::format("'{}' is not an IPv4 address to listen on", bindAddress);
			return nullptr;
		}
		address.port = port;
		impl.Server = true;
		impl.Host = enet_host_create(&address, maxPeers, ChannelCount, 0, 0);
		if (!impl.Host)
		{
			error = std::format("cannot listen on {}:{} (is the port taken?)", bindAddress, port);
			return nullptr;
		}
		impl.Host->maximumPacketSize = MaxMessageBytes;
		return session;
	}

	Scope<NetSession> NetSession::Connect(const std::string& host, uint16_t port, const NetConditions& conditions, std::string& error)
	{
		Scope<NetSession> session(new NetSession());
		Impl& impl = *session->m_Impl;
		if (!impl.Library.IsReady())
		{
			error = "cannot start the network library";
			return nullptr;
		}
		ENetAddress address{};
		if (conditions.IsClean())
		{
			if (enet_address_set_host(&address, host.c_str()) < 0)
			{
				error = std::format("cannot find the host '{}'", host);
				return nullptr;
			}
			address.port = port;
		}
		else
		{
			impl.Relay = NetRelay::Start(host, port, conditions, error);
			if (!impl.Relay)
				return nullptr;
			enet_address_set_host_ip(&address, LocalAddress);
			address.port = impl.Relay->GetPort();
		}
		impl.Host = enet_host_create(nullptr, 1, ChannelCount, 0, 0);
		if (!impl.Host)
		{
			error = "cannot create a UDP socket";
			return nullptr;
		}
		impl.Host->maximumPacketSize = MaxMessageBytes;
		if (!enet_host_connect(impl.Host, &address, ChannelCount, 0))
		{
			error = std::format("cannot connect to {}:{}", host, port);
			return nullptr;
		}
		return session;
	}

	bool NetSession::IsServer() const { return m_Impl->Server; }
	uint16_t NetSession::GetPort() const { return m_Impl->Server ? m_Impl->Host->address.port : 0; }

	std::vector<NetEvent> NetSession::Poll()
	{
		Impl& impl = *m_Impl;
		std::vector<NetEvent> events;
		ENetEvent event{};
		for (int count = 0; count < MaxEventsPerPoll && enet_host_service(impl.Host, &event, 0) > 0; count++)
		{
			switch (event.type)
			{
				case ENET_EVENT_TYPE_CONNECT:
				{
					const uint32_t id = impl.NextPeer++;
					event.peer->data = reinterpret_cast<void*>(static_cast<uintptr_t>(id));
					impl.Peers[id] = event.peer;
					enet_peer_timeout(event.peer, TimeoutLimit, TimeoutMinimumMs, TimeoutMaximumMs);
					// ENet drops unreliable messages by itself when the ping rises (its throttle). A game would rather have
					// them late: no deceleration.
					enet_peer_throttle_configure(event.peer, ENET_PEER_PACKET_THROTTLE_INTERVAL, ENET_PEER_PACKET_THROTTLE_SCALE, 0);
					events.push_back({ NetEventType::Connected, id, {} });
					break;
				}
				case ENET_EVENT_TYPE_DISCONNECT:
				{
					// A client that never got through has no id yet.
					const uint32_t id = event.peer->data ? Impl::IdOf(event.peer) : ServerPeer;
					event.peer->data = nullptr;
					impl.Peers.erase(id);
					events.push_back({ NetEventType::Disconnected, id, {} });
					break;
				}
				case ENET_EVENT_TYPE_RECEIVE:
				{
					if (event.packet->dataLength > 0)
					{
						events.push_back({ NetEventType::Message, Impl::IdOf(event.peer),
							std::string(reinterpret_cast<const char*>(event.packet->data), event.packet->dataLength) });
					}
					enet_packet_destroy(event.packet);
					break;
				}
				case ENET_EVENT_TYPE_NONE: break;
			}
		}
		impl.CountTraffic();
		return events;
	}

	bool NetSession::Send(uint32_t peer, std::string_view data, bool reliable)
	{
		const auto it = m_Impl->Peers.find(peer);
		if (it == m_Impl->Peers.end() || data.empty() || data.size() > MaxMessageBytes)
			return false;
		ENetPacket* packet = enet_packet_create(data.data(), data.size(), reliable ? static_cast<enet_uint32>(ENET_PACKET_FLAG_RELIABLE) : 0u);
		if (!packet)
			return false;
		if (enet_peer_send(it->second, reliable ? ReliableChannel : UnreliableChannel, packet) < 0)
		{
			enet_packet_destroy(packet);
			return false;
		}
		return true;
	}

	void NetSession::Flush()
	{
		enet_host_flush(m_Impl->Host);
		m_Impl->CountTraffic();
	}

	void NetSession::Disconnect(uint32_t peer)
	{
		if (const auto it = m_Impl->Peers.find(peer); it != m_Impl->Peers.end())
			enet_peer_disconnect_later(it->second, 0);
	}

	NetStatistics NetSession::GetStatistics() const
	{
		NetStatistics statistics;
		if (!m_Impl->Peers.empty())
			statistics.RoundTripMs = m_Impl->Peers.begin()->second->roundTripTime;
		statistics.BytesSent = m_Impl->BytesSent;
		statistics.BytesReceived = m_Impl->BytesReceived;
		statistics.DatagramsSent = m_Impl->DatagramsSent;
		statistics.DatagramsReceived = m_Impl->DatagramsReceived;
		return statistics;
	}

	bool ParseNetAddress(std::string_view text, std::string& host, uint16_t& port, std::string& error)
	{
		const size_t colon = text.rfind(':');
		uint16_t number = 0;
		bool valid = colon != std::string_view::npos && colon > 0;
		if (valid)
		{
			const std::string_view digits = text.substr(colon + 1);
			const auto [end, code] = std::from_chars(digits.data(), digits.data() + digits.size(), number);
			valid = code == std::errc() && end == digits.data() + digits.size() && number > 0;
		}
		if (!valid)
		{
			error = std::format("'{}' is not host:port, e.g. 127.0.0.1:7788", text);
			return false;
		}
		host = std::string(text.substr(0, colon));
		port = number;
		return true;
	}

}
