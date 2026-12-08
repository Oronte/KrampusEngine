#include "TestFramework.h"
#include "Network/NetworkManager.h"
#include <deque>
#include <thread>

using namespace Krampus;

namespace
{
	// ---- An in-memory transport: a host and its clients in the same process, no socket.

	struct Pipe
	{
		std::deque<std::pair<sf::Packet, bool>>	packets;	// packet, unreliable
		bool									closed	= false;
	};

	class MemorySocket final : public NetSocket
	{
		std::shared_ptr<Pipe> in, out;

	public:
		MemorySocket(std::shared_ptr<Pipe> _in, std::shared_ptr<Pipe> _out) : in(std::move(_in)), out(std::move(_out)) { }
		~MemorySocket() override { disconnect(); }

		sf::Socket::Status send(sf::Packet& _packet) override
		{
			if (out->closed) return sf::Socket::Status::Disconnected;
			out->packets.emplace_back(_packet, false);
			return sf::Socket::Status::Done;
		}

		sf::Socket::Status receive(sf::Packet& _packet, bool& _unreliable) override
		{
			if (in->packets.empty()) return in->closed ? sf::Socket::Status::Disconnected : sf::Socket::Status::NotReady;
			_packet = std::move(in->packets.front().first);
			_unreliable = in->packets.front().second;
			in->packets.pop_front();
			return sf::Socket::Status::Done;
		}

		void disconnect() override { in->closed = out->closed = true; }

		bool sendUnreliable(const sf::Packet& _packet) override
		{
			if (out->closed) return false;
			out->packets.emplace_back(_packet, true);
			return true;
		}

		bool HasUnreliable() const override { return true; }
	};

	class MemoryHost final : public NetTransport
	{
		std::deque<std::unique_ptr<NetSocket>> incoming;

	public:
		std::unique_ptr<NetSocket> Accept() override
		{
			if (incoming.empty()) return nullptr;
			std::unique_ptr<NetSocket> _socket = std::move(incoming.front());
			incoming.pop_front();
			return _socket;
		}

		/// <returns>The client's end of a new connection (the host's end waits for Accept).</returns>
		std::unique_ptr<NetSocket> Connect()
		{
			auto _toHost = std::make_shared<Pipe>(), _toClient = std::make_shared<Pipe>();
			incoming.push_back(std::make_unique<MemorySocket>(_toHost, _toClient));
			return std::make_unique<MemorySocket>(_toClient, _toHost);
		}
	};

	template <typename Done>
	bool Pump(NetworkManager& _a, NetworkManager& _b, Done _done, const int _milliseconds = 50)
	{
		for (int _i = 0; _i < _milliseconds; ++_i)
		{
			_a.Update();
			_b.Update();
			if (_done()) return true;
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		return false;
	}

	struct Received
	{
		int		count		= 0;
		bool	reliable	= false;
		int		sender		= -1;
		float	x			= 0.f;
	};
}

TEST(Network_HostAndClientInMemory)
{
	NetworkManager _host(nullptr), _client(nullptr);
	auto _transport = std::make_unique<MemoryHost>();
	MemoryHost& _memory = *_transport;
	_host.HostOn(std::move(_transport), "in memory");
	_client.JoinOn(std::make_unique<NetTransport>(), _memory.Connect(), "memory");

	CHECK(Pump(_host, _client, [&] { return _client.GetLocalId() == 1 && _host.GetPlayerCount() == 2; }));
	CHECK(_client.IsUdpReady());

	Received _got;
	auto _handle = _host.Subscribe("Pos", [&](const NetMessage& _message)
		{
			++_got.count;
			_got.reliable = _message.reliable;
			_got.sender = _message.sender;
			_got.x = _message.Float(0);
		});

	_client.Send("Pos", NetworkManager::Args(12.5f), NetTarget::Others, NetChannel::Unreliable);
	CHECK(Pump(_host, _client, [&] { return _got.count == 1; }));
	CHECK(!_got.reliable);			// came by the unreliable channel
	CHECK(_got.sender == 1);
	CHECK_NEAR(_got.x, 12.5f, 1e-6f);

	_client.Send("Pos", NetworkManager::Args(3.f), NetTarget::Others, NetChannel::Reliable);
	CHECK(Pump(_host, _client, [&] { return _got.count == 2; }));
	CHECK(_got.reliable);

	_client.Disconnect();
	CHECK(Pump(_host, _client, [&] { return _host.GetPlayerCount() == 1; }));
}

TEST(Network_HostRelaysUnreliableAsUnreliable)
{
	NetworkManager _host(nullptr), _a(nullptr), _b(nullptr);
	auto _transport = std::make_unique<MemoryHost>();
	MemoryHost& _memory = *_transport;
	_host.HostOn(std::move(_transport), "in memory");
	_a.JoinOn(std::make_unique<NetTransport>(), _memory.Connect(), "memory");
	_b.JoinOn(std::make_unique<NetTransport>(), _memory.Connect(), "memory");
	CHECK(Pump(_host, _a, [&] { _b.Update(); return _host.GetPlayerCount() == 3 && _b.GetLocalId() != 0 && _a.GetLocalId() != 0; }));

	Received _got;
	auto _handle = _b.Subscribe("Pos", [&](const NetMessage& _message) { ++_got.count; _got.reliable = _message.reliable; _got.sender = _message.sender; });
	_a.Send("Pos", NetworkManager::Args(1.f), NetTarget::Others, NetChannel::Unreliable);
	CHECK(Pump(_host, _a, [&] { _b.Update(); return _got.count == 1; }));
	CHECK(!_got.reliable);
	CHECK(_got.sender == _a.GetLocalId());
}

// The real TCP + UDP transport on this machine: the UDP link opens by itself.
TEST(Network_TcpTransportOpensUdp)
{
	NetworkManager _host(nullptr), _client(nullptr);
	_host.lanVisible = false;
	CHECK(_host.Host(0));	// any free port
	const unsigned short _port = _host.GetHostPort();
	CHECK(_port != 0);
	_client.Join("127.0.0.1", _port);

	CHECK(Pump(_host, _client, [&] { return _client.GetLocalId() == 1 && _client.IsUdpReady(); }, 3000));

	Received _got;
	auto _handle = _host.Subscribe("Pos", [&](const NetMessage& _message) { ++_got.count; _got.reliable = _message.reliable; });
	_client.Send("Pos", NetworkManager::Args(1.f), NetTarget::Others, NetChannel::Unreliable);
	CHECK(Pump(_host, _client, [&] { return _got.count == 1; }, 1000));
	CHECK(!_got.reliable);
}

// The engine's own messages (NetMessages.h) through the dispatcher: shared values both ways.
TEST(Network_SharedValuesInMemory)
{
	NetworkManager _host(nullptr), _client(nullptr);
	auto _transport = std::make_unique<MemoryHost>();
	MemoryHost& _memory = *_transport;
	_host.HostOn(std::move(_transport), "in memory");
	_client.JoinOn(std::make_unique<NetTransport>(), _memory.Connect(), "memory");
	CHECK(Pump(_host, _client, [&] { return _client.GetLocalId() == 1; }));

	_host.SetShared("round", 3);
	CHECK(Pump(_host, _client, [&] { return _client.GetShared<int>("round", 0) == 3; }));

	_client.AddShared("score", 2.f);
	CHECK(Pump(_host, _client, [&] { return _host.GetShared<float>("score", 0.f) == 2.f && _client.GetShared<float>("score", 0.f) == 2.f; }));
}
