#include "OutlinerPanel.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "Reflection/Reflection.h"

// The search field, the Filters and View menus of the World Outliner, and the active filters shown under them. Only how the
// list looks: nothing here changes the level, so nothing is undoable.

using namespace Krampus;
using namespace Krampus::Outliner;

namespace
{
	const char* const CLEAR_GLYPH = "\xE2\x9C\x95";	// a cross

	struct StateEntry { StateFilter flag; const char* name; const char* tip; };
	const StateEntry STATES[] =
	{
		{ Filter_Active,		"Active",				"Only what is active (SetActive)." },
		{ Filter_Inactive,		"Inactive",				"Only what was deactivated (SetActive(false))." },
		{ Filter_Visible,		"Visible",				"Only what the Viewport draws (eye open, parents too)." },
		{ Filter_Hidden,		"Hidden",				"Only what is hidden in the editor (its eye or a parent's)." },
		{ Filter_Locked,		"Locked",				"Only what is locked in the Viewport (its lock or a parent's)." },
		{ Filter_Unlocked,		"Unlocked",				"Only what the Viewport can pick." },
		{ Filter_Selected,		"Selected",				"Only the selection." },
		{ Filter_Root,			"Root Actors",			"Only what has no parent." },
		{ Filter_Child,			"Child Actors",			"Only what is attached to a parent." },
		{ Filter_NoComponents,	"Without Components",	"Only what has no component." },
	};

	const char* SORT_NAMES[] = { "Natural Order", "Name", "Class", "Component Count", "Active State" };
	const char* SORT_TIPS[] =
	{
		"The order of the level: the order actors were made in. It is also their update order.",
		"Alphabetical, inside each parent and folder.",
		"By class name, inside each parent and folder.",
		"Fewest components first, inside each parent and folder.",
		"Active ones first, inside each parent and folder.",
	};

	// A check entry that leaves the menu open: several filters are often picked in a row.
	bool CheckItem(const char* _label, const bool& _checked, const char* _tip)
	{
		ImGui::PushItemFlag(ImGuiItemFlags_AutoClosePopups, false);
		const bool _clicked = ImGui::MenuItem(_label, nullptr, _checked);
		ImGui::PopItemFlag();
		EditorUI::Tooltip(_tip);
		return _clicked;
	}

	void ToggleName(std::set<std::string>& _set, const std::string& _name)
	{
		if (!_set.erase(_name)) _set.insert(_name);
	}

	void ClassItems(std::set<std::string>& _set, const std::vector<ClassInfo*>& _classes, const char* _tip)
	{
		for (const ClassInfo* _class : _classes)
			if (CheckItem(_class->name.c_str(), _set.contains(_class->name), _tip)) ToggleName(_set, _class->name);
	}

	void TagItems(Filters& _filters)
	{
		const std::vector<GameplayTag> _all = GameplayTagsManager::GetAllTags();
		if (_all.empty()) { ImGui::TextDisabled("No tag declared (Tools > Gameplay Tags)"); return; }
		for (const GameplayTag& _tag : _all)
		{
			const std::string& _name = _tag.GetName();
			const int _depth = static_cast<int>(std::count(_name.begin(), _name.end(), '.'));
			const auto _found = std::find(_filters.tags.begin(), _filters.tags.end(), _tag);
			if (_depth > 0) ImGui::Indent(_depth * ImGui::GetStyle().IndentSpacing * 0.6f);
			if (CheckItem(_name.c_str(), _found != _filters.tags.end(), "Keeps what has this tag or one under it (\"Enemy\" keeps \"Enemy.Boss\")."))
			{
				if (_found != _filters.tags.end()) _filters.tags.erase(_found);
				else _filters.tags.push_back(_tag);
			}
			if (_depth > 0) ImGui::Unindent(_depth * ImGui::GetStyle().IndentSpacing * 0.6f);
		}
	}

	void FiltersMenu(Filters& _filters)
	{
		if (ImGui::BeginMenu("Classes"))
		{
			ClassItems(_filters.classes, ClassRegistry::GetActorClasses(), "Keeps the actors of this class or of a class made from it.");
			ImGui::Separator();
			ClassItems(_filters.classes, ClassRegistry::GetWidgetClasses(), "Keeps the HUD widgets of this class or of a class made from it.");
			ImGui::EndMenu();
		}
		EditorUI::Tooltip("Classes of the project (scripts included). Several checked: any of them.");
		if (ImGui::BeginMenu("Components"))
		{
			ClassItems(_filters.components, ClassRegistry::GetComponentClasses(), "Keeps the actors that have this component.");
			ImGui::Separator();
			ClassItems(_filters.components, ClassRegistry::GetWidgetComponentClasses(), "Keeps the widgets that have this component.");
			ImGui::EndMenu();
		}
		EditorUI::Tooltip("Several checked: what has any of them.");
		if (ImGui::BeginMenu("Gameplay Tags")) { TagItems(_filters); ImGui::EndMenu(); }
		EditorUI::Tooltip("The tags of a GameplayTagComponent. Several checked: any of them.");
		if (ImGui::BeginMenu("State"))
		{
			for (const StateEntry& _entry : STATES)
				if (CheckItem(_entry.name, (_filters.states & _entry.flag) != 0, _entry.tip)) _filters.states ^= _entry.flag;
			ImGui::EndMenu();
		}
		EditorUI::Tooltip("Several checked: what is in all of these states.");
		ImGui::Separator();
		if (ImGui::MenuItem("Reset Filters", nullptr, false, _filters.Any())) _filters = Filters();
		EditorUI::Tooltip("Removes every filter (the search stays).");
	}

	void ViewMenu(View& _view)
	{
		ImGui::TextDisabled("Sort");
		for (int _i = 0; _i < IM_ARRAYSIZE(SORT_NAMES); ++_i)
			if (CheckItem(SORT_NAMES[_i], static_cast<int>(_view.sort) == _i, SORT_TIPS[_i])) _view.sort = static_cast<SortKey>(_i);
		if (CheckItem("Descending", _view.descending, "Reverses the order. Folders always come first, by name.")) _view.descending = !_view.descending;
		ImGui::Separator();
		if (CheckItem("Flat Search Results", _view.flat,
			"With a search or filters: the matches one under the other. Unchecked: under their parents and folders (shown dimmed).")) _view.flat = !_view.flat;
		ImGui::Separator();
		ImGui::TextDisabled("Display only");
		EditorUI::Tooltip("Sorting changes only this list: the order the game updates and draws actors, their parents and ids stay as they are.");
	}

	// The active filters as small buttons: a click removes one.
	void Chips(Filters& _filters)
	{
		bool _first = true;
		const auto _chip = [&_first](const std::string& _label) -> bool
		{
			if (!_first) ImGui::SameLine();
			_first = false;
			if (ImGui::GetContentRegionAvail().x < ImGui::CalcTextSize(_label.c_str()).x + 30.f) ImGui::NewLine();
			const bool _clicked = ImGui::SmallButton((_label + " " + EditorTheme::Symbol(CLEAR_GLYPH, "x") + "##chip").c_str());
			EditorUI::Tooltip("Removes this filter.");
			return _clicked;
		};
		for (const std::string& _class : _filters.classes)
			if (_chip("Class: " + _class)) { _filters.classes.erase(_class); return; }	// the set changed: draw the rest next frame
		for (const std::string& _component : _filters.components)
			if (_chip("Has: " + _component)) { _filters.components.erase(_component); return; }
		for (size_t _i = 0; _i < _filters.tags.size(); ++_i)
			if (_chip("Tag: " + _filters.tags[_i].GetName())) { _filters.tags.erase(_filters.tags.begin() + _i); return; }
		for (const StateEntry& _entry : STATES)
			if ((_filters.states & _entry.flag) && _chip(_entry.name)) { _filters.states &= ~_entry.flag; return; }
		ImGui::SameLine();
		if (ImGui::SmallButton("Clear All")) _filters = Filters();
		EditorUI::Tooltip("Removes every filter (the search stays).");
	}
}

void Outliner::SetSearch(const std::string& _text)
{
	std::snprintf(panel.searchBuffer, sizeof(panel.searchBuffer), "%s", _text.c_str());
	panel.search = panel.searchBuffer;
	panel.view.query = ParseQuery(panel.search);
	panel.tree.closedFiltered.clear();
	panel.tree.closedFoldersFiltered.clear();
	panel.hiddenRevealId = 0;
}

void Outliner::DrawSearchBar(EditorContext& _context)
{
	// On the line of Add / Folder, at the right: Filters and View. Below, the search on the whole width (the panel is often narrow).
	View& _view = panel.view;
	const int _count = _view.filters.Count();
	const std::string _filtersLabel = _count > 0 ? "Filters (" + std::to_string(_count) + ")" : std::string("Filters");
	const ImGuiStyle& _style = ImGui::GetStyle();
	const float _buttonsW = ImGui::CalcTextSize(_filtersLabel.c_str()).x + ImGui::CalcTextSize("View").x + _style.FramePadding.x * 4.f + _style.ItemSpacing.x;
	const float _right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - _buttonsW;
	if (_right > ImGui::GetCursorPosX()) ImGui::SetCursorPosX(_right);
	else ImGui::NewLine();

	if (_count > 0) ImGui::PushStyleColor(ImGuiCol_Button, EditorTheme::Get(EditorTheme::Custom::Selection));
	if (ImGui::Button(_filtersLabel.c_str())) ImGui::OpenPopup("##filters");
	if (_count > 0) ImGui::PopStyleColor();
	EditorUI::Tooltip("Shows only some classes, components, tags or states. The groups and the search must all match.");
	if (ImGui::BeginPopup("##filters")) { FiltersMenu(_view.filters); ImGui::EndPopup(); }

	ImGui::SameLine();
	if (ImGui::Button("View")) ImGui::OpenPopup("##view");
	EditorUI::Tooltip("How the list is sorted and how search results are shown.");
	if (ImGui::BeginPopup("##view")) { ColumnsMenu(_context); ImGui::Separator(); ViewMenu(_view); ImGui::EndPopup(); }

	const float _clearW = panel.search.empty() ? 0.f : ImGui::GetFrameHeight() + _style.ItemSpacing.x;
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - _clearW);
	if (panel.focusSearch) { ImGui::SetKeyboardFocusHere(); panel.focusSearch = false; }
	if (ImGui::InputTextWithHint("##search", "Search name, class, component, tag...", panel.searchBuffer, sizeof(panel.searchBuffer))) SetSearch(panel.searchBuffer);
	EditorUI::Tooltip("Words found in the name (letters in order, a typo forgiven), class, components, tags or folder: all words must match.\n"
		"Keys: name: class: component: tag: folder: parent: active: visible: locked:   \"-\" in front excludes.\n"
		"Example: enemy -tag:Decoration visible:true");
	if (!panel.search.empty())
	{
		ImGui::SameLine();
		if (ImGui::Button(EditorTheme::Symbol(CLEAR_GLYPH, "x"), ImVec2(ImGui::GetFrameHeight(), 0.f))) SetSearch("");
		EditorUI::Tooltip("Clears the search (the selection stays).");
	}

	if (!_view.query.error.empty())
	{
		ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Get(EditorTheme::Custom::ConsoleWarning));
		ImGui::TextWrapped("%s", _view.query.error.c_str());
		ImGui::PopStyleColor();
	}
	if (_view.filters.Any()) Chips(_view.filters);
}
