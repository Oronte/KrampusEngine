#include "ConsoleInternal.h"
#include "EditorTheme.h"
#include "EditorIcons.h"

using namespace Krampus;

Console::Panel Console::panel;

namespace
{
	using namespace Krampus::Console;

	bool Passes(uint64_t _position, const LogEntry& _entry)
	{
		if (!LevelShown(_entry.type)) return false;
		if (panel.bookmarkedOnly && !panel.bookmarks.contains(_position)) return false;
		if (panel.timeFrom >= 0.0 && (_entry.elapsed < panel.timeFrom || _entry.elapsed > panel.timeTo)) return false;
		const std::string& _category = CategoryName(_entry.category);
		if (panel.channel != LogChannel::All && ChannelOf(_entry, _category) != panel.channel) return false;
		return CategoryShown(_category) && panel.query.Matches(_entry, _category);
	}

	uint64_t KeyOf(const LogEntry& _entry)
	{
		uint64_t _key = std::hash<std::string>{ }(_entry.message);
		for (const uint64_t _part : { static_cast<uint64_t>(_entry.type), static_cast<uint64_t>(_entry.category), static_cast<uint64_t>(_entry.line), _entry.objectId })
			_key = (_key ^ _part) * 1099511628211ull;
		return _key;
	}

	/// <summary>Same level, category, source line, message, object and asset: one diagnostic (time, frame, thread and stack may differ).</summary>
	bool Alike(const LogEntry& _a, const LogEntry& _b)
	{
		return _a.type == _b.type && _a.category == _b.category && _a.line == _b.line && _a.objectId == _b.objectId
			&& std::strcmp(_a.file ? _a.file : "", _b.file ? _b.file : "") == 0 && _a.message == _b.message && _a.asset == _b.asset;
	}

	/// <returns>True when the entry joined the group of an alike one (no new row), false when it starts a group.</returns>
	bool JoinGroup(uint64_t _position, const LogEntry& _entry)
	{
		std::vector<uint32_t>& _candidates = panel.groupsByKey[KeyOf(_entry)];
		for (const uint32_t _index : _candidates)
			if (Group& _group = panel.groups[_index]; Alike(panel.store.At(_group.positions.front()), _entry))
			{
				_group.positions.push_back(_position);
				return true;
			}
		_candidates.push_back(static_cast<uint32_t>(panel.groups.size()));
		panel.groupOf[_position] = static_cast<uint32_t>(panel.groups.size());
		panel.groups.push_back({ { _position } });
		return false;
	}

	/// <summary>Adds the rows of an entry at the end: its first line, and the others when it is expanded.</summary>
	void PushRows(uint64_t _position)
	{
		panel.rows.push_back({ _position, 0 });
		++panel.shownEntries;
		if (!panel.expanded.contains(_position)) return;
		const uint32_t _lines = LineCount(panel.store.At(_position).message);
		for (uint32_t _line = 1; _line < _lines; ++_line) panel.rows.push_back({ _position, _line });
	}
}

void Console::Update()
{
	Logger::DrainEntries(panel.incoming);
	CountIncoming(panel.incoming);
	for (const LogEntry& _entry : panel.incoming)	// the error notification (EditorConsole.cpp); a build says its errors itself
	{
		if (_entry.type < VerbosityType::Error) continue;
		panel.lastErrorTime = ImGui::GetTime();
		if (CategoryName(_entry.category) == "Build")
		{
			if (_entry.message.starts_with("Compilation FAILED") || _entry.message.starts_with("Packaging FAILED")) panel.buildFailed = true;
			continue;
		}
		panel.errorCame = true;
		if (panel.newErrors++ == 0) panel.firstNewError = _entry.message.substr(0, std::min<size_t>(_entry.message.find('\n'), 120));
	}
	panel.store.SetCapacity(static_cast<size_t>(std::max(100, static_cast<int>(panel.editorSettings->consoleMaxLines))));
	panel.store.Add(std::move(panel.incoming));
	panel.incoming.clear();
	if (panel.collapsed != panel.settings->collapse) panel.refilter = true;
	panel.categories = Logger::GetCategories();
	if (panel.queryCase != panel.settings->searchCaseSensitive || panel.queryRegex != panel.settings->searchRegex) SetSearch();	// changed in Settings

	// What was evicted: its rows (the list scrolls up by as many to stay on the same lines), its selection, its expansion.
	const uint64_t _first = panel.store.FirstPosition();
	// shortcut: collapsed, an evicted line rebuilds every group (a group is found by its first line); fine up to a few 100k lines kept.
	if (panel.collapsed && !panel.rows.empty() && panel.rows.front().position < _first) panel.refilter = true;
	const auto _lostBookmarks = panel.bookmarks.lower_bound(_first);
	panel.bookmarksLost += static_cast<uint64_t>(std::distance(panel.bookmarks.begin(), _lostBookmarks));
	panel.bookmarks.erase(panel.bookmarks.begin(), _lostBookmarks);
	ForgetStacks(_first);
	while (!panel.rows.empty() && panel.rows.front().position < _first)
	{
		if (panel.rows.front().line == 0) --panel.shownEntries;
		panel.rows.pop_front();
		panel.scrollCorrection += 1.f;
	}
	panel.selection.erase(panel.selection.begin(), panel.selection.lower_bound(_first));
	panel.expanded.erase(panel.expanded.begin(), panel.expanded.lower_bound(_first));
	if (panel.hasFocus && panel.focus < _first) panel.hasFocus = false;

	const bool _refiltered = panel.refilter;
	if (panel.refilter)
	{
		panel.rows.clear();
		panel.shownEntries = 0;
		panel.filteredEnd = _first;
		panel.scrollCorrection = 0.f;
		panel.refilter = false;
		panel.groups.clear();
		panel.groupsByKey.clear();
		panel.groupOf.clear();
		panel.collapsed = panel.settings->collapse;
	}
	panel.filteredEnd = std::max(panel.filteredEnd, _first);

	const uint64_t _end = panel.paused ? std::min(panel.pauseEnd, panel.store.EndPosition()) : panel.store.EndPosition();
	// A time budget per frame: a search over a million lines goes on over the next frames instead of freezing the editor.
	const auto _started = std::chrono::steady_clock::now();
	int _tested = 0;
	for (; panel.filteredEnd < _end; ++panel.filteredEnd)
	{
		if ((++_tested & 255) == 0 && std::chrono::steady_clock::now() - _started > std::chrono::milliseconds(4)) break;
		const LogEntry& _entry = panel.store.At(panel.filteredEnd);
		if (!Passes(panel.filteredEnd, _entry)) continue;
		if (panel.collapsed && JoinGroup(panel.filteredEnd, _entry)) { ++panel.shownEntries; continue; }
		PushRows(panel.filteredEnd);
		if (!panel.following && !_refiltered) ++panel.unseen;
	}
	panel.filtering = panel.filteredEnd < _end;
}

void Console::SetSearch()
{
	LogQuery _query;
	_query.Parse(panel.searchText, panel.settings->searchCaseSensitive, panel.settings->searchRegex);
	panel.queryCase = panel.settings->searchCaseSensitive;
	panel.queryRegex = panel.settings->searchRegex;
	panel.searchError = _query.Error();
	if (!panel.searchError.empty()) return;	// the lines shown stay those of the last good query
	panel.query = std::move(_query);
	panel.queryText = panel.searchText;
	panel.refilter = true;
}

bool Console::CategoryShown(const std::string& _name)
{
	return panel.categoryFilter.contains(_name) == panel.categoryOnly;
}

void Console::ToggleCategory(const std::string& _name)
{
	if (!panel.categoryFilter.erase(_name)) panel.categoryFilter.insert(_name);
	panel.refilter = true;
}

void Console::IsolateCategory(const std::string& _name)
{
	panel.categoryOnly = true;
	panel.categoryFilter = { _name };
	panel.refilter = true;
}

void Console::ShowAllCategories()
{
	panel.categoryOnly = false;
	panel.categoryFilter.clear();
	panel.refilter = true;
}

void Console::StepTo(bool _forward, Step _kind)
{
	const int _count = static_cast<int>(panel.rows.size());
	if (_count == 0) return;
	int _row = panel.hasFocus ? RowOf(panel.focus) : -1;
	if (_row < 0) _row = _forward ? -1 : _count;
	for (int _step = 0; _step < _count; ++_step)
	{
		_row = ((_forward ? _row + 1 : _row - 1) % _count + _count) % _count;	// round at the ends
		const Row& _candidate = panel.rows[_row];
		if (_candidate.line != 0) continue;
		if (_kind == Step::Errors && panel.store.At(_candidate.position).type < VerbosityType::Error) continue;
		if (_kind == Step::Bookmarks && !panel.bookmarks.contains(_candidate.position)) continue;
		ClickEntry(_candidate.position, false, false);
		panel.scrollToFocus = panel.scrollSmooth = true;
		FlashRow(_candidate.position);
		return;
	}
}

const Group* Console::GroupOf(uint64_t _position)
{
	if (!panel.collapsed) return nullptr;
	const auto _found = panel.groupOf.find(_position);
	return _found == panel.groupOf.end() ? nullptr : &panel.groups[_found->second];
}

size_t Console::OccurrencesOf(uint64_t _position)
{
	const Group* _group = GroupOf(_position);
	return _group ? _group->positions.size() : 1;
}

void Console::Clear()
{
	panel.store.Clear();
	panel.bookmarks.clear();
	panel.timeline.clear();
	panel.repeats.clear();
	ForgetStacks(UINT64_MAX);
	panel.refilter = true;
	// At once, not at the next Update: Clear may run between Update and DrawList (toolbar, shortcut), which reads every row.
	panel.rows.clear();
	panel.shownEntries = 0;
	panel.groups.clear();
	panel.groupsByKey.clear();
	panel.groupOf.clear();
	panel.selection.clear();
	panel.expanded.clear();
	panel.hasFocus = false;
	panel.unseen = 0;
	panel.pauseEnd = panel.store.EndPosition();
}

void Console::SetPaused(bool _paused)
{
	if (_paused == panel.paused) return;
	panel.paused = _paused;
	if (_paused)
	{
		panel.pauseEnd = panel.store.EndPosition();
		panel.evictedAtPause = panel.store.GetEvicted();
	}
}

bool Console::LevelShown(VerbosityType _type)
{
	const EditorSettings& _settings = *panel.editorSettings;
	switch (_type)
	{
	case VerbosityType::VeryVerbose:
	case VerbosityType::Verbose:	return _settings.consoleShowVerbose;
	case VerbosityType::Log:		return _settings.consoleShowLog;
	case VerbosityType::Display:	return _settings.consoleShowMessages;
	case VerbosityType::Warning:	return _settings.consoleShowWarnings;
	default:						return _settings.consoleShowErrors;
	}
}

int Console::RowOf(uint64_t _position)
{
	const auto _found = std::lower_bound(panel.rows.begin(), panel.rows.end(), _position, [](const Row& _row, uint64_t _value) { return _row.position < _value; });
	return _found != panel.rows.end() && _found->position == _position ? static_cast<int>(_found - panel.rows.begin()) : -1;
}

void Console::ToggleExpanded(uint64_t _position)
{
	if (!panel.store.Contains(_position)) return;
	const uint32_t _lines = LineCount(panel.store.At(_position).message);
	if (_lines <= 1) return;
	const int _row = RowOf(_position);
	if (panel.expanded.erase(_position))
	{
		if (_row >= 0) panel.rows.erase(panel.rows.begin() + _row + 1, panel.rows.begin() + _row + _lines);
		return;
	}
	panel.expanded.insert(_position);
	panel.expandedRow = _position;
	panel.expandTime = ImGui::GetTime();
	if (_row < 0) return;
	std::vector<Row> _more;
	for (uint32_t _line = 1; _line < _lines; ++_line) _more.push_back({ _position, _line });
	panel.rows.insert(panel.rows.begin() + _row + 1, _more.begin(), _more.end());
}

void Console::ClickEntry(uint64_t _position, bool _ctrl, bool _shift)
{
	if (_shift && panel.store.Contains(panel.anchor) && RowOf(panel.anchor) >= 0)
	{
		if (!_ctrl) panel.selection.clear();
		const int _from = std::min(RowOf(panel.anchor), RowOf(_position)), _to = std::max(RowOf(panel.anchor), RowOf(_position));
		for (int _row = std::max(_from, 0); _row <= _to; ++_row)
			if (panel.rows[_row].line == 0) panel.selection.insert(panel.rows[_row].position);
	}
	else if (_ctrl)
	{
		if (!panel.selection.erase(_position)) panel.selection.insert(_position);
		panel.anchor = _position;
	}
	else
	{
		panel.selection = { _position };
		panel.anchor = _position;
	}
	panel.focus = _position;
	panel.hasFocus = true;
}

void Console::SelectAll()
{
	panel.selection.clear();
	for (const Row& _row : panel.rows)
		if (_row.line == 0) panel.selection.insert(panel.selection.end(), _row.position);
}

std::vector<uint64_t> Console::SelectedPositions()
{
	std::vector<uint64_t> _positions;
	for (const uint64_t _position : panel.selection)
		if (panel.store.Contains(_position)) _positions.push_back(_position);
	return _positions;
}

const std::string& Console::CategoryName(uint16_t _index)
{
	static const std::string NONE;
	return _index < panel.categories.size() && panel.categories[_index] ? panel.categories[_index]->GetName() : NONE;
}

uint32_t Console::LineCount(const std::string& _message)
{
	return 1 + static_cast<uint32_t>(std::count(_message.begin(), _message.end(), '\n'));
}

std::string_view Console::MessageLine(const std::string& _message, uint32_t _line)
{
	size_t _start = 0;
	for (uint32_t _skipped = 0; _skipped < _line; ++_skipped)
	{
		_start = _message.find('\n', _start);
		if (_start == std::string::npos) return { };
		++_start;
	}
	size_t _end = _message.find('\n', _start);
	if (_end == std::string::npos) _end = _message.size();
	if (_end > _start && _message[_end - 1] == '\r') --_end;
	return std::string_view(_message).substr(_start, _end - _start);
}

std::string_view Console::FileName(const char* _path)
{
	const std::string_view _file(_path ? _path : "");
	const size_t _slash = _file.find_last_of("\\/");
	return _slash == std::string_view::npos ? _file : _file.substr(_slash + 1);
}

std::string Console::ClockText(const LogEntry& _entry, bool _withDate)
{
	const std::time_t _time = std::chrono::system_clock::to_time_t(_entry.time);
	std::tm _local{ };
	localtime_s(&_local, &_time);
	if (_withDate)
		return std::format("{:02}/{:02}/{} {:02}:{:02}:{:02}", _local.tm_mday, _local.tm_mon + 1, _local.tm_year + 1900, _local.tm_hour, _local.tm_min, _local.tm_sec);
	return std::format("{:02}:{:02}:{:02}", _local.tm_hour, _local.tm_min, _local.tm_sec);
}

void Console::SearchedText(std::string& _out, const LogEntry& _entry)
{
	_out.clear();
	if (const std::string& _category = CategoryName(_entry.category); !_category.empty()) _out.append(_category).append(": ");
	_out.append(_entry.message);
}

std::string Console::PlainText(const LogEntry& _entry)
{
	std::string _searched;
	SearchedText(_searched, _entry);
	std::string _text = "[" + ClockText(_entry, true) + "] " + VerbosityName(_entry.type) + ": " + _searched;
	if (_entry.line > 0) _text += std::format(" (File : {} | Func : {} | Line : {})", FileName(_entry.file), _entry.function, _entry.line);
	return _text;
}

std::string Console::DetailsText(const LogEntry& _entry)
{
	const std::string& _category = CategoryName(_entry.category);
	std::string _text = _entry.message + "\n\n";
	_text += std::format("Level: {}\nCategory: {}\nTime: {} ({:.3f} s after start)\nFrame: {}\nThread: {}\n",
		VerbosityName(_entry.type), _category.empty() ? "(none)" : _category, ClockText(_entry, true), _entry.elapsed, _entry.frame,
		_entry.thread == 0 ? std::string("Main") : "#" + std::to_string(_entry.thread));
	if (_entry.line > 0) _text += std::format("Source: {}:{}\nFunction: {}\n", _entry.file, _entry.line, _entry.function);
	if (_entry.objectId != 0) _text += std::format("Actor: {} (id {})\n", _entry.objectName, _entry.objectId);
	if (!_entry.asset.empty()) _text += std::format("Asset: {}\n", _entry.asset);
	_text += std::format("Id: {}", _entry.id);
	return _text;
}

std::string Console::Thousands(uint64_t _value)
{
	std::string _digits = std::to_string(_value);
	for (int _at = static_cast<int>(_digits.size()) - 3; _at > 0; _at -= 3) _digits.insert(static_cast<size_t>(_at), ",");
	return _digits;
}

ImVec4 Console::LevelColor(VerbosityType _type)
{
	switch (_type)
	{
	case VerbosityType::Warning:	return EditorTheme::Get(EditorTheme::Custom::ConsoleWarning);
	case VerbosityType::Error:		return EditorTheme::Get(EditorTheme::Custom::ConsoleError);
	case VerbosityType::Fatal:		return EditorTheme::Get(EditorTheme::Custom::ConsoleFatal);
	case VerbosityType::Display:	return EditorTheme::Get(EditorTheme::Custom::ConsoleMessage);
	case VerbosityType::Log:		return EditorTheme::Get(EditorTheme::Custom::ConsoleLog);
	default:
	{
		ImVec4 _verbose = EditorTheme::Get(EditorTheme::Custom::ConsoleLog);	// Verbose: the Log color, fainter
		_verbose.w *= 0.7f;
		return _verbose;
	}
	}
}

const char* Console::LevelIcon(VerbosityType _type)
{
	switch (_type)
	{
	case VerbosityType::Display:	return Icons::Get(Icons::Info, "");
	case VerbosityType::Warning:	return Icons::Get(Icons::Warning, "");
	case VerbosityType::Error:
	case VerbosityType::Fatal:		return Icons::Get(Icons::Error, "");
	default:						return "";
	}
}
