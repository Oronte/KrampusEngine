#include "ConsoleInternal.h"
#include "EditorWidgets.h"
#include "EditorBuild.h"
#include "EditorTools.h"
#include "Shortcuts.h"

using namespace Krampus;
using namespace Krampus::Console;

namespace
{
	enum Column { ColLevel, ColTime, ColElapsed, ColFrame, ColThread, ColCategory, ColMessage, ColSource, ColFunction };

	struct ColumnInfo
	{
		Column		column;
		const char*	name;
		float		width;		// in text heights; 0: stretch
		bool		hidden;		// hidden at first in the Table view (right click a header to show it)
	};

	constexpr ColumnInfo ALL_COLUMNS[] =
	{
		{ ColLevel, "Level", 5.f, false }, { ColTime, "Time", 4.5f, false }, { ColElapsed, "Elapsed", 4.5f, true },
		{ ColFrame, "Frame", 4.f, true }, { ColThread, "Thread", 3.5f, true }, { ColCategory, "Category", 6.f, false },
		{ ColMessage, "Message", 0.f, false }, { ColSource, "Source", 9.f, false }, { ColFunction, "Function", 8.f, true },
	};

	std::vector<ColumnInfo> ColumnsOf(const ConsoleSettings& _settings)
	{
		switch (_settings.viewMode)
		{
		case ConsoleSettings::Detailed:
			return { ALL_COLUMNS[ColLevel], ALL_COLUMNS[ColTime], ALL_COLUMNS[ColElapsed], ALL_COLUMNS[ColFrame], ALL_COLUMNS[ColThread],
				ALL_COLUMNS[ColCategory], ALL_COLUMNS[ColMessage], ALL_COLUMNS[ColSource] };
		case ConsoleSettings::Raw:
			return { ALL_COLUMNS[ColMessage] };
		case ConsoleSettings::Table:
			return std::vector<ColumnInfo>(std::begin(ALL_COLUMNS), std::end(ALL_COLUMNS));
		default:
			if (_settings.showIcons) return { { ColLevel, "Level", 1.4f, false }, ALL_COLUMNS[ColMessage] };
			return { ALL_COLUMNS[ColMessage] };
		}
	}

	/// <summary>_text in _color, the words of the search marked behind it (ImGuiCol_TextSelectedBg of the theme).</summary>
	void Highlighted(std::string_view _text, const ImVec4& _color)
	{
		if (panel.settings->highlightMatches && !panel.query.IsEmpty())
		{
			static std::vector<std::pair<size_t, size_t>> _marks;	// reused: no allocation per line
			panel.query.Highlights(_text, _marks);
			const ImVec2 _at = ImGui::GetCursorScreenPos();
			ImDrawList* _draw = ImGui::GetWindowDrawList();
			for (const auto& [_start, _length] : _marks)
			{
				const float _x = _at.x + ImGui::CalcTextSize(_text.data(), _text.data() + _start).x;
				const float _w = ImGui::CalcTextSize(_text.data() + _start, _text.data() + _start + _length).x;
				_draw->AddRectFilled(ImVec2(_x, _at.y), ImVec2(_x + _w, _at.y + ImGui::GetTextLineHeight()), ImGui::GetColorU32(ImGuiCol_TextSelectedBg), 2.f);
			}
		}
		ImGui::PushStyleColor(ImGuiCol_Text, _color);
		ImGui::TextUnformatted(_text.data(), _text.data() + _text.size());
		ImGui::PopStyleColor();
	}

	void Dim(const std::string_view& _text)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
		ImGui::TextUnformatted(_text.data(), _text.data() + _text.size());
		ImGui::PopStyleColor();
	}

	/// <summary>"Player.cpp:12", dim; a click opens it at that line.</summary>
	void SourceLink(const LogEntry& _entry)
	{
		Dim(std::format("{}:{}", FileName(_entry.file), _entry.line));
		if (ImGui::IsItemHovered())
		{
			const ImVec2 _min = ImGui::GetItemRectMin(), _max = ImGui::GetItemRectMax();
			ImGui::GetWindowDrawList()->AddLine(ImVec2(_min.x, _max.y), _max, ImGui::GetColorU32(ImGuiCol_TextDisabled));
			ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
		}
		if (ImGui::IsItemClicked()) OpenSource(_entry.file, _entry.line);
		EditorUI::Tooltip("Click: opens this file at this line in Visual Studio (double click on the line too).");
	}

	void LevelCell(const LogEntry& _entry, bool _withName)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, LevelColor(_entry.type));
		const char* _icon = LevelIcon(_entry.type);
		if (*_icon && panel.settings->showIcons)
		{
			ImGui::TextUnformatted(_icon);
			if (_withName) ImGui::SameLine();
		}
		if (_withName) ImGui::TextUnformatted(VerbosityName(_entry.type));
		ImGui::PopStyleColor();
	}

	/// <summary>The message cell: the line, with the "+n lines" button on the first line of a multi-line message.</summary>
	void MessageCell(const LogEntry& _entry, const Row& _row, ConsoleSettings::ViewMode _mode)
	{
		const uint32_t _lines = LineCount(_entry.message);
		if (_row.line > 0)
		{
			ImGui::Indent(ImGui::GetTextLineHeight());
			Highlighted(MessageLine(_entry.message, _row.line), LevelColor(_entry.type));
			ImGui::Unindent(ImGui::GetTextLineHeight());
			return;
		}

		if (_mode == ConsoleSettings::Raw)
		{
			std::string _text = "[" + ClockText(_entry, true) + "] " + VerbosityName(_entry.type) + ": ";
			if (const std::string& _category = CategoryName(_entry.category); !_category.empty()) _text += _category + ": ";
			_text += MessageLine(_entry.message, 0);
			if (_entry.line > 0 && panel.editorSettings->consoleShowSource) _text += std::format(" (File : {} | Func : {} | Line : {})", FileName(_entry.file), _entry.function, _entry.line);
			Highlighted(_text, ImGui::GetStyleColorVec4(ImGuiCol_Text));
		}
		else
		{
			if (_mode == ConsoleSettings::Compact)
			{
				if (panel.settings->showTimestamps) { Dim(ClockText(_entry)); ImGui::SameLine(); }
				if (const std::string& _category = CategoryName(_entry.category); panel.settings->showCategories && !_category.empty()) { Dim(_category); ImGui::SameLine(); }
			}
			Highlighted(MessageLine(_entry.message, 0), LevelColor(_entry.type));
			if (const size_t _count = OccurrencesOf(_row.position); _count > 1)
			{
				ImGui::SameLine();
				ImGui::TextColored(LevelColor(VerbosityType::Display), "\xC3\x97%s", Thousands(_count).c_str());
				EditorUI::Tooltip("Lines alike (Collapse): select it and go through each occurrence in the details.");
			}
			if (_mode == ConsoleSettings::Compact && _entry.line > 0 && panel.editorSettings->consoleShowSource)
			{
				ImGui::SameLine();
				SourceLink(_entry);
			}
		}

		if (_lines > 1)
		{
			ImGui::SameLine();
			const bool _open = panel.expanded.contains(_row.position);
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
			if (ImGui::SmallButton(_open ? "less" : std::format("+{} lines", _lines - 1).c_str())) ToggleExpanded(_row.position);
			ImGui::PopStyleColor();
			EditorUI::Tooltip(_open ? "Shows only the first line of this message." : "Shows every line of this message here (the details below always show it whole).");
		}
	}

	void Cell(const ColumnInfo& _column, const LogEntry& _entry, const Row& _row, ConsoleSettings::ViewMode _mode)
	{
		if (_row.line > 0 && _column.column != ColMessage) return;
		switch (_column.column)
		{
		case ColLevel:		LevelCell(_entry, _mode != ConsoleSettings::Compact); break;
		case ColTime:		Dim(ClockText(_entry)); break;
		case ColElapsed:	Dim(std::format("{:.3f}", _entry.elapsed)); break;
		case ColFrame:		Dim(std::to_string(_entry.frame)); break;
		case ColThread:		Dim(_entry.thread == 0 ? std::string("Main") : "#" + std::to_string(_entry.thread)); break;
		case ColCategory:	Dim(CategoryName(_entry.category)); break;
		case ColMessage:	MessageCell(_entry, _row, _mode); break;
		case ColSource:		if (_entry.line > 0) SourceLink(_entry); break;
		case ColFunction:	if (_entry.line > 0) Dim(_entry.function); break;
		}
	}

	void EntryMenu()
	{
		if (!panel.hasFocus || !panel.store.Contains(panel.focus)) { ImGui::CloseCurrentPopup(); return; }
		const LogEntry& _entry = panel.store.At(panel.focus);
		if (ImGui::MenuItem("Copy Message")) ImGui::SetClipboardText(_entry.message.c_str());
		const size_t _selected = SelectedPositions().size();
		if (_selected > 1 && ImGui::MenuItem(std::format("Copy Selected ({})", _selected).c_str(), Shortcuts::Text("Console: Copy").c_str())) CopySelected();
		if (ImGui::MenuItem("Copy Full Details")) ImGui::SetClipboardText(DetailsText(_entry).c_str());
		if (_entry.line > 0)
		{
			if (ImGui::MenuItem("Copy Source Location")) ImGui::SetClipboardText(std::format("{}:{}", _entry.file, _entry.line).c_str());
			std::filesystem::path _source;
			const bool _exists = ResolveSource(_entry.file, _source);
			if (ImGui::MenuItem("Open Source", Shortcuts::Text("Console: Open Source").c_str(), false, _exists)) OpenSource(_entry.file, _entry.line);
			EditorUI::Tooltip(_exists ? "Opens the file that wrote this line in Visual Studio, at that line." : "The file that wrote this line is not on this computer any more.");
		}
		if (!_entry.stack.empty() && ImGui::MenuItem("Copy Call Stack")) ImGui::SetClipboardText(StackText(panel.focus).c_str());
		if (_entry.objectId != 0 || !_entry.asset.empty())
		{
			ImGui::Separator();
			ObjectActions(_entry, true);
			AssetActions(_entry, true);
		}
		ImGui::Separator();
		const bool _marked = panel.bookmarks.contains(panel.focus);
		if (ImGui::MenuItem(_marked ? "Remove Bookmark" : "Bookmark", Shortcuts::Text("Console: Toggle Bookmark").c_str())) ToggleBookmark(panel.focus);
		EditorUI::Tooltip("A mark to find this line again (F2 / Shift+F2: next / previous bookmark). It goes with the line when the Console drops it.");
		if (LineCount(_entry.message) > 1 && ImGui::MenuItem(panel.expanded.contains(panel.focus) ? "Collapse Message" : "Expand Message")) ToggleExpanded(panel.focus);
		if (const std::string& _category = CategoryName(_entry.category); !_category.empty())
		{
			ImGui::Separator();
			if (ImGui::MenuItem(("Show Only \"" + _category + "\"").c_str())) IsolateCategory(_category);
			if (ImGui::MenuItem(("Hide \"" + _category + "\"").c_str()) && CategoryShown(_category)) ToggleCategory(_category);
			EditorUI::Tooltip("Hides its lines in this Console only: the Logger still writes them (Log Categories to change that).");
		}
	}

	void EmptyMenu(EditorContext& _context)
	{
		if (ImGui::MenuItem("Clear", Shortcuts::Text("Console: Clear").c_str())) Clear();
		if (ImGui::MenuItem("Reset Filters")) ResetFilters();
		ImGui::Separator();
		if (ImGui::MenuItem("Auto Scroll", nullptr, panel.editorSettings->autoScrollConsole))
		{
			panel.editorSettings->autoScrollConsole = !panel.editorSettings->autoScrollConsole;
			SavePrefs();
		}
		if (ImGui::MenuItem("Pause Display", Shortcuts::Text("Console: Pause Display").c_str(), panel.paused)) SetPaused(!panel.paused);
		if (ImGui::MenuItem("Collapse Alike Lines", nullptr, panel.settings->collapse)) { panel.settings->collapse = !panel.settings->collapse; SavePrefs(); }
		if (ImGui::MenuItem("Show Only Bookmarks", nullptr, panel.bookmarkedOnly)) { panel.bookmarkedOnly = !panel.bookmarkedOnly; panel.refilter = true; }
		if (ImGui::MenuItem("Clear Bookmarks", nullptr, false, !panel.bookmarks.empty())) { panel.bookmarks.clear(); if (panel.bookmarkedOnly) panel.refilter = true; }
		if (ImGui::MenuItem("Log Statistics...")) panel.statsOpen = true;
		ImGui::Separator();
		if (ImGui::MenuItem("Console Settings...")) _context.OpenSettings(false, "Console");
	}
}

void Console::CopySelected()
{
	std::string _text;
	for (const uint64_t _position : SelectedPositions())
	{
		_text.append(PlainText(panel.store.At(_position)));
		if (const size_t _count = OccurrencesOf(_position); _count > 1) _text += std::format(" (x{})", _count);
		_text.push_back('\n');
	}
	if (!_text.empty()) ImGui::SetClipboardText(_text.c_str());
}

void Console::DrawList(EditorContext& _context, const ImVec2& _size)
{
	const ConsoleSettings& _settings = *panel.settings;
	const ConsoleSettings::ViewMode _mode = static_cast<ConsoleSettings::ViewMode>(std::clamp<int>(_settings.viewMode, 0, ConsoleSettings::Table));
	const std::vector<ColumnInfo> _columns = ColumnsOf(_settings);

	ImGuiTableFlags _flags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit;
	if (_mode == ConsoleSettings::Detailed) _flags |= ImGuiTableFlags_Resizable;
	if (_mode != ConsoleSettings::Compact) _flags |= ImGuiTableFlags_ScrollX;	// many columns or long lines: scroll sideways rather than squeeze the message
	if (_mode == ConsoleSettings::Table) _flags |= ImGuiTableFlags_Resizable | ImGuiTableFlags_Reorderable | ImGuiTableFlags_Hideable | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg;
	static constexpr const char* TABLE_IDS[] = { "##ConsoleCompact", "##ConsoleDetailed", "##ConsoleRaw", "##ConsoleTable" };	// each view keeps its own widths

	ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(ImGui::GetStyle().CellPadding.x, 1.f));
	const bool _open = ImGui::BeginTable(TABLE_IDS[_mode], static_cast<int>(_columns.size()), _flags, _size);
	ImGui::PopStyleVar();
	if (!_open) return;

	const float _text = ImGui::GetTextLineHeight();
	for (const ColumnInfo& _column : _columns)
	{
		const bool _stretch = _column.width == 0.f && _mode == ConsoleSettings::Compact;
		ImGuiTableColumnFlags _columnFlags = _stretch ? ImGuiTableColumnFlags_WidthStretch : ImGuiTableColumnFlags_WidthFixed;
		if (_column.column == ColMessage) _columnFlags |= ImGuiTableColumnFlags_NoHide;
		if (_column.hidden && _mode == ConsoleSettings::Table) _columnFlags |= ImGuiTableColumnFlags_DefaultHide;
		// The message: wide in the views that scroll sideways (Raw: as wide as its longest line on screen).
		const float _width = _column.width > 0.f ? _column.width * _text : _mode == ConsoleSettings::Raw || _stretch ? 0.f : 40.f * _text;
		ImGui::TableSetupColumn(_column.name, _columnFlags, _width);
	}
	if (_mode == ConsoleSettings::Table)
	{
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableHeadersRow();
	}

	const float _rowHeight = _text + 2.f;	// the cell padding above and below
	if (panel.scrollCorrection > 0.f && !panel.following)
	{
		ImGui::SetScrollY(std::max(0.f, ImGui::GetScrollY() - panel.scrollCorrection * _rowHeight));
		ShiftScroll(-panel.scrollCorrection * _rowHeight);
	}
	panel.scrollCorrection = 0.f;
	UpdateScrolling(_rowHeight);
	if (panel.scrollToFocus && panel.hasFocus)
	{
		if (const int _row = RowOf(panel.focus); _row >= 0)
		{
			const float _top = _row * _rowHeight, _view = ImGui::GetWindowHeight() - (_mode == ConsoleSettings::Table ? _rowHeight * 2.f : _rowHeight);
			if (_top < ImGui::GetScrollY()) ScrollTo(_top, panel.scrollSmooth);
			else if (_top > ImGui::GetScrollY() + _view) ScrollTo(_top - _view, panel.scrollSmooth);
			else if (panel.scrollSmooth) panel.scrollTarget = -1.f;	// already in view: a glide elsewhere stops
		}
	}
	const bool _scrolledToFocus = panel.scrollToFocus && panel.hasFocus;
	panel.scrollToFocus = panel.scrollSmooth = false;

	// A new channel: the list fades in (one fade for the whole list, never one per line).
	if (panel.channel != panel.shownChannel) { panel.shownChannel = panel.channel; panel.channelTime = ImGui::GetTime(); }
	const float _listFade = Since(panel.channelTime, 0.12f);
	if (_listFade < 1.f) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * (0.3f + 0.7f * _listFade));

	const ImGuiID _menu = ImGui::GetID("EntryMenu");
	const ImGuiIO& _io = ImGui::GetIO();
	ImGuiListClipper _clipper;
	_clipper.Begin(static_cast<int>(panel.rows.size()), _rowHeight);
	while (_clipper.Step())
		for (int _index = _clipper.DisplayStart; _index < _clipper.DisplayEnd; ++_index)
		{
			const Row _row = panel.rows[_index];
			const LogEntry& _entry = panel.store.At(_row.position);
			ImGui::TableNextRow(ImGuiTableRowFlags_None, _rowHeight);
			if (_entry.type >= VerbosityType::Warning)	// a faint wash of the level's color: warnings and errors stand out in a long list
			{
				ImVec4 _wash = LevelColor(_entry.type);
				_wash.w = 0.07f;
				ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, ImGui::GetColorU32(_wash));
			}
			ImGui::PushID(_index);

			// The row's hit area first (spanning every column), then the cells over it.
			int _messageIndex = 0;
			for (int _c = 0; _c < static_cast<int>(_columns.size()); ++_c) if (_columns[_c].column == ColMessage) _messageIndex = _c;
			ImGui::TableSetColumnIndex(_messageIndex);
			const ImVec2 _start = ImGui::GetCursorPos();
			const bool _selected = panel.selection.contains(_row.position);
			PushRowColors();
			const bool _clicked = ImGui::Selectable("##row", _selected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap, ImVec2(0.f, _text));
			PopRowColors();
			DrawRowBackground(_row.position, _row.line, _selected);
			if (_clicked) ClickEntry(_row.position, _io.KeyCtrl, _io.KeyShift);
			if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
			{
				if (!_selected) ClickEntry(_row.position, false, false);
				panel.focus = _row.position;
				panel.hasFocus = true;
				ImGui::OpenPopup(_menu);
			}
			if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && _entry.line > 0) OpenSource(_entry.file, _entry.line);
			if (_row.line == 0 && panel.bookmarks.contains(_row.position))	// a bar at the left of a bookmarked line
			{
				const ImVec2 _min = ImGui::GetItemRectMin(), _max = ImGui::GetItemRectMax();
				ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(_min.x, _min.y), ImVec2(_min.x + 3.f, _max.y), ImGui::GetColorU32(ImGuiCol_CheckMark));
			}
			ImGui::SetCursorPos(_start);

			// The lines of a message just expanded fade in under it (the rows are already there: nothing moves later).
			const float _expand = _row.line > 0 && _row.position == panel.expandedRow ? Since(panel.expandTime, 0.13f) : 1.f;
			if (_expand < 1.f) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * _expand);
			for (int _c = 0; _c < static_cast<int>(_columns.size()); ++_c)
				if (ImGui::TableSetColumnIndex(_c)) Cell(_columns[_c], _entry, _row, _mode);
			if (_expand < 1.f) ImGui::PopStyleVar();
			ImGui::PopID();
		}

	if (_listFade < 1.f) ImGui::PopStyleVar();

	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, MenuAlpha(_menu));	// the menus fade in
	if (ImGui::BeginPopup("EntryMenu"))
	{
		EntryMenu();
		ImGui::EndPopup();
	}
	ImGui::PopStyleVar();
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, MenuAlpha(ImGui::GetID("ConsoleEmptyMenu")));
	if (ImGui::BeginPopupContextWindow("ConsoleEmptyMenu", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
	{
		EmptyMenu(_context);
		ImGui::EndPopup();
	}
	ImGui::PopStyleVar();

	// Scrolling: at the bottom, new lines stay in view (Auto Scroll); higher up, the list stays where it is and counts them.
	// A glide counts where it goes: the wheel moving up from the bottom is not pulled back by Auto Scroll.
	const bool _gliding = panel.scrollTarget >= 0.f;
	bool _atBottom = (_gliding ? panel.scrollTarget : ImGui::GetScrollY()) >= ImGui::GetScrollMaxY() - 1.f;
	if (panel.jumpToLatest)
	{
		ScrollTo(FLT_MAX, true);	// "the newest lines": glides (clamped to the end each frame, which moves as lines come)
		if (panel.scrollTarget < 0.f) ImGui::SetScrollHereY(1.f);
		_atBottom = true;
		panel.unseen = 0;
	}
	else if (panel.jumpToOldest) ScrollTo(0.f, true);
	else if (_atBottom && !_gliding && panel.editorSettings->autoScrollConsole && !_scrolledToFocus) ImGui::SetScrollHereY(1.f);
	panel.jumpToLatest = panel.jumpToOldest = false;
	panel.following = _atBottom && panel.editorSettings->autoScrollConsole;
	if (panel.following) panel.unseen = 0;

	ImGui::EndTable();
}

void Console::HandleKeyboard()
{
	if (!panel.keyboard || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) return;
	// These also work while typing the search: F3 goes through the results without leaving the field.
	if (Shortcuts::Pressed("Console: Next Result", true)) StepTo(true);
	if (Shortcuts::Pressed("Console: Previous Result", true)) StepTo(false);
	if (Shortcuts::Pressed("Console: Next Error", true)) StepTo(true, Step::Errors);
	if (Shortcuts::Pressed("Console: Previous Error", true)) StepTo(false, Step::Errors);
	if (Shortcuts::Pressed("Console: Next Bookmark", true)) StepTo(true, Step::Bookmarks);
	if (Shortcuts::Pressed("Console: Previous Bookmark", true)) StepTo(false, Step::Bookmarks);
	if (ImGui::GetIO().WantTextInput) return;

	if (Shortcuts::Pressed("Console: Clear")) Clear();
	if (Shortcuts::Pressed("Console: Search")) panel.focusSearch = true;
	if (Shortcuts::Pressed("Console: Copy")) CopySelected();
	if (Shortcuts::Pressed("Console: Select All")) SelectAll();
	if (Shortcuts::Pressed("Console: Jump to Latest")) panel.jumpToLatest = true;
	if (Shortcuts::Pressed("Console: Jump to Oldest")) panel.jumpToOldest = true;
	if (Shortcuts::Pressed("Console: Toggle Bookmark") && panel.hasFocus) ToggleBookmark(panel.focus);
	if (Shortcuts::Pressed("Console: Open Source") && panel.hasFocus && panel.store.Contains(panel.focus))
		OpenSource(panel.store.At(panel.focus).file, panel.store.At(panel.focus).line);
	if (Shortcuts::Pressed("Console: Clear Selection")) { panel.selection.clear(); panel.hasFocus = false; }

	const bool _down = Shortcuts::Pressed("Console: Next Row", true), _up = Shortcuts::Pressed("Console: Previous Row", true);
	const bool _extendDown = Shortcuts::Pressed("Console: Extend Down", true), _extendUp = Shortcuts::Pressed("Console: Extend Up", true);
	if (!(_down || _up || _extendDown || _extendUp) || panel.rows.empty()) return;

	const bool _forward = _down || _extendDown;
	int _row = panel.hasFocus ? RowOf(panel.focus) : -1;
	if (_row < 0) _row = _forward ? -1 : static_cast<int>(panel.rows.size());
	do _row += _forward ? 1 : -1;
	while (_row >= 0 && _row < static_cast<int>(panel.rows.size()) && panel.rows[_row].line != 0);
	if (_row < 0 || _row >= static_cast<int>(panel.rows.size())) return;

	const bool _extend = _extendDown || _extendUp;
	if (_extend && !panel.hasFocus) panel.anchor = panel.rows[_row].position;
	ClickEntry(panel.rows[_row].position, false, _extend);
	panel.scrollToFocus = true;
}

bool Krampus::ConsoleFocused()
{
	return panel.keyboard;
}
