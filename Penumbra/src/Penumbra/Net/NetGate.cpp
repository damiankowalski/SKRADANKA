#include "pnpch.h"
#include "Penumbra/Net/NetGate.h"

namespace Penumbra {

	namespace {

		// Addresses kept before those that have been quiet are let go. The limit for all calls together keeps it near this.
		constexpr size_t RememberedAddresses = 256;

	}

	void NetGate::Bucket::Fill(const NetAllowance& allowance, double now)
	{
		if (Since >= 0.0)
			Left = std::min(allowance.AtOnce, Left + static_cast<float>(now - Since) * allowance.PerSecond);
		Since = now;
	}

	bool NetGate::Bucket::Take(const NetAllowance& allowance, float amount, double now)
	{
		Fill(allowance, now);
		if (Left < amount)
			return false;
		Left -= amount;
		return true;
	}

	bool NetGate::AdmitCall(uint32_t address, double now)
	{
		const auto known = m_Addresses.find(address);
		if (known != m_Addresses.end() && !known->second.Take(m_Limits.CallsPerAddress, 1.0f, now))
			return false; // and takes nothing from the others' share
		if (!m_Calls.Take(m_Limits.Calls, 1.0f, now))
			return false;
		if (known != m_Addresses.end())
			return true;
		if (m_Addresses.size() >= RememberedAddresses)
		{
			std::erase_if(m_Addresses, [&](auto& entry) {
				entry.second.Fill(m_Limits.CallsPerAddress, now);
				return entry.second.Left >= m_Limits.CallsPerAddress.AtOnce;
			});
		}
		return m_Addresses.emplace(address, Bucket(m_Limits.CallsPerAddress)).first->second.Take(m_Limits.CallsPerAddress, 1.0f, now);
	}

	NetGate::Peer& NetGate::PeerAt(uint32_t peer)
	{
		return m_Peers.try_emplace(peer, Peer{ Bucket(m_Limits.Datagrams), Bucket(m_Limits.Bytes), Bucket(m_Limits.Messages) }).first->second;
	}

	bool NetGate::AdmitDatagram(uint32_t peer, size_t bytes, double now)
	{
		Peer& entry = PeerAt(peer);
		return entry.Datagrams.Take(m_Limits.Datagrams, 1.0f, now) && entry.Bytes.Take(m_Limits.Bytes, static_cast<float>(bytes), now);
	}

	bool NetGate::AdmitMessage(uint32_t peer, double now)
	{
		return PeerAt(peer).Messages.Take(m_Limits.Messages, 1.0f, now);
	}

}
