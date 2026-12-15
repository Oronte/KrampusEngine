#include "TestFramework.h"
#include "McpTransport.h"
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

using namespace Krampus;
using nlohmann::json;

namespace
{
	constexpr DWORD WAIT_MS = 2000;

	std::string TestPipe(const char* _what) { return "krampus-mcp-test-" + std::to_string(GetCurrentProcessId()) + "-" + _what; }

	/// <summary>Synchronous client, like the MCP server would open it.</summary>
	HANDLE Connect(const std::string& _name)
	{
		const std::string _narrow = "\\\\.\\pipe\\" + _name;
		const std::wstring _path(_narrow.begin(), _narrow.end());
		const ULONGLONG _deadline = GetTickCount64() + WAIT_MS;
		while (GetTickCount64() < _deadline)
		{
			const HANDLE _pipe = CreateFileW(_path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
			if (_pipe != INVALID_HANDLE_VALUE)
				return _pipe;
			if (GetLastError() == ERROR_PIPE_BUSY)
				WaitNamedPipeW(_path.c_str(), 100);
			else
				Sleep(5);
		}
		return INVALID_HANDLE_VALUE;
	}

	bool Send(const HANDLE _pipe, const std::string& _bytes)
	{
		DWORD _written = 0;
		return WriteFile(_pipe, _bytes.data(), static_cast<DWORD>(_bytes.size()), &_written, nullptr) && _written == _bytes.size();
	}

	/// <summary>Next message, or nothing after WAIT_MS or once the pipe is closed (never blocks: PeekNamedPipe first).</summary>
	std::optional<json> Receive(const HANDLE _pipe, Mcp::FrameReader& _reader)
	{
		const ULONGLONG _deadline = GetTickCount64() + WAIT_MS;
		while (GetTickCount64() < _deadline)
		{
			if (auto _message = _reader.Next())
				return _message;
			DWORD _available = 0;
			if (!PeekNamedPipe(_pipe, nullptr, 0, nullptr, &_available, nullptr))
				return std::nullopt;
			if (_available == 0)
			{
				Sleep(1);
				continue;
			}
			std::string _bytes(_available, '\0');
			DWORD _read = 0;
			if (!ReadFile(_pipe, _bytes.data(), _available, &_read, nullptr))
				return std::nullopt;
			_reader.Push(_bytes.data(), _read);
		}
		return std::nullopt;
	}

	/// <summary>true once the server closed the pipe without sending anything.</summary>
	bool ClosedWithoutAnswer(const HANDLE _pipe)
	{
		const ULONGLONG _deadline = GetTickCount64() + WAIT_MS;
		while (GetTickCount64() < _deadline)
		{
			DWORD _available = 0;
			if (!PeekNamedPipe(_pipe, nullptr, 0, nullptr, &_available, nullptr))
				return true;
			if (_available > 0)
				return false;
			Sleep(1);
		}
		return false;
	}

	std::optional<Mcp::Request> PopWithin(Mcp::Transport& _transport)
	{
		const ULONGLONG _deadline = GetTickCount64() + WAIT_MS;
		while (GetTickCount64() < _deadline)
		{
			if (auto _request = _transport.Pop())
				return _request;
			Sleep(1);
		}
		return std::nullopt;
	}

	json Hello(const std::string& _token) { return json{ { "id", "0" }, { "op", "hello" }, { "token", _token } }; }

	/// <summary>Connects and says hello with the right token: the pipe, ready for requests (INVALID_HANDLE_VALUE on failure).</summary>
	HANDLE Greeted(const std::string& _name, const std::string& _token, Mcp::FrameReader& _reader)
	{
		const HANDLE _pipe = Connect(_name);
		if (_pipe == INVALID_HANDLE_VALUE)
			return _pipe;
		const std::optional<json> _answer = Send(_pipe, Mcp::Frame(Hello(_token))) ? Receive(_pipe, _reader) : std::nullopt;
		if (!_answer || (*_answer)["id"] != "0" || (*_answer)["ok"] != true || (*_answer)["result"]["bridgeProtocol"] != 1)
		{
			CloseHandle(_pipe);
			return INVALID_HANDLE_VALUE;
		}
		return _pipe;
	}
}

TEST(McpTransportRejectsBadToken)
{
	const std::string _name = TestPipe("token");
	Mcp::Transport _transport;
	CHECK(_transport.Start(_name, Mcp::RandomToken()));
	const HANDLE _pipe = Connect(_name);
	CHECK(_pipe != INVALID_HANDLE_VALUE);
	CHECK(Send(_pipe, Mcp::Frame(Hello("bad"))));
	CHECK(ClosedWithoutAnswer(_pipe));
	CHECK(!_transport.Pop());
	CHECK(_transport.Connections() == 0);
	CloseHandle(_pipe);
	_transport.Stop(Mcp::Error("EDITOR_RELOADING", "test", true));
}

TEST(McpTransportQueuesRequest)
{
	const std::string _name = TestPipe("queue");
	const std::string _token = Mcp::RandomToken();
	CHECK(_token.size() == 64 && _token.find_first_not_of("0123456789abcdef") == std::string::npos);
	Mcp::Transport _transport;
	CHECK(_transport.Start(_name, _token));
	Mcp::FrameReader _reader;
	const HANDLE _pipe = Greeted(_name, _token, _reader);
	CHECK(_pipe != INVALID_HANDLE_VALUE);
	CHECK(_transport.Connections() == 1);

	CHECK(Send(_pipe, Mcp::Frame(json{ { "id", "1" }, { "op", "ping" } })));
	const std::optional<Mcp::Request> _request = PopWithin(_transport);
	CHECK(_request && _request->message["op"] == "ping");
	if (_request)
		_transport.Reply(_request->connection, json{ { "id", "1" }, { "ok", true }, { "result", json::object() } });
	const std::optional<json> _answer = Receive(_pipe, _reader);
	CHECK(_answer && (*_answer)["id"] == "1" && (*_answer)["ok"] == true);

	CloseHandle(_pipe);
	_transport.Stop(Mcp::Error("EDITOR_RELOADING", "test", true));
}

TEST(McpTransportAnswersBadRequests)
{
	const std::string _name = TestPipe("bad");
	const std::string _token = Mcp::RandomToken();
	Mcp::Transport _transport;
	CHECK(_transport.Start(_name, _token));
	Mcp::FrameReader _reader;
	const HANDLE _pipe = Greeted(_name, _token, _reader);
	CHECK(_pipe != INVALID_HANDLE_VALUE);

	// No id: answered by the transport, never queued.
	CHECK(Send(_pipe, Mcp::Frame(json{ { "op", "ping" } })));
	const std::optional<json> _invalid = Receive(_pipe, _reader);
	CHECK(_invalid && (*_invalid)["ok"] == false && (*_invalid)["error"]["code"] == "INVALID_ARGUMENT");

	// 64 requests fill the queue: the 65th is answered QUEUE_FULL (retryable).
	std::string _burst;
	for (int _i = 0; _i <= 64; ++_i)
		_burst += Mcp::Frame(json{ { "id", _i }, { "op", "ping" } });
	CHECK(Send(_pipe, _burst));
	const std::optional<json> _full = Receive(_pipe, _reader);
	CHECK(_full && (*_full)["id"] == 64 && (*_full)["error"]["code"] == "QUEUE_FULL" && (*_full)["error"]["retryable"] == true);
	int _queued = 0;
	while (_transport.Pop())
		++_queued;
	CHECK(_queued == 64);

	CloseHandle(_pipe);
	_transport.Stop(Mcp::Error("EDITOR_RELOADING", "test", true));
}

TEST(McpTransportStopAnswersPending)
{
	const std::string _name = TestPipe("stop");
	const std::string _token = Mcp::RandomToken();
	Mcp::Transport _transport;
	CHECK(_transport.Start(_name, _token));
	Mcp::FrameReader _reader;
	const HANDLE _pipe = Greeted(_name, _token, _reader);
	CHECK(_pipe != INVALID_HANDLE_VALUE);

	CHECK(Send(_pipe, Mcp::Frame(json{ { "id", "7" }, { "op", "ping" } })));
	_transport.Stop(Mcp::Error("EDITOR_RELOADING", "The editor is reloading", true));
	const std::optional<json> _answer = Receive(_pipe, _reader);
	CHECK(_answer && (*_answer)["id"] == "7" && (*_answer)["ok"] == false && (*_answer)["error"]["code"] == "EDITOR_RELOADING"
		&& (*_answer)["error"]["retryable"] == true);
	CHECK(ClosedWithoutAnswer(_pipe));

	// Like a hot reload: the old client still holds its handle when the new module starts on the same name.
	CHECK(_transport.Start(_name, _token));
	CloseHandle(_pipe);
	Mcp::FrameReader _again;
	const HANDLE _second = Greeted(_name, _token, _again);
	CHECK(_second != INVALID_HANDLE_VALUE);
	CloseHandle(_second);
	_transport.Stop(Mcp::Error("EDITOR_RELOADING", "test", true));
}

TEST(McpTransportRejectsHugeFrame)
{
	const std::string _name = TestPipe("huge");
	const std::string _token = Mcp::RandomToken();
	Mcp::Transport _transport;
	CHECK(_transport.Start(_name, _token));
	Mcp::FrameReader _reader;
	const HANDLE _pipe = Greeted(_name, _token, _reader);
	CHECK(_pipe != INVALID_HANDLE_VALUE);

	const std::uint32_t _size = static_cast<std::uint32_t>(Mcp::MAX_MESSAGE + 1);
	std::string _header(4, '\0');
	for (int _i = 0; _i < 4; ++_i)
		_header[_i] = static_cast<char>((_size >> (8 * _i)) & 0xFF);
	CHECK(Send(_pipe, _header));
	CHECK(ClosedWithoutAnswer(_pipe));
	CHECK(!_transport.Pop());

	CloseHandle(_pipe);
	_transport.Stop(Mcp::Error("EDITOR_RELOADING", "test", true));
}
