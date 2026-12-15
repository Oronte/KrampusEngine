#pragma once
#include "McpProtocol.h"
#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

namespace Krampus::Mcp
{
	struct Request
	{
		uint64_t								connection = 0;
		nlohmann::json							message;
		std::chrono::steady_clock::time_point	received;
	};

	/// <summary>32 random bytes (BCryptGenRandom) in lowercase hex.</summary>
	std::string RandomToken();

	/// <summary>
	/// Named pipe server of the MCP bridge: a listener thread accepts up to 4 clients (overlapped I/O, current user only), one thread per
	/// client reads frames, checks the hello token and queues the requests (64 at most) for the main thread. Stop() (also called by the
	/// destructor) leaves no thread and no handle behind: required before EditorModule.dll is unloaded.
	/// </summary>
	class Transport
	{
	public:
		Transport();
		Transport(const Transport&) = delete;
		Transport& operator=(const Transport&) = delete;
		~Transport();

		/// <summary>_pipeName without the \\.\pipe\ prefix. false if the pipe cannot be created (name already taken...).</summary>
		bool Start(const std::string& _pipeName, const std::string& _token);
		/// <summary>Answers _pendingError (an Error()) to every request not handled yet, then joins all threads.</summary>
		void Stop(const nlohmann::json& _pendingError);
		/// <summary>Main thread: the oldest request, if any.</summary>
		std::optional<Request> Pop();
		/// <summary>Sends _response to the client (written by the client's own thread). No-op if the client is gone.</summary>
		void Reply(uint64_t _connection, const nlohmann::json& _response);
		/// <summary>Clients that passed the hello.</summary>
		size_t Connections() const;

	private:
		struct Connection;

		void* CreateInstance(bool _first);
		void Listen(void* _instance);
		/// <summary>Starts the thread of a connected pipe instance (owned from then on). false = the caller closes it.</summary>
		bool Spawn(void* _pipe);
		/// <summary>Joins the connections that ended. Returns the ones still open.</summary>
		size_t Reap();
		void ReleaseHandles();
		void Serve(Connection& _connection);
		/// <summary>false = close the connection without answering.</summary>
		bool OnMessage(Connection& _connection, const nlohmann::json& _message);

		std::wstring	m_path;
		std::string		m_token;
		void*			m_security = nullptr;	// SECURITY_DESCRIPTOR from LocalAlloc
		void*			m_stopEvent = nullptr;	// manual reset: every thread waits on it
		void*			m_slotEvent = nullptr;	// a connection ended: the listener may accept again
		std::thread		m_listener;

		mutable std::mutex								m_mutex;	// everything below
		std::map<uint64_t, std::unique_ptr<Connection>>	m_connections;
		std::deque<Request>								m_queue;
		uint64_t										m_nextConnection = 0;
		bool											m_stopping = false;
		nlohmann::json									m_pendingError;
	};
}
