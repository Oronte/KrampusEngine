#include "OutlinerPanel.h"
#include "OutlinerSettings.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "Actors/Actor.h"
#include "UI/Widgets/Widget.h"
#include <imgui.h>

// The optional columns of the World Outliner (Class, Components, Tags, Active, Network), between the name and the eye / lock.
// Which ones and how wide are personal preferences (OutlinerSettings, Settings/Editor/EditorSettings.cfg), never the scene.
// The header sorts on a click (the View menu's sort) and resizes by dragging the left edge of a column.

using namespace Krampus;
using namespace Krampus::Outliner;

namespace
{
	struct Spec
	{
		Column			column;
		const char*		name;
		Bool			OutlinerSettings::* show;
		Float			OutlinerSettings::* width;	// nullptr: fixed (Active)
		SortKey			sort;						// Natural: the header does not sort on it
		const char*		tip;
	};

	constexpr Spec SPECS[] = {
		{ Column::Class,		"Class",		&OutlinerSettings::showClass,		&OutlinerSettings::classWidth,		SortKey::Class,			"The class of the actor or widget. Click: sort by class." },
		{ Column::Components,	"Components",	&OutlinerSettings::showComponents,	&OutlinerSettings::componentsWidth,	SortKey::Components,	"How many components, and their classes. Click: sort by count." },
		{ Column::Tags,			"Tags",			&OutlinerSettings::showTags,		&OutlinerSettings::tagsWidth,		SortKey::Natural,		"The gameplay tags of the actor (GameplayTagComponent)." },
		{ Column::Active,		"Active",		&OutlinerSettings::showActive,		nullptr,							SortKey::Active,		"Active: the game's own on / off, saved in the scene (not the editor's eye). Click: sort, active first (again: inactive first)." },
		{ Column::Network,		"Network",		&OutlinerSettings::showNetwork,		&OutlinerSettings::networkWidth,	SortKey::Natural,		"\"Synced\": the actor has a NetworkSyncComponent." },
	};

	struct Cell
	{
		const Spec*		spec;
		float			x, width;
	};

	float ActiveWidth() { return ImGui::CalcTextSize("Active").x + ImGui::GetStyle().ItemSpacing.x * 2.f; }
	float TogglesWidth() { return (ImGui::GetTextLineHeight() + 4.f) * 2.f + ImGui::GetStyle().ItemSpacing.x; }

	// The shown columns from left to right, ending where the eye and the lock start. A column that would leave the name less
	// than MIN_NAME pixels is left out (the rightmost ones are kept): a narrow Outliner still shows names.
	constexpr float MIN_NAME = 100.f;

	std::vector<Cell> Layout(const EditorContext& _context, const float& _rowLeft, const float& _rowRight)
	{
		std::vector<Cell> _cells;
		if (!_context.outlinerSettings) return _cells;
		const OutlinerSettings& _settings = *_context.outlinerSettings;
		float _x = _rowRight - TogglesWidth();
		for (int _i = static_cast<int>(std::size(SPECS)) - 1; _i >= 0; --_i)
		{
			const Spec& _spec = SPECS[_i];
			if (!(_settings.*_spec.show)) continue;
			const float _width = _spec.width ? _settings.*_spec.width : ActiveWidth();
			if (_x - _width < _rowLeft + MIN_NAME) break;
			_x -= _width;
			_cells.insert(_cells.begin(), Cell{ &_spec, _x, _width });
		}
		return _cells;
	}

	std::string CellText(const Row& _row, const Column& _column)
	{
		if (_row.actor) return ColumnText(*_row.actor, _column);
		if (_row.widget) return ColumnText(*_row.widget, _column);
		return "";
	}

	// The text cut to the cell, the whole text in a tooltip when the mouse is on it.
	void DrawText(const std::string& _text, const ImVec2& _min, const ImVec2& _max, const bool& _dim)
	{
		if (_text.empty()) return;
		ImDrawList* _draw = ImGui::GetWindowDrawList();
		_draw->PushClipRect(_min, ImVec2(_max.x - 4.f, _max.y), true);
		_draw->AddText(ImVec2(_min.x, _min.y + (_max.y - _min.y - ImGui::GetTextLineHeight()) * 0.5f), ImGui::GetColorU32(_dim ? ImGuiCol_TextDisabled : ImGuiCol_Text, _dim ? 1.f : 0.8f), _text.c_str());
		_draw->PopClipRect();
		if (ImGui::IsMouseHoveringRect(_min, _max) && ImGui::IsWindowHovered() && !ImGui::GetDragDropPayload()) EditorUI::ShowTooltip(_text.c_str());
	}
}

float Outliner::ColumnsLeft(const EditorContext& _context, const ImVec2& _rowMin, const float& _rowWidth)
{
	const std::vector<Cell> _cells = Layout(_context, _rowMin.x, _rowMin.x + _rowWidth);
	return (_cells.empty() ? _rowMin.x + _rowWidth - TogglesWidth() : _cells.front().x) - ImGui::GetStyle().ItemSpacing.x;
}

void Outliner::DrawColumnCells(EditorContext& _context, const Row& _row, const ImVec2& _rowMin, const float& _rowWidth)
{
	panel.rowsLeft = _rowMin.x;
	panel.rowsRight = _rowMin.x + _rowWidth;
	if (!_row.actor && !_row.widget) return;
	const float _rowH = RowHeight();
	for (const Cell& _cell : Layout(_context, _rowMin.x, _rowMin.x + _rowWidth))
	{
		const ImVec2 _min(_cell.x, _rowMin.y), _max(_cell.x + _cell.width, _rowMin.y + _rowH);
		if (_cell.spec->column != Column::Active)
		{
			DrawText(CellText(_row, _cell.spec->column), _min, _max, _cell.spec->column != Column::Class);
			continue;
		}
		// Active: a check mark that switches it (one undo step). Not the eye: the game sees this one.
		const bool _active = _row.actor ? _row.actor->IsActive() : _row.widget->IsActive();
		ImGui::SetCursorScreenPos(ImVec2(_min.x + (_cell.width - ImGui::GetTextLineHeight()) * 0.5f, _min.y + (_rowH - ImGui::GetTextLineHeight()) * 0.5f));
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.f, 0.f));
		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.f, 0.f, 0.f, 0.f));
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(_active ? ImGuiCol_Text : ImGuiCol_TextDisabled));
		const bool _clicked = ImGui::Button((std::string(_active ? EditorTheme::Symbol("\xE2\x9C\x93", "on") : EditorTheme::Symbol("\xC2\xB7", "off")) + "##active").c_str(),
			ImVec2(ImGui::GetTextLineHeight(), ImGui::GetTextLineHeight()));
		ImGui::PopStyleColor(2);
		ImGui::PopStyleVar();
		EditorUI::Tooltip(_active ? "Active (the game updates and draws it). Click: deactivate. Saved in the scene." : "Inactive: the game skips it. Click: activate. Saved in the scene.");
		if (!_clicked) continue;
		const std::string _label = (_active ? "Deactivate " : "Activate ") + (_row.actor ? _row.actor->GetName() : _row.widget->GetName());
		Actor* _actor = _row.actor;
		Widget* _widget = _row.widget;
		panel.deferred.push_back([&_context, _actor, _widget, _active, _label]()
			{
				_context.history.Record(_context, _label);
				if (_actor) _actor->SetActive(!_active); else _widget->SetActive(!_active);
				LOG(VerbosityType::Log, "Outliner: " + _label);
			});
	}
}

void Outliner::DrawColumnHeader(EditorContext& _context)
{
	if (!_context.outlinerSettings || panel.rowsRight <= panel.rowsLeft) return;
	OutlinerSettings& _settings = *_context.outlinerSettings;
	const std::vector<Cell> _cells = Layout(_context, panel.rowsLeft, panel.rowsRight);
	if (_cells.empty()) return;

	const float _y = ImGui::GetCursorScreenPos().y, _h = ImGui::GetTextLineHeightWithSpacing();
	View& _view = panel.view;
	// A click on a sortable title: ascending, then descending, then back to the level's order.
	const auto _title = [&](const char* _id, const char* _name, const float& _x, const float& _width, const SortKey& _sort, const char* _tip)
		{
			std::string _text = _name;
			if (_sort != SortKey::Natural && _view.sort == _sort) _text += _view.descending ? " \xE2\x96\xBC" : " \xE2\x96\xB2";
			ImGui::SetCursorScreenPos(ImVec2(_x, _y));
			ImGui::InvisibleButton(_id, ImVec2(std::max(_width, 1.f), _h));
			const bool _hovered = ImGui::IsItemHovered();
			ImGui::GetWindowDrawList()->AddText(ImVec2(_x, _y + (_h - ImGui::GetTextLineHeight()) * 0.5f), ImGui::GetColorU32(_hovered ? ImGuiCol_Text : ImGuiCol_TextDisabled), _text.c_str());
			EditorUI::Tooltip(_tip);
			if (!ImGui::IsItemClicked() || _sort == SortKey::Natural) return;
			if (_view.sort != _sort) { _view.sort = _sort; _view.descending = false; }
			else if (!_view.descending) _view.descending = true;
			else { _view.sort = SortKey::Natural; _view.descending = false; }
		};
	const float _nameX = panel.rowsLeft + ImGui::GetStyle().FramePadding.x;
	_title("##hName", "Name", _nameX, _cells.front().x - _nameX - 6.f, SortKey::Name, "Click: sort by name (A to Z, Z to A, then the scene's order).");
	for (const Cell& _cell : _cells)
	{
		ImGui::PushID(_cell.spec->name);
		_title("##title", _cell.spec->name, _cell.x + 6.f, _cell.width - 6.f, _cell.spec->sort, _cell.spec->tip);
		if (_cell.spec->width)	// its left edge widens or narrows it
		{
			ImGui::SetCursorScreenPos(ImVec2(_cell.x - 3.f, _y));
			ImGui::InvisibleButton("##grip", ImVec2(6.f, _h));
			const bool _active = ImGui::IsItemActive();
			if (ImGui::IsItemHovered() || _active) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
			ImGui::GetWindowDrawList()->AddLine(ImVec2(_cell.x, _y + 3.f), ImVec2(_cell.x, _y + _h - 3.f), ImGui::GetColorU32(_active ? ImGuiCol_SeparatorActive : ImGuiCol_Separator));
			if (_active) _settings.*_cell.spec->width = std::clamp(_settings.*_cell.spec->width - ImGui::GetIO().MouseDelta.x, 40.f, 400.f);
			if (ImGui::IsItemDeactivatedAfterEdit() || ImGui::IsItemDeactivated()) { if (_context.savePreferences) _context.savePreferences(); }
			EditorUI::Tooltip("Drag to resize the column (saved in your preferences).");
		}
		ImGui::PopID();
	}
	ImGui::SetCursorScreenPos(ImVec2(panel.rowsLeft, _y + _h));
	ImGui::Dummy(ImVec2(0.f, 0.f));
}

void Outliner::ColumnsMenu(EditorContext& _context)
{
	if (!_context.outlinerSettings) return;
	const bool _open = ImGui::BeginMenu("Columns");
	EditorUI::Tooltip("Extra information on each line, saved in your preferences (Settings > World Outliner). Name, eye and lock are always there. A column that does not fit leaves the name at least 100 pixels: widen the panel.");
	if (!_open) return;
	OutlinerSettings& _settings = *_context.outlinerSettings;
	bool _changed = false;
	ImGui::PushItemFlag(ImGuiItemFlags_AutoClosePopups, false);
	for (const Spec& _spec : SPECS)
	{
		bool _show = _settings.*_spec.show;
		if (ImGui::MenuItem(_spec.name, nullptr, &_show)) { _settings.*_spec.show = _show; _changed = true; }
		EditorUI::Tooltip(_spec.tip);
	}
	ImGui::PopItemFlag();
	ImGui::EndMenu();
	if (_changed && _context.savePreferences) _context.savePreferences();
}
