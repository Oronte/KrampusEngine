#include "McpTransport.h"
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <sddl.h>
#include <bcrypt.h>
#include <algorithm>
#include <vector>

#pragma comment(lib, "bcrypt")

using namespace Krampus;
using nlohmann::json;

namespace
{
	constexpr DWORD MAX_INSTANCES = 4;
	constexpr size_t MAX_QUEUE = 64;
	constexpr DWORD BUFFER_SIZE = 64 * 1024;
	constexpr DWORD FLUSH_MS = 1000;	// a client that stops reading cannot hold Stop longer than this
	constexpr DWORD RETRY_MS = 500;
	// Only the owner of the pipe (the user running the editor) may open it.
	constexpr const wchar_t* PIPE_SDDL = L"D:P(A;;GA;;;OW)";

	std::wstring Widen(const std::string& _text)
	{
		const int _size = MultiByteToWideChar(CP_UTF8, 0, _text.data(), static_cast<int>(_text.size()), nullptr, 0);
		std::wstring _wide(static_cast<size_t>(std::max(_size, 0)), L'\0');
		MultiByteToWideChar(CP_UTF8, 0, _text.data(), static_cast<int>(_text.size()), _wide.data(), _size);
		return _wide;
	}

	/// <summary>Constant time: the first differing byte does not show in the timing.</summary>
	bool SameToken(const std::string& _given, const std::string& _expected)
	{
		if (_given.size() != _expected.size() || _expected.empty())
			return false;
		unsigned char _difference = 0;
		for (size_t _i = 0; _i < _given.size(); ++_i)
			_difference |= static_cast<unsigned char>(_given[_i] ^ _expected[_i]);
		return _difference == 0;
	}

	json Failure(const json& _id, const json& _error) { return json{ { "id", _id }, { "ok", false }, { "error", _error } }; }

	/// <summary>Waits for an overlapped operation (cancelled after _timeoutMs). Once it returns, the operation is over.</summary>
	bool Finish(const HANDLE _pipe, OVERLAPPED& _overlapped, const DWORD _timeoutMs, DWORD& _bytes)
	{
		if (WaitForSingleObject(_overlapped.hEvent, _timeoutMs) != WAIT_OBJECT_0)
			CancelIoEx(_pipe, &_overlapped);
		return GetOverlappedResult(_pipe, &_overlapped, &_bytes, TRUE) != FALSE;
	}
}

struct Mcp::Transport::Connection
{
	uint64_t				id = 0;
	HANDLE					pipe = nullptr;			// closed by the connection's thread
	HANDLE					readEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	HANDLE					writeEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	HANDLE					outboxEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	std::thread				thread;
	std::deque<std::string>	outbox;					// framed answers, under m_mutex like the two flags
	bool					authenticated = false;
	bool					done = false;

	Connection() = default;
	Connection(const Connection&) = delete;
	Connection& operator=(const Connection&) = delete;
	~Connection()
	{
		for (const HANDLE _event : { readEvent, writeEvent, outboxEvent })
			if (_event)
				CloseHandle(_event);
	}
};

std::string Mcp::RandomToken()
{
	unsigned char _bytes[32];
	if (!BCRYPT_SUCCESS(BCryptGenRandom(nullptr, _bytes, sizeof(_bytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG)))
		return {};	// Start refuses an empty token
	static constexpr char HEX[] = "0123456789abcdef";
	std::string _token;
	for (const unsigned char _byte : _bytes)
	{
		_token += HEX[_byte >> 4];
		_token += HEX[_byte & 0xF];
	}
	return _token;
}

Mcp::Transport::Transport() = default;

Mcp::Transport::~Transport()
{
	Stop(Error("EDITOR_RELOADING", "The editor closed the MCP bridge.", true));
}

bool Mcp::Transport::Start(const std::string& _pipeName, const std::string& _token)
{
	if (m_listener.joinable() || _pipeName.empty() || _token.empty())
		return false;
	m_path = L"\\\\.\\pipe\\" + Widen(_pipeName);
	m_token = _token;
	{
		std::lock_guard _lock(m_mutex);
		m_queue.clear();
		m_stopping = false;
		m_pendingError = nullptr;
	}
	PSECURITY_DESCRIPTOR _security = nullptr;
	if (ConvertStringSecurityDescriptorToSecurityDescriptorW(PIPE_SDDL, SDDL_REVISION_1, &_security, nullptr))
		m_security = _security;
	m_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	m_slotEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	// The first instance is created here so that a name already taken (another editor, a squatter) fails Start.
	void* const _first = m_security && m_stopEvent && m_slotEvent ? CreateInstance(true) : nullptr;
	if (!_first)
	{
		ReleaseHandles();
		return false;
	}
	m_listener = std::thread(&Transport::Listen, this, _first);
	return true;
}

void Mcp::Transport::Stop(const json& _pendingError)
{
	if (!m_listener.joinable())
		return;
	{
		std::lock_guard _lock(m_mutex);
		m_stopping = true;	// from now on the connections answer _pendingError themselves
		m_pendingError = _pendingError;
		for (const Request& _request : m_queue)
		{
			const auto _found = m_connections.find(_request.connection);
			if (_found != m_connections.end() && !_found->second->done)
				_found->second->outbox.push_back(Frame(Failure(_request.message.at("id"), _pendingError)));
		}
		m_queue.clear();
	}
	SetEvent(m_stopEvent);
	m_listener.join();
	std::map<uint64_t, std::unique_ptr<Connection>> _connections;
	{
		std::lock_guard _lock(m_mutex);
		_connections.swap(m_connections);
	}
	for (auto& [_id, _connection] : _connections)
		_connection->thread.join();
	_connections.clear();
	ReleaseHandles();
}

std::optional<Mcp::Request> Mcp::Transport::Pop()
{
	std::lock_guard _lock(m_mutex);
	if (m_queue.empty())
		return std::nullopt;
	Request _request = std::move(m_queue.front());
	m_queue.pop_front();
	return _request;
}

void Mcp::Transport::Reply(const uint64_t _connection, const json& _response)
{
	std::string _bytes = Frame(_response);
	std::lock_guard _lock(m_mutex);
	const auto _found = m_connections.find(_connection);
	if (_found == m_connections.end() || _found->second->done)
		return;
	_found->second->outbox.push_back(std::move(_bytes));
	SetEvent(_found->second->outboxEvent);
}

size_t Mcp::Transport::Connections() const
{
	std::lock_guard _lock(m_mutex);
	return static_cast<size_t>(std::count_if(m_connections.begin(), m_connections.end(), [](const auto& _entry) { return _entry.second->authenticated && !_entry.second->done; }));
}

void* Mcp::Transport::CreateInstance(const bool _first)
{
	SECURITY_ATTRIBUTES _attributes{ sizeof(SECURITY_ATTRIBUTES), m_security, FALSE };
	const HANDLE _pipe = CreateNamedPipeW(m_path.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (_first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
		PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, MAX_INSTANCES, BUFFER_SIZE, BUFFER_SIZE, 0, &_attributes);
	return _pipe == INVALID_HANDLE_VALUE ? nullptr : _pipe;
}

void Mcp::Transport::Listen(void* const _first)
{
	HANDLE _instance = _first;
	const HANDLE _connectEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	while (_connectEvent)
	{
		if (!_instance)
		{
			if (Reap() >= MAX_INSTANCES)
			{
				const HANDLE _events[] = { m_stopEvent, m_slotEvent };
				if (WaitForMultipleObjects(2, _events, FALSE, INFINITE) != WAIT_OBJECT_0 + 1)
					break;
				continue;
			}
			_instance = CreateInstance(false);
			if (!_instance)
			{
				if (WaitForSingleObject(m_stopEvent, RETRY_MS) != WAIT_TIMEOUT)
					break;
				continue;
			}
		}

		OVERLAPPED _overlapped{};
		_overlapped.hEvent = _connectEvent;
		ResetEvent(_connectEvent);
		bool _connected = ConnectNamedPipe(_instance, &_overlapped) != FALSE;
		if (!_connected)
		{
			const DWORD _error = GetLastError();
			_connected = _error == ERROR_PIPE_CONNECTED;
			if (_error == ERROR_IO_PENDING)
			{
				const HANDLE _events[] = { m_stopEvent, _connectEvent };
				const bool _stopped = WaitForMultipleObjects(2, _events, FALSE, INFINITE) != WAIT_OBJECT_0 + 1;
				if (_stopped)
					CancelIoEx(_instance, &_overlapped);
				DWORD _bytes = 0;
				_connected = GetOverlappedResult(_instance, &_overlapped, &_bytes, TRUE) != FALSE && !_stopped;
				if (_stopped)
					break;
			}
		}
		if (!_connected || !Spawn(_instance))
			CloseHandle(_instance);	// ERROR_NO_DATA: the client already left
		_instance = nullptr;
	}
	if (_instance)
		CloseHandle(_instance);
	if (_connectEvent)
		CloseHandle(_connectEvent);
}

bool Mcp::Transport::Spawn(void* const _pipe)
{
	auto _connection = std::make_unique<Connection>();
	if (!_connection->readEvent || !_connection->writeEvent || !_connection->outboxEvent)
		return false;
	_connection->pipe = _pipe;
	std::lock_guard _lock(m_mutex);
	_connection->id = ++m_nextConnection;
	_connection->thread = std::thread(&Transport::Serve, this, std::ref(*_connection));
	m_connections.emplace(_connection->id, std::move(_connection));
	return true;
}

size_t Mcp::Transport::Reap()
{
	std::vector<std::unique_ptr<Connection>> _finished;
	size_t _open = 0;
	{
		std::lock_guard _lock(m_mutex);
		for (auto _it = m_connections.begin(); _it != m_connections.end();)
		{
			if (_it->second->done)
			{
				_finished.push_back(std::move(_it->second));
				_it = m_connections.erase(_it);
			}
			else
				++_it;
		}
		_open = m_connections.size();
	}
	for (const auto& _connection : _finished)
		_connection->thread.join();	// done is its last step: returns at once
	return _open;
}

void Mcp::Transport::ReleaseHandles()
{
	for (void** _event : { &m_stopEvent, &m_slotEvent })
	{
		if (*_event)
			CloseHandle(*_event);
		*_event = nullptr;
	}
	if (m_security)
		LocalFree(m_security);
	m_security = nullptr;
}

void Mcp::Transport::Serve(Connection& _connection)
{
	const HANDLE _pipe = _connection.pipe;
	std::vector<char> _buffer(BUFFER_SIZE);
	OVERLAPPED _readOverlapped{};
	_readOverlapped.hEvent = _connection.readEvent;
	OVERLAPPED _writeOverlapped{};
	_writeOverlapped.hEvent = _connection.writeEvent;
	FrameReader _reader;
	std::string _writing;
	bool _readPending = false;
	bool _writePending = false;
	bool _stopping = false;
	DWORD _bytes = 0;

	// false = close the connection (bad hello, bad or oversized frame).
	const auto _handle = [&](const DWORD _size)
	{
		_reader.Push(_buffer.data(), _size);
		while (std::optional<json> _message = _reader.Next())
			if (!OnMessage(_connection, *_message))
				return false;
		return !_reader.Failed();
	};
	// Starts writing the next answer, if any. false = the pipe is broken.
	const auto _startWrite = [&]
	{
		if (_writePending)
			return true;
		{
			std::lock_guard _lock(m_mutex);
			if (_connection.outbox.empty())
				return true;
			_writing = std::move(_connection.outbox.front());
			_connection.outbox.pop_front();
		}
		_writePending = WriteFile(_pipe, _writing.data(), static_cast<DWORD>(_writing.size()), nullptr, &_writeOverlapped) || GetLastError() == ERROR_IO_PENDING;
		return _writePending;
	};

	for (;;)
	{
		if (!_readPending)
		{
			if (!ReadFile(_pipe, _buffer.data(), BUFFER_SIZE, nullptr, &_readOverlapped) && GetLastError() != ERROR_IO_PENDING)
				break;
			_readPending = true;
		}
		if (!_startWrite())
			break;

		// The write before the read: a client that never stops sending cannot starve the answers.
		HANDLE _events[4];
		DWORD _count = 0;
		_events[_count++] = m_stopEvent;
		if (_writePending)
			_events[_count++] = _connection.writeEvent;
		_events[_count++] = _connection.readEvent;
		_events[_count++] = _connection.outboxEvent;
		const DWORD _signaled = WaitForMultipleObjects(_count, _events, FALSE, INFINITE);
		if (_signaled >= WAIT_OBJECT_0 + _count)
			break;
		const HANDLE _event = _events[_signaled - WAIT_OBJECT_0];
		if (_event == m_stopEvent)
		{
			_stopping = true;
			break;
		}
		if (_event == _connection.writeEvent)
		{
			_writePending = false;
			if (!GetOverlappedResult(_pipe, &_writeOverlapped, &_bytes, FALSE) || _bytes != _writing.size())
				break;
		}
		else if (_event == _connection.readEvent)
		{
			_readPending = false;
			if (!GetOverlappedResult(_pipe, &_readOverlapped, &_bytes, FALSE) || !_handle(_bytes))
				break;
		}
	}

	// The read in flight may have received data just before Stop: those requests get _pendingError too.
	bool _drain = _stopping;
	if (_readPending)
	{
		CancelIoEx(_pipe, &_readOverlapped);
		const bool _received = GetOverlappedResult(_pipe, &_readOverlapped, &_bytes, TRUE) != FALSE;
		_drain = _drain && (!_received || _handle(_bytes));
	}
	// One pass over what the client wrote before Stop (bounded: what is in the pipe now, not what comes next).
	DWORD _available = 0;
	if (_drain && PeekNamedPipe(_pipe, nullptr, 0, nullptr, &_available, nullptr))
	{
		while (_available > 0)
		{
			const bool _started = ReadFile(_pipe, _buffer.data(), std::min(_available, BUFFER_SIZE), nullptr, &_readOverlapped) || GetLastError() == ERROR_IO_PENDING;
			if (!_started || !Finish(_pipe, _readOverlapped, FLUSH_MS, _bytes) || _bytes == 0 || !_handle(_bytes))
				break;
			_available -= std::min(_available, _bytes);
		}
	}
	// Flush the answers (bounded), then close: the client still reads what is in the pipe after CloseHandle.
	const ULONGLONG _deadline = GetTickCount64() + FLUSH_MS;
	while (_startWrite() && _writePending)
	{
		const ULONGLONG _now = GetTickCount64();
		_writePending = false;
		if (!Finish(_pipe, _writeOverlapped, _now < _deadline ? static_cast<DWORD>(_deadline - _now) : 0, _bytes) || _bytes != _writing.size())
			break;
	}
	CloseHandle(_pipe);

	{
		std::lock_guard _lock(m_mutex);
		_connection.done = true;
		_connection.outbox.clear();
	}
	SetEvent(m_slotEvent);
}

bool Mcp::Transport::OnMessage(Connection& _connection, const json& _message)
{
	const auto _field = [&](const char* _key) -> const json*
	{
		if (!_message.is_object())
			return nullptr;
		const auto _found = _message.find(_key);
		return _found == _message.end() ? nullptr : &*_found;
	};
	const json* _id = _field("id");
	if (_id && !_id->is_string() && !_id->is_number())
		_id = nullptr;

	std::lock_guard _lock(m_mutex);
	if (!_connection.authenticated)
	{
		const json* _op = _field("op");
		const json* _token = _field("token");
		if (!_op || *_op != "hello" || !_token || !_token->is_string() || !SameToken(_token->get_ref<const std::string&>(), m_token))
			return false;
		_connection.authenticated = true;
		_connection.outbox.push_back(Frame(json{ { "id", _id ? *_id : json() }, { "ok", true }, { "result", json{ { "bridgeProtocol", PROTOCOL_VERSION } } } }));
		return true;
	}
	if (!_id)
		_connection.outbox.push_back(Frame(Failure(json(), Error("INVALID_ARGUMENT", "A request must be a JSON object with a string or number \"id\"."))));
	else if (m_stopping)
		_connection.outbox.push_back(Frame(Failure(*_id, m_pendingError)));
	else if (m_queue.size() >= MAX_QUEUE)
		_connection.outbox.push_back(Frame(Failure(*_id, Error("QUEUE_FULL", "64 requests are already waiting for the editor.", true))));
	else
		m_queue.push_back(Request{ _connection.id, _message, std::chrono::steady_clock::now() });
	return true;
}
