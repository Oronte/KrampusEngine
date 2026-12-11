#include "EditorContext.h"
#include "EditorScene.h"
#include "EditorBuild.h"
#include "BuildDiagnostics.h"
#include "EditorTools.h"

#include "Core/Engine.h"

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <imgui.h>
#include <future>
#include <fstream>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")

using namespace Krampus;

KDEFINE_LOG_CATEGORY(LogBuild, Log);

#ifndef KRAMPUS_CMAKE_COMMAND
#define KRAMPUS_CMAKE_COMMAND "cmake"
#endif

// "Compile" button: builds the EditorModule target the way Visual Studio would (CMake first looks for new scripts, so a class
// created a minute ago is part of the build). The compiler messages go to the Console. Once the DLL is written, Editor.exe reloads it.

namespace
{
	struct CompileState
	{
		HANDLE						process		= nullptr;
		HANDLE						pipe		= nullptr;
		std::string					pending;						// output of the compiler not yet cut in lines
		BuildParser					parser;							// the diagnostics, also shown by the Error List (it reads the raw log)
		std::ofstream				raw;							// every line, as the compiler wrote it (BuildLogs)
		std::chrono::steady_clock::time_point start;
		int							errors		= 0;
		int							warnings	= 0;
		bool						shipping	= false;						// the Package target (Ship configuration) instead of EditorModule
		std::filesystem::path		packageDir;									// shipping: where the game goes
		NotificationId				notification = 0;							// the progress notification of the build
		int							shownErrors	= 0;							// errors already in its text
	};

	CompileState g_compile;
	int g_failedErrors = -1;	// FailedBuildErrors

	/// <summary>A log entry keeps its file and function as pointers (Logger.h): these strings live as long as the module.</summary>
	const char* Interned(const std::string& _text)
	{
		static std::set<std::string> _strings;
		return _strings.insert(_text).first->c_str();
	}

	/// <summary>A diagnostic in the Console, with its own file and line as the source (a double click opens it there).</summary>
	void LogDiagnostic(const BuildDiagnostic& _diagnostic)
	{
		const VerbosityType _type = _diagnostic.severity == BuildSeverity::Error ? VerbosityType::Error
			: _diagnostic.severity == BuildSeverity::Warning ? VerbosityType::Warning : VerbosityType::Log;
		std::string _text = (_diagnostic.code.empty() ? std::string() : _diagnostic.code + ": ") + _diagnostic.message;
		if (_diagnostic.file.empty() && !_diagnostic.tool.empty()) _text = _diagnostic.tool + ": " + _text;
		for (const std::string& _extra : _diagnostic.extra) _text += "\n" + _extra;
		Logger::PrintLog(&LogBuild, _type, std::move(_text), Interned(_diagnostic.file), Interned(_diagnostic.code), _diagnostic.line);
	}

	void HandleLine(std::string _line)
	{
		while (!_line.empty() && _line.back() == '\r') _line.pop_back();
		if (g_compile.raw) g_compile.raw << _line << '\n';

		const size_t _before = g_compile.parser.Diagnostics().size();
		g_compile.parser.Feed(_line);
		// A template error goes on for a few lines: it is written to the Console when the next one starts (or at the end).
		if (g_compile.parser.Diagnostics().size() > _before && _before > 0) LogDiagnostic(g_compile.parser.Diagnostics()[_before - 1]);
		g_compile.errors = g_compile.parser.Count(BuildSeverity::Error);
		g_compile.warnings = g_compile.parser.Count(BuildSeverity::Warning);
		if (g_compile.parser.LineOwners().back() >= 0) return;

		const std::string _trimmed = _line.substr(std::min(_line.size(), _line.find_first_not_of(' ')));
		if (_trimmed.find("EditorModule.vcxproj ->") != std::string::npos || _trimmed.find("KrampusGame.vcxproj ->") != std::string::npos)
			KLOG(LogBuild, Display, _trimmed);
		else if (_trimmed.rfind("-- Package", 0) == 0)
			KLOG(LogBuild, Display, _trimmed.substr(3));	// what the package script says
	}

	const std::filesystem::path BUILD_LOGS = "Saved/Logs/Build";
	constexpr size_t KEPT_BUILD_LOGS = 10;

	/// <summary>A new raw log for this build; the oldest ones beyond KEPT_BUILD_LOGS go.</summary>
	std::filesystem::path NewBuildLog(const std::string& _target, const std::string& _config)
	{
		std::error_code _error;
		std::filesystem::create_directories(BUILD_LOGS, _error);
		std::vector<std::filesystem::path> _logs = BuildLogs();
		while (_logs.size() >= KEPT_BUILD_LOGS)
		{
			std::filesystem::remove(_logs.back(), _error);
			_logs.pop_back();
		}
		const std::time_t _now = std::time(nullptr);
		std::tm _time{ };
		localtime_s(&_time, &_now);
		char _stamp[32];
		std::strftime(_stamp, sizeof(_stamp), "%Y-%m-%d_%H-%M-%S", &_time);
		return BUILD_LOGS / ("Build_" + std::string(_stamp) + "_" + _target + "_" + _config + ".log");
	}

	void ReadOutput()
	{
		char _buffer[1024];
		DWORD _available = 0;
		while (PeekNamedPipe(g_compile.pipe, nullptr, 0, nullptr, &_available, nullptr) && _available > 0)
		{
			DWORD _count = 0;
			if (!ReadFile(g_compile.pipe, _buffer, std::min<DWORD>(_available, sizeof(_buffer)), &_count, nullptr) || _count == 0) break;
			g_compile.pending.append(_buffer, _count);
		}

		size_t _end;
		while ((_end = g_compile.pending.find('\n')) != std::string::npos)
		{
			HandleLine(g_compile.pending.substr(0, _end));
			g_compile.pending.erase(0, _end + 1);
		}
		if (g_compile.raw) g_compile.raw.flush();	// the Error List reads the file while the build runs
	}
}

// ---- Build lock
// A build outlives the module that started it: the module is reloaded when the DLL is written, while MSBuild still finishes its work.
// Intermediate/KrampusBuild.lock holds the id of the running build process, so that the reloaded module (and the editor host,
// KEngine/Editor/Source/Main.cpp, which waits for it before reloading) know a build is still going and do not start a second one.

namespace
{
	const std::filesystem::path BUILD_LOCK = "Intermediate/KrampusBuild.lock";

	void WriteBuildLock(const DWORD _processId)
	{
		std::ofstream _file(BUILD_LOCK, std::ios::trunc);
		_file << _processId;
	}

	void RemoveBuildLock()
	{
		std::error_code _error;
		std::filesystem::remove(BUILD_LOCK, _error);
	}

	/// <returns>True when the lock names a cmake process that is still running (a stale lock is removed).</returns>
	bool LockedBuildRunning()
	{
		std::ifstream _file(BUILD_LOCK);
		DWORD _processId = 0;
		if (!_file || !(_file >> _processId) || _processId == 0) return false;
		_file.close();

		bool _running = false;
		if (HANDLE _process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, _processId))
		{
			wchar_t _image[MAX_PATH];
			DWORD _length = MAX_PATH;
			const bool _isCmake = QueryFullProcessImageNameW(_process, 0, _image, &_length)
				&& std::filesystem::path(std::wstring(_image, _length)).filename() == L"cmake.exe";	// the id may belong to another program by now
			_running = _isCmake && WaitForSingleObject(_process, 0) == WAIT_TIMEOUT;
			CloseHandle(_process);
		}
		if (!_running) RemoveBuildLock();
		return _running;
	}
}

namespace
{
	bool Picking();		// the folder of Package Game is being chosen (below)
}

bool Krampus::IsCompiling()
{
	if (g_compile.process != nullptr || Picking()) return true;

	// A build started by the module before a hot reload: checked twice a second, not at each of the calls of a frame.
	static sf::Clock _clock;
	static bool _external = false;
	static bool _checked = false;
	if (!_checked || _clock.getElapsedTime().asSeconds() > 0.5f)
	{
		_external = LockedBuildRunning();
		_checked = true;
		_clock.restart();
	}
	return _external;
}

namespace
{
	void StartBuild(const bool& _shipping)
	{
	if (IsCompiling() || LockedBuildRunning())
	{
		LOG_WARNING("A build is already running: wait until it ends (the Console says when)");
		return;
	}

	PrepareSolutionForBuild();

#ifdef DEBUG
	const char* _editorConfig = "Debug";
#else
	const char* _editorConfig = "Release";
#endif
	// The editor builds its own module in its own configuration; a package is always made in Ship.
	const char* _config = _shipping ? "Ship" : _editorConfig;
	const char* _target = _shipping ? "Package" : "EditorModule";

	SECURITY_ATTRIBUTES _security { sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
	HANDLE _read = nullptr, _write = nullptr;
	if (!CreatePipe(&_read, &_write, &_security, 0))
	{
		LOG_ERROR("Cannot start the compilation (no pipe)");
		return;
	}
	SetHandleInformation(_read, HANDLE_FLAG_INHERIT, 0);

	STARTUPINFOW _startup { };
	_startup.cb = sizeof(_startup);
	_startup.dwFlags = STARTF_USESTDHANDLES;
	_startup.hStdOutput = _write;
	_startup.hStdError = _write;

	const std::string _cmake = KRAMPUS_CMAKE_COMMAND;
	const std::string _config2 = _config;
	std::wstring _command = L"\"" + std::wstring(_cmake.begin(), _cmake.end()) + L"\" --build \"Intermediate\" --config "
		+ std::wstring(_config2.begin(), _config2.end()) + L" --target " + std::wstring(_target, _target + std::strlen(_target)) + L" -- /nologo /verbosity:minimal";

	const std::wstring _directory = std::filesystem::current_path().wstring();
	PROCESS_INFORMATION _process { };
	const bool _started = CreateProcessW(nullptr, _command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
		nullptr, _directory.c_str(), &_startup, &_process) != 0;
	CloseHandle(_write);

	if (!_started)
	{
		CloseHandle(_read);
		LOG_ERROR("Cannot run CMake. Is the solution generated? Run: cmake --preset windows-vs2026");
		return;
	}

	CloseHandle(_process.hThread);
	WriteBuildLock(_process.dwProcessId);
	g_compile = CompileState { };
	g_compile.start = std::chrono::steady_clock::now();
	g_compile.raw.open(NewBuildLog(_target, _config), std::ios::trunc);
	// The first line says what the build is (the Error List shows it); the compiler's own lines follow.
	g_compile.raw << "# Krampus build: " << _target << " (" << _config << ")\n";
	g_compile.raw.flush();
	g_failedErrors = -1;
	g_compile.process = _process.hProcess;
	g_compile.pipe = _read;
	g_compile.shipping = _shipping;
	g_compile.notification = NotifyProgress(_shipping ? "Packaging the game..." : "Compiling...");
	KLOG(LogBuild, Display, _shipping ? "Packaging the game (Ship build: the engine and the game are compiled again and gathered with their Content and the runtime DLLs in a folder, a few minutes the first time)..."
		: std::string("Compiling EditorModule (") + _config + ")...");
	}
}

void Krampus::StartCompile()
{
	StartBuild(false);
}

namespace
{
	const std::filesystem::path DEFAULT_PACKAGE_ROOT = "Binaries/windows-x64/Ship/Package";

	/// <summary>The name of the game as a file name (what KEngine/CMake/Package.cmake does): no \ / : * ? " < > |, no dot or space at the end.</summary>
	std::string PackageName(const std::string& _gameName)
	{
		std::string _name;
		for (const char _c : _gameName)
			if (std::string("\\/:*?\"<>|").find(_c) == std::string::npos) _name += _c;
		while (!_name.empty() && (_name.back() == ' ' || _name.back() == '.')) _name.pop_back();
		while (!_name.empty() && _name.front() == ' ') _name.erase(_name.begin());
		return _name.empty() ? std::string("KrampusGame") : _name;
	}

	std::filesystem::path PackageRoot(const ShipSettings& _ship)
	{
		return _ship.packageFolder.empty() ? DEFAULT_PACKAGE_ROOT : std::filesystem::path(_ship.packageFolder);
	}

	/// <summary>The folder picker of Windows, opened on _start. Nothing when it is cancelled. Runs on its own thread (FolderPick):
	/// on the main thread, COM is not in the mode the dialog needs (STA) and the call never came back, the editor froze.</summary>
	std::optional<std::filesystem::path> PickFolder(HWND _owner, const std::filesystem::path& _start)
	{
		const HRESULT _init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
		std::optional<std::filesystem::path> _result;
		IFileOpenDialog* _dialog = nullptr;
		if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&_dialog))))
		{
			DWORD _options = 0;
			_dialog->GetOptions(&_options);
			_dialog->SetOptions(_options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
			_dialog->SetTitle(L"Package Game: where to write the game (it goes in a folder named after it)");
			_dialog->SetOkButtonLabel(L"Package here");
			std::error_code _error;
			const std::filesystem::path _folder = std::filesystem::absolute(_start, _error);
			IShellItem* _startItem = nullptr;
			if (std::filesystem::is_directory(_folder, _error)
				&& SUCCEEDED(SHCreateItemFromParsingName(_folder.c_str(), nullptr, IID_PPV_ARGS(&_startItem))))
			{
				_dialog->SetFolder(_startItem);
				_startItem->Release();
			}
			IShellItem* _item = nullptr;
			if (SUCCEEDED(_dialog->Show(_owner)) && SUCCEEDED(_dialog->GetResult(&_item)))
			{
				PWSTR _path = nullptr;
				if (SUCCEEDED(_item->GetDisplayName(SIGDN_FILESYSPATH, &_path)))
				{
					_result = std::filesystem::path(_path);
					CoTaskMemFree(_path);
				}
				_item->Release();
			}
			_dialog->Release();
		}
		if (SUCCEEDED(_init)) CoUninitialize();
		return _result;
	}

	/// <summary>The folder picker open on its thread: the editor keeps running, PumpCompile starts the package when it closes.</summary>
	struct FolderPickState
	{
		std::future<std::optional<std::filesystem::path>>	result;
		Engine*												engine		= nullptr;
	};

	FolderPickState g_pick;

	bool Picking()
	{
		return g_pick.result.valid();
	}

	void StartPackage(Engine* _engine, std::optional<std::filesystem::path> _chosen);
}

void Krampus::StartShip(EditorContext& _context)
{
	if (Picking()) return;
	if (IsCompiling() || LockedBuildRunning())
	{
		LOG_WARNING("A build is already running: wait until it ends (the Console says when)");
		return;
	}
	const std::filesystem::path _root = PackageRoot(_context.engine->GetSettings().ship);
	std::error_code _error;
	std::filesystem::create_directories(_root, _error);	// the picker opens on it

	const HWND _owner = static_cast<HWND>(_context.engine->GetWindowRef().GetRenderWindow().getNativeHandle());
	g_pick.engine = _context.engine;
	g_pick.result = std::async(std::launch::async, [_owner, _root]() { return PickFolder(_owner, _root); });
	LOG_MSG("Package Game: choose the folder where the game goes");
}

namespace
{
void PumpFolderPick()
{
	if (!Picking() || g_pick.result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
	std::optional<std::filesystem::path> _chosen = g_pick.result.get();
	g_pick.result = { };
	StartPackage(g_pick.engine, std::move(_chosen));
}

void StartPackage(Engine* _engine, std::optional<std::filesystem::path> _chosen)
{
	if (!_chosen)
	{
		LOG_MSG("Package Game: cancelled");
		return;
	}
	EngineSettings& _settings = _engine->GetSettings();
	ShipSettings& _ship = _settings.ship;
	std::error_code _error;
	// The folder of the game itself was picked (an older package): its parent is meant.
	if (_chosen->filename() == std::filesystem::path(PackageName(_ship.gameName)) && std::filesystem::exists(*_chosen / "BuildInfo.txt", _error))
		_chosen = _chosen->parent_path();

	// Remembered in the settings (KEngine/CMake/Package.cmake reads them): the default folder stays written as "nothing".
	const bool _isDefault = std::filesystem::equivalent(*_chosen, DEFAULT_PACKAGE_ROOT, _error);
	_ship.packageFolder = _isDefault ? std::string() : _chosen->generic_string();
	if (!_settings.Save()) LOG_WARNING("Package Game: the settings could not be saved, the package goes to " + PackageRoot(_ship).generic_string());

	StartBuild(true);
	g_compile.packageDir = PackageRoot(_ship) / PackageName(_ship.gameName);
}
}

int Krampus::FailedBuildErrors()
{
	return g_failedErrors;
}

bool Krampus::IsShipping()
{
	return g_compile.shipping;
}

std::filesystem::path Krampus::GetPackageDirectory(const EditorContext& _context)
{
	const ShipSettings& _ship = _context.engine->GetSettings().ship;
	return PackageRoot(_ship) / PackageName(_ship.gameName);
}

void Krampus::PumpCompile()
{
	PumpFolderPick();
	if (g_compile.process == nullptr && Picking()) return;
	if (!IsCompiling()) return;

	ReadOutput();
	if (g_compile.errors != g_compile.shownErrors)
	{
		g_compile.shownErrors = g_compile.errors;
		SetProgress(g_compile.notification, -1.f, std::string(g_compile.shipping ? "Packaging the game..." : "Compiling...") + " ("
			+ std::to_string(g_compile.errors) + (g_compile.errors == 1 ? " error)" : " errors)"));
	}
	if (WaitForSingleObject(g_compile.process, 0) != WAIT_OBJECT_0) return;

	ReadOutput();
	if (!g_compile.pending.empty()) HandleLine(g_compile.pending);
	if (!g_compile.parser.Diagnostics().empty()) LogDiagnostic(g_compile.parser.Diagnostics().back());	// the last one waited for its lines
	const double _seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_compile.start).count();

	DWORD _exitCode = 1;
	GetExitCodeProcess(g_compile.process, &_exitCode);
	if (g_compile.raw) g_compile.raw << "# Krampus result: exit " << _exitCode << ", " << std::format("{:.1f}", _seconds) << " s\n";
	g_compile.raw.close();
	CloseHandle(g_compile.process);
	CloseHandle(g_compile.pipe);
	RemoveBuildLock();

	const int _errors = g_compile.errors;
	const int _warnings = g_compile.warnings;
	const bool _shipping = g_compile.shipping;
	const std::filesystem::path _packageDir = g_compile.packageDir;
	const NotificationId _notification = g_compile.notification;
	g_compile = CompileState { };
	g_failedErrors = _exitCode == 0 ? -1 : _errors;

	std::vector<NotifyAction> _actions;
	if (_exitCode != 0)
	{
		_actions.push_back({ "Error List", "Shows the errors of this build: double click one to open its file at its line.", [] { OpenBuildWindow(false); } });
		_actions.push_back({ _shipping ? "Packaging Log" : "Build Output", "Shows every line the compiler wrote for this build (Build window, Output tab).", [] { OpenBuildWindow(true); } });
	}
	else if (_shipping)
		_actions.push_back({ "Open folder", "Opens the folder of the packaged game in the Explorer.", [_packageDir]
			{ ShellExecuteW(nullptr, L"open", std::filesystem::absolute(_packageDir).c_str(), nullptr, nullptr, SW_SHOWNORMAL); } });
	if (_exitCode == 0) FinishProgress(_notification, _shipping ? "Package ready" : "Compile OK", NotifyType::Success, std::move(_actions));
	else FinishProgress(_notification, std::string(_shipping ? "Package" : "Compile") + " failed (" + std::to_string(_errors) + " errors)",
		NotifyType::Error, std::move(_actions));

	const std::string _took = std::format(" in {:.1f} s", _seconds);
	if (_exitCode == 0 && _shipping)
		KLOG(LogBuild, Display, "Package ready" + _took + ": " + std::filesystem::absolute(_packageDir).generic_string() + " (copy the whole folder to another PC and run "
			+ _packageDir.filename().string() + ".exe: nothing to install).");
	else if (_exitCode == 0)
		KLOG(LogBuild, Display, "Compilation succeeded" + _took + " (" + std::to_string(_warnings) + " warnings). The game reloads in a moment.");
	else if (_shipping)
		KLOG(LogBuild, Error, "Packaging FAILED" + _took + " (" + std::to_string(_errors) + " errors, " + std::to_string(_warnings) + " warnings: Build > Error List).");
	else
		KLOG(LogBuild, Error, "Compilation FAILED" + _took + " (" + std::to_string(_errors) + " errors, " + std::to_string(_warnings) + " warnings: Build > Error List). Fix them and press Compile again.");
}

std::vector<std::filesystem::path> Krampus::BuildLogs()
{
	std::vector<std::filesystem::path> _logs;
	std::error_code _error;
	for (auto _it = std::filesystem::directory_iterator(BUILD_LOGS, _error); !_error && _it != std::filesystem::directory_iterator(); _it.increment(_error))
		if (_it->path().extension() == ".log" && _it->path().filename().string().rfind("Build_", 0) == 0) _logs.push_back(_it->path());
	std::sort(_logs.begin(), _logs.end(), std::greater<>());	// the date is in the name
	return _logs;
}
