#include "ConsoleInternal.h"
#include "EditorWidgets.h"
#include "EditorIcons.h"
#include <fstream>

using namespace Krampus;
using namespace Krampus::Console;

namespace
{
	/// <summary>A saved set of filters: levels, categories, search.</summary>
	struct Preset
	{
		std::string				name;
		std::array<bool, GroupCount> levels{ };
		bool					only			= false;
		std::set<std::string>	categories;
		bool					caseSensitive	= false;
		bool					regex			= false;
		std::string				search;
	};

	struct FiltersState
	{
		std::vector<Preset>		presets;
		bool					loaded			= false;
		char					newName[64]		= "";
		char					categorySearch[64] = "";
	} state;

	const std::filesystem::path PRESETS_PATH = "Settings/Editor/ConsoleFilterPresets.cfg";	// personal, like the other editor preferences
	constexpr char LIST_SEPARATOR = '\x1F';	// between category names (any of them can be empty: "no category")

	std::vector<std::string> Split(const std::string& _text, char _separator)
	{
		std::vector<std::string> _parts;
		size_t _start = 0;
		while (true)
		{
			const size_t _at = _text.find(_separator, _start);
			_parts.push_back(_text.substr(_start, _at == std::string::npos ? std::string::npos : _at - _start));
			if (_at == std::string::npos) return _parts;
			_start = _at + 1;
		}
	}

	// One preset per line: name, levels (5 x 0/1), only, categories ('=' before each name), case, regex, search; tabs between.
	void LoadPresets()
	{
		state.loaded = true;
		state.presets.clear();
		std::ifstream _file(PRESETS_PATH);
		for (std::string _line; std::getline(_file, _line);)
		{
			const std::vector<std::string> _fields = Split(_line, '\t');
			if (_fields.size() < 7 || _fields[0].empty() || _fields[1].size() != GroupCount) continue;
			Preset _preset;
			_preset.name = _fields[0];
			for (int _group = 0; _group < GroupCount; ++_group) _preset.levels[_group] = _fields[1][_group] == '1';
			_preset.only = _fields[2] == "1";
			if (!_fields[3].empty())
				for (const std::string& _category : Split(_fields[3], LIST_SEPARATOR))
					if (!_category.empty() && _category[0] == '=') _preset.categories.insert(_category.substr(1));
			_preset.caseSensitive = _fields[4] == "1";
			_preset.regex = _fields[5] == "1";
			_preset.search = _line.substr(_line.find('\t', _line.find('\t', _line.find('\t', _line.find('\t', _line.find('\t', _line.find('\t') + 1) + 1) + 1) + 1) + 1) + 1);	// the rest: the search may hold tabs
			state.presets.push_back(std::move(_preset));
		}
	}

	void SavePresets()
	{
		std::error_code _error;
		std::filesystem::create_directories(PRESETS_PATH.parent_path(), _error);
		std::ofstream _file(PRESETS_PATH, std::ios::trunc);
		for (const Preset& _preset : state.presets)
		{
			std::string _levels, _categories;
			for (const bool _level : _preset.levels) _levels.push_back(_level ? '1' : '0');
			for (const std::string& _category : _preset.categories)
			{
				if (!_categories.empty()) _categories.push_back(LIST_SEPARATOR);
				_categories += "=" + _category;
			}
			_file << _preset.name << '\t' << _levels << '\t' << (_preset.only ? '1' : '0') << '\t' << _categories << '\t'
				<< (_preset.caseSensitive ? '1' : '0') << '\t' << (_preset.regex ? '1' : '0') << '\t' << _preset.search << '\n';
		}
		if (!_file) LOG_WARNING("Console: the filter presets could not be saved to " + PRESETS_PATH.generic_string());
	}

	Preset Current(const std::string& _name)
	{
		Preset _preset;
		_preset.name = _name;
		for (int _group = 0; _group < GroupCount; ++_group) _preset.levels[_group] = Shown(_group);
		_preset.only = panel.categoryOnly;
		_preset.categories = panel.categoryFilter;
		_preset.caseSensitive = panel.settings->searchCaseSensitive;
		_preset.regex = panel.settings->searchRegex;
		_preset.search = panel.searchText;
		return _preset;
	}

	void Apply(const Preset& _preset)
	{
		for (int _group = 0; _group < GroupCount; ++_group) Shown(_group) = _preset.levels[_group];
		panel.categoryOnly = _preset.only;
		panel.categoryFilter = _preset.categories;
		panel.settings->searchCaseSensitive = _preset.caseSensitive;
		panel.settings->searchRegex = _preset.regex;
		const size_t _length = std::min(_preset.search.size(), sizeof(panel.searchText) - 1);
		_preset.search.copy(panel.searchText, _length);
		panel.searchText[_length] = '\0';
		SetSearch();
		panel.refilter = true;
		SavePrefs();
	}

	const char* DisplayName(const std::string& _category) { return _category.empty() ? "(no category)" : _category.c_str(); }

	/// <summary>The category names that have lines in the Console, by name, "" (no category) first when it has some.</summary>
	std::vector<std::pair<std::string, uint16_t>> CategoriesWithLines()
	{
		std::vector<std::pair<std::string, uint16_t>> _names;
		for (size_t _index = 0; _index < panel.store.CategorySlots(); ++_index)
		{
			const LogStore::Counts& _counts = panel.store.GetCounts(static_cast<uint16_t>(_index));
			if (std::any_of(_counts.begin(), _counts.end(), [](uint64_t _count) { return _count > 0; }))
				_names.emplace_back(CategoryName(static_cast<uint16_t>(_index)), static_cast<uint16_t>(_index));
		}
		std::sort(_names.begin(), _names.end());
		return _names;
	}

	void Counts(const LogStore::Counts& _counts)
	{
		uint64_t _total = 0;
		for (const uint64_t _count : _counts) _total += _count;
		ImGui::TextDisabled("%s", Thousands(_total).c_str());
		if (const uint64_t _warnings = _counts[VerbosityType::Warning])
		{
			ImGui::SameLine();
			ImGui::TextColored(LevelColor(VerbosityType::Warning), "%s %s", LevelIcon(VerbosityType::Warning), Thousands(_warnings).c_str());
		}
		if (const uint64_t _errors = _counts[VerbosityType::Error] + _counts[VerbosityType::Fatal])
		{
			ImGui::SameLine();
			ImGui::TextColored(LevelColor(VerbosityType::Error), "%s %s", LevelIcon(VerbosityType::Error), Thousands(_errors).c_str());
		}
	}

	/// <summary>A removable tag; true when clicked. Goes to the next line when the row is full.</summary>
	bool Tag(const std::string& _text, const char* _tooltip, bool& _first)
	{
		const std::string _label = _text + "  " + Icons::Get(Icons::Clear, "x");
		const float _width = ImGui::CalcTextSize(_label.c_str()).x + ImGui::GetStyle().FramePadding.x * 2.f;
		if (!_first && ImGui::GetContentRegionAvail().x > _width + ImGui::GetStyle().ItemSpacing.x) ImGui::SameLine();
		_first = false;
		ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ImGui::GetFrameHeight() * 0.5f);
		const bool _clicked = ImGui::SmallButton(_label.c_str());
		ImGui::PopStyleVar();
		EditorUI::Tooltip(_tooltip);
		return _clicked;
	}
}

bool Console::AnyFilter()
{
	for (int _group = 0; _group < GroupCount; ++_group)
		if (!Shown(_group)) return true;
	return panel.channel != LogChannel::All || panel.categoryOnly || !panel.categoryFilter.empty() || !panel.query.IsEmpty() || panel.bookmarkedOnly || panel.timeFrom >= 0.0;
}

void Console::FiltersMenu()
{
	if (!state.loaded) LoadPresets();
	ImGui::TextDisabled("A line shows when its level, its category and the search all let it through.");

	ImGui::SeparatorText("Levels");
	const LogStore::Counts& _counts = panel.store.GetCounts();
	for (int _group = 0; _group < GroupCount; ++_group)
	{
		bool _value = Shown(_group);
		if (ImGui::Checkbox(std::format("{} ({})##level", GROUP_NAMES[_group], Thousands(CountOf(_counts, _group))).c_str(), &_value))
		{
			Shown(_group) = _value;
			panel.refilter = true;
			SavePrefs();
		}
		EditorUI::Tooltip(GROUP_TOOLTIPS[_group]);
	}

	ImGui::SeparatorText("Categories");
	if (ImGui::SmallButton("Show All")) ShowAllCategories();
	EditorUI::Tooltip("Every category shown again.");
	ImGui::SameLine();
	if (ImGui::SmallButton("Log Categories...")) panel.categoriesOpen = true;
	EditorUI::Tooltip("Every category of the Logger, with its counts, and what the Logger writes for it (Verbose for Physics...).");
	const std::vector<std::pair<std::string, uint16_t>> _names = CategoriesWithLines();
	const float _height = std::min(static_cast<float>(_names.size()) * ImGui::GetFrameHeightWithSpacing() + 4.f, 260.f);
	if (_names.empty()) ImGui::TextDisabled("No line in the Console yet.");
	else if (ImGui::BeginChild("##categories", ImVec2(360.f, _height)))
	{
		for (const auto& [_name, _index] : _names)
		{
			ImGui::PushID(_name.c_str());
			bool _shown = CategoryShown(_name);
			if (ImGui::Checkbox(DisplayName(_name), &_shown)) ToggleCategory(_name);
			ImGui::SameLine();
			Counts(panel.store.GetCounts(_index));
			ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize("Only").x - ImGui::GetStyle().FramePadding.x * 2.f);
			if (ImGui::SmallButton("Only")) IsolateCategory(_name);
			EditorUI::Tooltip("Shows this category alone.");
			ImGui::PopID();
		}
	}
	if (!_names.empty()) ImGui::EndChild();

	ImGui::SeparatorText("Other");
	if (ImGui::Checkbox(std::format("Only bookmarks ({})", panel.bookmarks.size()).c_str(), &panel.bookmarkedOnly)) panel.refilter = true;
	EditorUI::Tooltip("Shows only the lines you bookmarked (Ctrl+F2, or right click a line).");
	if (panel.timeFrom >= 0.0)
	{
		if (ImGui::SmallButton("Clear Time Range")) { panel.timeFrom = panel.timeTo = -1.0; panel.refilter = true; }
		EditorUI::Tooltip("Shows the lines of every moment again (the range comes from Shift+drag on the timeline).");
	}

	ImGui::SeparatorText("Presets");
	int _remove = -1;
	for (int _i = 0; _i < static_cast<int>(state.presets.size()); ++_i)
	{
		ImGui::PushID(_i);
		if (ImGui::Selectable(state.presets[_i].name.c_str(), false, ImGuiSelectableFlags_AllowOverlap | ImGuiSelectableFlags_DontClosePopups, ImVec2(300.f, 0.f)))
			Apply(state.presets[_i]);
		EditorUI::Tooltip(("Applies these levels, categories and search." + (state.presets[_i].search.empty() ? std::string() : " Search: " + state.presets[_i].search)).c_str());
		ImGui::SameLine();
		if (ImGui::SmallButton(Icons::Get(Icons::Clear, "x"))) _remove = _i;
		EditorUI::Tooltip("Deletes this preset.");
		ImGui::PopID();
	}
	if (_remove >= 0)
	{
		state.presets.erase(state.presets.begin() + _remove);
		SavePresets();
	}
	ImGui::SetNextItemWidth(200.f);
	const bool _enter = ImGui::InputTextWithHint("##presetName", "Preset name", state.newName, sizeof(state.newName), ImGuiInputTextFlags_EnterReturnsTrue);
	EditorUI::Tooltip("Name of a new preset (saved in Settings/Editor/ConsoleFilterPresets.cfg, for you only).");
	ImGui::SameLine();
	ImGui::BeginDisabled(state.newName[0] == '\0');
	if (ImGui::Button("Save Current") || (_enter && state.newName[0] != '\0'))
	{
		const std::string _name = state.newName;
		std::erase_if(state.presets, [&](const Preset& _preset) { return _preset.name == _name; });	// same name: replaced
		state.presets.push_back(Current(_name));
		SavePresets();
		state.newName[0] = '\0';
	}
	ImGui::EndDisabled();
	EditorUI::Tooltip("Saves the levels, categories and search shown now under this name.");

	ImGui::Separator();
	if (ImGui::MenuItem("Reset Filters")) ResetFilters();
	EditorUI::Tooltip("Shows every level and category again and empties the search.");
}

void Console::DrawFilterTags()
{
	if (!AnyFilter()) return;
	bool _first = true;
	if (panel.channel != LogChannel::All && Tag(std::string("Channel ") + ChannelName(panel.channel), "Shows every channel again (the All tab).", _first))
	{
		panel.channel = LogChannel::All;
		panel.channelChanged = true;
		panel.refilter = true;
	}
	for (int _group = 0; _group < GroupCount; ++_group)
		if (!Shown(_group) && Tag(std::string("Hide ") + GROUP_NAMES[_group], "Shows these lines again.", _first))
		{
			Shown(_group) = true;
			panel.refilter = true;
			SavePrefs();
		}
	if (panel.categoryOnly)
	{
		std::string _names;
		for (const std::string& _name : panel.categoryFilter) _names += (_names.empty() ? "" : ", ") + std::string(DisplayName(_name));
		if (Tag("Only " + (_names.empty() ? std::string("(none)") : _names), "Shows every category again.", _first)) ShowAllCategories();
	}
	else
		for (const std::string& _name : std::set<std::string>(panel.categoryFilter))
			if (Tag(std::string("Hide ") + DisplayName(_name), "Shows this category again.", _first)) ToggleCategory(_name);
	if (panel.bookmarkedOnly && Tag("Only bookmarks", "Shows every line again, not only the bookmarked ones.", _first)) { panel.bookmarkedOnly = false; panel.refilter = true; }
	if (panel.timeFrom >= 0.0 && Tag(std::format("Time {:.1f} - {:.1f} s", panel.timeFrom, panel.timeTo), "Shows the lines of every moment again.", _first))
	{
		panel.timeFrom = panel.timeTo = -1.0;
		panel.refilter = true;
	}
	if (!panel.query.IsEmpty() && Tag("Search \"" + panel.queryText + "\"", "Empties the search.", _first))
	{
		panel.searchText[0] = '\0';
		SetSearch();
	}
	ImGui::SameLine();
	if (ImGui::SmallButton("Clear All")) ResetFilters();
	EditorUI::Tooltip("Removes every filter: all the lines kept are shown.");
}

void Console::DrawCategoriesWindow()
{
	ImGui::SetNextWindowSize(ImVec2(640.f, 380.f), ImGuiCond_FirstUseEver);
	if (ImGui::Begin("Log Categories", &panel.categoriesOpen))
	{
		ImGui::TextWrapped("Shown hides or shows a category in the Console only. Logged from changes what the Logger writes for it "
			"(log file and Console), for this run only: a restart goes back to the defaults. Warnings and errors are always written.");
		ImGui::SetNextItemWidth(220.f);
		EditorUI::SearchField("##categorySearch", "Search categories", state.categorySearch, sizeof(state.categorySearch), "Shows the categories whose name has this text.");
		ImGui::SameLine();
		if (ImGui::Button("Show All")) ShowAllCategories();
		EditorUI::Tooltip("Every category shown in the Console again.");
		ImGui::SameLine();
		bool _overridden = false;
		for (LogCategory* _category : panel.categories) _overridden = _overridden || (_category && _category->HasOverride());
		ImGui::BeginDisabled(!_overridden);
		if (ImGui::Button("Reset Logged From"))
			for (LogCategory* _category : panel.categories) if (_category) _category->ResetVerbosity();
		ImGui::EndDisabled();
		EditorUI::Tooltip("Every category writes from its default level again.");

		std::vector<LogCategory*> _sorted;
		std::string _filter = state.categorySearch;
		std::transform(_filter.begin(), _filter.end(), _filter.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		for (LogCategory* _category : panel.categories)
		{
			if (!_category) continue;
			std::string _lower = _category->GetName();
			std::transform(_lower.begin(), _lower.end(), _lower.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
			if (_lower.find(_filter) != std::string::npos) _sorted.push_back(_category);
		}
		std::sort(_sorted.begin(), _sorted.end(), [](const LogCategory* _a, const LogCategory* _b) { return _a->GetName() < _b->GetName(); });

		if (ImGui::BeginTable("##logCategories", 4, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable))
		{
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableSetupColumn("Category", ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn("Lines", ImGuiTableColumnFlags_WidthFixed, 150.f);
			ImGui::TableSetupColumn("Shown", ImGuiTableColumnFlags_WidthFixed, 90.f);
			ImGui::TableSetupColumn("Logged from", ImGuiTableColumnFlags_WidthFixed, 150.f);
			ImGui::TableHeadersRow();
			for (LogCategory* _category : _sorted)
			{
				const std::string& _name = _category->GetName();
				ImGui::PushID(_category);
				ImGui::TableNextRow();
				ImGui::TableSetColumnIndex(0);
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted(_name.c_str());
				ImGui::TableSetColumnIndex(1);
				ImGui::AlignTextToFramePadding();
				Counts(panel.store.GetCounts(_category->GetIndex()));
				ImGui::TableSetColumnIndex(2);
				bool _shown = CategoryShown(_name);
				if (ImGui::Checkbox("##shown", &_shown)) ToggleCategory(_name);
				EditorUI::Tooltip("Shows or hides its lines in the Console (the Logger still writes them).");
				ImGui::SameLine();
				if (ImGui::SmallButton("Only")) IsolateCategory(_name);
				EditorUI::Tooltip("Shows this category alone in the Console.");
				ImGui::TableSetColumnIndex(3);
				const bool _override = _category->HasOverride();
				const std::string _current = _override ? VerbosityName(_category->GetVerbosity())
					: std::string("Default (") + VerbosityName(_category->GetDefaultVerbosity()) + ")";
				ImGui::SetNextItemWidth(-FLT_MIN);
				if (_override) ImGui::PushStyleColor(ImGuiCol_Text, LevelColor(VerbosityType::Warning));
				const bool _open = ImGui::BeginCombo("##verbosity", _current.c_str());
				if (_override) ImGui::PopStyleColor();
				if (_open)
				{
					if (ImGui::Selectable(("Default (" + std::string(VerbosityName(_category->GetDefaultVerbosity())) + ")").c_str(), !_override)) _category->ResetVerbosity();
					for (int _level = VerbosityType::VeryVerbose; _level <= VerbosityType::Warning; ++_level)
						if (ImGui::Selectable(VerbosityName(static_cast<VerbosityType>(_level)), _override && _category->GetVerbosity() == _level))
							_category->SetVerbosity(static_cast<VerbosityType>(_level));
					ImGui::EndCombo();
				}
				EditorUI::Tooltip(_override ? "Changed for this run: the Logger writes this category from this level (log file too). Pick Default to go back."
					: "The lowest level the Logger writes for this category (log file and Console). Verbose shows the details; Warning keeps only problems. For this run only.");
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
	}
	ImGui::End();
}
