#include "EditorContext.h"
#include "Scene/Scene.h"
#include "Managers/LevelManager.h"
#include "Components/CameraComponent.h"
#include "UI/Widgets/Widget.h"
#include <imgui.h>

using namespace Krampus;

std::filesystem::path EditHistory::Directory()
{
	return EDITOR_SAVED_DIRECTORY / "_undo";
}

void EditHistory::Forget(std::vector<Entry>& _stack)
{
	std::error_code _error;
	for (const Entry& _entry : _stack)
		std::filesystem::remove(_entry.file, _error);
	_stack.clear();
}

void EditHistory::Clear()
{
	std::error_code _error;
	std::filesystem::remove_all(Directory(), _error);
	undoStack.clear();
	redoStack.clear();
	lastKey.clear();
	pending = false;
}

std::filesystem::path EditHistory::Snapshot(EditorContext& _context)
{
	Level* _level = _context.GetLevel();
	if (!_level) return { };

	std::error_code _error;
	std::filesystem::create_directories(Directory(), _error);

	char _name[32];
	std::snprintf(_name, sizeof(_name), "%06d.ka7", ++counter);
	const std::filesystem::path _file = Directory() / _name;
	return Scene::Save(*_level, _file, true) ? _file : std::filesystem::path();
}

EditHistory::Selection EditHistory::SelectionOf(EditorContext& _context)
{
	Selection _selection;
	Level* _level = _context.GetLevel();
	if (!_level) return _selection;

	if (_context.selected)
	{
		int _index = 0;
		for (const std::unique_ptr<Actor>& _actor : _level->GetActorManager().GetActors())
		{
			if (_actor.get() == _context.selected) { _selection = { 1, _index }; break; }
			++_index;
		}
	}
	else if (_context.selectedWidget)
	{
		int _index = 0;
		for (const std::unique_ptr<Widget>& _widget : _level->GetHUD().GetWidgets())
		{
			if (_widget.get() == _context.selectedWidget) { _selection = { 2, _index }; break; }
			++_index;
		}
	}
	return _selection;
}

void EditHistory::Record(EditorContext& _context, const std::string& _label, const std::string& _key)
{
	if (_context.playing || pending) return;

	Level* _level = _context.GetLevel();
	if (!_level || !Cast<SceneLevel>(_level)) return;

	const double _now = ImGui::GetTime();
	if (!_key.empty() && _key == lastKey && _now - lastKeyTime < 1.2)
	{
		lastKeyTime = _now;	// the same change goes on: still one step
		return;
	}
	lastKey = _key;
	lastKeyTime = _now;

	Entry _entry;
	_entry.file = Snapshot(_context);
	if (_entry.file.empty()) return;
	_entry.label = _label;
	_entry.selection = SelectionOf(_context);

	undoStack.push_back(_entry);
	++_context.sceneChanges;	// unsaved changes now
	Forget(redoStack);	// a new change ends the redo line

	if (undoStack.size() > MAX_STEPS)
	{
		std::error_code _error;
		std::filesystem::remove(undoStack.front().file, _error);
		undoStack.erase(undoStack.begin());
	}
	LOG(VerbosityType::Verbose, "History: step '" + _label + "' (" + std::to_string(undoStack.size()) + " in the undo list)");
}

void EditHistory::DropLast(EditorContext& _context, const std::string& _label)
{
	if (pending || undoStack.empty() || undoStack.back().label != _label) return;
	std::error_code _error;
	std::filesystem::remove(undoStack.back().file, _error);
	undoStack.pop_back();
	--_context.sceneChanges;
	lastKey.clear();
	LOG(VerbosityType::Verbose, "History: step '" + _label + "' given up");
}

void EditHistory::Restore(EditorContext& _context, const Entry& _entry)
{
	Level* _level = _context.GetLevel();
	LevelManager* _levels = _context.engine->GetLevelManager();

	_levels->SetNextChangeSilent();
	_levels->SetLevel<SceneLevel>()->SetScenePath(_entry.file);

	pending = true;
	pendingSerial = _levels->GetLevelSerial();
	pendingSelection = _entry.selection;
	pendingFile = _entry.file;
	_context.Select(nullptr);	// the whole selection: its actors are destroyed with the level
	_context.selectedWidget = nullptr;
	lastKey.clear();
}

// Each step jumped over goes to the other list with the scene as it was there, so it can be gone back to; the last one is put back.
bool EditHistory::Move(EditorContext& _context, std::vector<Entry>& _from, std::vector<Entry>& _to, int _steps, const char* _verb)
{
	if (_from.empty() || pending || _context.playing) return false;
	_steps = std::clamp(_steps, 1, static_cast<int>(_from.size()));

	Entry _above;
	_above.file = Snapshot(_context);
	_above.selection = SelectionOf(_context);
	for (int _i = 0; _i < _steps; ++_i)
	{
		const Entry _target = _from.back();
		_from.pop_back();
		_above.label = _target.label;
		if (!_above.file.empty()) _to.push_back(_above);
		if (_i + 1 < _steps)
		{
			_above = _target;
			continue;
		}
		++_context.sceneChanges;
		LOG_MSG(std::string(_verb) + ": " + _target.label + (_steps > 1 ? " (" + std::to_string(_steps) + " steps)" : std::string()));
		Restore(_context, _target);
	}
	return true;
}

bool EditHistory::Undo(EditorContext& _context, const int& _steps)
{
	return Move(_context, undoStack, redoStack, _steps, "Undo");
}

bool EditHistory::Redo(EditorContext& _context, const int& _steps)
{
	return Move(_context, redoStack, undoStack, _steps, "Redo");
}

std::vector<std::string> EditHistory::UndoLabels() const
{
	std::vector<std::string> _labels;
	for (const Entry& _entry : undoStack) _labels.push_back(_entry.label);
	return _labels;
}

std::vector<std::string> EditHistory::RedoLabels() const
{
	std::vector<std::string> _labels;
	for (auto _it = redoStack.rbegin(); _it != redoStack.rend(); ++_it) _labels.push_back(_it->label);
	return _labels;
}

void EditHistory::Update(EditorContext& _context)
{
	if (!pending) return;
	LevelManager* _levels = _context.engine->GetLevelManager();
	if (_levels->GetLevelSerial() <= pendingSerial) return;	// the swap happens at the start of a frame
	pending = false;

	Level* _level = _context.GetLevel();
	if (_level)
	{
		if (pendingSelection.kind == 1)
		{
			const auto& _actors = _level->GetActorManager().GetActors();
			if (pendingSelection.index >= 0 && pendingSelection.index < static_cast<int>(_actors.size()))
				_context.Select(_actors[pendingSelection.index].get());
		}
		else if (pendingSelection.kind == 2)
		{
			const auto& _widgets = _level->GetHUD().GetWidgets();
			if (pendingSelection.index >= 0 && pendingSelection.index < static_cast<int>(_widgets.size()))
				_context.selectedWidget = _widgets[pendingSelection.index].get();
		}
	}

	std::error_code _error;
	std::filesystem::remove(pendingFile, _error);	// the scene that was put back: the level is made of it now
}
