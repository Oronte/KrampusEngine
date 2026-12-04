#include "EditorContext.h"
#include "EditorTools.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include <imgui.h>

using namespace Krampus;

// Edit > History: every change of the scene, oldest at the top. A click goes back (or forward) to just after that change.

namespace
{
	struct HistoryWindowState
	{
		bool	open		= false;
		size_t	lastCount	= 0;	// a new step scrolls the list to it
	} state;
}

void Krampus::OpenHistoryWindow()
{
	state.open = true;
	ImGui::SetWindowFocus("History");
}

void Krampus::DrawHistoryWindow(EditorContext& _context)
{
	if (!state.open) return;
	ImGui::SetNextWindowSize(ImVec2(280.f, 360.f), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("History", &state.open))
	{
		ImGui::End();
		return;
	}

	EditHistory& _history = _context.history;
	const std::vector<std::string> _done = _history.UndoLabels();
	const std::vector<std::string> _undone = _history.RedoLabels();
	const int _doneCount = static_cast<int>(_done.size());
	const bool _canMove = !_context.playing && (_history.CanUndo() || _history.CanRedo());

	if (_context.playing) ImGui::TextDisabled("Stop Play to go back in the history");
	ImGui::BeginDisabled(!_canMove);

	// Row 0 = the scene before the first change kept; row i = just after change i.
	const auto _row = [&](const int& _index, const std::string& _label, const bool& _current, const bool& _redo)
	{
		ImGui::PushID(_index);
		if (_redo) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
		if (ImGui::Selectable(_label.c_str(), _current) && !_current)
		{
			if (_index < _doneCount) _history.Undo(_context, _doneCount - _index);
			else _history.Redo(_context, _index - _doneCount);
		}
		if (_redo) ImGui::PopStyleColor();
		if (_current && state.lastCount != _done.size() + _undone.size()) ImGui::SetScrollHereY(1.f);
		ImGui::PopID();
	};

	_row(0, "Start (oldest step kept)", _doneCount == 0, false);
	EditorUI::Tooltip("The scene before the oldest change kept (64 at most). Click to go back to it.");
	for (int _i = 0; _i < _doneCount; ++_i)
	{
		_row(_i + 1, _done[_i], _i + 1 == _doneCount, false);
		EditorUI::Tooltip("Click to go back to just after this change.");
	}
	for (int _i = 0; _i < static_cast<int>(_undone.size()); ++_i)
	{
		_row(_doneCount + _i + 1, _undone[_i], false, true);
		EditorUI::Tooltip("Undone: click to redo up to this change. A new change forgets it.");
	}
	state.lastCount = _done.size() + _undone.size();

	ImGui::EndDisabled();
	ImGui::End();
}
