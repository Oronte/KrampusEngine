#include "EditorContext.h"
#include "EditorWidgets.h"
#include "EditorIcons.h"
#include "InspectorInternal.h"
#include "Reflection/Reflection.h"
#include "Utilities/System/FuzzySearch.h"
#include <imgui.h>
#include <algorithm>
#include <functional>

using namespace Krampus;

namespace Krampus::InspectorInternal
{
	// ---- Add Component: the classes by category (Reflection::CategoryOf), each with its icon and description; a search finds a
	// class by its name (letters in order, "phys" or "pc"), its category, description and keywords ("rigidbody" finds Physics).
	namespace
	{
		struct ComponentChoice
		{
			ClassInfo*		info		= nullptr;
			std::string		category;
			std::string		shown;		// "Physics Component"
			int				score		= 0;
		};

		/// <returns>-1 when one word of _search is nowhere; else how well the class matches (its name counts most).</returns>
		int ChoiceScore(const ComponentChoice& _choice, const std::string& _search)
		{
			const std::string _other = Lower(_choice.category + " " + _choice.info->description + " " + _choice.info->keywords);
			int _total = 0;
			for (size_t _start = 0; _start < _search.size(); )
			{
				const size_t _space = _search.find(' ', _start);
				const std::string _word = _search.substr(_start, _space == std::string::npos ? std::string::npos : _space - _start);
				_start = _space == std::string::npos ? _search.size() : _space + 1;
				if (_word.empty()) continue;
				const int _name = std::max(FuzzyScore(_word, _choice.info->name), FuzzyScore(_word, _choice.shown));
				if (_name >= 0) _total += _name + 20;
				else if (_other.find(_word) != std::string::npos) _total += 10;	// whole word in the description or the keywords
				else return -1;
			}
			return _total;
		}

		struct PickerState
		{
			char	search[64]	= "";
			int		cursor		= 0;
		} picker;
	}

	/// <summary>
	/// "Add Component" button + popup: the classes by category, or the best matches of the search first (focused when it opens).
	/// Arrows move the highlight, Enter adds the highlighted class. _isPresent(class) greys out a class the owner already has.
	/// </summary>
	/// <returns>The class to add, or null.</returns>
	ClassInfo* DrawComponentPicker(const std::vector<ClassInfo*>& _classes, const std::function<bool(const ClassInfo&)>& _isPresent)
	{
		if (ImGui::Button(Icons::Label(Icons::Find("Star"), "Add Component").c_str(), ImVec2(-1.f, 0.f)))
		{
			picker.search[0] = 0;
			picker.cursor = 0;
			ImGui::OpenPopup("AddComponent");
		}
		EditorUI::Tooltip("Adds a component to the selection. Type to search (name, category, description), arrows + Enter to pick.");

		ClassInfo* _chosen = nullptr;
		ImGui::SetNextWindowSizeConstraints(ImVec2(340.f, 0.f), ImVec2(FLT_MAX, 480.f));
		if (!ImGui::BeginPopup("AddComponent")) return nullptr;

		if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (EditorUI::SearchField("##componentsearch", "Search a component...", picker.search, sizeof(picker.search),
			"Finds a component by its name (letters in order: \"pm\" finds Player Movement), its category, description or other words (\"rigidbody\")."))
			picker.cursor = 0;

		// The list: by category then name; with a search, the best matches first.
		const std::string _search = Lower(picker.search);
		std::vector<ComponentChoice> _shown;
		for (ClassInfo* _class : _classes)
		{
			ComponentChoice _choice{ _class, Reflection::CategoryOf(*_class), Reflection::ReadableName(_class->name) };
			if (!_search.empty() && (_choice.score = ChoiceScore(_choice, _search)) < 0) continue;
			_shown.push_back(std::move(_choice));
		}
		std::sort(_shown.begin(), _shown.end(), [&_search](const ComponentChoice& _a, const ComponentChoice& _b)
		{
			if (!_search.empty() && _a.score != _b.score) return _a.score > _b.score;
			if (_search.empty() && _a.category != _b.category) return _a.category < _b.category;
			return _a.shown < _b.shown;
		});

		// The highlight skips the classes already there (they cannot be added twice).
		const int _count = static_cast<int>(_shown.size());
		const auto _step = [&](const int _from, const int _direction)
		{
			for (int _i = _from + _direction; _i >= 0 && _i < _count; _i += _direction)
				if (!_isPresent(*_shown[_i].info)) return _i;
			return _from;
		};
		if (picker.cursor < 0 || picker.cursor >= _count || _isPresent(*_shown[picker.cursor].info)) picker.cursor = _step(-1, 1);	// -1 when nothing can be added
		const bool _moved = ImGui::IsKeyPressed(ImGuiKey_DownArrow) || ImGui::IsKeyPressed(ImGuiKey_UpArrow);
		if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) picker.cursor = _step(picker.cursor, 1);
		if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) picker.cursor = _step(picker.cursor, -1);

		const float _line = ImGui::GetTextLineHeight();
		const float _rowHeight = _line * 2.f + ImGui::GetStyle().ItemSpacing.y;
		ImGui::BeginChild("##componentlist", ImVec2(0.f, std::min(static_cast<float>(_count) * (_rowHeight + ImGui::GetStyle().ItemSpacing.y) + _line * 6.f, 380.f)));
		std::string_view _category;
		for (int _i = 0; _i < _count; ++_i)
		{
			const ComponentChoice& _choice = _shown[_i];
			if (_search.empty() && _choice.category != _category)
			{
				_category = _choice.category;
				ImGui::SeparatorText(_choice.category.c_str());
			}
			const bool _present = _isPresent(*_choice.info);
			ImGui::PushID(_choice.info->name.c_str());
			ImGui::BeginDisabled(_present);
			const ImVec2 _start = ImGui::GetCursorPos();
			if (ImGui::Selectable("##row", _i == picker.cursor && !_present, ImGuiSelectableFlags_None, ImVec2(0.f, _rowHeight)))
				_chosen = _choice.info;
			const bool _hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
			if (_i == picker.cursor && _moved) ImGui::SetScrollHereY();
			const ImVec2 _end = ImGui::GetCursorPos();

			// Icon and name, the category on the right while searching, the description under it.
			ImGui::SetCursorPos(ImVec2(_start.x + 4.f, _start.y));
			const char* _icon = Icons::Find(_choice.info->icon);
			ImGui::Text("%s%s%s", _icon, *_icon ? "  " : "", _choice.shown.c_str());
			if (!_search.empty())
			{
				ImGui::SameLine(ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(_choice.category.c_str()).x + ImGui::GetCursorPosX() - 4.f);
				ImGui::TextDisabled("%s", _choice.category.c_str());
			}
			ImGui::SetCursorPos(ImVec2(_start.x + 4.f + (*_icon ? ImGui::CalcTextSize(_icon).x + ImGui::CalcTextSize("  ").x : 0.f), _start.y + _line));
			ImGui::TextDisabled("%s", _choice.info->description.empty() ? _choice.info->name.c_str() : _choice.info->description.c_str());
			ImGui::SetCursorPos(_end);
			ImGui::EndDisabled();
			if (_hovered)
				EditorUI::ShowTooltip((std::string(_present ? "Already on this object (one component of each class).\n\n" : "")
					+ std::string(_choice.info->description.empty() ? "" : _choice.info->description + "\n\n") + "C++ class: " + _choice.info->name).c_str());
			ImGui::PopID();
		}
		if (_count == 0) ImGui::TextDisabled("No component matches");
		ImGui::EndChild();

		if ((ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)) && picker.cursor >= 0 && picker.cursor < _count && !_isPresent(*_shown[picker.cursor].info))
			_chosen = _shown[picker.cursor].info;
		if (_chosen) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		return _chosen;
	}
}
