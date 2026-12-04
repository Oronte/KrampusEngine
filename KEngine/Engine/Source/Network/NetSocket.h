#pragma once
#include <SFML/Network.hpp>
#include <memory>

namespace Krampus
{
	/// <summary>
	/// One connection to a player, whatever carries it: TCP + UDP (TcpTransport.cpp), Steam (SteamNet.cpp) or memory (tests).
	/// A reliable channel (in order, never lost) and, when the transport has one, an unreliable one (positions).
	/// </summary>
	class NetSocket
	{
	public:
		enum class State { Connecting, Connected, Failed };

		virtual ~NetSocket() = default;

		/// <summary>Sends a whole packet (reliable, in order). Partial when the buffer is full: call again with the same packet.</summary>
		virtual sf::Socket::Status send(sf::Packet& _packet) = 0;

		/// <summary>
		/// Takes the next packet if one arrived, from either channel (_unreliable tells which).
		/// NotReady when there is none, Disconnected when the other side left.
		/// </summary>
		virtual sf::Socket::Status receive(sf::Packet& _packet, bool& _unreliable) = 0;

		virtual void disconnect() = 0;
		virtual void setBlocking(bool) { }

		/// <summary>A packet that may get lost (positions). False when the unreliable channel is not open: send it reliably instead.</summary>
		virtual bool sendUnreliable(const sf::Packet&) { return false; }

		/// <returns>True when sendUnreliable can be used (TCP: once the UDP link answered).</returns>
		virtual bool HasUnreliable() const { return false; }

		/// <summary>A connection being made (Join) is Connecting until it is Connected or Failed.</summary>
		virtual State GetState() { return State::Connected; }
	};

	/// <summary>
	/// What carries the connections of a game: hands the host the clients that connected (Accept) and runs what the sockets share
	/// (the UDP socket of TcpTransport). Made by Host / HostSteam / Join / JoinSteam, kept by the NetworkManager until Disconnect,
	/// destroyed after its sockets. The NetworkManager never knows which transport it holds.
	/// </summary>
	class NetTransport
	{
	public:
		virtual ~NetTransport() = default;

		/// <returns>Host: the next client that connected, or nullptr.</returns>
		virtual std::unique_ptr<NetSocket> Accept() { return nullptr; }

		/// <summary>Every frame, before the sockets are read.</summary>
		virtual void Update(float /*_dt*/) { }

		/// <returns>Seconds a client waits for the host (connection and Welcome) before giving up.</returns>
		virtual float GetConnectTimeout() const { return 8.f; }
	};
}
