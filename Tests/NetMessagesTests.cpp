#include "TestFramework.h"
#include "Network/NetMessages.h"
#include "Network/NetworkProtocol.h"

using namespace Krampus;

namespace
{
	// FVector2 and Color have no ==: the values are compared as written on the wire.
	std::string Bytes(const std::vector<PropertyValue>& _values)
	{
		sf::Packet _packet;
		for (const PropertyValue& _value : _values) NetProtocol::WriteValue(_packet, _value);
		return std::string(static_cast<const char*>(_packet.getData()), _packet.getDataSize());
	}

	// Through the wire: fields -> NetMessage -> packet -> NetMessage -> fields, and the values must come back the same.
	template <NetMessageType T>
	bool RoundTrip(const T& _message)
	{
		NetMessage _sent;
		_sent.name = T::Name;
		_sent.args = WriteFields(_message);
		sf::Packet _packet;
		NetProtocol::WriteMessage(_packet, _sent, NetProtocol::ToAll);

		std::uint8_t _type = 0;
		NetMessage _received;
		int _target = 0;
		if (!(_packet >> _type) || !NetProtocol::ReadMessage(_packet, _received, _target) || _received.name != T::Name) return false;
		T _read;
		return ReadFields(_received.args, _read) && Bytes(WriteFields(_read)) == Bytes(_sent.args);
	}

	struct ScoreMessage
	{
		static constexpr const char* Name = "Score";
		int			points	= 0;
		std::string	player;
		auto Fields() { return std::tie(points, player); }
	};
}

TEST(NetMessages_RoundTrip)
{
	CHECK(RoundTrip(NetMessages::Sync{ 7, FVector2(1.f, 2.f), 90.f, FVector2(1.f, 1.f), { 3, std::string("red"), true } }));
	CHECK(RoundTrip(NetMessages::Sync{ 7, FVector2(1.f, 2.f), 0.f, FVector2(2.f, 2.f), { } }));
	CHECK(RoundTrip(NetMessages::Spawn{ 0x40000001, "Player", 2, FVector2(10.f, -5.f) }));
	CHECK(RoundTrip(NetMessages::SpawnRequest{ "Crate", FVector2(3.f, 4.f) }));
	CHECK(RoundTrip(NetMessages::Despawn{ 12 }));
	CHECK(RoundTrip(NetMessages::DespawnRequest{ 12 }));
	CHECK(RoundTrip(NetMessages::Rpc{ 5, "Explode", { 12.5f } }));
	CHECK(RoundTrip(NetMessages::Rpc{ 5, "Explode", { } }));
	CHECK(RoundTrip(NetMessages::Shared{ "round", 3 }));
	CHECK(RoundTrip(NetMessages::SetSharedRequest{ "color", Color::White() }));
	CHECK(RoundTrip(NetMessages::AddSharedRequest{ "score", 1.5f }));
	CHECK(RoundTrip(ScoreMessage{ 10, "Alice" }));
}

TEST(NetMessages_WrongValuesAreRefused)
{
	ScoreMessage _score;
	CHECK(!ReadFields({ PropertyValue(10) }, _score));								// missing
	CHECK(!ReadFields({ PropertyValue(1.5f), PropertyValue(std::string("A")) }, _score));	// float instead of int
	CHECK(!ReadFields({ PropertyValue(10), PropertyValue(std::string("A")), PropertyValue(1) }, _score));	// one too many
	CHECK(ReadFields({ PropertyValue(10), PropertyValue(std::string("A")) }, _score));
	CHECK(_score.points == 10 && _score.player == "A");
}

TEST(NetMessages_TypedSendAndSubscribe)
{
	NetworkManager _net(nullptr);
	int _points = 0;
	auto _handle = _net.Subscribe<ScoreMessage>([&](const ScoreMessage& _score, const NetMessage&) { _points = _score.points; });
	_net.Send(ScoreMessage{ 42, "Bob" });		// offline, target All: delivered here
	CHECK(_points == 42);
}
