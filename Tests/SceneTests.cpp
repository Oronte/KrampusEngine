#include "TestFramework.h"
#include "Scene/Scene.h"
#include "GameFramework/Level.h"
#include "Actors/EmptyActor.h"

using namespace Krampus;

namespace
{
	struct TestLevel : Level { TestLevel() : Level(nullptr) {} };	// a level without an engine: only its actors are used
}

// The eye and the lock of the Hierarchy go through a copy (the same writer as a scene file); an old file has neither.
TEST(Scene_EditorHiddenAndLockedAreSaved)
{
	TestLevel _level;
	Actor* _hidden = _level.SpawnActor<EmptyActor>();
	_hidden->editorHidden = true;
	Actor* _locked = _level.SpawnActor<EmptyActor>();
	_locked->editorLocked = true;
	Actor* _plain = _level.SpawnActor<EmptyActor>();

	CHECK(Scene::CopyActors({ _hidden, _locked, _plain }, "copy.ka7"));
	const std::vector<Actor*> _pasted = Scene::PasteActors(_level, "copy.ka7");
	CHECK(_pasted.size() == 3);
	if (_pasted.size() != 3) return;
	CHECK(_pasted[0]->editorHidden && !_pasted[0]->editorLocked);
	CHECK(!_pasted[1]->editorHidden && _pasted[1]->editorLocked);
	CHECK(!_pasted[2]->editorHidden && !_pasted[2]->editorLocked);

	// A child of a hidden actor is hidden too.
	_plain->AddChild(_pasted[2]);
	_plain->editorHidden = true;
	CHECK(_pasted[2]->IsHiddenInEditor());
	CHECK(!_pasted[2]->IsLockedInEditor());
}

// The editor's own scene files (reload backup, Play snapshot) are paths from the project root, not names in Content.
TEST(Scene_ResolveKeepsProjectPaths)
{
	CHECK(Scene::Resolve("Saved/Editor/_reload_backup.ka7") == std::filesystem::path("Saved/Editor/_reload_backup.ka7"));
	CHECK(Scene::Resolve("Content/Scenes/MainMenu") == std::filesystem::path("Content/Scenes/MainMenu.ka7"));
}
