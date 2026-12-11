#include "BuildDiagnostics.h"
#include <regex>

using namespace Krampus;

namespace
{
	// "C:\A B\x.cpp(12,5): error C2065: text", "x.h(3): note: text", "...targets(166,5): error MSB3073: text"
	const std::regex LOCATED(R"(^(.*?[^ ])\((\d+)(?:,(\d+))?(?:,\d+,\d+)?\)\s*:\s*(fatal error|error|warning|note)(?:\s+([A-Za-z]+\d+))?\s*:\s*(.*)$)",
		std::regex::optimize);
	// "LINK : fatal error LNK1104: text", "Engine.lib(Actor.obj) : error LNK2005: text", "cl : command line warning D9025 : text"
	const std::regex UNLOCATED(R"(^(.+?)\s+:\s*(?:command line )?(fatal error|error|warning)\s+([A-Za-z]+\d+)\s*:\s*(.*)$)", std::regex::optimize);
	// "CMake Error at C:/x/CMakeLists.txt:12 (message):"
	const std::regex CMAKE_AT(R"(^CMake (Error|Warning|Deprecation Warning)(?: \(dev\))? at (.+):(\d+) \((.*)\):?\s*$)", std::regex::optimize);
	// "CMake Error: text"
	const std::regex CMAKE_PLAIN(R"(^CMake (Error|Warning)(?: \(dev\))?:\s*(.*)$)", std::regex::optimize);
	// "  12>" before every line of a parallel MSBuild
	const std::regex NODE_PREFIX(R"(^\s*\d+>)", std::regex::optimize);

	std::string Trim(std::string_view _text)
	{
		const size_t _begin = _text.find_first_not_of(" \t");
		if (_begin == std::string_view::npos) return { };
		const size_t _end = _text.find_last_not_of(" \t\r");
		return std::string(_text.substr(_begin, _end - _begin + 1));
	}

	BuildSeverity SeverityOf(const std::string& _word)
	{
		if (_word.find("error") != std::string::npos || _word == "Error") return BuildSeverity::Error;
		if (_word == "note") return BuildSeverity::Note;
		return BuildSeverity::Warning;
	}

	int Number(const std::ssub_match& _match) { return _match.matched ? std::atoi(_match.str().c_str()) : 0; }

	std::string ToolOfCode(const std::string& _code)
	{
		if (_code.rfind("MSB", 0) == 0) return "MSBuild";
		if (_code.rfind("LNK", 0) == 0) return "Linker";
		return "MSVC";
	}
}

const char* Krampus::SeverityName(BuildSeverity _severity)
{
	switch (_severity)
	{
	case BuildSeverity::Error:		return "Error";
	case BuildSeverity::Warning:	return "Warning";
	default:						return "Note";
	}
}

int BuildParser::Add(BuildDiagnostic _diagnostic)
{
	const std::string _key = std::to_string(static_cast<int>(_diagnostic.severity)) + "|" + _diagnostic.file + "|" + std::to_string(_diagnostic.line)
		+ "|" + std::to_string(_diagnostic.column) + "|" + _diagnostic.code + "|" + _diagnostic.message;
	if (!seen.insert(_key).second)
	{
		for (size_t _i = 0; _i < diagnostics.size(); ++_i)	// the earlier one stays: this line is part of it
		{
			const BuildDiagnostic& _other = diagnostics[_i];
			if (_other.severity == _diagnostic.severity && _other.file == _diagnostic.file && _other.line == _diagnostic.line && _other.column == _diagnostic.column
				&& _other.code == _diagnostic.code && _other.message == _diagnostic.message) return -2 - static_cast<int>(_i);
		}
	}
	++counts[static_cast<int>(_diagnostic.severity)];
	diagnostics.push_back(std::move(_diagnostic));
	return static_cast<int>(diagnostics.size()) - 1;
}

void BuildParser::Feed(std::string_view _raw)
{
	const size_t _index = owners.size();
	owners.push_back(-1);

	std::string _line(_raw);
	while (!_line.empty() && (_line.back() == '\r' || _line.back() == '\n')) _line.pop_back();
	std::smatch _match;
	if (std::regex_search(_line, _match, NODE_PREFIX)) _line.erase(0, _match.length());

	// MSBuild ends its lines with the project: " [C:\x\EditorModule.vcxproj]".
	std::string _project;
	if (!_line.empty() && _line.back() == ']')
		if (const size_t _bracket = _line.rfind(" ["); _bracket != std::string::npos && _line.find(".vcxproj", _bracket) != std::string::npos)
		{
			const std::string _path = _line.substr(_bracket + 2, _line.size() - _bracket - 3);
			const size_t _slash = _path.find_last_of("\\/");
			_project = _path.substr(_slash == std::string::npos ? 0 : _slash + 1);
			_project.erase(_project.rfind(".vcxproj"));
			_line.resize(_bracket);
		}

	const std::string _trimmed = Trim(_line);
	const size_t _indent = _line.find_first_not_of(" \t");

	// The text of an open CMake message: indented lines, until a line that is not.
	if (cmakeBlock && open >= 0)
	{
		if (_trimmed.empty()) { owners[_index] = open; return; }
		if (_indent != std::string::npos && _indent >= 1 && _line.rfind("CMake ", 0) != 0)
		{
			BuildDiagnostic& _diagnostic = diagnostics[open];
			if (_diagnostic.message.empty()) _diagnostic.message = _trimmed;
			else _diagnostic.extra.push_back(_trimmed);
			owners[_index] = open;
			return;
		}
		cmakeBlock = false;
		open = -1;
	}
	if (_trimmed.empty()) return;

	if (std::regex_match(_trimmed, _match, LOCATED))
	{
		const BuildSeverity _severity = SeverityOf(_match[4].str());
		if (_severity == BuildSeverity::Note && open >= 0)	// "see reference to ...": part of the error above
		{
			diagnostics[open].notes.push_back({ _match[1].str(), Number(_match[2]), Trim(_match[6].str()) });
			owners[_index] = open;
			return;
		}
		BuildDiagnostic _diagnostic;
		_diagnostic.severity = _severity;
		_diagnostic.file = _match[1].str();
		_diagnostic.line = Number(_match[2]);
		_diagnostic.column = Number(_match[3]);
		_diagnostic.code = _match[5].str();
		_diagnostic.message = Trim(_match[6].str());
		_diagnostic.project = _project;
		_diagnostic.tool = ToolOfCode(_diagnostic.code);
		_diagnostic.rawLine = _index;
		const int _added = Add(std::move(_diagnostic));
		owners[_index] = _added >= 0 ? _added : -2 - _added;
		open = _added >= 0 ? _added : -1;
		return;
	}
	if (std::regex_match(_trimmed, _match, UNLOCATED))
	{
		BuildDiagnostic _diagnostic;
		_diagnostic.severity = SeverityOf(_match[2].str());
		_diagnostic.tool = _match[1].str();
		_diagnostic.code = _match[3].str();
		_diagnostic.message = Trim(_match[4].str());
		_diagnostic.project = _project;
		_diagnostic.rawLine = _index;
		const int _added = Add(std::move(_diagnostic));
		owners[_index] = _added >= 0 ? _added : -2 - _added;
		open = _added >= 0 ? _added : -1;
		return;
	}
	if (std::regex_match(_trimmed, _match, CMAKE_AT) || std::regex_match(_trimmed, _match, CMAKE_PLAIN))
	{
		const bool _located = _match.size() == 5;
		BuildDiagnostic _diagnostic;
		_diagnostic.severity = SeverityOf(_match[1].str());
		_diagnostic.tool = "CMake";
		_diagnostic.project = _project;
		_diagnostic.rawLine = _index;
		if (_located) { _diagnostic.file = _match[2].str(); _diagnostic.line = Number(_match[3]); }
		else _diagnostic.message = Trim(_match[2].str());
		const int _added = Add(std::move(_diagnostic));
		owners[_index] = _added >= 0 ? _added : -2 - _added;
		open = _added >= 0 ? _added : -1;
		cmakeBlock = _added >= 0;
		return;
	}

	// The lines a template error goes on with ("          with", "          [", "              T=int", "          ]"): indented more
	// than MSBuild's own messages (2 spaces).
	if (open >= 0 && _indent != std::string::npos && (_indent >= 4 || _trimmed == "with" || _trimmed == "[" || _trimmed == "]"))
	{
		diagnostics[open].extra.push_back(_trimmed);
		owners[_index] = open;
		return;
	}
	open = -1;	// anything else (another project's line in a parallel build) ends it
}
