#include "TestFramework.h"
#include "Scene/Scene.h"
#include "GameFramework/Level.h"
#include "Actors/EmptyActor.h"
#include "UI/Widgets/Widget.h"
#include "Reflection/Reflection.h"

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

// World Outliner data (folders, selection groups, an actor's folder, a widget's id / eye / lock) goes through a scene file.
TEST(Scene_OutlinerDataIsSaved)
{
	std::uint64_t _enemyId = 0, _plainId = 0, _widgetId = 0;
	{
		TestLevel _level;
		Actor* _enemy = _level.SpawnActor<EmptyActor>();
		_enemy->editorFolder = "Gameplay/Enemies";
		Actor* _plain = _level.SpawnActor<EmptyActor>();
		_enemyId = _enemy->GetId();
		_plainId = _plain->GetId();
		_level.editorFolders = { { "Gameplay", Color(200, 40, 40), true, false }, { "Empty", Color::Transparent(), false, true } };	// eye closed / locked
		_level.selectionGroups = { { "Both", { _enemyId, _plainId, 12345 } } };	// 12345: no actor, dropped at load

		const ClassInfo* _imageClass = ClassRegistry::Find("ImageWidget");	// a control widget would need an engine (input)
		CHECK(_imageClass && _imageClass->widgetFactory);
		if (!_imageClass || !_imageClass->widgetFactory) return;
		Widget* _widget = _imageClass->widgetFactory(&_level);
		_widget->editorHidden = true;
		_widget->editorLocked = true;
		_widgetId = _widget->GetId();
		CHECK(_widgetId != 0);

		CHECK(Scene::Save(_level, "outliner.ka7", true));
	}

	TestLevel _loaded;
	CHECK(Scene::Load(_loaded, "outliner.ka7"));
	const auto& _actors = _loaded.GetActorManager().GetActors();
	CHECK(_actors.size() == 2);
	if (_actors.size() != 2) return;
	CHECK(_actors[0]->GetId() == _enemyId && _actors[0]->editorFolder == "Gameplay/Enemies");
	CHECK(_actors[1]->GetId() == _plainId && _actors[1]->editorFolder.empty());

	CHECK(_loaded.editorFolders.size() == 2);
	if (_loaded.editorFolders.size() == 2)
	{
		CHECK(_loaded.editorFolders[0].path == "Gameplay" && _loaded.editorFolders[0].color.r == 200 && _loaded.editorFolders[0].color.a == 255);
		CHECK(_loaded.editorFolders[1].path == "Empty" && _loaded.editorFolders[1].color.a == 0);
		CHECK(_loaded.editorFolders[0].hidden && !_loaded.editorFolders[0].locked);
		CHECK(!_loaded.editorFolders[1].hidden && _loaded.editorFolders[1].locked);
	}
	CHECK(_loaded.selectionGroups.size() == 1);
	if (_loaded.selectionGroups.size() == 1)
		CHECK(_loaded.selectionGroups[0].name == "Both" && _loaded.selectionGroups[0].ids == std::vector<std::uint64_t>({ _enemyId, _plainId }));

	const auto& _widgets = _loaded.GetHUD().GetWidgets();
	CHECK(_widgets.size() == 1);
	if (_widgets.size() == 1)
		CHECK(_widgets[0]->GetId() == _widgetId && _widgets[0]->editorHidden && _widgets[0]->editorLocked);

	// A scene without this data (every scene before) loads with none.
	{
		TestLevel _empty;
		CHECK(Scene::Save(_empty, "plain.ka7", true));
	}
	TestLevel _plainLoaded;
	CHECK(Scene::Load(_plainLoaded, "plain.ka7"));
	CHECK(_plainLoaded.editorFolders.empty() && _plainLoaded.selectionGroups.empty());
}

// The editor's own scene files (reload backup, Play snapshot) are paths from the project root, not names in Content.
TEST(Scene_ResolveKeepsProjectPaths)
{
	CHECK(Scene::Resolve("Saved/Editor/_reload_backup.ka7") == std::filesystem::path("Saved/Editor/_reload_backup.ka7"));
	CHECK(Scene::Resolve("Content/Scenes/MainMenu") == std::filesystem::path("Content/Scenes/MainMenu.ka7"));
}
