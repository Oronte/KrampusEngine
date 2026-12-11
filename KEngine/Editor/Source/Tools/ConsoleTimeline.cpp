#include "ConsoleInternal.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include <cmath>

using namespace Krampus;
using namespace Krampus::Console;

namespace
{
	struct TimelineState
	{
		float		pressX		= 0.f;
		bool		selecting	= false;		// Shift+drag: a time range
		bool		panning		= false;
		double		pressFrom	= 0.0, pressTo = 0.0;	// the view when the drag started

		// Log Statistics, worked out at most twice a second
		double							nextStats	= 0.0;
		std::vector<const Repeat*>		topRepeats;
		size_t							memory		= 0;
	} state;

	constexpr size_t MAX_SECONDS	= 7 * 24 * 3600;	// a week of timeline (12 bytes a second)
	constexpr size_t MAX_REPEATS	= 20000;			// distinct messages counted; past that, new ones are not
	constexpr size_t REPEAT_TEXT	= 160;

	std::string_view FirstLine(const std::string& _message)
	{
		const std::string_view _line = MessageLine(_message, 0);
		return _line.substr(0, REPEAT_TEXT);
	}

	uint64_t RepeatKey(const LogEntry& _entry, std::string_view _text)
	{
		return std::hash<std::string_view>{ }(_text) ^ (static_cast<uint64_t>(_entry.type) << 56) ^ (static_cast<uint64_t>(_entry.category) << 40);
	}

	/// <summary>The view of the timeline, in elapsed seconds.</summary>
	void View(double& _from, double& _to)
	{
		const double _all = std::max(10.0, static_cast<double>(panel.timeline.size()));
		if (panel.viewTo > panel.viewFrom) { _from = panel.viewFrom; _to = panel.viewTo; }
		else { _from = 0.0; _to = _all; }
	}

	void SetView(double _from, double _to)
	{
		const double _all = std::max(10.0, static_cast<double>(panel.timeline.size()));
		const double _span = std::clamp(_to - _from, 2.0, _all);
		if (_span >= _all) { panel.viewFrom = panel.viewTo = 0.0; return; }	// everything: the view follows the new seconds
		_from = std::clamp(_from, 0.0, _all - _span);
		panel.viewFrom = _from;
		panel.viewTo = _from + _span;
	}

	/// <summary>Selects the first shown line written at or after _seconds, and scrolls to it.</summary>
	void JumpTo(double _seconds)
	{
		uint64_t _low = panel.store.FirstPosition(), _high = panel.store.EndPosition();
		while (_low < _high)	// elapsed grows with the position (the Logger numbers lines in order)
		{
			const uint64_t _middle = _low + (_high - _low) / 2;
			if (panel.store.At(_middle).elapsed < _seconds) _low = _middle + 1;
			else _high = _middle;
		}
		const auto _row = std::lower_bound(panel.rows.begin(), panel.rows.end(), _low, [](const Row& _r, uint64_t _value) { return _r.position < _value; });
		if (_row == panel.rows.end()) return;
		ClickEntry(_row->position, false, false);
		panel.scrollToFocus = panel.scrollSmooth = true;
		FlashRow(_row->position);
	}

	std::string Seconds(double _seconds) { return std::format("{:.1f} s", _seconds); }
}

void Console::CountIncoming(const std::vector<LogEntry>& _entries)
{
	for (const LogEntry& _entry : _entries)
	{
		++panel.totals[static_cast<size_t>(_entry.type)];
		if (const size_t _second = static_cast<size_t>(std::max(0.0, _entry.elapsed)); _second < MAX_SECONDS)
		{
			if (panel.timeline.size() <= _second) panel.timeline.resize(_second + 1);
			Second& _bucket = panel.timeline[_second];
			++_bucket.lines;
			if (_entry.type == VerbosityType::Warning) ++_bucket.warnings;
			else if (_entry.type >= VerbosityType::Error) ++_bucket.errors;
		}

		const std::string_view _text = FirstLine(_entry.message);
		const uint64_t _key = RepeatKey(_entry, _text);
		if (const auto _found = panel.repeats.find(_key); _found != panel.repeats.end())
		{
			if (_found->second.text == _text && _found->second.type == _entry.type) ++_found->second.count;	// else another text on the same hash: not counted
		}
		else if (panel.repeats.size() < MAX_REPEATS) panel.repeats.emplace(_key, Repeat{ 1, _entry.type, _entry.category, std::string(_text) });
	}
}

void Console::DrawTimeline()
{
	if (!panel.settings->showTimeline || panel.timeline.empty()) return;
	const ImVec2 _size(ImGui::GetContentRegionAvail().x, std::round(ImGui::GetFrameHeight() * 1.1f));
	if (_size.x < 20.f) return;
	ImGui::InvisibleButton("##timeline", _size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
	const ImVec2 _min = ImGui::GetItemRectMin(), _max = ImGui::GetItemRectMax();
	ImDrawList* _draw = ImGui::GetWindowDrawList();
	_draw->AddRectFilled(_min, _max, ImGui::GetColorU32(ImGuiCol_FrameBg), ImGui::GetStyle().FrameRounding);

	double _from, _to;
	View(_from, _to);
	const double _perPixel = (_to - _from) / _size.x;
	const auto _secondAt = [&](float _x) { return _from + (_x - _min.x) * _perPixel; };
	const auto _xOf = [&](double _seconds) { return _min.x + static_cast<float>((_seconds - _from) / _perPixel); };

	// One column per pixel, the seconds under it added up: a week of lines costs as much to draw as a minute.
	const int _columns = static_cast<int>(_size.x);
	static std::vector<Second> _sums;
	_sums.assign(static_cast<size_t>(_columns), Second{ });
	uint32_t _highest = 1;
	for (int _x = 0; _x < _columns; ++_x)
	{
		const size_t _begin = static_cast<size_t>(std::max(0.0, _from + _x * _perPixel));
		const size_t _end = std::min(panel.timeline.size(), std::max(_begin + 1, static_cast<size_t>(std::max(0.0, _from + (_x + 1) * _perPixel))));
		Second& _sum = _sums[static_cast<size_t>(_x)];
		for (size_t _s = _begin; _s < _end; ++_s)
		{
			_sum.lines += panel.timeline[_s].lines;
			_sum.warnings += panel.timeline[_s].warnings;
			_sum.errors += panel.timeline[_s].errors;
		}
		_highest = std::max(_highest, _sum.lines);
	}
	const float _scale = (_size.y - 2.f) / std::log1p(static_cast<float>(_highest));	// logarithmic: a burst does not flatten the rest
	ImVec4 _lineColor = LevelColor(VerbosityType::Log);
	_lineColor.w *= 0.55f;
	const ImU32 _plain = ImGui::GetColorU32(_lineColor), _warning = ImGui::GetColorU32(LevelColor(VerbosityType::Warning)), _error = ImGui::GetColorU32(LevelColor(VerbosityType::Error));
	for (int _x = 0; _x < _columns; ++_x)
	{
		const Second& _sum = _sums[static_cast<size_t>(_x)];
		if (_sum.lines == 0) continue;
		const float _height = std::max(1.f, std::log1p(static_cast<float>(_sum.lines)) * _scale);
		const ImU32 _color = _sum.errors ? _error : _sum.warnings ? _warning : _plain;
		_draw->AddRectFilled(ImVec2(_min.x + _x, _max.y - 1.f - _height), ImVec2(_min.x + _x + 1.f, _max.y - 1.f), _color);
	}

	// The time filter, and the range being picked.
	const ImU32 _range = ImGui::GetColorU32(ImGuiCol_CheckMark, 0.25f);
	if (panel.timeFrom >= 0.0)
		_draw->AddRectFilled(ImVec2(std::max(_min.x, _xOf(panel.timeFrom)), _min.y), ImVec2(std::min(_max.x, _xOf(panel.timeTo)), _max.y), _range);
	const ImGuiIO& _io = ImGui::GetIO();
	if (state.selecting && ImGui::IsItemActive())
		_draw->AddRectFilled(ImVec2(std::min(state.pressX, _io.MousePos.x), _min.y), ImVec2(std::max(state.pressX, _io.MousePos.x), _max.y), _range);

	if (ImGui::IsItemHovered())
	{
		if (_io.MouseWheel != 0.f)	// zoom around the mouse
		{
			const double _at = _secondAt(_io.MousePos.x), _factor = std::pow(0.8, static_cast<double>(_io.MouseWheel));
			SetView(_at - (_at - _from) * _factor, _at + (_to - _at) * _factor);
		}
		if (!ImGui::IsItemActive())
		{
			const size_t _second = static_cast<size_t>(std::max(0.0, _secondAt(_io.MousePos.x)));
			const Second _here = _second < panel.timeline.size() ? panel.timeline[_second] : Second{ };
			EditorUI::Tooltip(std::format("At {}: {} lines, {} warnings, {} errors.\nClick: go to that moment. Wheel: zoom. Drag: move. Shift+drag: show only that time. "
				"Right click: reset.", Seconds(static_cast<double>(_second)), Thousands(_here.lines), Thousands(_here.warnings), Thousands(_here.errors)).c_str());
		}
	}
	if (ImGui::IsItemActivated() && ImGui::IsMouseDown(ImGuiMouseButton_Left))
	{
		state.pressX = _io.MousePos.x;
		state.selecting = _io.KeyShift;
		state.panning = false;
		state.pressFrom = _from;
		state.pressTo = _to;
	}
	if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left) && !state.selecting && std::abs(_io.MousePos.x - state.pressX) > 3.f)
	{
		state.panning = true;
		const double _shift = (state.pressX - _io.MousePos.x) * (state.pressTo - state.pressFrom) / _size.x;
		SetView(state.pressFrom + _shift, state.pressTo + _shift);
	}
	if (ImGui::IsItemDeactivated() && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
	{
		const float _moved = std::abs(_io.MousePos.x - state.pressX);
		if (state.selecting && _moved > 3.f)
		{
			panel.timeFrom = std::max(0.0, _secondAt(std::min(state.pressX, _io.MousePos.x)));
			panel.timeTo = _secondAt(std::max(state.pressX, _io.MousePos.x));
			panel.refilter = true;
		}
		else if (!state.panning && _moved <= 3.f) JumpTo(std::floor(_secondAt(_io.MousePos.x)));
		state.selecting = state.panning = false;
	}
	if (ImGui::BeginPopupContextItem("##timelineMenu"))
	{
		if (ImGui::MenuItem("Show All Time", nullptr, false, panel.viewTo > panel.viewFrom)) panel.viewFrom = panel.viewTo = 0.0;
		EditorUI::Tooltip("Zooms out to every second since the start.");
		if (ImGui::MenuItem("Clear Time Filter", nullptr, false, panel.timeFrom >= 0.0)) { panel.timeFrom = panel.timeTo = -1.0; panel.refilter = true; }
		EditorUI::Tooltip("Shows the lines of every moment again.");
		ImGui::EndPopup();
	}
}

void Console::DrawStatisticsWindow()
{
	ImGui::SetNextWindowSize(ImVec2(560.f, 560.f), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Log Statistics", &panel.statsOpen)) { ImGui::End(); return; }

	const double _now = ImGui::GetTime();
	if (_now >= state.nextStats)	// the costly parts, twice a second at most
	{
		state.nextStats = _now + 0.5;
		state.topRepeats.clear();
		for (const auto& [_key, _repeat] : panel.repeats)
			if (_repeat.count > 1) state.topRepeats.push_back(&_repeat);
		const size_t _top = std::min<size_t>(15, state.topRepeats.size());
		std::partial_sort(state.topRepeats.begin(), state.topRepeats.begin() + static_cast<std::ptrdiff_t>(_top), state.topRepeats.end(),
			[](const Repeat* _a, const Repeat* _b) { return _a->count > _b->count; });
		state.topRepeats.resize(_top);
		state.memory = 0;
		for (uint64_t _position = panel.store.FirstPosition(); _position < panel.store.EndPosition(); ++_position)
		{
			const LogEntry& _entry = panel.store.At(_position);
			state.memory += sizeof(LogEntry) + _entry.message.capacity() + _entry.objectName.capacity() + _entry.asset.capacity() + _entry.stack.capacity() * sizeof(void*);
		}
	}

	ImGui::TextDisabled("Every line since the editor started or was last hot reloaded; filters ignored. Click a row to filter the Console by it.");

	// Rate: the last ten whole seconds, and the busiest second.
	const size_t _seconds = panel.timeline.size();
	uint64_t _recent = 0, _peak = 0;
	size_t _peakAt = 0;
	for (size_t _s = 0; _s < _seconds; ++_s)
	{
		if (_s + 11 > _seconds && _s + 1 < _seconds) _recent += panel.timeline[_s].lines;
		if (panel.timeline[_s].lines > _peak) { _peak = panel.timeline[_s].lines; _peakAt = _s; }
	}
	ImGui::SeparatorText("Rate");
	ImGui::Text("%.1f lines a second (last 10 s)", static_cast<double>(_recent) / 10.0);
	EditorUI::Tooltip("Lines written during the last ten whole seconds, divided by ten.");
	ImGui::SameLine();
	ImGui::TextDisabled("  busiest second: %s lines at %s", Thousands(_peak).c_str(), Seconds(static_cast<double>(_peakAt)).c_str());

	ImGui::SeparatorText("Levels");
	const LogStore::Counts& _kept = panel.store.GetCounts();
	if (ImGui::BeginTable("##statsLevels", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
	{
		ImGui::TableSetupColumn("Level");
		ImGui::TableSetupColumn("Written");
		ImGui::TableSetupColumn("Kept");
		ImGui::TableHeadersRow();
		for (int _level = VerbosityType::VeryVerbose; _level < VERBOSITY_COUNT; ++_level)
		{
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex(0);
			ImGui::PushStyleColor(ImGuiCol_Text, LevelColor(static_cast<VerbosityType>(_level)));
			if (ImGui::Selectable(VerbosityName(static_cast<VerbosityType>(_level)), false, ImGuiSelectableFlags_SpanAllColumns))
			{
				const int _group = _level <= VerbosityType::Verbose ? GroupVerbose : _level == VerbosityType::Log ? GroupLog
					: _level == VerbosityType::Display ? GroupMessage : _level == VerbosityType::Warning ? GroupWarning : GroupError;
				for (int _other = 0; _other < GroupCount; ++_other) Shown(_other) = _other == _group;
				panel.refilter = true;
				SavePrefs();
			}
			ImGui::PopStyleColor();
			EditorUI::Tooltip("Click: the Console shows only this level.");
			ImGui::TableSetColumnIndex(1);
			ImGui::TextUnformatted(Thousands(panel.totals[static_cast<size_t>(_level)]).c_str());
			ImGui::TableSetColumnIndex(2);
			ImGui::TextDisabled("%s", Thousands(_kept[static_cast<VerbosityType>(_level)]).c_str());
		}
		ImGui::EndTable();
	}

	ImGui::SeparatorText("Busiest categories (kept)");
	std::vector<std::pair<uint64_t, uint16_t>> _categories;
	for (size_t _index = 0; _index < panel.store.CategorySlots(); ++_index)
	{
		uint64_t _count = 0;
		for (const uint64_t _n : panel.store.GetCounts(static_cast<uint16_t>(_index))) _count += _n;
		if (_count > 0) _categories.emplace_back(_count, static_cast<uint16_t>(_index));
	}
	std::sort(_categories.rbegin(), _categories.rend());
	if (_categories.size() > 10) _categories.resize(10);
	for (const auto& [_count, _index] : _categories)
	{
		const std::string& _name = CategoryName(_index);
		if (ImGui::Selectable(std::format("{}  {}##cat{}", Thousands(_count), _name.empty() ? std::string("(no category)") : _name, _index).c_str())) IsolateCategory(_name);
		EditorUI::Tooltip("Click: the Console shows only this category.");
	}

	ImGui::SeparatorText("Most repeated");
	if (state.topRepeats.empty()) ImGui::TextDisabled("No message came back twice yet.");
	for (size_t _i = 0; _i < state.topRepeats.size(); ++_i)
	{
		const Repeat& _repeat = *state.topRepeats[_i];
		ImGui::PushStyleColor(ImGuiCol_Text, LevelColor(_repeat.type));
		const bool _clicked = ImGui::Selectable(std::format("{}x  {}##repeat{}", Thousands(_repeat.count), _repeat.text, _i).c_str());
		ImGui::PopStyleColor();
		EditorUI::Tooltip("Click: the Console searches this message (regular expressions turned off).");
		if (_clicked)
		{
			std::string _quoted;
			for (const char _c : _repeat.text) { if (_c == '"') _quoted.push_back('\\'); _quoted.push_back(_c); }
			const std::string _search = std::format("level:{} \"{}\"", VerbosityName(_repeat.type), _quoted);
			const size_t _length = std::min(_search.size(), sizeof(panel.searchText) - 1);
			_search.copy(panel.searchText, _length);
			panel.searchText[_length] = '\0';
			panel.settings->searchRegex = false;
			SetSearch();
			SavePrefs();
		}
	}
	if (panel.repeats.size() >= MAX_REPEATS) ImGui::TextDisabled("Counting stopped at %s different messages: new ones are not counted.", Thousands(MAX_REPEATS).c_str());

	ImGui::SeparatorText("Memory");
	ImGui::Text("%s lines kept, about %.1f MB", Thousands(panel.store.Size()).c_str(), static_cast<double>(state.memory) / (1024.0 * 1024.0));
	EditorUI::Tooltip("What the lines kept by the Console take (messages, fields, call stacks). The maximum is in Settings > Editor > Console max lines.");
	ImGui::Text("%s dropped by the Console, %s lost by the Logger, %s bookmarks dropped", Thousands(panel.store.GetEvicted()).c_str(),
		Thousands(Logger::GetLostEntries()).c_str(), Thousands(panel.bookmarksLost).c_str());
	EditorUI::Tooltip("Dropped: the oldest lines past the maximum (the log file keeps them). Lost: lines nobody read in time (more than 200,000 waiting). "
		"A bookmark goes with its line.");
	ImGui::End();
}
