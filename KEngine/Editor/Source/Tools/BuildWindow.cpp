#include "EditorTools.h"
#include "EditorBuild.h"
#include "BuildDiagnostics.h"
#include "ConsoleInternal.h"	// Console::OpenSource
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "EditorIcons.h"
#include "Shortcuts.h"
#include <imgui.h>
#include <fstream>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

using namespace Krampus;

// The Build window: the diagnostics (Error List) and the raw output of the builds, read from their logs in Saved/Logs/Build
// (Compile.cpp writes them). Reading the files, not the build itself, keeps the list across a hot reload and for older builds.

namespace
{
	struct LoadedBuild
	{
		std::filesystem::path		path;
		std::uintmax_t				offset		= 0;
		std::string					partial;					// a line not ended yet
		std::vector<std::string>	lines;
		BuildParser					parser;
		std::string					title;						// "EditorModule (Debug)"
		std::string					result;						// "exit 0, 12.3 s"; empty while it runs (or if the editor stopped first)
		bool						failed		= false;
	};

	struct BuildWindowState
	{
		bool					open			= false;
		bool					focus			= false;
		int						tabRequest		= -1;		// 0: Error List, 1: Output
		bool					follow			= true;		// shows the newest build
		LoadedBuild				build;
		std::vector<std::filesystem::path> logs;
		double					nextScan		= 0.0;
		bool					showErrors		= true;
		bool					showWarnings	= true;
		bool					showNotes		= true;
		char					search[128]		= { };
		std::string				appliedSearch;
		int						selected		= -1;		// a diagnostic
		bool					scrollToSelected = false;
		std::vector<int>		rows;						// the diagnostics shown, in their order
		bool					rowsDirty		= true;
		int						sortColumn		= -1;		// -1: build order
		bool					sortAscending	= true;
		size_t					shownLines		= 0;		// Output: to follow the end while it grows
		std::string				status;						// what Export did
	} state;

	std::string Lower(std::string _text)
	{
		for (char& _c : _text) _c = static_cast<char>(std::tolower(static_cast<unsigned char>(_c)));
		return _text;
	}

	/// <summary>"Build_2026-12-10_15-42-10_EditorModule_Debug.log" -> "12-10 15:42:10  EditorModule Debug".</summary>
	std::string LabelOf(const std::filesystem::path& _path)
	{
		std::string _name = _path.stem().string();
		if (_name.rfind("Build_", 0) != 0 || _name.size() < 25) return _name;
		std::string _time = _name.substr(17, 8);
		std::replace(_time.begin(), _time.end(), '-', ':');
		std::string _rest = _name.substr(26);
		std::replace(_rest.begin(), _rest.end(), '_', ' ');
		return _name.substr(11, 5) + " " + _time + "  " + _rest;
	}

	void Load(const std::filesystem::path& _path)
	{
		state.build = LoadedBuild{ };
		state.build.path = _path;
		state.selected = -1;
		state.rowsDirty = true;
		state.shownLines = 0;
	}

	void ReadNewLines()
	{
		LoadedBuild& _build = state.build;
		if (_build.path.empty()) return;
		std::error_code _error;
		const std::uintmax_t _size = std::filesystem::file_size(_build.path, _error);
		if (_error || _size <= _build.offset) return;
		std::ifstream _file(_build.path, std::ios::binary);
		if (!_file) return;
		_file.seekg(static_cast<std::streamoff>(_build.offset));
		std::string _chunk(static_cast<size_t>(_size - _build.offset), '\0');
		_file.read(_chunk.data(), static_cast<std::streamsize>(_chunk.size()));
		_chunk.resize(static_cast<size_t>(_file.gcount()));
		_build.offset += _chunk.size();
		_build.partial += _chunk;

		const size_t _before = _build.parser.Diagnostics().size();
		size_t _end;
		while ((_end = _build.partial.find('\n')) != std::string::npos)
		{
			std::string _line = _build.partial.substr(0, _end);
			_build.partial.erase(0, _end + 1);
			if (!_line.empty() && _line.back() == '\r') _line.pop_back();
			if (_line.rfind("# Krampus build: ", 0) == 0) { _build.title = _line.substr(17); continue; }
			if (_line.rfind("# Krampus result: ", 0) == 0)
			{
				_build.result = _line.substr(18);
				_build.failed = _build.result.rfind("exit 0,", 0) != 0;
				continue;
			}
			_build.lines.push_back(_line);
			_build.parser.Feed(_line);
		}
		if (_build.parser.Diagnostics().size() != _before) state.rowsDirty = true;
	}

	/// <summary>Twice a second: a new build (followed when showing the newest), and the new lines of the one shown.</summary>
	void Refresh(bool _force = false)
	{
		const double _now = ImGui::GetTime();
		if (!_force && _now < state.nextScan) return;
		state.nextScan = _now + 0.5;
		state.logs = BuildLogs();
		if (state.logs.empty()) { if (!state.build.path.empty()) Load({ }); return; }
		if ((state.follow && state.logs.front() != state.build.path) || state.build.path.empty()) Load(state.logs.front());
		ReadNewLines();
	}

	bool Shown(const BuildDiagnostic& _diagnostic)
	{
		if (_diagnostic.severity == BuildSeverity::Error && !state.showErrors) return false;
		if (_diagnostic.severity == BuildSeverity::Warning && !state.showWarnings) return false;
		if (_diagnostic.severity == BuildSeverity::Note && !state.showNotes) return false;
		if (state.appliedSearch.empty()) return true;
		const std::string _text = Lower(_diagnostic.code + " " + _diagnostic.message + " " + _diagnostic.file + " " + _diagnostic.project + " " + _diagnostic.tool);
		return _text.find(state.appliedSearch) != std::string::npos;
	}

	void BuildRows()
	{
		state.rowsDirty = false;
		state.rows.clear();
		const std::vector<BuildDiagnostic>& _all = state.build.parser.Diagnostics();
		for (size_t _i = 0; _i < _all.size(); ++_i)
			if (Shown(_all[_i])) state.rows.push_back(static_cast<int>(_i));
		if (state.sortColumn < 0) return;
		const auto _key = [&](const BuildDiagnostic& _d) -> std::tuple<std::string, int>
		{
			switch (state.sortColumn)
			{
			case 0: return { std::string(1, static_cast<char>('0' + static_cast<int>(_d.severity))), 0 };
			case 1: return { _d.code, 0 };
			case 2: return { Lower(_d.message), 0 };
			case 3: return { Lower(std::filesystem::path(_d.file).filename().string()), _d.line };
			case 4: return { std::string(), _d.line };
			default: return { Lower(_d.project), 0 };
			}
		};
		std::stable_sort(state.rows.begin(), state.rows.end(), [&](int _a, int _b)
		{
			const auto _ka = _key(_all[_a]), _kb = _key(_all[_b]);
			return state.sortAscending ? _ka < _kb : _kb < _ka;
		});
	}

	void Open(const BuildDiagnostic& _diagnostic)
	{
		if (_diagnostic.file.empty())
		{
			LOG_WARNING("Error List: " + (_diagnostic.code.empty() ? std::string("this diagnostic") : _diagnostic.code) + " has no file (" + _diagnostic.tool + ").");
			return;
		}
		Console::OpenSource(_diagnostic.file.c_str(), _diagnostic.line);
	}

	std::string LineText(const BuildDiagnostic& _d)
	{
		std::string _text = std::string(SeverityName(_d.severity)) + "\t" + _d.code + "\t" + _d.message + "\t" + _d.file + "\t"
			+ (_d.line > 0 ? std::to_string(_d.line) : "") + "\t" + (_d.column > 0 ? std::to_string(_d.column) : "") + "\t" + _d.project;
		for (const std::string& _extra : _d.extra) _text += "\n\t\t" + _extra;
		for (const BuildNote& _note : _d.notes) _text += "\n\t\tnote: " + _note.file + "(" + std::to_string(_note.line) + "): " + _note.text;
		return _text;
	}

	std::string Csv(const std::string& _text)
	{
		std::string _quoted = "\"";
		for (const char _c : _text) { if (_c == '"') _quoted.push_back('"'); _quoted.push_back(_c); }
		return _quoted + "\"";
	}

	void Export()
	{
		std::filesystem::path _path = state.build.path;
		_path.replace_filename(_path.stem().string() + "_ErrorList.csv");
		std::ofstream _file(_path, std::ios::trunc);
		_file << "Severity,Code,Description,File,Line,Column,Project,Tool\n";
		for (const int _row : state.rows)
		{
			const BuildDiagnostic& _d = state.build.parser.Diagnostics()[_row];
			std::string _message = _d.message;
			for (const std::string& _extra : _d.extra) _message += "\n" + _extra;
			_file << SeverityName(_d.severity) << "," << Csv(_d.code) << "," << Csv(_message) << "," << Csv(_d.file) << "," << _d.line << "," << _d.column
				<< "," << Csv(_d.project) << "," << Csv(_d.tool) << "\n";
		}
		state.status = _file ? "Exported " + std::to_string(state.rows.size()) + " rows to " + _path.generic_string() : "Could not write " + _path.generic_string();
		if (_file) ShellExecuteW(nullptr, L"open", std::filesystem::absolute(_path.parent_path()).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
	}

	ImVec4 SeverityColor(BuildSeverity _severity)
	{
		switch (_severity)
		{
		case BuildSeverity::Error:		return EditorTheme::Get(EditorTheme::Custom::ConsoleError);
		case BuildSeverity::Warning:	return EditorTheme::Get(EditorTheme::Custom::ConsoleWarning);
		default:						return EditorTheme::Get(EditorTheme::Custom::ConsoleLog);
		}
	}

	const char* SeverityIcon(BuildSeverity _severity)
	{
		return _severity == BuildSeverity::Error ? Icons::Error : _severity == BuildSeverity::Warning ? Icons::Warning : Icons::Info;
	}

	bool Toggle(const char* _label, bool& _on, const char* _tooltip)
	{
		if (_on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
		const bool _clicked = ImGui::Button(_label);
		if (_on) ImGui::PopStyleColor();
		EditorUI::Tooltip(_tooltip);
		if (_clicked) { _on = !_on; state.rowsDirty = true; }
		return _clicked;
	}

	void DrawErrorList()
	{
		const BuildParser& _parser = state.build.parser;
		const std::string _errors = std::format("{} {} Errors##errors", Icons::Error, _parser.Count(BuildSeverity::Error));
		const std::string _warnings = std::format("{} {} Warnings##warnings", Icons::Warning, _parser.Count(BuildSeverity::Warning));
		const std::string _notes = std::format("{} {} Notes##notes", Icons::Info, _parser.Count(BuildSeverity::Note));
		Toggle(_errors.c_str(), state.showErrors, "Shows or hides the errors (what made the build fail).");
		ImGui::SameLine();
		Toggle(_warnings.c_str(), state.showWarnings, "Shows or hides the warnings (the build went on).");
		ImGui::SameLine();
		Toggle(_notes.c_str(), state.showNotes, "Shows or hides the notes that stand alone (those of an error are in its details).");
		ImGui::SameLine();
		if (ImGui::ArrowButton("##previous", ImGuiDir_Up)) BuildErrorStep(-1);
		EditorUI::Tooltip(("Previous error: selects it and opens its file at its line (" + Shortcuts::Text("Previous Build Error") + ").").c_str());
		ImGui::SameLine();
		if (ImGui::ArrowButton("##next", ImGuiDir_Down)) BuildErrorStep(1);
		EditorUI::Tooltip(("Next error: selects it and opens its file at its line (" + Shortcuts::Text("Next Build Error") + ").").c_str());
		ImGui::SameLine();
		if (ImGui::Button("Copy"))
		{
			std::string _text;
			for (const int _row : state.rows)
				if (state.selected < 0 || _row == state.selected) _text += LineText(_parser.Diagnostics()[_row]) + "\n";
			ImGui::SetClipboardText(_text.c_str());
		}
		EditorUI::Tooltip("Copies the selected diagnostic (all those shown when none is selected), tab separated, with its notes.");
		ImGui::SameLine();
		if (ImGui::Button("Export")) Export();
		EditorUI::Tooltip("Writes the diagnostics shown to a .csv file next to the build's log (Saved/Logs/Build) and opens that folder.");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(std::max(100.f, ImGui::GetContentRegionAvail().x));
		if (EditorUI::SearchField("##buildSearch", "Search code, text, file, project", state.search, sizeof(state.search),
			"Shows only the diagnostics whose code, description, file, project or tool has this text (any case)."))
		{
			state.appliedSearch = Lower(state.search);
			state.rowsDirty = true;
		}
		if (!state.status.empty()) ImGui::TextDisabled("%s", state.status.c_str());

		const BuildDiagnostic* _selected = state.selected >= 0 && state.selected < static_cast<int>(_parser.Diagnostics().size()) ? &_parser.Diagnostics()[state.selected] : nullptr;
		const float _details = _selected ? ImGui::GetTextLineHeightWithSpacing() * std::min<float>(10.f, 2.f + _selected->extra.size() + _selected->notes.size()) : 0.f;
		const ImGuiTableFlags _flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY
			| ImGuiTableFlags_Sortable | ImGuiTableFlags_SortTristate | ImGuiTableFlags_Hideable | ImGuiTableFlags_Reorderable;
		if (ImGui::BeginTable("##errorList", 7, _flags, ImVec2(0.f, std::max(60.f, ImGui::GetContentRegionAvail().y - _details))))
		{
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableSetupColumn("Severity", ImGuiTableColumnFlags_WidthFixed, 80.f);
			ImGui::TableSetupColumn("Code", ImGuiTableColumnFlags_WidthFixed, 70.f);
			ImGui::TableSetupColumn("Description", ImGuiTableColumnFlags_WidthStretch, 3.f);
			ImGui::TableSetupColumn("File", ImGuiTableColumnFlags_WidthStretch, 1.f);
			ImGui::TableSetupColumn("Line", ImGuiTableColumnFlags_WidthFixed, 44.f);
			ImGui::TableSetupColumn("Col", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoSort, 34.f);
			ImGui::TableSetupColumn("Project", ImGuiTableColumnFlags_WidthFixed, 100.f);
			ImGui::TableHeadersRow();
			if (ImGuiTableSortSpecs* _sort = ImGui::TableGetSortSpecs(); _sort && _sort->SpecsDirty)
			{
				const int _column = _sort->SpecsCount > 0 ? static_cast<int>(_sort->Specs[0].ColumnIndex) : -1;
				state.sortColumn = _column == 6 ? 5 : _column;	// Col (5) does not sort: Project is key 5
				state.sortAscending = _sort->SpecsCount == 0 || _sort->Specs[0].SortDirection == ImGuiSortDirection_Ascending;
				_sort->SpecsDirty = false;
				state.rowsDirty = true;
			}
			if (state.rowsDirty) BuildRows();

			ImGuiListClipper _clipper;
			_clipper.Begin(static_cast<int>(state.rows.size()));
			if (state.scrollToSelected)
				for (size_t _r = 0; _r < state.rows.size(); ++_r)
					if (state.rows[_r] == state.selected) _clipper.IncludeItemByIndex(static_cast<int>(_r));
			while (_clipper.Step())
				for (int _r = _clipper.DisplayStart; _r < _clipper.DisplayEnd; ++_r)
				{
					const int _index = state.rows[_r];
					const BuildDiagnostic& _d = _parser.Diagnostics()[_index];
					ImGui::PushID(_index);
					ImGui::TableNextRow();
					ImGui::TableNextColumn();
					ImGui::PushStyleColor(ImGuiCol_Text, SeverityColor(_d.severity));
					const std::string _label = std::string(SeverityIcon(_d.severity)) + " " + SeverityName(_d.severity);
					if (ImGui::Selectable(_label.c_str(), state.selected == _index, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick))
					{
						state.selected = _index;
						if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) Open(_d);
					}
					ImGui::PopStyleColor();
					if (state.scrollToSelected && state.selected == _index) { ImGui::SetScrollHereY(0.5f); state.scrollToSelected = false; }
					EditorUI::Tooltip(_d.file.empty() ? (_d.message + "\n(from " + _d.tool + ", no file)").c_str()
						: (_d.message + "\n" + _d.file + (_d.line > 0 ? "(" + std::to_string(_d.line) + ")" : "") + "\nDouble click: open it at this line. Right click: more.").c_str());
					if (ImGui::BeginPopupContextItem("##row"))
					{
						state.selected = _index;
						if (ImGui::MenuItem("Open File", nullptr, false, !_d.file.empty())) Open(_d);
						EditorUI::Tooltip("Opens the file in Visual Studio at the line of the diagnostic.");
						if (ImGui::MenuItem("Copy")) ImGui::SetClipboardText(LineText(_d).c_str());
						if (ImGui::MenuItem("Copy Description")) ImGui::SetClipboardText(_d.message.c_str());
						if (ImGui::MenuItem("Show in Output")) { state.tabRequest = 1; state.shownLines = 0; }
						EditorUI::Tooltip("The raw lines of the compiler, at this diagnostic.");
						ImGui::EndPopup();
					}
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(_d.code.c_str());
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(_d.message.c_str());
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(_d.file.empty() ? _d.tool.c_str() : std::filesystem::path(_d.file).filename().string().c_str());
					ImGui::TableNextColumn();
					if (_d.line > 0) ImGui::Text("%d", _d.line);
					ImGui::TableNextColumn();
					if (_d.column > 0) ImGui::Text("%d", _d.column);
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(_d.project.c_str());
					ImGui::PopID();
				}
			if (state.rows.empty())
			{
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::TextDisabled(_parser.Diagnostics().empty() ? (state.build.result.empty() ? "Nothing yet." : "No error, no warning.") : "Hidden by the filters.");
			}
			ImGui::EndTable();
		}

		if (_selected && ImGui::BeginChild("##details", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders))
		{
			ImGui::TextWrapped("%s", _selected->message.c_str());
			for (const std::string& _extra : _selected->extra) ImGui::TextDisabled("    %s", _extra.c_str());
			for (size_t _n = 0; _n < _selected->notes.size(); ++_n)
			{
				const BuildNote& _note = _selected->notes[_n];
				ImGui::PushID(static_cast<int>(_n));
				const std::string _text = "note: " + std::filesystem::path(_note.file).filename().string() + "(" + std::to_string(_note.line) + "): " + _note.text;
				if (ImGui::Selectable(_text.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick) && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
					Console::OpenSource(_note.file.c_str(), _note.line);
				EditorUI::Tooltip((_note.file + "\nDouble click: open it at this line.").c_str());
				ImGui::PopID();
			}
		}
		if (_selected) ImGui::EndChild();
	}

	void DrawOutput()
	{
		const LoadedBuild& _build = state.build;
		if (ImGui::Button("Copy All"))
		{
			std::string _text;
			for (const std::string& _line : _build.lines) _text += _line + "\n";
			ImGui::SetClipboardText(_text.c_str());
		}
		EditorUI::Tooltip("Copies every line the compiler wrote for this build.");
		ImGui::SameLine();
		if (ImGui::Button("Open Log File"))
			ShellExecuteW(nullptr, L"open", std::filesystem::absolute(_build.path).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		EditorUI::Tooltip("Opens the raw log of this build (Saved/Logs/Build, the last 10 builds are kept).");
		ImGui::SameLine();
		ImGui::TextDisabled("%zu lines", _build.lines.size());

		if (!ImGui::BeginChild("##output", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar)) { ImGui::EndChild(); return; }
		const bool _atEnd = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 2.f;
		const std::vector<int>& _owners = _build.parser.LineOwners();
		int _jump = -1;
		if (state.shownLines == 0 && state.selected >= 0 && state.selected < static_cast<int>(_build.parser.Diagnostics().size()))
			_jump = static_cast<int>(_build.parser.Diagnostics()[state.selected].rawLine);
		ImGuiListClipper _clipper;
		_clipper.Begin(static_cast<int>(_build.lines.size()));
		if (_jump >= 0) _clipper.IncludeItemByIndex(_jump);
		while (_clipper.Step())
			for (int _i = _clipper.DisplayStart; _i < _clipper.DisplayEnd; ++_i)
			{
				const int _owner = _i < static_cast<int>(_owners.size()) ? _owners[_i] : -1;
				if (_owner >= 0) ImGui::PushStyleColor(ImGuiCol_Text, SeverityColor(_build.parser.Diagnostics()[_owner].severity));
				ImGui::PushID(_i);
				if (ImGui::Selectable(_build.lines[_i].empty() ? " " : _build.lines[_i].c_str(), _owner >= 0 && _owner == state.selected, ImGuiSelectableFlags_AllowDoubleClick)
					&& _owner >= 0)
				{
					state.selected = _owner;
					if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) Open(_build.parser.Diagnostics()[_owner]);
				}
				ImGui::PopID();
				if (_owner >= 0) ImGui::PopStyleColor();
				if (_i == _jump) ImGui::SetScrollHereY(0.3f);
			}
		if (_jump < 0 && _atEnd && _build.lines.size() != state.shownLines) ImGui::SetScrollHereY(1.f);	// follows a running build
		state.shownLines = _build.lines.size();
		ImGui::EndChild();
	}
}

void Krampus::OpenBuildWindow(bool _output)
{
	state.open = true;
	state.focus = true;
	state.tabRequest = _output ? 1 : 0;
	state.follow = true;
	Refresh(true);
}

int Krampus::BuildErrorCount()
{
	Refresh();
	return state.build.parser.Count(BuildSeverity::Error);
}

void Krampus::BuildErrorStep(int _step)
{
	Refresh(true);
	if (state.rowsDirty) BuildRows();
	std::vector<int> _errors;
	for (const int _row : state.rows)
		if (state.build.parser.Diagnostics()[_row].severity == BuildSeverity::Error) _errors.push_back(_row);
	if (_errors.empty())	// hidden by the filters or the search: the errors in build order
		for (size_t _i = 0; _i < state.build.parser.Diagnostics().size(); ++_i)
			if (state.build.parser.Diagnostics()[_i].severity == BuildSeverity::Error) _errors.push_back(static_cast<int>(_i));
	if (_errors.empty()) return;
	const auto _at = std::find(_errors.begin(), _errors.end(), state.selected);
	int _position = _at == _errors.end() ? (_step > 0 ? 0 : static_cast<int>(_errors.size()) - 1)
		: (static_cast<int>(_at - _errors.begin()) + _step + static_cast<int>(_errors.size())) % static_cast<int>(_errors.size());
	state.selected = _errors[_position];
	state.scrollToSelected = true;
	state.open = true;
	state.tabRequest = 0;
	Open(state.build.parser.Diagnostics()[state.selected]);
}

void Krampus::DrawBuildWindow(EditorContext&)
{
	if (!state.open) return;
	ImGui::SetNextWindowSize(ImVec2(900.f, 380.f), ImGuiCond_FirstUseEver);
	if (state.focus) { ImGui::SetNextWindowFocus(); state.focus = false; }
	if (!ImGui::Begin("Build", &state.open)) { ImGui::End(); return; }
	Refresh();

	// Which build, and how it ended.
	ImGui::SetNextItemWidth(300.f);
	const std::string _current = state.build.path.empty() ? std::string("No build yet") : LabelOf(state.build.path) + (state.follow ? "  (newest)" : "");
	if (ImGui::BeginCombo("##buildLog", _current.c_str()))
	{
		for (size_t _i = 0; _i < state.logs.size(); ++_i)
			if (ImGui::Selectable(LabelOf(state.logs[_i]).c_str(), state.logs[_i] == state.build.path))
			{
				state.follow = _i == 0;
				Load(state.logs[_i]);
				ReadNewLines();
			}
		ImGui::EndCombo();
	}
	EditorUI::Tooltip("The build shown: the newest one (followed: a new Compile or Package replaces it), or one of the 10 kept in Saved/Logs/Build.");
	ImGui::SameLine();
	const LoadedBuild& _build = state.build;
	if (_build.path.empty()) ImGui::TextDisabled("Compile (F7) or Package Game to see its errors here.");
	else if (_build.result.empty()) ImGui::TextDisabled(IsCompiling() && state.follow ? "%s: running..." : "%s: no result (stopped?)", _build.title.c_str());
	else ImGui::TextColored(_build.failed ? EditorTheme::Get(EditorTheme::Custom::ConsoleError) : EditorTheme::Get(EditorTheme::Custom::NotifySuccess),
		"%s: %s (%s)", _build.title.c_str(), _build.failed ? "failed" : "succeeded", _build.result.c_str());

	if (ImGui::BeginTabBar("##buildTabs"))
	{
		if (ImGui::BeginTabItem("Error List", nullptr, state.tabRequest == 0 ? ImGuiTabItemFlags_SetSelected : 0)) { DrawErrorList(); ImGui::EndTabItem(); }
		EditorUI::Tooltip("The errors, warnings and notes the compiler, the linker and CMake gave, one row each.");
		if (ImGui::BeginTabItem("Output", nullptr, state.tabRequest == 1 ? ImGuiTabItemFlags_SetSelected : 0)) { DrawOutput(); ImGui::EndTabItem(); }
		EditorUI::Tooltip("Every line the build wrote, as it wrote it. The lines of a diagnostic are colored; double click one to open its file.");
		state.tabRequest = -1;
		ImGui::EndTabBar();
	}
	ImGui::End();
}
