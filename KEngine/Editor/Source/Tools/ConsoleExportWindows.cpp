#include "ConsoleInternal.h"
#include "ConsoleExport.h"
#include "EditorContext.h"
#include "EditorBuild.h"
#include "EditorPanels.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "../ProjectFile.h"
#include "Plugins/PluginManager.h"
#include <fstream>
#include <regex>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>

// The Console's files: Export (its lines to TXT / CSV / JSON / Markdown), Bug Report (a local Markdown report, nothing sent anywhere)
// and Log Files (a log file of the disk read back, apart from the live lines).

using namespace Krampus;
using namespace Krampus::Console;
namespace fs = std::filesystem;

namespace
{
	enum class Scope { Shown, Selected, Errors, All };

	struct ExportState
	{
		bool			open		= false;
		Scope			scope		= Scope::Shown;
		ExportOptions	options;
		std::string		result;		// what the last export did
	};

	struct BugReportState
	{
		bool			open		= false;
		bool			dirty		= true;		// an option changed: build the text again
		char			description[2048] = "";
		bool			environment	= true, scene = true, plugins = true, selected = true, recent = true, stacks = true, build = true, crash = true;
		bool			maskPaths	= true;		// the project folder and the user folder become <Project> / <User>
		bool			maskNetwork	= true;		// IP addresses and Steam ids become <IP> / <SteamID>
		int				recentCount	= 20;
		std::string		text;
		std::string		result;
	};

	struct LogFilesState
	{
		bool						open		= false;
		fs::path					file;
		std::vector<ImportedLine>	lines;
		std::vector<int>			shown;		// indices in lines
		char						search[256]	= "";
		LogQuery					query;
		std::string					searchError;
		bool						errors = true, warnings = true, others = true;
		bool						refilter	= true;
		std::string					readError;
	};

	ExportState		exportState;
	BugReportState	report;
	LogFilesState	files;

	void Reveal(const fs::path& _file)
	{
		const std::wstring _arguments = L"/select,\"" + fs::absolute(_file).wstring() + L"\"";
		ShellExecuteW(nullptr, L"open", L"explorer.exe", _arguments.c_str(), nullptr, SW_SHOWNORMAL);
	}

	void OpenWithShell(const fs::path& _path)
	{
		ShellExecuteW(nullptr, L"open", fs::absolute(_path).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
	}

	std::string Stamp()
	{
		const std::time_t _now = std::time(nullptr);
		std::tm _local{ };
		localtime_s(&_local, &_now);
		char _text[32];
		std::strftime(_text, sizeof(_text), "%Y-%m-%d_%H-%M-%S", &_local);
		return _text;
	}

	/// <returns>The written file, or an empty path (_error says why).</returns>
	fs::path WriteText(const fs::path& _directory, const std::string& _name, const std::string& _text, std::string& _error)
	{
		std::error_code _code;
		fs::create_directories(_directory, _code);
		const fs::path _file = _directory / _name;
		std::ofstream _out(_file, std::ios::binary);
		_out << _text;
		if (!_out) { _error = "Could not write " + _file.generic_string(); return { }; }
		return _file;
	}

	std::vector<std::string> StackLines(uint64_t _position)
	{
		std::vector<std::string> _lines;
		for (const StackFrame& _frame : StackOf(_position))
		{
			if (_frame.system) continue;
			std::string _line = _frame.function.empty() ? "?" : _frame.function;
			if (!_frame.file.empty()) _line += "  " + std::string(FileName(_frame.file.c_str())) + ":" + std::to_string(_frame.line);
			_lines.push_back(_line + "  [" + _frame.module + "]");
		}
		return _lines;
	}

	std::vector<uint64_t> Positions(Scope _scope)
	{
		std::vector<uint64_t> _positions;
		const LogStore& _store = panel.store;
		switch (_scope)
		{
		case Scope::Shown:
			for (const Row& _row : panel.rows) if (_row.line == 0 && _store.Contains(_row.position)) _positions.push_back(_row.position);
			break;
		case Scope::Selected:
			_positions = SelectedPositions();
			break;
		case Scope::Errors:
		case Scope::All:
			for (uint64_t _position = _store.FirstPosition(); _position < _store.EndPosition(); ++_position)
				if (_scope == Scope::All || _store.At(_position).type >= VerbosityType::Error) _positions.push_back(_position);
			break;
		}
		return _positions;
	}

	std::vector<ExportRow> RowsOf(const std::vector<uint64_t>& _positions, bool _stacks)
	{
		std::vector<ExportRow> _rows;
		_rows.reserve(_positions.size());
		for (const uint64_t _position : _positions)
		{
			const LogEntry& _entry = panel.store.At(_position);
			_rows.push_back({ &_entry, CategoryName(_entry.category), _stacks && !_entry.stack.empty() ? StackLines(_position) : std::vector<std::string>{ } });
		}
		return _rows;
	}

	// ---------------------------------------------------------------- Export

	void DrawExportWindow()
	{
		ImGui::SetNextWindowSize(ImVec2(460.f, 0.f), ImGuiCond_FirstUseEver);
		if (!ImGui::Begin("Export Logs", &exportState.open)) { ImGui::End(); return; }
		ExportOptions& _options = exportState.options;

		ImGui::TextDisabled("From the Console's memory: the lines it keeps now (up to Max Lines).");
		ImGui::TextDisabled("Every line of this run is in Saved/Logs/log.txt (Log Files).");
		ImGui::SeparatorText("Lines");
		static constexpr const char* SCOPES[] = { "Shown (with the filters and the search)", "Selected", "Errors and fatal errors", "All kept" };
		static constexpr const char* SCOPE_TIPS[] =
		{
			"The lines the list shows now, with its filters, channel and search.", "The lines selected in the list (Ctrl / Shift + click).",
			"Every Error and Fatal line kept, whatever the filters.", "Every line kept, whatever the filters.",
		};
		for (int _i = 0; _i < 4; ++_i)
		{
			if (ImGui::RadioButton(SCOPES[_i], exportState.scope == static_cast<Scope>(_i))) exportState.scope = static_cast<Scope>(_i);
			EditorUI::Tooltip(SCOPE_TIPS[_i]);
		}
		const std::vector<uint64_t> _positions = Positions(exportState.scope);
		ImGui::TextDisabled("%zu line(s)", _positions.size());

		ImGui::SeparatorText("Format");
		static constexpr const char* FORMATS[] = { "Text (.txt)", "CSV (.csv)", "JSON (.json)", "Markdown (.md)" };
		static constexpr const char* FORMAT_TIPS[] =
		{
			"Readable, like the log file.", "For a spreadsheet or an analysis tool: one line per log, quoted fields.",
			"Structured: every field kept (level, category, source, frame, thread, actor, asset, stack).", "For a bug report: each message in a code block.",
		};
		for (int _i = 0; _i < 4; ++_i)
		{
			if (ImGui::RadioButton(FORMATS[_i], _options.format == static_cast<ExportFormat>(_i))) _options.format = static_cast<ExportFormat>(_i);
			EditorUI::Tooltip(FORMAT_TIPS[_i]);
			if (_i % 2 == 0) ImGui::SameLine(200.f);
		}

		ImGui::SeparatorText("Include");
		ImGui::Checkbox("Time", &_options.time);
		EditorUI::Tooltip("Date and time of each line, to the millisecond.");
		ImGui::SameLine(200.f);
		ImGui::Checkbox("Category", &_options.category);
		EditorUI::Tooltip("The log category (Physics, Build...).");
		ImGui::Checkbox("Source", &_options.source);
		EditorUI::Tooltip("File, line and function that wrote the line.");
		ImGui::SameLine(200.f);
		ImGui::BeginDisabled(!_options.source);
		ImGui::Checkbox("Full paths", &_options.fullPaths);
		EditorUI::Tooltip("The source file's whole path (it shows your folders), else its name only.");
		ImGui::EndDisabled();
		ImGui::Checkbox("Call stacks", &_options.stack);
		EditorUI::Tooltip("The call stack of the lines that have one (errors), named with the debug symbols.");
		ImGui::SameLine(200.f);
		ImGui::Checkbox("Metadata", &_options.metadata);
		EditorUI::Tooltip("Frame, thread, actor, asset and line number of the Logger.");
		ImGui::Checkbox("UTF-8 with BOM", &_options.bom);
		EditorUI::Tooltip("Always UTF-8. With a byte order mark, Excel reads the accents of a CSV right; other tools may show it as a character.");

		ImGui::Separator();
		// shortcut: written in this frame; the Console keeps Max Lines at most, so the text stays small. A thread if exports ever read the log files.
		ImGui::BeginDisabled(_positions.empty());
		if (ImGui::Button("Export"))
		{
			const std::string _text = ExportLogs(RowsOf(_positions, _options.stack), _options);
			std::string _error;
			const fs::path _file = WriteText("Saved/Logs/Exports", "Console_" + Stamp() + FormatExtension(_options.format), _text, _error);
			exportState.result = _file.empty() ? _error : "Written: " + _file.generic_string();
			if (!_file.empty()) Reveal(_file);
		}
		EditorUI::Tooltip("Writes Saved/Logs/Exports/Console_<date> and shows it in the Explorer.");
		ImGui::SameLine();
		if (ImGui::Button("Copy"))
		{
			ExportOptions _plain = _options;
			_plain.bom = false;
			ImGui::SetClipboardText(ExportLogs(RowsOf(_positions, _options.stack), _plain).c_str());
			exportState.result = "Copied " + std::to_string(_positions.size()) + " line(s).";
		}
		EditorUI::Tooltip("The same text to the clipboard.");
		ImGui::EndDisabled();
		if (!exportState.result.empty()) ImGui::TextWrapped("%s", exportState.result.c_str());
		ImGui::End();
	}

	// ---------------------------------------------------------------- Bug report

	std::string WindowsVersion()
	{
		using RtlGetVersionFunction = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
		RTL_OSVERSIONINFOW _info{ sizeof(_info) };
		if (const HMODULE _ntdll = GetModuleHandleW(L"ntdll.dll"))
			if (const auto _get = reinterpret_cast<RtlGetVersionFunction>(GetProcAddress(_ntdll, "RtlGetVersion")); _get && _get(&_info) == 0)
				return std::string(_info.dwBuildNumber >= 22000 ? "Windows 11" : "Windows 10") + " (build " + std::to_string(_info.dwBuildNumber) + ")";
		return "Windows";
	}

	std::string ProjectName()
	{
		std::error_code _error;
		for (const fs::directory_entry& _file : fs::directory_iterator(fs::current_path(), _error))
			if (_file.path().extension() == ProjectFile::EXTENSION)	// ProjectFile.cpp is in the host only: its "name = " line read here
			{
				std::ifstream _in(_file.path());
				for (std::string _line; std::getline(_in, _line); )
					if (_line.starts_with("name = ")) return _line.substr(7);
				return _file.path().stem().string();
			}
		return fs::current_path().filename().string();
	}

	std::string ReadHead(const fs::path& _file, size_t _lines, const char* _stopAt = nullptr)
	{
		std::ifstream _in(_file);
		std::string _line, _text;
		for (size_t _i = 0; _i < _lines && std::getline(_in, _line); ++_i)
		{
			if (_stopAt && _line.starts_with(_stopAt)) break;
			_text += _line + "\n";
		}
		return _text;
	}

	std::string BuildReport(const EditorContext& _context)
	{
		std::string _md = "# Bug report\n\n## What happened\n\n";
		_md += report.description[0] ? std::string(report.description) : "(What you did, what you expected, what happened instead.)";
		_md += "\n\n";
		if (report.environment)
		{
			_md += "## Environment\n\n";
			_md += "- Krampus Engine " + std::string(ProjectFile::ENGINE_VERSION) +
#ifdef DEBUG
				", Debug build\n";
#else
				", Release build\n";
#endif
			_md += "- " + WindowsVersion() + "\n";
			_md += "- Project: " + ProjectName() + "\n";
			_md += std::string("- Mode: ") + (_context.playing ? "Playing" : "Editing") + "\n\n";
		}
		if (report.scene)
			_md += "## Scene\n\n" + (_context.scenePath.empty() ? std::string("Untitled (never saved)") : _context.scenePath.generic_string())
				+ (_context.SceneDirty() ? " (unsaved changes)" : "") + "\n\n";
		if (report.plugins)
		{
			_md += "## Plugins\n\n";
			const std::vector<PluginInfo>& _plugins = PluginManager::GetPlugins();
			if (_plugins.empty()) _md += "None.\n";
			for (const PluginInfo& _plugin : _plugins)
				_md += "- " + _plugin.name + " " + _plugin.version + (PluginManager::IsLoaded(_plugin.name) ? "" : " (not loaded)") + "\n";
			_md += "\n";
		}
		ExportOptions _options;
		_options.format = ExportFormat::Markdown;
		_options.stack = report.stacks;
		const auto _lines = [&](const char* _title, const std::vector<uint64_t>& _positions)
		{
			std::string _text = ExportLogs(RowsOf(_positions, report.stacks), _options);
			_text.erase(0, _text.find('\n') + 2);	// its own "# Logs" title
			_md += std::string("## ") + _title + "\n\n" + (_positions.empty() ? "None.\n" : _text) + "\n";
		};
		if (report.selected) _lines("Lines selected in the Console", SelectedPositions());
		if (report.recent)
		{
			std::vector<uint64_t> _recent;
			const LogStore& _store = panel.store;
			for (uint64_t _position = _store.EndPosition(); _position > _store.FirstPosition() && _recent.size() < static_cast<size_t>(report.recentCount); --_position)
				if (_store.At(_position - 1).type >= VerbosityType::Warning) _recent.push_back(_position - 1);
			std::reverse(_recent.begin(), _recent.end());
			_lines(("Last " + std::to_string(report.recentCount) + " warnings and errors").c_str(), _recent);
		}
		if (report.build)
		{
			_md += "## Last build\n\n";
			const std::vector<fs::path> _logs = BuildLogs();
			if (_logs.empty()) _md += "None in Saved/Logs/Build.\n\n";
			else
			{
				std::ifstream _in(_logs.front());
				std::string _line, _first, _result;
				std::vector<std::string> _diagnostics;
				while (std::getline(_in, _line))
				{
					if (_first.empty()) _first = _line;
					if (_line.starts_with("# Krampus result:")) _result = _line;
					else if (_diagnostics.size() < 15 && (_line.find(": error ") != std::string::npos || _line.find(": fatal error ") != std::string::npos)) _diagnostics.push_back(_line);
				}
				_md += "- " + _logs.front().filename().string() + "\n- " + _first + "\n- " + (_result.empty() ? "# (still running, or stopped)" : _result) + "\n";
				if (!_diagnostics.empty())
				{
					_md += "\n```\n";
					for (const std::string& _diagnostic : _diagnostics) _md += _diagnostic + "\n";
					_md += "```\n";
				}
				_md += "\n";
			}
		}
		if (report.crash)
		{
			_md += "## Last crash\n\n";
			fs::path _newest;
			std::error_code _error;
			for (const fs::directory_entry& _directory : fs::directory_iterator("Saved/Crashes", _error))
				if (_directory.is_directory() && _directory.path().filename().string().starts_with("Crash_") && _directory.path() > _newest) _newest = _directory.path();
			if (_newest.empty() || !fs::exists(_newest / "CrashReport.txt")) _md += "None in Saved/Crashes.\n\n";
			else
			{
				// The crash reporter's own report: its header, then the call stack of the crashing thread.
				std::string _head = ReadHead(_newest / "CrashReport.txt", 60, "=== Loaded modules");
				_md += _newest.filename().string() + "\n\n```\n" + _head + "```\n\n";
			}
		}

		if (report.maskPaths)
		{
			std::vector<std::pair<std::string, std::string>> _paths = { { fs::current_path().string(), "<Project>" } };
			if (const char* _home = std::getenv("USERPROFILE")) _paths.push_back({ _home, "<User>" });
			_md = MaskPaths(std::move(_md), _paths);
		}
		if (report.maskNetwork)
		{
			static const std::regex IP(R"(\b(?:\d{1,3}\.){3}\d{1,3}(?::\d+)?\b)"), STEAM(R"(\b7656\d{13}\b)");
			_md = std::regex_replace(std::regex_replace(_md, IP, "<IP>"), STEAM, "<SteamID>");
		}
		return _md;
	}

	void DrawBugReportWindow(const EditorContext& _context)
	{
		ImGui::SetNextWindowSize(ImVec2(820.f, 620.f), ImGuiCond_FirstUseEver);
		if (!ImGui::Begin("Bug Report", &report.open)) { ImGui::End(); return; }
		ImGui::TextDisabled("A local Markdown file: nothing is sent anywhere. Read it before you share it.");

		if (ImGui::BeginTable("##report", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
		{
			ImGui::TableSetupColumn("options", ImGuiTableColumnFlags_WidthFixed, 260.f);
			ImGui::TableSetupColumn("preview", ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableNextColumn();
			ImGui::TextUnformatted("What happened");
			report.dirty |= ImGui::InputTextMultiline("##description", report.description, sizeof(report.description), ImVec2(-FLT_MIN, 110.f));
			EditorUI::Tooltip("Your description: what you did, what you expected, what happened instead.");
			ImGui::SeparatorText("Include");
			const auto _box = [](const char* _label, bool& _value, const char* _tooltip) { report.dirty |= ImGui::Checkbox(_label, &_value); EditorUI::Tooltip(_tooltip); };
			_box("Environment", report.environment, "Engine version, build (Debug / Release), Windows version, project name, Edit or Play.");
			_box("Scene", report.scene, "The scene open in the editor and whether it has unsaved changes.");
			_box("Plugins", report.plugins, "The plugins compiled in, with their version.");
			_box("Selected lines", report.selected, "The lines selected in the Console.");
			_box("Recent warnings and errors", report.recent, "The last warnings and errors the Console keeps.");
			if (report.recent)
			{
				ImGui::SetNextItemWidth(-FLT_MIN);
				report.dirty |= EditorUI::SliderInt("##recent", &report.recentCount, 1, 100, "last %d");
				EditorUI::Tooltip("How many of them.");
			}
			_box("Call stacks", report.stacks, "The call stacks of the lines included, when they have one.");
			_box("Last build", report.build, "Result of the last Compile / Package and its first errors (Saved/Logs/Build).");
			_box("Last crash", report.crash, "Header and call stack of the last crash report (Saved/Crashes), from the crash reporter.");
			ImGui::SeparatorText("Privacy");
			_box("Hide local paths", report.maskPaths, "The project folder becomes <Project>, your user folder <User>.");
			_box("Hide network addresses", report.maskNetwork, "IP addresses become <IP>, Steam ids <SteamID>.");
			ImGui::Spacing();
			if (ImGui::Button("Refresh")) report.dirty = true;
			EditorUI::Tooltip("Builds the report again with the Console's lines of now.");

			ImGui::TableNextColumn();
			if (report.dirty) { report.text = BuildReport(_context); report.dirty = false; }
			ImGui::TextUnformatted("Preview");
			ImGui::InputTextMultiline("##preview", report.text.data(), report.text.size() + 1, ImVec2(-FLT_MIN, -ImGui::GetFrameHeightWithSpacing() * 1.5f), ImGuiInputTextFlags_ReadOnly);
			if (ImGui::Button("Copy")) { ImGui::SetClipboardText(report.text.c_str()); report.result = "Copied to the clipboard."; }
			EditorUI::Tooltip("The report to the clipboard, to paste in a message or an issue.");
			ImGui::SameLine();
			if (ImGui::Button("Save"))
			{
				std::string _error;
				const fs::path _file = WriteText("Saved/BugReports", "BugReport_" + Stamp() + ".md", report.text, _error);
				report.result = _file.empty() ? _error : "Written: " + _file.generic_string();
				if (!_file.empty()) Reveal(_file);
			}
			EditorUI::Tooltip("Writes Saved/BugReports/BugReport_<date>.md and shows it in the Explorer.");
			ImGui::SameLine();
			ImGui::TextDisabled("%s", report.result.c_str());
			ImGui::EndTable();
		}
		ImGui::End();
	}

	// ---------------------------------------------------------------- Log files

	std::vector<fs::path> LogFiles()
	{
		std::vector<fs::path> _backups;
		std::error_code _error;
		for (const fs::directory_entry& _file : fs::directory_iterator("Saved/Logs", _error))
			if (_file.path().filename().string().starts_with("log-backup-")) _backups.push_back(_file.path());
		std::sort(_backups.rbegin(), _backups.rend());	// newest first
		return _backups;
	}

	std::optional<fs::path> BrowseLogFile()
	{
		const HRESULT _init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
		std::optional<fs::path> _result;
		IFileOpenDialog* _dialog = nullptr;
		if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&_dialog))))
		{
			const COMDLG_FILTERSPEC _filter[] = { { L"Log files", L"*.txt;*.log" }, { L"All files", L"*.*" } };
			_dialog->SetFileTypes(2, _filter);
			DWORD _options = 0;
			_dialog->GetOptions(&_options);
			_dialog->SetOptions(_options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
			_dialog->SetTitle(L"Import a log file");
			IShellItem* _item = nullptr;
			if (SUCCEEDED(_dialog->Show(GetActiveWindow())) && SUCCEEDED(_dialog->GetResult(&_item)))
			{
				PWSTR _path = nullptr;
				if (SUCCEEDED(_item->GetDisplayName(SIGDN_FILESYSPATH, &_path))) { _result = fs::path(_path); CoTaskMemFree(_path); }
				_item->Release();
			}
			_dialog->Release();
		}
		if (SUCCEEDED(_init)) CoUninitialize();
		return _result;
	}

	void ReadLogFile(const fs::path& _file)
	{
		files.file = _file;
		files.lines.clear();
		files.readError.clear();
		std::ifstream _in(_file, std::ios::binary);
		if (!_in) files.readError = "Could not read " + _file.generic_string();
		else files.lines = ParseLogFile(_in);
		files.refilter = true;
		files.open = true;
		ImGui::SetWindowFocus("Log Files");
	}

	void DrawLogFilesWindow()
	{
		ImGui::SetNextWindowSize(ImVec2(900.f, 520.f), ImGuiCond_FirstUseEver);
		if (!ImGui::Begin("Log Files", &files.open)) { ImGui::End(); return; }

		const std::string _current = files.file.empty() ? "(none)" : files.file.filename().string();
		ImGui::SetNextItemWidth(320.f);
		if (ImGui::BeginCombo("##file", _current.c_str()))
		{
			if (ImGui::Selectable("log.txt (this run, so far)")) ReadLogFile("Saved/Logs/log.txt");
			for (const fs::path& _backup : LogFiles())
				if (ImGui::Selectable(_backup.filename().string().c_str(), _backup == files.file)) ReadLogFile(_backup);
			for (const fs::path& _build : BuildLogs())
				if (ImGui::Selectable(("Build/" + _build.filename().string()).c_str(), _build == files.file)) ReadLogFile(_build);
			ImGui::EndCombo();
		}
		EditorUI::Tooltip("log.txt of this run, the logs of the last runs (log-backup-<date>), or a build's output.");
		ImGui::SameLine();
		if (ImGui::Button("Import...")) if (const std::optional<fs::path> _file = BrowseLogFile()) ReadLogFile(*_file);
		EditorUI::Tooltip("Reads any log file of the disk (one written by the Logger is read line by line; another is kept as plain lines).");
		ImGui::SameLine();
		ImGui::BeginDisabled(files.file.empty());
		if (ImGui::Button("Refresh")) ReadLogFile(files.file);
		EditorUI::Tooltip("Reads the file again (log.txt grows while the editor runs).");
		ImGui::SameLine();
		if (ImGui::Button("Open")) OpenWithShell(files.file);
		EditorUI::Tooltip("Opens the file in its program (Notepad...).");
		ImGui::SameLine();
		if (ImGui::Button("Show in Explorer")) Reveal(files.file);
		EditorUI::Tooltip("Shows the file in the Explorer.");
		ImGui::EndDisabled();

		ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "Imported from the disk: not live, not in the Console, not sent to the Logger.");
		if (!files.readError.empty()) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleError), "%s", files.readError.c_str());

		files.refilter |= ImGui::Checkbox("Errors", &files.errors);
		EditorUI::Tooltip("Error and Fatal lines.");
		ImGui::SameLine();
		files.refilter |= ImGui::Checkbox("Warnings", &files.warnings);
		EditorUI::Tooltip("Warning lines.");
		ImGui::SameLine();
		files.refilter |= ImGui::Checkbox("Others", &files.others);
		EditorUI::Tooltip("Display, Log, Verbose lines, and the lines of another form.");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::InputTextWithHint("##search", "Search, like the Console's (level:, category:, file:, -word...)", files.search, sizeof(files.search)))
		{
			LogQuery _query;
			_query.Parse(files.search, false, false);
			files.searchError = _query.Error();
			if (files.searchError.empty()) { files.query = std::move(_query); files.refilter = true; }
		}
		if (!files.searchError.empty()) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleError), "%s", files.searchError.c_str());

		if (files.refilter)
		{
			files.refilter = false;
			files.shown.clear();
			for (int _i = 0; _i < static_cast<int>(files.lines.size()); ++_i)
			{
				const ImportedLine& _line = files.lines[_i];
				const VerbosityType _type = _line.entry.type;
				const bool _level = _type >= VerbosityType::Error ? files.errors : _type == VerbosityType::Warning ? files.warnings : files.others;
				if (_level && files.query.Matches(_line.entry, _line.category)) files.shown.push_back(_i);
			}
		}
		ImGui::TextDisabled("%zu line(s), %zu shown", files.lines.size(), files.shown.size());

		const ImGuiTableFlags _flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY;
		if (ImGui::BeginTable("##lines", 5, _flags))
		{
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthFixed, 140.f);
			ImGui::TableSetupColumn("Level", ImGuiTableColumnFlags_WidthFixed, 70.f);
			ImGui::TableSetupColumn("Category", ImGuiTableColumnFlags_WidthFixed, 90.f);
			ImGui::TableSetupColumn("Message", ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthFixed, 170.f);
			ImGui::TableHeadersRow();
			ImGuiListClipper _clipper;
			_clipper.Begin(static_cast<int>(files.shown.size()));
			while (_clipper.Step())
				for (int _row = _clipper.DisplayStart; _row < _clipper.DisplayEnd; ++_row)
				{
					const ImportedLine& _line = files.lines[files.shown[_row]];
					const LogEntry& _entry = _line.entry;
					const VerbosityType _type = _entry.type;
					const bool _colored = _type >= VerbosityType::Warning;
					if (_colored) ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Get(_type >= VerbosityType::Error ? EditorTheme::Custom::ConsoleError : EditorTheme::Custom::ConsoleWarning));
					ImGui::TableNextRow();
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(_line.time.c_str());
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(VerbosityName(_type));
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(_line.category.c_str());
					ImGui::TableNextColumn();
					const size_t _break = _entry.message.find('\n');
					if (_break == std::string::npos) ImGui::TextUnformatted(_entry.message.c_str());
					else
					{
						ImGui::Text("%s  (+%d lines)", _entry.message.substr(0, _break).c_str(), static_cast<int>(LineCount(_entry.message)) - 1);
						if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", _entry.message.c_str());
					}
					ImGui::TableNextColumn();
					if (_entry.line > 0) ImGui::Text("%s:%d", _line.file.c_str(), _entry.line);
					if (_colored) ImGui::PopStyleColor();
				}
			ImGui::EndTable();
		}
		ImGui::End();
	}
}

void Console::OpenExport()		{ exportState.open = true; ImGui::SetWindowFocus("Export Logs"); }
void Console::OpenLogFile(const fs::path& _file) { ReadLogFile(_file); }

void Console::DrawFileWindows(EditorContext& _context)
{
	if (exportState.open) DrawExportWindow();
	if (report.open) DrawBugReportWindow(_context);
	if (files.open) DrawLogFilesWindow();
}

fs::path Console::PreviousLog()
{
	const std::vector<fs::path> _backups = LogFiles();
	return _backups.empty() ? fs::path() : _backups.front();
}

void Krampus::OpenBugReport()
{
	report.open = true;
	report.dirty = true;
	ImGui::SetWindowFocus("Bug Report");
}
