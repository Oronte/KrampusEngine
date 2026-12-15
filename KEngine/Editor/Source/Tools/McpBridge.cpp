#include "McpBridge.h"
#include "McpInternal.h"
#include "McpTransport.h"
#include "EditorSettings.h"
#include "../ProjectFile.h"
#include <process.h>
#include <fstream>

using namespace Krampus;
using nlohmann::json;
using Clock = std::chrono::steady_clock;

KDEFINE_LOG_CATEGORY(LogMcp, Log);

namespace
{
	const std::filesystem::path	BRIDGE_FILE			= "Saved/MCP/bridge.json";
	constexpr int				DEFAULT_DEADLINE_MS	= 10000;
	constexpr auto				PUMP_BUDGET			= std::chrono::milliseconds(8);

	/// <summary>Written to a temporary file, then renamed: a reader never sees half a file.</summary>
	bool WriteAtomically(const std::filesystem::path& _path, const std::string& _text)
	{
		std::error_code _error;
		std::filesystem::create_directories(_path.parent_path(), _error);
		std::filesystem::path _temporary = _path;
		_temporary += ".tmp";
		{
			std::ofstream _file(_temporary, std::ios::binary | std::ios::trunc);
			if (!_file) return false;
			_file << _text;
			if (!_file) return false;
		}
		std::filesystem::rename(_temporary, _path, _error);
		if (_error) std::filesystem::remove(_temporary, _error);
		return !_error;
	}

	bool Allowed(const Mcp::Permission _permission, const int _mode)
	{
		switch (_permission)
		{
		case Mcp::Permission::Read:				return true;
		case Mcp::Permission::SceneWrite:		return _mode >= 1;
		case Mcp::Permission::RuntimeControl:	return _mode >= 2;
		}
		return false;
	}

	const char* PermissionName(const Mcp::Permission _permission)
	{
		switch (_permission)
		{
		case Mcp::Permission::Read:				return "Read";
		case Mcp::Permission::SceneWrite:		return "SceneWrite";
		case Mcp::Permission::RuntimeControl:	return "RuntimeControl";
		}
		return "?";
	}

	Mcp::OpResult Failed(const std::string_view _code, std::string _message, const bool _retryable = false)
	{
		Mcp::OpResult _result;
		_result.error = Mcp::Error(_code, std::move(_message), _retryable);
		return _result;
	}

	/// <summary>A request whose operation answers later (Wait).</summary>
	struct Waiting
	{
		std::uint64_t			connection	= 0;
		json					id;
		std::string				op;
		Clock::time_point		received;
		Clock::time_point		deadline;
		std::uint64_t			readyFrame	= 0;
		bool					write		= false;	// not a Read op: it already ran, so an error now must not invite a retry
		json					warnings;
		std::function<std::optional<Mcp::OpResult>()>	poll;
	};

	/// <summary>A wait that ends without its answer: a read may be asked again, a write already ran (details {ran:true}).</summary>
	Mcp::OpResult WaitFailed(const Waiting& _wait, const std::string_view _code, std::string _message)
	{
		Mcp::OpResult _result;
		_result.error = _wait.write ? Mcp::Error(_code, std::move(_message) + " The operation already ran: check the state before repeating it.", false, { { "ran", true } })
			: Mcp::Error(_code, std::move(_message), true);
		return _result;
	}
}

struct McpBridge::State
{
	Mcp::Transport			transport;
	EditorContext*			context		= nullptr;
	bool					running		= false;
	bool					failed		= false;	// Start failed: not tried again until mcpEnabled is turned off and on
	std::uint64_t			frame		= 0;		// Pump calls
	std::vector<Waiting>	waiting;

	void Reply(const std::uint64_t _connection, const json& _id, const std::string& _op, const Clock::time_point _received, Mcp::OpResult _answer, const json& _warnings = json::array())
	{
		const bool _ok = _answer.error.is_null();
		json _response = { { "id", _id }, { "ok", _ok } };
		if (_ok) _response["result"] = std::move(_answer.result);
		else _response["error"] = std::move(_answer.error);
		json _allWarnings = _warnings;
		for (json& _warning : _answer.warnings) _allWarnings.push_back(std::move(_warning));
		_response["warnings"] = std::move(_allWarnings);
		const long long _duration = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - _received).count();
		_response["durationMs"] = _duration;
		_response["revision"] = context ? context->sceneChanges : 0;
		KLOG(LogMcp, Verbose, _op + " -> " + (_ok ? std::string("ok") : _response["error"]["code"].get<std::string>()) + " in " + std::to_string(_duration) + " ms");
		transport.Reply(_connection, _response);
	}

	/// <returns>True when the operation asked that nothing else runs this frame.</returns>
	bool Handle(EditorContext& _context, const sf::Texture& _viewport, const std::uint64_t& _viewportFrame, const Mcp::Request& _request)
	{
		const json& _message = _request.message;
		const auto _idField = _message.find("id");
		const json _id = _idField != _message.end() ? *_idField : json();
		const auto _op = _message.find("op");
		const std::string _name = _op != _message.end() && _op->is_string() ? _op->get<std::string>() : std::string();
		const auto _deadlineField = _message.find("deadlineMs");
		const long long _deadlineMs = _deadlineField != _message.end() && _deadlineField->is_number() && _deadlineField->get<double>() > 0.0
			? static_cast<long long>(std::min(_deadlineField->get<double>(), 3600000.0)) : DEFAULT_DEADLINE_MS;
		const Clock::time_point _deadline = _request.received + std::chrono::milliseconds(_deadlineMs);

		if (_name.empty())
		{
			Reply(_request.connection, _id, "?", _request.received, Failed("INVALID_ARGUMENT", "The request has no \"op\" string."));
			return false;
		}
		if (Clock::now() > _deadline)	// the client gave up: a write must not happen after its TIMEOUT
		{
			Reply(_request.connection, _id, _name, _request.received, Failed("TIMEOUT", "The request waited past its deadline before it could run.", true));
			return false;
		}
		if (_name == "hello")	// a second hello after the one the transport checked
		{
			Mcp::OpResult _hello;
			_hello.result = { { "bridgeProtocol", Mcp::PROTOCOL_VERSION } };
			Reply(_request.connection, _id, _name, _request.received, std::move(_hello));
			return false;
		}

		const std::vector<Mcp::Op>& _operations = Mcp::Operations();
		const auto _found = std::find_if(_operations.begin(), _operations.end(), [&](const Mcp::Op& _candidate) { return _candidate.name == _name; });
		if (_found == _operations.end())
		{
			Reply(_request.connection, _id, _name, _request.received, Failed("UNKNOWN_OPERATION", "Unknown operation '" + _name + "'."));
			return false;
		}
		const int _mode = std::clamp(_context.settings->mcpPermissionMode, 0, 2);
		if (!Allowed(_found->permission, _mode))
		{
			Mcp::OpResult _denied;
			_denied.error = Mcp::Error("PERMISSION_DENIED", "'" + _name + "' needs the " + PermissionName(_found->permission) + " permission; the editor's MCP permission mode is "
				+ Mcp::PERMISSION_MODES[_mode] + " (Editor Preferences).", false, { { "required", PermissionName(_found->permission) }, { "mode", Mcp::PERMISSION_MODES[_mode] } });
			Reply(_request.connection, _id, _name, _request.received, std::move(_denied));
			return false;
		}
		const auto _args = _message.find("args");
		if (_args != _message.end() && !_args->is_null() && !_args->is_object())
		{
			Reply(_request.connection, _id, _name, _request.received, Failed("INVALID_ARGUMENT", "\"args\" must be an object."));
			return false;
		}

		const json _noArgs = json::object();
		Mcp::OpCall _call{ _context, _args != _message.end() && _args->is_object() ? *_args : _noArgs, _viewport, _viewportFrame };
		Mcp::OpResult _answer;
		try
		{
			_answer = _found->run(_call);
		}
		catch (const std::exception& _exception)	// a JSON access the checks missed: one failed request, never a crash of the editor
		{
			_answer = Failed("INTERNAL_ERROR", std::string("The operation failed: ") + _exception.what());
		}

		if (_answer.wait && _answer.wait->poll)
			waiting.push_back({ _request.connection, _id, _name, _request.received, _deadline, frame + static_cast<std::uint64_t>(std::max(_answer.wait->frames, 0)),
				_found->permission != Mcp::Permission::Read, std::move(_answer.warnings), std::move(_answer.wait->poll) });
		else
			Reply(_request.connection, _id, _name, _request.received, std::move(_answer));
		return _call.endFrame;
	}

	void PollWaits()
	{
		for (size_t _i = 0; _i < waiting.size();)
		{
			Waiting& _wait = waiting[_i];
			std::optional<Mcp::OpResult> _answer;
			if (Clock::now() > _wait.deadline)
				_answer = WaitFailed(_wait, "TIMEOUT", "'" + _wait.op + "' did not finish before its deadline.");
			else if (frame >= _wait.readyFrame)
			{
				try
				{
					_answer = _wait.poll();
				}
				catch (const std::exception& _exception)
				{
					_answer = Failed("INTERNAL_ERROR", std::string("The operation failed: ") + _exception.what());
				}
			}
			if (!_answer)
			{
				++_i;
				continue;
			}
			_answer->wait.reset();
			Reply(_wait.connection, _wait.id, _wait.op, _wait.received, std::move(*_answer), _wait.warnings);
			waiting.erase(waiting.begin() + static_cast<std::ptrdiff_t>(_i));
		}
	}
};

McpBridge::McpBridge() : state(std::make_unique<State>()) { }

McpBridge::~McpBridge() = default;

void McpBridge::Start(EditorContext& _context)
{
	state->context = &_context;
	if (state->running || !_context.settings || !_context.settings->mcpEnabled) return;

	try	// a path or a file the system refuses: the bridge stays off, the editor runs on
	{
		const std::filesystem::path _root = std::filesystem::absolute(std::filesystem::current_path());	// the host made it the folder of Content/
		const std::string _pipe = Mcp::PipeName(_root);
		const std::string _token = Mcp::RandomToken();
		if (_token.empty())
		{
			KLOG(LogMcp, Error, "the bridge is off: no random token could be made");
			state->failed = true;
			return;
		}
		if (!state->transport.Start(_pipe, _token))
		{
			KLOG(LogMcp, Error, "the bridge is off: the pipe " + _pipe + " could not be opened (another editor on this project?)");
			state->failed = true;
			return;
		}

		const Mcp::ProjectInfo _project = Mcp::ReadProject(_root);
		if (!WriteAtomically(BRIDGE_FILE, Mcp::BridgeFileText(_pipe, _token, _getpid(), _root, _project.name, ProjectFile::ENGINE_VERSION)))
		{
			KLOG(LogMcp, Error, "the bridge is off: " + BRIDGE_FILE.generic_string() + " could not be written");
			state->transport.Stop(Mcp::Error("EDITOR_RELOADING", "The bridge could not start.", true));
			state->failed = true;
			return;
		}
		state->running = true;
		state->failed = false;
		KLOG(LogMcp, Display, "bridge listening on \\\\.\\pipe\\" + _pipe + " (permission mode " + Mcp::PERMISSION_MODES[std::clamp(_context.settings->mcpPermissionMode, 0, 2)] + ")");
	}
	catch (const std::exception& _exception)
	{
		KLOG(LogMcp, Error, std::string("the bridge is off: ") + _exception.what());
		state->transport.Stop(Mcp::Error("EDITOR_RELOADING", "The bridge could not start.", true));
		state->failed = true;
	}
}

void McpBridge::Stop()
{
	if (!state->running) return;
	for (Waiting& _wait : state->waiting)
		state->Reply(_wait.connection, _wait.id, _wait.op, _wait.received, WaitFailed(_wait, "EDITOR_RELOADING", "The editor is reloading or closing its MCP bridge: retry in a moment."), _wait.warnings);
	state->waiting.clear();
	state->transport.Stop(Mcp::Error("EDITOR_RELOADING", "The editor is reloading or closing its MCP bridge: retry in a moment.", true));	// sends those answers (queued requests never ran), then joins every thread
	std::error_code _ignored;
	std::filesystem::remove(BRIDGE_FILE, _ignored);
	state->running = false;
	KLOG(LogMcp, Display, "bridge stopped");
}

void McpBridge::Pump(EditorContext& _context, const sf::Texture& _viewport, const std::uint64_t& _viewportFrame)
{
	if (!_context.settings) return;
	if (!_context.settings->mcpEnabled)
	{
		Stop();
		state->failed = false;	// turned on again: Start is tried again
		return;
	}
	if (!state->running && !state->failed) Start(_context);
	if (!state->running) return;

	++state->frame;
	_context.history.Update(_context);	// an Undo swapped the level at the start of this frame: finished now, so the edits below are recorded
	state->PollWaits();

	const Clock::time_point _start = Clock::now();
	while (Clock::now() - _start < PUMP_BUDGET)
	{
		std::optional<Mcp::Request> _request = state->transport.Pop();
		if (!_request) break;
		if (state->Handle(_context, _viewport, _viewportFrame, *_request)) break;
	}
}
