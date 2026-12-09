#include "OutlinerPanel.h"
#include "Shortcuts.h"
#include "Actors/Actor.h"
#include "UI/Widgets/Widget.h"
#include <imgui.h>
#include <fstream>
#include <sstream>

// The World Outliner from the keyboard (arrows, Shift+arrows, Ctrl+A, Ctrl+F, Ctrl+Shift+N: all in Settings > Shortcuts, context
// "Outliner"), and what it remembers of each scene: open / closed rows, search, filters, sort, scroll. That memory is personal,
// in Saved/Editor/Outliner, never in the scene: the game and the other users of the project never see it.

using namespace Krampus;
using namespace Krampus::Outliner;

namespace
{
	bool Selectable(const Row& _row) { return _row.kind == RowKind::Actor || _row.kind == RowKind::Widget || _row.kind == RowKind::Folder; }

	// The row of the selection the Inspector shows (or of the selected folder), -1 when none is listed.
	int CurrentRow(const EditorContext& _context)
	{
		const std::vector<Row>& _rows = panel.tree.rows;
		for (size_t _i = 0; _i < _rows.size(); ++_i)
		{
			const Row& _row = _rows[_i];
			if ((!panel.selectedFolder.empty() && _row.kind == RowKind::Folder && _row.folder == panel.selectedFolder)
				|| (panel.selectedFolder.empty() && _context.selectedWidget && _row.widget == _context.selectedWidget)
				|| (panel.selectedFolder.empty() && !_context.selectedWidget && _context.selected && _row.actor == _context.selected))
				return static_cast<int>(_i);
		}
		return -1;
	}

	int Step(const int& _from, const int& _direction)
	{
		const std::vector<Row>& _rows = panel.tree.rows;
		for (int _i = _from + _direction; _i >= 0 && _i < static_cast<int>(_rows.size()); _i += _direction)
			if (Selectable(_rows[_i])) return _i;
		return -1;
	}

	void SelectRow(EditorContext& _context, const Row& _row, const bool& _extend)
	{
		panel.clickedHere = true;	// no reveal: the row is already on screen (scrolled to below)
		switch (_row.kind)
		{
		case RowKind::Actor:
			panel.selectedFolder.clear();
			if (_extend && _context.selected) _context.AddToSelection(_row.actor);
			else _context.Select(_row.actor);
			break;
		case RowKind::Widget:
			panel.selectedFolder.clear();
			_context.Select(nullptr);
			_context.selectedWidget = _row.widget;
			break;
		default:
			_context.Select(nullptr);
			_context.selectedWidget = nullptr;
			panel.selectedFolder = _row.folder;
			break;
		}
	}

	std::filesystem::path MemoryFile(const std::string& _scene)
	{
		std::string _name = _scene;
		for (char& _char : _name)
			if (_char == '/' || _char == '\\' || _char == ':') _char = '_';
		return EDITOR_SAVED_DIRECTORY / "Outliner" / (_name + ".txt");
	}
}

void Outliner::ToggleOpen(const Row& _row, const bool& _open)
{
	const bool _filtering = panel.view.Filtering();	// closing a row of the results does not close it for later
	auto& _closed = _filtering ? panel.tree.closedFiltered : panel.tree.closed;
	auto& _closedFolders = _filtering ? panel.tree.closedFoldersFiltered : panel.tree.closedFolders;
	switch (_row.kind)
	{
	case RowKind::Scene:	if (!_filtering) panel.tree.sceneClosed = !_open; break;
	case RowKind::Hud:		if (!_filtering) panel.tree.hudClosed = !_open; break;
	case RowKind::Folder:	if (_open) _closedFolders.erase(_row.folder); else _closedFolders.insert(_row.folder); break;
	case RowKind::Actor:	if (_open) _closed.erase(_row.actor->GetId()); else _closed.insert(_row.actor->GetId()); break;
	case RowKind::Widget:	if (_open) _closed.erase(_row.widget->GetId()); else _closed.insert(_row.widget->GetId()); break;
	}
}

void Outliner::HandleKeyboard(EditorContext& _context, Level& _level)
{
	if (ImGui::GetIO().WantTextInput || ImGui::GetDragDropPayload() || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) return;

	if (Shortcuts::Pressed("Outliner: Search")) { panel.focusSearch = true; return; }
	if (Shortcuts::Pressed("Outliner: New Folder"))
	{
		panel.deferred.push_back([&_context, &_level]() { CreateFolder(_context, _level, panel.selectedFolder); });
		return;
	}
	if (Shortcuts::Pressed("Focus Selection") && _context.selected) _context.focusRequested = true;
	const std::vector<Row>& _rows = panel.tree.rows;
	if (Shortcuts::Pressed("Outliner: Select All"))
	{
		_context.Select(nullptr);
		panel.selectedFolder.clear();
		for (const Row& _row : _rows)
			if (_row.kind == RowKind::Actor && !_row.context) _context.AddToSelection(_row.actor);
		panel.clickedHere = true;
		return;
	}

	const bool _down = Shortcuts::Pressed("Outliner: Next Row", true), _up = Shortcuts::Pressed("Outliner: Previous Row", true);
	const bool _extendDown = Shortcuts::Pressed("Outliner: Extend Down", true), _extendUp = Shortcuts::Pressed("Outliner: Extend Up", true);
	const bool _left = Shortcuts::Pressed("Outliner: Collapse", true), _right = Shortcuts::Pressed("Outliner: Expand", true);
	if (!_down && !_up && !_extendDown && !_extendUp && !_left && !_right) return;

	const int _current = CurrentRow(_context);
	int _target = -1;
	if (_current < 0) _target = Step(-1, 1);	// nothing selected yet: the first row
	else if (_down || _extendDown) _target = Step(_current, 1);
	else if (_up || _extendUp) _target = Step(_current, -1);
	else
	{
		const Row& _row = _rows[_current];
		if (_left)
		{
			if (_row.hasChildren && _row.open) { ToggleOpen(_row, false); return; }
			for (int _i = _current - 1; _i >= 0; --_i)	// else up to the row that holds it
				if (_rows[_i].depth < _row.depth) { if (Selectable(_rows[_i])) _target = _i; break; }
		}
		else
		{
			if (_row.hasChildren && !_row.open) { ToggleOpen(_row, true); return; }
			if (_row.open && _current + 1 < static_cast<int>(_rows.size()) && _rows[_current + 1].depth > _row.depth) _target = _current + 1;	// its first child
		}
	}
	if (_target < 0) return;
	SelectRow(_context, _rows[_target], _extendDown || _extendUp);
	panel.scrollToRow = _target;
}

void Outliner::SyncViewMemory(const EditorContext& _context)
{
	const std::string _scene = _context.scenePath.empty() ? "" : _context.scenePath.lexically_normal().generic_string();
	if (panel.memoryReady && _scene == panel.memoryScene) return;
	if (!Prefs().rememberState) { panel.memoryReady = true; panel.memoryScene.clear(); return; }	// nothing read nor written
	if (panel.memoryReady) SaveViewMemory();	// the scene shown until now
	panel.memoryReady = true;
	panel.memoryScene = _scene;
	if (_scene.empty()) return;	// never saved: what is on screen stays

	std::ifstream _file(MemoryFile(_scene));
	if (!_file) return;	// first time (or a scene just saved for the first time): what is on screen stays
	std::stringstream _text;
	_text << _file.rdbuf();
	ViewMemory _memory{ &panel.tree, &panel.search, &panel.view };
	ReadViewMemory(_text.str(), _memory);
	SetSearch(panel.search);
	panel.restoreScroll = _memory.scroll;
	panel.restoreFrames = 5;
	LOG(VerbosityType::Verbose, "Outliner: state of " + _scene + " read");
}

void Outliner::SaveViewMemory()
{
	if (!panel.memoryReady || panel.memoryScene.empty()) return;
	const std::filesystem::path _path = MemoryFile(panel.memoryScene);
	std::error_code _error;
	std::filesystem::create_directories(_path.parent_path(), _error);
	std::ofstream _file(_path, std::ios::trunc);
	if (!_file) { LOG(VerbosityType::Warning, "Outliner: cannot write " + _path.string() + " (the open rows will not be remembered)"); return; }
	_file << WriteViewMemory(ViewMemory{ &panel.tree, &panel.search, &panel.view, panel.scroll });
}
