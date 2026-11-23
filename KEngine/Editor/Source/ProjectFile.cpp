#include "ProjectFile.h"

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <fstream>
#include <iostream>
#include <vector>

namespace fs = std::filesystem;

namespace
{
	constexpr const wchar_t* PROG_ID = L"KrampusEngine.Project";

	std::vector<std::wstring> Arguments()
	{
		std::vector<std::wstring> _result;
		int _count = 0;
		if (LPWSTR* _arguments = CommandLineToArgvW(GetCommandLineW(), &_count))
		{
			for (int _i = 1; _i < _count; ++_i) _result.emplace_back(_arguments[_i]);
			LocalFree(_arguments);
		}
		return _result;
	}

	std::string Trim(const std::string& _text)
	{
		const size_t _first = _text.find_first_not_of(" \t\r\n");
		if (_first == std::string::npos) return { };
		return _text.substr(_first, _text.find_last_not_of(" \t\r\n") - _first + 1);
	}

	/// <summary>Value of "key = value" in a text file (first match in _section, or anywhere when _section is empty).</summary>
	std::string ReadValue(const fs::path& _file, const std::string& _section, const std::string& _key)
	{
		std::ifstream _in(_file);
		std::string _line, _current;
		while (std::getline(_in, _line))
		{
			_line = Trim(_line);
			if (_line.starts_with('[')) { _current = _line; continue; }
			const size_t _equal = _line.find('=');
			if (_equal == std::string::npos || (!_section.empty() && _current != _section)) continue;
			if (Trim(_line.substr(0, _equal)) == _key) return Trim(_line.substr(_equal + 1));
		}
		return { };
	}

	std::wstring ReadRegistry(const std::wstring& _key, const wchar_t* _name = nullptr)
	{
		wchar_t _buffer[1024];
		DWORD _size = sizeof(_buffer);
		if (RegGetValueW(HKEY_CURRENT_USER, _key.c_str(), _name, RRF_RT_REG_SZ, nullptr, _buffer, &_size) != ERROR_SUCCESS) return { };
		return _buffer;
	}

	void WriteRegistry(const std::wstring& _key, const std::wstring& _value, const wchar_t* _name = nullptr)
	{
		RegSetKeyValueW(HKEY_CURRENT_USER, _key.c_str(), _name, REG_SZ, _value.c_str(), static_cast<DWORD>((_value.size() + 1) * sizeof(wchar_t)));
	}

	/// <summary>Starts a program and does not wait for it.</summary>
	bool Start(std::wstring _commandLine, const fs::path& _directory, const DWORD _flags = 0)
	{
		STARTUPINFOW _startup{ };
		_startup.cb = sizeof(_startup);
		PROCESS_INFORMATION _process{ };
		if (!CreateProcessW(nullptr, _commandLine.data(), nullptr, nullptr, FALSE, _flags, nullptr, _directory.c_str(), &_startup, &_process))
			return false;
		CloseHandle(_process.hThread);
		CloseHandle(_process.hProcess);
		return true;
	}

	void ShowError(const std::wstring& _text)
	{
		MessageBoxW(nullptr, _text.c_str(), L"Krampus Engine", MB_OK | MB_ICONERROR);
	}
}

fs::path ProjectFile::FromCommandLine()
{
	for (const std::wstring& _argument : Arguments())
	{
		const fs::path _path(_argument);
		if (_path.extension() == EXTENSION && fs::exists(_path)) return fs::absolute(_path);
	}
	return { };
}

std::string ProjectFile::ReadName(const fs::path& _file)
{
	const std::string _name = ReadValue(_file, "", "name");
	return _name.empty() ? _file.stem().string() : _name;
}

ProjectFile::Project ProjectFile::FindOrCreate(const fs::path& _root)
{
	std::error_code _error;
	for (const fs::directory_entry& _entry : fs::directory_iterator(_root, _error))
		if (_entry.is_regular_file() && _entry.path().extension() == EXTENSION)
			return { _entry.path(), ReadName(_entry.path()) };

	std::string _name = ReadValue(_root / "Settings/EngineSettings.cfg", "[ShipSettings]", "gameName");
	if (_name.empty()) _name = _root.filename().string();
	const fs::path _file = _root / (_name + EXTENSION);
	std::ofstream _out(_file);
	if (!_out) return { { }, _name };
	_out << "# Krampus Engine project. Double-click this file to open the project in the editor\n"
			"# (right-click: Launch Game, Generate Visual Studio Files).\n"
			"name = " << _name << "\n"
			"engineVersion = " << ENGINE_VERSION << "\n";
	std::cout << "[Editor] Project file created: " << _file.string() << std::endl;
	return { _file, _name };
}

void ProjectFile::RegisterFileType(const fs::path& _editorExe)
{
	const std::wstring _exe = L"\"" + _editorExe.wstring() + L"\"";
	const std::wstring _classes = L"Software\\Classes\\";
	const std::wstring _prog = _classes + PROG_ID;
	const std::wstring _openCommand = _exe + L" \"%1\"";

	// Nothing to do when this exe is already the one registered.
	if (ReadRegistry(_classes + L".kproject") == PROG_ID && ReadRegistry(_prog + L"\\shell\\open\\command") == _openCommand) return;

	WriteRegistry(_classes + L".kproject", PROG_ID);
	WriteRegistry(_prog, L"Krampus Engine Project");
	WriteRegistry(_prog + L"\\DefaultIcon", _exe + L",0");
	WriteRegistry(_prog + L"\\shell", L"open");
	WriteRegistry(_prog + L"\\shell\\open", L"Open with Krampus Engine");
	WriteRegistry(_prog + L"\\shell\\open\\command", _openCommand);
	WriteRegistry(_prog + L"\\shell\\launchgame", L"Launch Game");
	WriteRegistry(_prog + L"\\shell\\launchgame", _exe, L"Icon");
	WriteRegistry(_prog + L"\\shell\\launchgame\\command", _exe + L" --launch-game \"%1\"");
	WriteRegistry(_prog + L"\\shell\\generate", L"Generate Visual Studio Files");
	WriteRegistry(_prog + L"\\shell\\generate\\command", _exe + L" --generate \"%1\"");
	SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
	std::cout << "[Editor] .kproject files now open with " << _editorExe.string() << std::endl;
}

bool ProjectFile::RunShellAction(const fs::path& _editorDirectory)
{
	const std::vector<std::wstring> _arguments = Arguments();
	std::wstring _action;
	for (const std::wstring& _argument : _arguments)
		if (_argument == L"--launch-game" || _argument == L"--generate") _action = _argument;
	if (_action.empty()) return false;

	const fs::path _project = FromCommandLine();
	if (_project.empty())
	{
		ShowError(L"No .kproject file given.");
		return true;
	}
	const fs::path _root = _project.parent_path();

	if (_action == L"--launch-game")
	{
		// Bin/<platform>/<Config>/Editor -> Bin/<platform>/<Config>/Game. Debug/Release games use the SFML DLLs next to the editor.
		const fs::path _game = _editorDirectory.parent_path() / "Game" / "KrampusGame.exe";
		if (!fs::exists(_game))
		{
			ShowError(L"The game is not built:\n" + _game.wstring() + L"\n\nBuild it first (target KrampusGame).");
			return true;
		}
		std::wstring _path(32767, L'\0');
		_path.resize(GetEnvironmentVariableW(L"PATH", _path.data(), static_cast<DWORD>(_path.size())));
		SetEnvironmentVariableW(L"PATH", (_editorDirectory.wstring() + L";" + _path).c_str());
		if (!Start(L"\"" + _game.wstring() + L"\"", _root))
			ShowError(L"Could not start " + _game.wstring());
		return true;
	}

	// --generate: the same as Open Solution in the editor, in a console window that stays open until a key is pressed.
	if (!Start(L"cmd.exe /c \"cmake --preset windows-vs2026 & pause\"", _root, CREATE_NEW_CONSOLE))
		ShowError(L"Could not start cmake.");
	return true;
}
