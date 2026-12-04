#pragma once
#include "NetSocket.h"
#include <memory>
#include <string>

namespace Krampus
{
	/// <summary>
	/// The LAN / internet transport: TCP for the reliable channel, one UDP socket for the unreliable one (shared by every connection,
	/// sorted by the address that sends). A client opens its UDP link by itself: it gives the host a token over TCP, then sends it by
	/// UDP until the host answers. Until then (or when UDP is blocked) HasUnreliable is false and the messages go by TCP.
	/// </summary>
	class TcpTransport final : public NetTransport
	{
	public:
		struct Link;

		/// <summary>Host: listens on _port (TCP, and UDP on the same port). nullptr and _error when the TCP port is taken.</summary>
		static std::unique_ptr<TcpTransport> Listen(unsigned short _port, std::string& _error);

		/// <summary>Client: the transport, and in _socket the connection to the host (Connecting: the connect runs on its own thread).</summary>
		static std::unique_ptr<TcpTransport> Connect(const sf::IpAddress& _address, unsigned short _port, std::unique_ptr<NetSocket>& _socket);

		explicit TcpTransport(std::shared_ptr<Link> _link);
		~TcpTransport() override;

		std::unique_ptr<NetSocket> Accept() override;
		unsigned short GetPort() const { return listener.getLocalPort(); }
		void Update(float _dt) override;

	private:
		std::shared_ptr<Link>	link;
		sf::TcpListener			listener;
	};
}
