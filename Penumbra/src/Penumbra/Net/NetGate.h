#pragma once

#include "Penumbra/Core/Base.h"

#include <cstdint>
#include <unordered_map>

namespace Penumbra {

	// So much at once, and so much more every second.
	struct NetAllowance
	{
		float PerSecond = 0.0f;
		float AtOnce = 0.0f;
	};

	// What a server takes from whoever writes to its port. Meant for real time: a player sends 60 datagrams a second.
	struct NetLimits
	{
		NetAllowance CallsPerAddress{ 2.0f, 6.0f };   // datagrams that ask for a connection, from one IPv4 address
		NetAllowance Calls{ 40.0f, 40.0f };           // the same, from all of them together
		NetAllowance Datagrams{ 240.0f, 480.0f };     // of one connected peer
		NetAllowance Bytes{ 48000.0f, 96000.0f };
		NetAllowance Messages{ 600.0f, 1200.0f };     // above it the connection is closed: a datagram holds many small ones
		uint32_t HalfOpen = 16;                       // connections that have asked and not yet proved their address
		uint32_t HalfOpenMs = 3000;                   // for how long one may stay so
		uint32_t PeersPerAddress = 4;
		uint32_t SilentMs = 5000;                     // a peer of whom nothing at all has come for so long is given up (NetConditions)
	};

	// Counts what comes against the limits. Knows nothing of sockets; time is the caller's, in seconds, and never goes back.
	class NetGate
	{
	public:
		explicit NetGate(const NetLimits& limits) : m_Limits(limits), m_Calls(limits.Calls) {}

		const NetLimits& GetLimits() const { return m_Limits; }

		// May this address ask for a connection now?
		bool AdmitCall(uint32_t address, double now);
		// May this datagram of a connected peer in?
		bool AdmitDatagram(uint32_t peer, size_t bytes, double now);
		// And this message of his?
		bool AdmitMessage(uint32_t peer, double now);
		// A new connection in this place: it starts afresh.
		void Forget(uint32_t peer) { m_Peers.erase(peer); }

		size_t GetAddressCount() const { return m_Addresses.size(); }

	private:
		struct Bucket
		{
			Bucket() = default;
			explicit Bucket(const NetAllowance& allowance) : Left(allowance.AtOnce) {}

			void Fill(const NetAllowance& allowance, double now);
			bool Take(const NetAllowance& allowance, float amount, double now);

			float Left = 0.0f;
			double Since = -1.0; // not yet used
		};

		struct Peer
		{
			Bucket Datagrams, Bytes, Messages;
		};

		Peer& PeerAt(uint32_t peer);

	private:
		NetLimits m_Limits;
		Bucket m_Calls;
		std::unordered_map<uint32_t, Bucket> m_Addresses; // those that have called lately
		std::unordered_map<uint32_t, Peer> m_Peers;
	};

}
