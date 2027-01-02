#pragma once

#include "Penumbra/Core/Base.h"
#include "Penumbra/Net/NetGate.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Penumbra {

	// A bad line on purpose, so a match on one computer can be tested as if it went over the internet (docs/Multiplayer.md).
	struct NetConditions
	{
		float PingMs = 0.0f;      // added to the round trip, half of it each way
		float JitterMs = 0.0f;    // each datagram is up to this much later still (uniform), so some overtake others
		float LossPercent = 0.0f; // of the datagrams, each way
		uint64_t Seed = 1;        // which datagrams are lost and late

		// A server of which nothing at all has come for so long is given up; 0: ENet's own judgement, which takes about 15 s.
		// For programs that run in real time, where something comes many times a second.
		uint32_t SilentMs = 0;

		bool IsClean() const { return PingMs <= 0.0f && JitterMs <= 0.0f && LossPercent <= 0.0f; }
	};

	enum class NetEventType
	{
		Connected,
		Disconnected, // left, timed out or (a client) never got through
		Message
	};

	struct NetEvent
	{
		NetEventType Type = NetEventType::Message;
		uint32_t Peer = 0;
		std::string Data;     // Message only: the bytes as sent
		uint32_t Address = 0; // Connected at a server only: the peer's IPv4 address, without its port
	};

	struct NetStatistics
	{
		uint32_t RoundTripMs = 0; // of the first connected peer, as ENet measures it
		uint64_t BytesSent = 0;   // UDP payloads, ENet's headers and acknowledgements included
		uint64_t BytesReceived = 0;
		uint64_t DatagramsSent = 0;
		uint64_t DatagramsReceived = 0;
		uint64_t DatagramsRefused = 0; // of those received: thrown away unread (NetLimits)
	};

	// One end of a UDP connection (ENet): a server that listens or a client of one server. It carries bytes and knows
	// nothing of the game. It is not a layer of security: nothing is encrypted and whoever knows the address may connect, so
	// everything received is untrusted input to the scripts that read it. With limits a server also throws away what is too
	// much or not ENet's, and sends nobody whose address is not proved more than he sent.
	class NetSession
	{
	public:
		static constexpr size_t MaxMessageBytes = 1024;  // longer messages are refused on both ends
		static constexpr uint32_t ServerPeer = 1;        // what a client calls its server
		static constexpr const char* LocalAddress = "127.0.0.1";

		// Port 0 takes a free one (GetPort). bindAddress: only packets sent to that address of this machine arrive; the
		// default hears nobody but this machine. nullptr with a message on failure.
		// limits: for a server that plays in real time; without them it takes all there is.
		static Scope<NetSession> Listen(const std::string& bindAddress, uint16_t port, size_t maxPeers, std::string& error,
			const std::optional<NetLimits>& limits = std::nullopt);
		// Returns at once; Connected (or Disconnected) comes with Poll.
		static Scope<NetSession> Connect(const std::string& host, uint16_t port, const NetConditions& conditions, std::string& error);
		// A client whose connection is gone tries again; Connected or Disconnected follows. False: it still has one, or is a server.
		bool Reconnect();
		// Says goodbye to connected peers, so they need not wait for a timeout.
		~NetSession();

		NetSession(const NetSession&) = delete;
		NetSession& operator=(const NetSession&) = delete;

		bool IsServer() const;
		uint16_t GetPort() const; // the server's own port; 0 for a client

		// What arrived since the last call, in order. Also keeps the connection alive: call it every frame.
		std::vector<NetEvent> Poll();
		// Reliable messages arrive once and in order; the others may be lost, and one that a newer one overtook is dropped.
		// Goes out with the next Flush or Poll. False: no such peer, or the message is empty or too long.
		bool Send(uint32_t peer, std::string_view data, bool reliable);
		void Flush();
		// Closes the connection once what was sent reliably has arrived; Disconnected follows.
		void Disconnect(uint32_t peer);

		NetStatistics GetStatistics() const;

	private:
		NetSession();

	private:
		struct Impl;
		Scope<Impl> m_Impl;
	};

	// Reads "host:port". False with a message when it is not one.
	bool ParseNetAddress(std::string_view text, std::string& host, uint16_t& port, std::string& error);

}
