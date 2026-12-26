#pragma once

#include "Penumbra/Core/Base.h"
#include "Penumbra/Net/NetSession.h"

#include <atomic>
#include <string>
#include <thread>

namespace Penumbra {

	// The bad line of NetConditions: a UDP relay on this machine between one client and the server. It works on whole
	// datagrams, below ENet, so acknowledgements and resent packets are late and lost like everything else, as on a real
	// line. Its own thread, so the delays do not depend on the frame rate.
	class NetRelay
	{
	public:
		// The client then connects to 127.0.0.1:GetPort(). nullptr with a message on failure. ENet must be initialized.
		static Scope<NetRelay> Start(const std::string& serverHost, uint16_t serverPort, const NetConditions& conditions,
			std::string& error);
		~NetRelay();

		NetRelay(const NetRelay&) = delete;
		NetRelay& operator=(const NetRelay&) = delete;

		uint16_t GetPort() const { return m_Port; }

	private:
		NetRelay() = default;
		void Run();

	private:
		struct Sockets;
		Scope<Sockets> m_Sockets;
		NetConditions m_Conditions;
		uint16_t m_Port = 0;
		std::atomic<bool> m_Stop = false;
		std::thread m_Thread;
	};

}
