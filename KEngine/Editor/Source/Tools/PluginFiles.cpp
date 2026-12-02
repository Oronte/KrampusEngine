#include "PluginFiles.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <set>
#include <sstream>

using namespace Krampus;

namespace
{
	std::string Trim(std::string _text)
	{
		const size_t _start = _text.find_first_not_of(" \t\r\n");
		if (_start == std::string::npos) return "";
		const size_t _end = _text.find_last_not_of(" \t\r\n");
		return _text.substr(_start, _end - _start + 1);
	}

	std::string Lower(std::string _text)
	{
		std::transform(_text.begin(), _text.end(), _text.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		return _text;
	}

	std::vector<std::string> ReadLines(const std::filesystem::path& _file)
	{
		std::vector<std::string> _lines;
		std::ifstream _in(_file);
		for (std::string _line; std::getline(_in, _line);)
		{
			if (!_line.empty() && _line.back() == '\r') _line.pop_back();
			_lines.push_back(_line);
		}
		return _lines;
	}

	/// <returns>The value of "key = value" ("" when missing). Same rule as krampus_read_key in Plugins.cmake.</returns>
	std::string ReadKey(const std::vector<std::string>& _lines, const std::string& _key)
	{
		for (const std::string& _line : _lines)
		{
			const size_t _equal = _line.find('=');
			if (_equal == std::string::npos || Trim(_line).rfind('#', 0) == 0) continue;
			if (Trim(_line.substr(0, _equal)) == _key) return Trim(_line.substr(_equal + 1));
		}
		return "";
	}

	std::vector<std::string> SplitList(const std::string& _text)
	{
		std::vector<std::string> _items;
		std::stringstream _stream(_text);
		for (std::string _item; std::getline(_stream, _item, ';');)
			if (!Trim(_item).empty()) _items.push_back(Trim(_item));
		return _items;
	}

	std::string JoinList(const std::vector<std::string>& _items)
	{
		std::string _text;
		for (const std::string& _item : _items) _text += (_text.empty() ? "" : ";") + _item;
		return _text;
	}

	bool IsTrue(const std::string& _value)
	{
		const std::string _lower = Lower(_value);
		return _lower == "true" || _lower == "1" || _lower == "yes" || _lower == "on";
	}

	bool WriteText(const std::filesystem::path& _file, const std::string& _text)
	{
		std::ofstream _out(_file, std::ios::binary | std::ios::trunc);
		_out << _text;
		return _out.good();
	}

	/// <summary>Sets "key = value" in the lines, replacing the line that has the key or adding one at the end.</summary>
	void SetKey(std::vector<std::string>& _lines, const std::string& _key, const std::string& _value)
	{
		for (std::string& _line : _lines)
		{
			const size_t _equal = _line.find('=');
			if (_equal == std::string::npos || Trim(_line).rfind('#', 0) == 0) continue;
			if (Trim(_line.substr(0, _equal)) != _key) continue;
			_line = _key + " = " + _value;
			return;
		}
		if (!_value.empty()) _lines.push_back(_key + " = " + _value);	// no empty line for a list nobody uses
	}

	/// <returns>The source files (.h, .cpp) of a folder, recursively.</returns>
	std::vector<std::filesystem::path> SourcesOf(const std::filesystem::path& _folder)
	{
		std::vector<std::filesystem::path> _files;
		std::error_code _error;
		if (!std::filesystem::is_directory(_folder, _error)) return _files;
		for (const auto& _entry : std::filesystem::recursive_directory_iterator(_folder, _error))
		{
			const std::string _extension = _entry.path().extension().string();
			if (_entry.is_regular_file() && (_extension == ".h" || _extension == ".cpp")) _files.push_back(_entry.path());
		}
		return _files;
	}

	/// <returns>True when a Visual Studio project lists every file of _sources (the paths in a .vcxproj are absolute, with \).</returns>
	bool ProjectListsAll(const std::filesystem::path& _project, const std::vector<std::filesystem::path>& _sources)
	{
		std::ifstream _file(_project, std::ios::binary);
		if (!_file) return _sources.empty();
		const std::string _text((std::istreambuf_iterator<char>(_file)), std::istreambuf_iterator<char>());
		std::error_code _error;
		for (const std::filesystem::path& _source : _sources)
		{
			std::string _relative = _source.generic_string();	// relative to the root, like the end of the absolute paths of the project
			std::replace(_relative.begin(), _relative.end(), '/', '\\');
			if (_text.find(_relative) == std::string::npos) return false;
		}
		return true;
	}

	/// <returns>True when a Visual Studio project lists a source file of Plugins/ that is gone (deleted outside the editor):
	/// the build would fail on it.</returns>
	bool ProjectListsMissing(const std::filesystem::path& _project)
	{
		std::ifstream _file(_project, std::ios::binary);
		if (!_file) return false;
		const std::string _text((std::istreambuf_iterator<char>(_file)), std::istreambuf_iterator<char>());
		const std::string _marker = "Include=\"";	// <ClCompile Include="C:\...\Plugins\X\Source\Runtime\A.cpp" />
		std::error_code _error;
		for (size_t _position = _text.find(_marker); _position != std::string::npos; _position = _text.find(_marker, _position + 1))
		{
			const size_t _begin = _position + _marker.size();
			const size_t _end = _text.find('"', _begin);
			if (_end == std::string::npos) break;
			const std::string _path = _text.substr(_begin, _end - _begin);
			const std::string _extension = std::filesystem::path(_path).extension().string();
			if (_path.find("\\Plugins\\") != std::string::npos && (_extension == ".h" || _extension == ".cpp") && !std::filesystem::exists(_path, _error))
				return true;
		}
		return false;
	}
}

std::vector<PluginDescriptor> PluginFiles::FindAll()
{
	std::vector<PluginDescriptor> _plugins;
	std::error_code _error;
	for (const auto& _entry : std::filesystem::directory_iterator(PLUGINS_DIRECTORY, _error))
	{
		if (!_entry.is_directory()) continue;
		const std::string _name = _entry.path().filename().string();
		const std::filesystem::path _file = _entry.path() / (_name + ".kplugin");
		if (!std::filesystem::exists(_file, _error)) continue;

		const std::vector<std::string> _lines = ReadLines(_file);
		PluginDescriptor _plugin;
		_plugin.name = _name;
		_plugin.directory = PLUGINS_DIRECTORY / _name;
		_plugin.friendlyName = ReadKey(_lines, "friendlyName");
		if (_plugin.friendlyName.empty()) _plugin.friendlyName = _name;
		const std::string _version = ReadKey(_lines, "version");
		if (!_version.empty()) _plugin.version = _version;
		_plugin.author = ReadKey(_lines, "author");
		_plugin.description = ReadKey(_lines, "description");
		_plugin.enabledByDefault = IsTrue(ReadKey(_lines, "enabledByDefault"));
		_plugins.push_back(_plugin);
	}
	std::sort(_plugins.begin(), _plugins.end(), [](const PluginDescriptor& _a, const PluginDescriptor& _b) { return _a.name < _b.name; });
	return _plugins;
}

std::filesystem::path PluginFiles::ProjectFile()
{
	std::vector<std::filesystem::path> _files;
	std::error_code _error;
	for (const auto& _entry : std::filesystem::directory_iterator(".", _error))
		if (_entry.is_regular_file() && _entry.path().extension() == ".kproject") _files.push_back(_entry.path().filename());
	std::sort(_files.begin(), _files.end());
	return _files.empty() ? std::filesystem::path() : _files.front();
}

bool PluginFiles::IsEnabled(const PluginDescriptor& _plugin)
{
	const std::vector<std::string> _lines = ReadLines(ProjectFile());
	const std::vector<std::string> _enabled = SplitList(ReadKey(_lines, "enabledPlugins"));
	const std::vector<std::string> _disabled = SplitList(ReadKey(_lines, "disabledPlugins"));
	if (std::find(_enabled.begin(), _enabled.end(), _plugin.name) != _enabled.end()) return true;
	if (std::find(_disabled.begin(), _disabled.end(), _plugin.name) != _disabled.end()) return false;
	return _plugin.enabledByDefault;
}

bool PluginFiles::SetEnabled(const PluginDescriptor& _plugin, const bool& _on)
{
	const std::filesystem::path _project = ProjectFile();
	if (_project.empty()) return false;

	std::vector<std::string> _lines = ReadLines(_project);
	std::vector<std::string> _enabled = SplitList(ReadKey(_lines, "enabledPlugins"));
	std::vector<std::string> _disabled = SplitList(ReadKey(_lines, "disabledPlugins"));
	std::erase(_enabled, _plugin.name);
	std::erase(_disabled, _plugin.name);
	(_on ? _enabled : _disabled).push_back(_plugin.name);
	std::sort(_enabled.begin(), _enabled.end());
	std::sort(_disabled.begin(), _disabled.end());
	SetKey(_lines, "enabledPlugins", JoinList(_enabled));
	SetKey(_lines, "disabledPlugins", JoinList(_disabled));

	std::string _text;
	for (const std::string& _line : _lines) _text += _line + "\n";
	return WriteText(_project, _text);
}

bool PluginFiles::SolutionOutOfDate()
{
	const std::vector<PluginDescriptor> _plugins = FindAll();

	// Which plugins CMake compiled, against those that are on now.
	std::set<std::string> _built, _wanted;
	for (const std::string& _line : ReadLines(BUILT_LIST))
		if (!Trim(_line).empty()) _built.insert(Trim(_line));
	for (const PluginDescriptor& _plugin : _plugins)
		if (IsEnabled(_plugin)) _wanted.insert(_plugin.name);
	if (_built != _wanted) return true;

	// A source file added or removed (the projects only list the files that existed when CMake ran).
	for (const PluginDescriptor& _plugin : _plugins)
	{
		if (!_wanted.contains(_plugin.name)) continue;
		if (!ProjectListsAll("Intermediate/Plugin_" + _plugin.name + ".vcxproj", SourcesOf(_plugin.directory / "Source" / "Runtime"))) return true;
		const std::vector<std::filesystem::path> _editor = SourcesOf(_plugin.directory / "Source" / "Editor");
		if (!_editor.empty() && !ProjectListsAll("Intermediate/Plugin_" + _plugin.name + "Editor.vcxproj", _editor)) return true;
		if (ProjectListsMissing("Intermediate/Plugin_" + _plugin.name + ".vcxproj")) return true;
		if (!_editor.empty() && ProjectListsMissing("Intermediate/Plugin_" + _plugin.name + "Editor.vcxproj")) return true;
	}
	return false;
}

std::string PluginFiles::CheckNewName(const std::string& _name)
{
	if (_name.empty()) return "Type a name";
	if (!(std::isalpha(static_cast<unsigned char>(_name[0])) || _name[0] == '_')) return "The name must start with a letter";
	for (const char _c : _name)
		if (!std::isalnum(static_cast<unsigned char>(_c)) && _c != '_') return "Letters, digits and _ only (it names C++ classes)";
	std::error_code _error;
	if (std::filesystem::exists(PLUGINS_DIRECTORY / _name, _error)) return "Plugins/" + _name + " already exists";
	return "";
}

std::string PluginFiles::Create(const std::string& _name, const std::string& _description, const bool& _withEditor)
{
	if (const std::string _problem = CheckNewName(_name); !_problem.empty()) return _problem;

	const std::filesystem::path _root = PLUGINS_DIRECTORY / _name;
	std::error_code _error;
	std::filesystem::create_directories(_root / "Source" / "Runtime", _error);
	std::filesystem::create_directories(_root / "Content" / "Textures", _error);
	if (_withEditor) std::filesystem::create_directories(_root / "Source" / "Editor", _error);
	if (_error) return "Cannot make the folder " + _root.generic_string() + ": " + _error.message();

	const std::string _descriptor =
		"# Krampus Engine plugin (read by KEngine/CMake/Plugins.cmake and Tools > Plugins).\n"
		"name = " + _name + "\n"
		"friendlyName = " + _name + "\n"
		"version = 1.0\n"
		"author = \n"
		"description = " + _description + "\n"
		"enabledByDefault = false\n";

	const std::string _moduleHeader =
		"#pragma once\n"
		"#include \"Plugins/PluginManager.h\"\n\n"
		"namespace Krampus\n{\n\n"
		"\t// Told when the engine starts and stops (in the editor and in the game). Actors and components of the plugin go next to\n"
		"\t// this file like any script (KACTOR, KCOMPONENT); assets go in Plugins/" + _name + "/Content/<Folder>, named \"_plugin_" + _name + "/...\".\n"
		"\tclass " + _name + "Module : public PluginModule\n\t{\n\tpublic:\n"
		"\t\tvoid OnStartup(Engine& _engine) override;\n"
		"\t\tvoid OnShutdown(Engine& _engine) override;\n"
		"\t};\n\n}\n";
	const std::string _moduleSource =
		"#include \"" + _name + "Module.h\"\n"
		"#include \"Core/CoreMinimal.h\"\n\n"
		"namespace Krampus\n{\n\n"
		"KPLUGIN_MODULE(" + _name + "Module)\n\n"
		"void " + _name + "Module::OnStartup(Engine& _engine)\n{\n\tLOG(VerbosityType::Log, \"" + _name + ": started\");\n}\n\n"
		"void " + _name + "Module::OnShutdown(Engine& _engine)\n{\n}\n\n}\n";

	const std::string _editorSource =
		"#include \"EditorPlugin.h\"\n"
		"#include \"EditorWidgets.h\"\n"
		"#include <imgui.h>\n\n"
		"namespace Krampus\n{\n\n"
		"\t// The editor part of the plugin (never in the game): menu items in Tools, windows, commands of the palette (Ctrl+K).\n"
		"\tclass " + _name + "Editor : public EditorPlugin\n\t{\n\tpublic:\n"
		"\t\tvoid DrawMenu(EditorContext& _context) override\n\t\t{\n"
		"\t\t\tImGui::MenuItem(\"" + _name + "\", nullptr, &open);\n\t\t}\n\n"
		"\t\tvoid DrawWindows(EditorContext& _context) override\n\t\t{\n"
		"\t\t\tif (!open) return;\n"
		"\t\t\tImGui::SetNextWindowSize(ImVec2(360.f, 200.f), ImGuiCond_FirstUseEver);\n"
		"\t\t\tif (ImGui::Begin(\"" + _name + "\", &open))\n"
		"\t\t\t\tImGui::TextWrapped(\"Window of the plugin " + _name + " (Plugins/" + _name + "/Source/Editor).\");\n"
		"\t\t\tImGui::End();\n\t\t}\n\n"
		"\t\tvoid AddCommands(EditorContext& _context, std::vector<PluginCommand>& _commands) override\n\t\t{\n"
		"\t\t\t_commands.push_back({ \"Open " + _name + "\", [this]() { open = true; } });\n\t\t}\n\n"
		"\tprivate:\n\t\tbool open = false;\n\t};\n\n"
		"\tKEDITOR_PLUGIN(" + _name + "Editor)\n\n}\n";

	const std::filesystem::path _runtime = _root / "Source" / "Runtime";
	bool _written = WriteText(_root / (_name + ".kplugin"), _descriptor)
		&& WriteText(_runtime / (_name + "Module.h"), _moduleHeader)
		&& WriteText(_runtime / (_name + "Module.cpp"), _moduleSource);
	if (_written && _withEditor) _written = WriteText(_root / "Source" / "Editor" / (_name + "Editor.cpp"), _editorSource);
	if (!_written)
	{
		std::filesystem::remove_all(_root, _error);
		return "Cannot write the files of " + _root.generic_string();
	}

	PluginDescriptor _plugin;
	_plugin.name = _name;
	_plugin.directory = _root;
	if (!SetEnabled(_plugin, true)) return "Plugin made, but the .kproject could not be written: turn it on in Tools > Plugins";
	return "";
}
