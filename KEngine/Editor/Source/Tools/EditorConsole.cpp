#include "ConsoleInternal.h"
#include "EditorTools.h"
#include "EditorPanels.h"
#include "EditorWidgets.h"
#include "EditorBuild.h"
#include "EditorIcons.h"
#include "EditorTheme.h"
#include "Shortcuts.h"
#include "EditorNotifications.h"
#include <imgui_internal.h>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

using namespace Krampus;
using namespace Krampus::Console;

namespace
{
	/// <summary>A toolbar button: an icon (or a short text without the icon font), lit while _on.</summary>
	bool ToolButton(const char* _icon, const char* _fallback, const char* _tooltip, bool _on = false)
	{
		if (_on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
		const bool _pressed = ImGui::Button(Icons::Get(_icon, _fallback));
		if (_on) ImGui::PopStyleColor();
		EditorUI::Tooltip(_tooltip);
		return _pressed;
	}

	std::string WithKey(const char* _text, const char* _action)
	{
		const std::string _key = Shortcuts::Text(_action);
		return _key.empty() ? std::string(_text) : std::string(_text) + " (" + _key + ")";
	}

	/// <summary>The level counters: a click shows or hides that level, a right click shows only it. Narrow: the counts alone.</summary>
	void DrawCounters(bool _narrow)
	{
		const LogStore::Counts& _counts = panel.store.GetCounts();
		for (int _group = 0; _group < GroupCount; ++_group)
		{
			ImGui::SameLine(0.f, _group == 0 ? ImGui::GetStyle().ItemSpacing.x * 2.f : 2.f);
			const bool _on = Shown(_group);
			// On and off fade into each other (the filter itself changed at once).
			const std::string _toggleId = "##levelToggle" + std::to_string(_group);
			const ImVec4 _full = LevelColor(GROUP_COLORS[_group]);
			const ImVec4 _color = ToggleColor(_toggleId.c_str(), _on, _full, ImVec4(_full.x, _full.y, _full.z, _full.w * 0.35f));
			const ImVec4 _frame = ImGui::GetStyleColorVec4(ImGuiCol_FrameBg);
			const ImVec4 _background = ToggleColor((_toggleId + "bg").c_str(), _on, _frame, ImVec4(_frame.x, _frame.y, _frame.z, 0.f));
			const char* _icon = LevelIcon(GROUP_COLORS[_group]);
			const std::string _count = Thousands(CountOf(_counts, _group));
			// Narrow: the icon (or the first letter of the level when it has none) and the count.
			const std::string _name = _narrow ? (*_icon ? std::string() : std::string(1, GROUP_NAMES[_group][0]) + " ") : std::string(GROUP_NAMES[_group]) + " ";
			const std::string _label = (*_icon ? std::string(_icon) + " " : std::string()) + _name + _count + "##level" + std::to_string(_group);
			ImGui::PushStyleColor(ImGuiCol_Text, _color);
			ImGui::PushStyleColor(ImGuiCol_Button, _background);
			if (ImGui::Button(_label.c_str()))
			{
				Shown(_group) = !_on;
				panel.refilter = true;
				SavePrefs();
			}
			ImGui::PopStyleColor(2);
			if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
			{
				for (int _other = 0; _other < GroupCount; ++_other) Shown(_other) = _other == _group;
				panel.refilter = true;
				SavePrefs();
			}
			EditorUI::Tooltip((std::string(GROUP_TOOLTIPS[_group]) + " Counted in the Console (not hidden by the filters). Click: show or hide them. Right click: show only them.").c_str());
		}
	}

	void ViewMenu()
	{
		ConsoleSettings& _settings = *panel.settings;
		static constexpr const char* MODES[] = { "Compact", "Detailed", "Raw", "Table" };
		static constexpr const char* MODE_TOOLTIPS[] =
		{
			"Level, time and message: many lines at a glance.", "Every field known on each line: time, elapsed, frame, thread, category, source.",
			"The lines as in the log file.", "Columns you choose, resize and move: right click a header to show or hide one.",
		};
		for (int _mode = 0; _mode < 4; ++_mode)
		{
			if (ImGui::MenuItem(MODES[_mode], nullptr, _settings.viewMode == _mode)) { _settings.viewMode = _mode; SavePrefs(); }
			EditorUI::Tooltip(MODE_TOOLTIPS[_mode]);
		}
		ImGui::Separator();
		const auto _toggle = [](const char* _label, Bool& _value, const char* _tooltip)
		{
			if (ImGui::MenuItem(_label, nullptr, static_cast<bool>(_value))) { _value = !_value; SavePrefs(); }
			EditorUI::Tooltip(_tooltip);
		};
		_toggle("Timestamps", _settings.showTimestamps, "Compact view: the time of each line.");
		_toggle("Categories", _settings.showCategories, "Compact view: the category of each line.");
		_toggle("Source", panel.editorSettings->consoleShowSource, "Compact and Raw views: the file and line that wrote each line.");
		_toggle("Icons", _settings.showIcons, "An icon for the messages, warnings and errors.");
		_toggle("Collapse Alike Lines", _settings.collapse, "Lines alike (same level, category, source line, message, actor, asset) shown once with their count.");
		_toggle("Timeline", _settings.showTimeline, "Under the list: lines, warnings and errors each second. Click to go to a moment, Shift+drag to show only that time.");
		ImGui::Separator();
		if (ImGui::MenuItem("Details", Shortcuts::Text("Console: Toggle Details").c_str(), static_cast<bool>(_settings.showDetails))) { _settings.showDetails = !_settings.showDetails; SavePrefs(); }
		EditorUI::Tooltip("The details of the selected line, under the list.");
	}

	void MoreMenu(EditorContext& _context)
	{
		ConsoleSettings& _settings = *panel.settings;
		if (ImGui::MenuItem("Clear on Play", nullptr, static_cast<bool>(_settings.clearOnPlay))) { _settings.clearOnPlay = !_settings.clearOnPlay; SavePrefs(); }
		EditorUI::Tooltip("Empties the Console when Play starts. The log file keeps everything.");
		if (ImGui::MenuItem("Clear on Compile", nullptr, static_cast<bool>(_settings.clearOnCompile))) { _settings.clearOnCompile = !_settings.clearOnCompile; SavePrefs(); }
		EditorUI::Tooltip("Empties the Console when a compilation starts. The log file keeps everything.");
		ImGui::Separator();
		if (ImGui::MenuItem("Copy Selected", Shortcuts::Text("Console: Copy").c_str(), false, !panel.selection.empty())) CopySelected();
		if (ImGui::MenuItem("Select All", Shortcuts::Text("Console: Select All").c_str(), false, panel.shownEntries > 0)) SelectAll();
		if (ImGui::MenuItem("Console Variables...")) panel.cvarsOpen = true;
		EditorUI::Tooltip("Every console variable (t.TimeScale, r.VSync...): its value, edit it for this session, reset it.");
		if (ImGui::MenuItem("Log Statistics...")) panel.statsOpen = true;
		EditorUI::Tooltip("Lines a second, per level and category, the most repeated messages, memory.");
		if (ImGui::MenuItem("Export...")) OpenExport();
		EditorUI::Tooltip("The lines shown, selected, the errors or all kept to a TXT, CSV, JSON or Markdown file.");
		if (ImGui::MenuItem("Bug Report...")) OpenBugReport();
		EditorUI::Tooltip("A local Markdown report: environment, scene, plugins, these lines, last build, last crash. Nothing is sent.");
		if (ImGui::BeginMenu("Log Files"))
		{
			if (ImGui::MenuItem("Open Current Log"))
				ShellExecuteW(nullptr, L"open", std::filesystem::absolute("Saved/Logs/log.txt").c_str(), nullptr, nullptr, SW_SHOWNORMAL);
			EditorUI::Tooltip("Saved/Logs/log.txt in its program: every line of this run, also those the Console dropped or hides.");
			const std::filesystem::path _previous = PreviousLog();
			if (ImGui::MenuItem("Open Previous Log", nullptr, false, !_previous.empty())) OpenLogFile(_previous);
			EditorUI::Tooltip("The log of the last run (log-backup-<date>.txt, the last 10 are kept), in the Log Files window.");
			if (ImGui::MenuItem("Read Current Log")) OpenLogFile("Saved/Logs/log.txt");
			EditorUI::Tooltip("log.txt in the Log Files window, with levels and search (Refresh reads it again).");
			if (ImGui::MenuItem("Open Log Directory"))
				ShellExecuteW(nullptr, L"open", std::filesystem::absolute("Saved/Logs").c_str(), nullptr, nullptr, SW_SHOWNORMAL);
			EditorUI::Tooltip("Saved/Logs in the Explorer: log.txt, the logs of the last runs, Build/, Exports/.");
			ImGui::EndMenu();
		}
		EditorUI::Tooltip("The log files of the disk: this run, the last ones, any other (Import in the Log Files window).");
		ImGui::Separator();
		if (ImGui::MenuItem("Console Settings...")) _context.OpenSettings(false, "Console");
	}

	void DrawToolbar(EditorContext& _context)
	{
		const float _width = ImGui::GetContentRegionAvail().x;
		const bool _narrow = _width < 720.f;

		if (ToolButton(Icons::Delete, "Clear", WithKey("Clear: empties the Console. The log file keeps every line.", "Console: Clear").c_str())) Clear();
		ImGui::SameLine();
		if (ToolButton(panel.paused ? Icons::Play : Icons::Pause, panel.paused ? "Resume" : "Pause",
			panel.paused ? "Resume Display: the list takes the new lines again." : "Pause Display: the list stops moving so you can read. The Logger and the log file go on; the new lines wait.", panel.paused))
			SetPaused(!panel.paused);
		ImGui::SameLine();
		if (ToolButton(Icons::Down, "Auto", "Auto Scroll: at the bottom, the newest line stays in view. Scroll up to read: the list stays where you are.", panel.editorSettings->autoScrollConsole))
		{
			panel.editorSettings->autoScrollConsole = !panel.editorSettings->autoScrollConsole;
			if (panel.editorSettings->autoScrollConsole) panel.jumpToLatest = true;
			SavePrefs();
		}

		DrawCounters(_narrow);

		// The search takes what is left, the menus at the right end.
		const float _button = ImGui::GetFrameHeight() + ImGui::GetStyle().FramePadding.x * 2.f;
		const float _menus = (_button + ImGui::GetStyle().ItemSpacing.x) * 5.f;	// Aa, .*, Filters, View, More
		ImGui::SameLine();
		if (ImGui::GetContentRegionAvail().x - _menus < 160.f) ImGui::NewLine();	// too narrow: the search and the menus go on a second line
		ImGui::SetNextItemWidth(std::max(80.f, ImGui::GetContentRegionAvail().x - _menus));
		if (panel.focusSearch) { ImGui::SetKeyboardFocusHere(); panel.focusSearch = false; }
		const bool _bad = !panel.searchError.empty();
		if (_bad) ImGui::PushStyleColor(ImGuiCol_Border, LevelColor(VerbosityType::Error));
		if (_bad) ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
		if (EditorUI::SearchField("##consoleSearch", "Search  (level:error  category:Physics  -word  a,b)", panel.searchText, IM_ARRAYSIZE(panel.searchText),
			_bad ? panel.searchError.c_str() : WithKey("Every word is needed; a,b: one of them; -word: not it; \"a phrase\". Fields: level:warning, level:>=warning, "
				"category:Physics, file:Player.cpp, function:Update, thread:main, frame:100..200, message:text. Looks in the message, category, file and function. "
				"F3 / Shift+F3: next / previous result.", "Console: Search").c_str()))
			SetSearch();
		if (_bad) ImGui::PopStyleVar();
		if (_bad) ImGui::PopStyleColor();

		ConsoleSettings& _settings = *panel.settings;
		ImGui::SameLine();
		if (ImGui::Button(_settings.searchCaseSensitive ? "Aa##case" : "aa##case")) { _settings.searchCaseSensitive = !_settings.searchCaseSensitive; SetSearch(); SavePrefs(); }
		EditorUI::Tooltip(_settings.searchCaseSensitive ? "Case sensitive: Player is not player. Click: any case." : "Any case: Player is player. Click: case sensitive.");
		ImGui::SameLine();
		if (ToolButton(".*", ".*", "Regular expressions: the plain words of the search are ECMAScript patterns (\\d+ ms, ^Loaded). Fields stay plain text.", _settings.searchRegex))
		{
			_settings.searchRegex = !_settings.searchRegex;
			SetSearch();
			SavePrefs();
		}
		ImGui::SameLine();
		if (ToolButton(Icons::Filter, "Filters", "Filters: levels, categories, saved presets, Log Categories. Lit while some lines are hidden.", AnyFilter())) ImGui::OpenPopup("ConsoleFilters");
		if (ImGui::BeginPopup("ConsoleFilters")) { FiltersMenu(); ImGui::EndPopup(); }
		ImGui::SameLine();
		if (ToolButton(Icons::List, "View", "View: Compact, Detailed, Raw or Table, what each line shows, the details.")) ImGui::OpenPopup("ConsoleView");
		if (ImGui::BeginPopup("ConsoleView")) { ViewMenu(); ImGui::EndPopup(); }
		ImGui::SameLine();
		if (ToolButton(Icons::More, "...", "More: Clear on Play, Clear on Compile, copy, log file, Console settings.")) ImGui::OpenPopup("ConsoleMore");
		if (ImGui::BeginPopup("ConsoleMore")) { MoreMenu(_context); ImGui::EndPopup(); }
	}

	void DrawChannels()
	{
		static constexpr const char* TOOLTIPS[LOG_CHANNEL_COUNT] =
		{
			"Every line.",
			"Lines written by the engine's code (KEngine/Engine).",
			"Lines written by the game's scripts (Content/Scripts).",
			"Lines written by the editor (KEngine/Editor).",
			"Compile and Package: start, errors and warnings of the compiler (their details: Build > Error List).",
			"The categories Network, Net... and Steam.",
			"Lines written by the plugins (Plugins/).",
		};
		if (!ImGui::BeginTabBar("##consoleChannels", ImGuiTabBarFlags_FittingPolicyScroll | ImGuiTabBarFlags_NoTooltip)) return;
		for (int _i = 0; _i < LOG_CHANNEL_COUNT; ++_i)
		{
			const LogChannel _channel = static_cast<LogChannel>(_i);
			const ImGuiTabItemFlags _flags = panel.channelChanged && panel.channel == _channel ? ImGuiTabItemFlags_SetSelected : 0;
			if (ImGui::BeginTabItem(ChannelName(_channel), nullptr, _flags))
			{
				if (!panel.channelChanged && panel.channel != _channel) { panel.channel = _channel; panel.refilter = true; }
				ImGui::EndTabItem();
			}
			EditorUI::Tooltip((std::string(TOOLTIPS[_i]) + " Channels share the same lines: a filter, not a copy.").c_str());
		}
		panel.channelChanged = false;
		ImGui::EndTabBar();
	}

	/// <summary>The preferences Open on Error / Open on Build Failure (off by default): the Console comes to the front.</summary>
	void OpenOnErrors()
	{
		const bool _build = panel.buildFailed, _error = panel.errorCame;
		panel.buildFailed = panel.errorCame = false;
		if (!panel.settings) return;
		if (_build && panel.settings->openOnBuildFailure) { ShowConsole("level:error,fatal", static_cast<int>(LogChannel::Build)); return; }
		const double _now = ImGui::GetTime();
		// Never while a field has the keyboard (typing a name, a value...): the error stays counted in the status bar.
		if (_error && panel.settings->openOnError && !panel.keyboard && !ImGui::GetIO().WantTextInput && _now - panel.lastOpenOnError >= 10.0)
		{
			panel.lastOpenOnError = _now;
			panel.jumpToLatest = true;
			ImGui::SetWindowFocus("Console");
		}
	}

	/// <summary>Errors while the Console is not looked at: one notification at most every 10 s.</summary>
	void NotifyErrors()
	{
		if (panel.newErrors == 0) return;
		if (panel.keyboard || !panel.settings || !panel.settings->notifyErrors) { panel.newErrors = 0; return; }
		const double _now = ImGui::GetTime();
		if (_now - panel.lastErrorNotify < 10.0) return;	// they add up until the next one
		panel.lastErrorNotify = _now;
		const std::string _text = panel.newErrors == 1 ? "Error: " + panel.firstNewError : std::to_string(panel.newErrors) + " errors, the first: " + panel.firstNewError;
		Notify(_text, NotifyType::Error, { { "Show Errors", "Shows the Console with only the errors.", [] { ShowConsole("level:error,fatal"); } } });
		panel.newErrors = 0;
	}

	void DrawConsoleStatus()
	{
		const LogStore::Counts& _counts = panel.store.GetCounts();
		const uint64_t _errors = _counts[VerbosityType::Error] + _counts[VerbosityType::Fatal];
		std::string _text = std::format("{} logs  \xC2\xB7  {} {}", Thousands(panel.store.Size()), Thousands(panel.shownEntries), panel.query.IsEmpty() ? "shown" : "results");
		if (panel.collapsed) _text += std::format(" in {} rows", Thousands(panel.groups.size()));
		if (panel.filtering) _text += "  \xC2\xB7  searching...";
		if (const size_t _selected = panel.selection.size(); _selected > 0) _text += std::format("  \xC2\xB7  {} selected", Thousands(_selected));
		if (_errors > 0) _text += std::format("  \xC2\xB7  {} error{}", Thousands(_errors), _errors > 1 ? "s" : "");
		if (const uint64_t _dropped = panel.store.GetEvicted() + Logger::GetLostEntries(); _dropped > 0) _text += std::format("  \xC2\xB7  {} dropped", Thousands(_dropped));
#ifdef DEBUG
		_text += panel.paused ? "  \xC2\xB7  Paused" : "  \xC2\xB7  Live";
#else
		_text += "  \xC2\xB7  Logger off in this build";	// the Logger only writes with DEBUG (Debug configuration)
#endif
		// New lines out of view: first on the bar, a button brings them (and resumes a paused display).
		const uint64_t _waiting = panel.paused ? panel.store.EndPosition() - std::min(panel.pauseEnd, panel.store.EndPosition()) : panel.unseen;
		if (_waiting > 0)
		{
			const std::string _label = std::format("{} {} new", Icons::Get(Icons::Down, "v"), Thousands(_waiting));
			ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
			if (ImGui::Button(_label.c_str()))
			{
				SetPaused(false);
				panel.jumpToLatest = true;
			}
			ImGui::PopStyleColor();
			const uint64_t _evictedWhilePaused = panel.paused ? panel.store.GetEvicted() - panel.evictedAtPause : 0;
			EditorUI::Tooltip(_evictedWhilePaused > 0
				? std::format("Goes to the newest lines. {} old lines were dropped from the Console while it was paused (the log file has them).", Thousands(_evictedWhilePaused)).c_str()
				: WithKey("Goes to the newest lines.", "Console: Jump to Latest").c_str());
			ImGui::SameLine();
		}
		ImGui::AlignTextToFramePadding();
		ImGui::TextDisabled("%s", _text.c_str());
		EditorUI::Tooltip("Logs: lines kept by the Console (Settings > Editor > Console max lines). Shown: those the filters let through. "
			"Dropped: the oldest lines past the maximum; the log file keeps them.");
		if (!panel.searchError.empty())
		{
			ImGui::SameLine();
			EditorUI::Status(NotifyType::Error, "%s", panel.searchError.c_str());
		}
	}

	void DrawSplitter()
	{
		ConsoleSettings& _settings = *panel.settings;
		ImGui::InvisibleButton("##consoleSplit", ImVec2(-FLT_MIN, 5.f));
		const bool _hovered = ImGui::IsItemHovered(), _active = ImGui::IsItemActive();
		if (_hovered || _active) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
		if (_active) _settings.detailsHeight = std::clamp(_settings.detailsHeight - ImGui::GetIO().MouseDelta.y, 60.f, 800.f);
		if (ImGui::IsItemDeactivated()) SavePrefs();
		const ImVec2 _min = ImGui::GetItemRectMin(), _max = ImGui::GetItemRectMax();
		const float _y = (_min.y + _max.y) * 0.5f;
		ImGui::GetWindowDrawList()->AddLine(ImVec2(_min.x, _y), ImVec2(_max.x, _y), ImGui::GetColorU32(_hovered || _active ? ImGuiCol_SeparatorHovered : ImGuiCol_Separator));
	}
}

void Console::ResetFilters()
{
	for (int _group = 0; _group < GroupCount; ++_group) Shown(_group) = true;
	panel.categoryOnly = false;
	panel.channel = LogChannel::All;
	panel.channelChanged = true;
	panel.categoryFilter.clear();
	panel.bookmarkedOnly = false;
	panel.timeFrom = panel.timeTo = -1.0;
	panel.searchText[0] = '\0';
	SetSearch();
	panel.refilter = true;
	SavePrefs();
}

void Console::SavePrefs()
{
	EngineSettings::SaveSections(EditorSettings::GetPath(), { panel.editorSettings, panel.settings });
}

void Krampus::ShowConsole(const std::string& _search, int _channel)
{
	std::snprintf(panel.searchText, sizeof(panel.searchText), "%s", _search.c_str());
	panel.applySearch = true;
	panel.channel = static_cast<LogChannel>(std::clamp(_channel, 0, LOG_CHANNEL_COUNT - 1));
	panel.channelChanged = true;
	panel.refilter = true;
	panel.jumpToLatest = true;
	ImGui::SetWindowFocus("Console");
}

ConsoleIndicator Krampus::GetConsoleIndicator()
{
	const LogStore::Counts& _counts = panel.store.GetCounts();
	ConsoleIndicator _indicator;
	_indicator.warnings = _counts[VerbosityType::Warning];
	_indicator.errors = _counts[VerbosityType::Error] + _counts[VerbosityType::Fatal];
	_indicator.unseenErrors = panel.totals[VerbosityType::Error] + panel.totals[VerbosityType::Fatal] > panel.errorsSeen;
	_indicator.glow = 1.f - Since(panel.lastErrorTime, 0.8f);
	return _indicator;
}

void Krampus::ClearConsole()
{
	Console::Clear();
}

void Krampus::DrawConsolePanel(EditorContext& _context, EditorSettings& _editorSettings, ConsoleSettings& _settings)
{
	panel.editorSettings = &_editorSettings;
	panel.settings = &_settings;
	panel.context = &_context;
	static constexpr int STACK_FROM[] = { VERBOSITY_COUNT, VerbosityType::Error, VerbosityType::Warning };	// Never, Errors, Warnings and errors
	Logger::stackFrom = STACK_FROM[std::clamp<int>(_settings.captureStack, 0, 2)];

	// Clear on Play / Compile: when they start, whether or not the Console is open.
	if (_context.playing && !panel.wasPlaying && _settings.clearOnPlay) Clear();
	const bool _compiling = IsCompiling();
	if (_compiling && !panel.wasCompiling && _settings.clearOnCompile) Clear();
	panel.wasPlaying = _context.playing;
	panel.wasCompiling = _compiling;

	Update();	// even when the panel is closed: the counts and the store stay right

	if (panel.applySearch) { panel.applySearch = false; SetSearch(); }
	NotifyErrors();
	OpenOnErrors();

	panel.keyboard = false;
	if (ImGui::Begin("Console"))
	{
		panel.keyboard = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
		if (panel.keyboard) panel.errorsSeen = panel.totals[VerbosityType::Error] + panel.totals[VerbosityType::Fatal];
		HandleKeyboard();
		if (panel.keyboard && !ImGui::GetIO().WantTextInput)
		{
			if (Shortcuts::Pressed("Console: Pause Display")) SetPaused(!panel.paused);
			if (Shortcuts::Pressed("Console: Toggle Details")) { _settings.showDetails = !_settings.showDetails; SavePrefs(); }
		}

		DrawToolbar(_context);
		DrawChannels();
		DrawFilterTags();

		const float _status = ImGui::GetFrameHeightWithSpacing() + CommandLineHeight() + (_settings.showTimeline && !panel.timeline.empty() ? std::round(ImGui::GetFrameHeight() * 1.1f) + ImGui::GetStyle().ItemSpacing.y : 0.f);
		const float _available = ImGui::GetContentRegionAvail().y - _status;
		const float _details = _settings.showDetails ? std::clamp(static_cast<float>(_settings.detailsHeight), 60.f, std::max(60.f, _available * 0.5f)) : 0.f;	// the list keeps half
		const float _split = _settings.showDetails ? 5.f + ImGui::GetStyle().ItemSpacing.y : 0.f;
		DrawList(_context, ImVec2(0.f, std::max(40.f, _available - _details - _split)));
		if (_settings.showDetails)
		{
			DrawSplitter();
			// Another line in the details: they fade in from faint (never invisible, nothing moves).
			if (panel.hasFocus && panel.focus != panel.detailsOf) { panel.detailsOf = panel.focus; panel.detailsTime = ImGui::GetTime(); }
			const float _fade = Since(panel.detailsTime, 0.15f);
			ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * (0.4f + 0.6f * _fade));
			if (ImGui::BeginChild("##consoleDetails", ImVec2(0.f, _details))) DrawDetails(_context);
			ImGui::EndChild();
			ImGui::PopStyleVar();
		}
		DrawTimeline();
		DrawCommandLine(_context);
		DrawConsoleStatus();
	}
	ImGui::End();
	if (panel.categoriesOpen) DrawCategoriesWindow();
	if (panel.statsOpen) DrawStatisticsWindow();
	if (panel.cvarsOpen) DrawCVarBrowser(_context);
	DrawFileWindows(_context);
}
