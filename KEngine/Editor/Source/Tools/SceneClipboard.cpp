#include "EditorContext.h"
#include "EditorScene.h"
#include "Scene/Scene.h"
#include "GameFramework/Level.h"
#include "Actors/Actor.h"
#include "UI/Widgets/Widget.h"

using namespace Krampus;

// Delete, Copy, Paste and Duplicate of the selected actors (Hierarchy, Viewport, Edit menu, shortcuts).
namespace
{
	const std::filesystem::path	CLIPBOARD_PATH	= EDITOR_SAVED_DIRECTORY / "_clipboard.ka7";	// kept between sessions
	const std::filesystem::path	DUPLICATE_PATH	= EDITOR_SAVED_DIRECTORY / "_duplicate.ka7";	// Duplicate leaves the clipboard alone
}

void Krampus::DeleteSelection(EditorContext& _context)
{
	Level* _level = _context.GetLevel();
	if (!_level || _context.playing) return;

	if (_context.selected)
	{
		const std::vector<Actor*> _doomed = _context.selection.empty() ? std::vector<Actor*>{ _context.selected } : _context.selection;
		_context.history.Record(_context, _doomed.size() == 1 ? "Delete " + _context.selected->GetName() : "Delete " + std::to_string(_doomed.size()) + " actors");
		for (Actor* _doomedActor : _doomed)
		{
			LOG(VerbosityType::Log, "Editor: deleting actor " + _doomedActor->GetName());
			_doomedActor->Destroy();	// leaves its parent by itself
		}
		_context.Select(nullptr);
	}
	else if (_context.selectedWidget)
	{
		_context.history.Record(_context, "Delete " + _context.selectedWidget->GetName());
		LOG(VerbosityType::Log, "Editor: deleting widget " + _context.selectedWidget->GetName());
		for (const std::unique_ptr<Widget>& _widget : _level->GetHUD().GetWidgets())
			_widget->RemoveChild(_context.selectedWidget);
		_context.selectedWidget->Destroy();
		_context.selectedWidget = nullptr;
	}
}

namespace
{
	// Pastes a CopyActors file: the new actors a bit to the side of the copied ones (so they are seen), and selected.
	std::vector<Actor*> PasteFrom(EditorContext& _context, const std::filesystem::path& _path, const std::string& _what, const FVector2& _offset = FVector2(20.f, 20.f))
	{
		Level* _level = _context.GetLevel();
		if (!_level || _context.playing || !std::filesystem::exists(_path)) return {};

		_context.history.Record(_context, _what);
		const std::vector<Actor*> _pasted = Scene::PasteActors(*_level, _path);
		if (_pasted.empty()) return {};

		_context.Select(nullptr);
		for (Actor* _actor : _pasted)
		{
			_actor->Move(_offset);		// the children follow
			_context.AddToSelection(_actor);
		}
		LOG(VerbosityType::Log, "Editor: " + _what + " (" + std::to_string(_pasted.size()) + " actor(s))");
		return _pasted;
	}
}

void Krampus::CopySelection(EditorContext& _context)
{
	if (!_context.selected || _context.playing) return;
	const std::vector<Actor*> _roots = _context.SelectedRoots();
	if (Scene::CopyActors(_roots, CLIPBOARD_PATH))
		LOG(VerbosityType::Log, "Editor: copied " + std::to_string(_roots.size()) + " actor(s)");
}

void Krampus::PasteActors(EditorContext& _context)
{
	PasteFrom(_context, CLIPBOARD_PATH, "Paste");
}

std::vector<Actor*> Krampus::DuplicateSelection(EditorContext& _context, const bool& _inPlace)
{
	if (!_context.selected || _context.playing) return {};
	if (!Scene::CopyActors(_context.SelectedRoots(), DUPLICATE_PATH)) return {};
	return _inPlace ? PasteFrom(_context, DUPLICATE_PATH, "Duplicate", FVector2(0.f, 0.f)) : PasteFrom(_context, DUPLICATE_PATH, "Duplicate");
}

bool Krampus::CanPaste()
{
	return std::filesystem::exists(CLIPBOARD_PATH);
}
