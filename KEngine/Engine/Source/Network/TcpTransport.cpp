#include "TcpTransport.h"
#include "Utilities/Debug/Logger.h"
#include <deque>
#include <future>
#include <optional>
#include <random>

using namespace Krampus;

namespace
{
	// Packets of the transport itself, never handed to the NetworkManager (its packet types are all below 0xF0).
	constexpr std::uint8_t UdpHello	= 0xF0;		// client -> host, by TCP once then by UDP until answered: token
	constexpr std::uint8_t UdpAck		= 0xF1;		// host -> client (UDP)
	constexpr float HelloInterval		= 0.5f;
	constexpr size_t MaxQueued			= 256;		// unreliable packets waiting to be read, per connection (more are dropped)

	std::uint8_t FirstByte(const sf::Packet& _packet)
	{
		return _packet.getDataSize() > 0 ? static_cast<const std::uint8_t*>(_packet.getData())[0] : 0;
	}

	class TcpNetSocket;
}

struct TcpTransport::Link
{
	sf::UdpSocket				udp;
	bool						udpBound	= false;
	std::vector<TcpNetSocket*>	sockets;	// every connection alive, to sort the UDP packets
};

namespace
{
	class TcpNetSocket final : public NetSocket
	{
	public:
		sf::TcpSocket						tcp;
		std::shared_ptr<TcpTransport::Link>	link;		// shared: a socket may outlive its transport
		bool								client		= false;
		std::uint32_t						token		= 0;	// client: chosen at connect; host: the one the client sent by TCP
		std::optional<sf::IpAddress>		udpAddress;			// client: the host; host: learnt from the UDP hello
		unsigned short						udpPort		= 0;
		bool								udpReady	= false;
		float								helloTimer	= 0.f;
		std::deque<sf::Packet>				unreliable;			// UDP packets sorted here by TcpTransport::Update
		State								state		= State::Connected;
		std::future<sf::Socket::Status>		connecting;

		explicit TcpNetSocket(std::shared_ptr<TcpTransport::Link> _link) : link(std::move(_link)) { link->sockets.push_back(this); }

		~TcpNetSocket() override
		{
			if (connecting.valid()) connecting.wait();	// the thread uses tcp
			std::erase(link->sockets, this);
		}

		sf::Socket::Status send(sf::Packet& _packet) override { return tcp.send(_packet); }

		sf::Socket::Status receive(sf::Packet& _packet, bool& _unreliable) override
		{
			for (;;)
			{
				const sf::Socket::Status _status = tcp.receive(_packet);
				if (_status == sf::Socket::Status::Done)
				{
					if (!client && FirstByte(_packet) == UdpHello)
					{
						std::uint8_t _type = 0;
						_packet >> _type >> token;
						continue;
					}
					_unreliable = false;
					return _status;
				}
				if (_status == sf::Socket::Status::NotReady && !unreliable.empty())
				{
					_packet = std::move(unreliable.front());
					unreliable.pop_front();
					_unreliable = true;
					return sf::Socket::Status::Done;
				}
				return _status;
			}
		}

		void disconnect() override { tcp.disconnect(); }
		void setBlocking(const bool _blocking) override { tcp.setBlocking(_blocking); }

		bool sendUnreliable(const sf::Packet& _packet) override
		{
			if (!udpReady || !link->udpBound) return false;
			sf::Packet _copy = _packet;
			(void)link->udp.send(_copy, *udpAddress, udpPort);	// may be lost: that is the deal
			return true;
		}

		bool HasUnreliable() const override { return udpReady && link->udpBound; }

		State GetState() override
		{
			if (state != State::Connecting || connecting.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return state;
			if (connecting.get() != sf::Socket::Status::Done)
			{
				state = State::Failed;
				return state;
			}
			if (link->udpBound)
			{
				sf::Packet _hello;
				_hello << UdpHello << token;
				(void)tcp.send(_hello);		// still blocking: sent whole
			}
			tcp.setBlocking(false);
			state = State::Connected;
			return state;
		}
	};
}

TcpTransport::TcpTransport(std::shared_ptr<Link> _link) : link(std::move(_link)) { }

TcpTransport::~TcpTransport()
{
	listener.close();
}

std::unique_ptr<TcpTransport> TcpTransport::Listen(const unsigned short _port, std::string& _error)
{
	auto _transport = std::make_unique<TcpTransport>(std::make_shared<Link>());
	_transport->listener.setBlocking(false);
	if (_transport->listener.listen(_port) != sf::Socket::Status::Done)
	{
		_error = "port " + std::to_string(_port) + " is already in use";
		return nullptr;
	}
	Link& _link = *_transport->link;
	_link.udp.setBlocking(false);
	const unsigned short _tcpPort = _transport->GetPort();		// the one the system picked when _port is 0: clients send UDP there
	_link.udpBound = _link.udp.bind(_tcpPort) == sf::Socket::Status::Done;
	if (!_link.udpBound)
		LOG_WARNING("Network: UDP port " + std::to_string(_tcpPort) + " is not available: unreliable messages will use TCP");
	return _transport;
}

std::unique_ptr<TcpTransport> TcpTransport::Connect(const sf::IpAddress& _address, const unsigned short _port, std::unique_ptr<NetSocket>& _socket)
{
	auto _transport = std::make_unique<TcpTransport>(std::make_shared<Link>());
	Link& _link = *_transport->link;
	_link.udp.setBlocking(false);
	_link.udpBound = _link.udp.bind(sf::Socket::AnyPort) == sf::Socket::Status::Done;
	if (!_link.udpBound)
		LOG_WARNING("Network: no UDP socket available: unreliable messages will use TCP");

	auto _tcp = std::make_unique<TcpNetSocket>(_transport->link);
	_tcp->client = true;
	_tcp->token = std::random_device()() | 1u;		// never 0: 0 is "no token yet" on the host
	_tcp->udpAddress = _address;
	_tcp->udpPort = _port;
	_tcp->state = NetSocket::State::Connecting;
	// A connect that cannot reach anybody blocks for seconds: it runs on its own, GetState picks the result up.
	TcpNetSocket* _raw = _tcp.get();
	_tcp->connecting = std::async(std::launch::async, [_raw, _address, _port]() { return _raw->tcp.connect(_address, _port, sf::seconds(3)); });
	_socket = std::move(_tcp);
	return _transport;
}

std::unique_ptr<NetSocket> TcpTransport::Accept()
{
	auto _socket = std::make_unique<TcpNetSocket>(link);
	if (listener.accept(_socket->tcp) != sf::Socket::Status::Done) return nullptr;
	_socket->tcp.setBlocking(false);
	return _socket;
}

void TcpTransport::Update(const float _dt)
{
	if (!link->udpBound) return;
	sf::UdpSocket& _udp = link->udp;

	// A client says hello by UDP until the host answers (the first ones may be lost, or arrive before the token sent by TCP).
	for (TcpNetSocket* _socket : link->sockets)
	{
		if (!_socket->client || _socket->udpReady || _socket->state != NetSocket::State::Connected) continue;
		_socket->helloTimer += _dt;
		if (_socket->helloTimer < HelloInterval) continue;
		_socket->helloTimer = 0.f;
		sf::Packet _hello;
		_hello << UdpHello << _socket->token;
		(void)_udp.send(_hello, *_socket->udpAddress, _socket->udpPort);
	}

	for (int _i = 0; _i < 256; ++_i)
	{
		sf::Packet _packet;
		std::optional<sf::IpAddress> _address;
		unsigned short _port = 0;
		if (_udp.receive(_packet, _address, _port) != sf::Socket::Status::Done) return;
		if (!_address) continue;

		const std::uint8_t _type = FirstByte(_packet);
		if (_type == UdpHello)
		{
			// Host: the client that sent this token over TCP talks from this address from now on.
			std::uint8_t _byte = 0;
			std::uint32_t _token = 0;
			if (!(_packet >> _byte >> _token) || _token == 0) continue;
			for (TcpNetSocket* _socket : link->sockets)
			{
				if (_socket->client || _socket->token != _token) continue;
				_socket->udpAddress = _address;
				_socket->udpPort = _port;
				_socket->udpReady = true;
				sf::Packet _ack;
				_ack << UdpAck;
				(void)_udp.send(_ack, *_address, _port);
				break;
			}
			continue;
		}

		// Anything else only from a known address.
		for (TcpNetSocket* _socket : link->sockets)
		{
			if (!_socket->udpAddress || *_socket->udpAddress != *_address || _socket->udpPort != _port) continue;
			if (!_socket->client && !_socket->udpReady) continue;
			if (_socket->client) _socket->udpReady = true;		// the host answers or already sends: the link works
			if (_type != UdpAck && _socket->unreliable.size() < MaxQueued) _socket->unreliable.push_back(std::move(_packet));
			break;
		}
	}
}
