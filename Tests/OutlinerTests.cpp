#include "TestFramework.h"
#include <chrono>
#include <cstdio>
#include "OutlinerInternal.h"
#include "GameFramework/Level.h"
#include "Actors/EmptyActor.h"
#include "Components/GameplayTagComponent.h"

using namespace Krampus;
using namespace Krampus::Outliner;

namespace
{
	struct TestLevel : Level { TestLevel() : Level(nullptr) {} };	// a level without an engine: only its actors are used

	std::vector<std::string> Kinds(const TreeState& _state)	// "S", "F:path", "A:name", "H"
	{
		std::vector<std::string> _out;
		for (const Row& _row : _state.rows)
			switch (_row.kind)
			{
			case RowKind::Scene:	_out.push_back("S"); break;
			case RowKind::Folder:	_out.push_back("F:" + _row.folder); break;
			case RowKind::Actor:	_out.push_back("A:" + _row.actor->GetName() + "@" + std::to_string(_row.depth)); break;
			case RowKind::Hud:		_out.push_back("H"); break;
			case RowKind::Widget:	_out.push_back("W"); break;
			}
		return _out;
	}
}

// Folders come from the level's list and from the actors' editorFolder, with their parents, sorted.
TEST(Outliner_FolderPaths)
{
	TestLevel _level;
	_level.editorFolders = { { "Systems" } };
	Actor* _enemy = _level.SpawnActor<EmptyActor>();
	_enemy->editorFolder = "Gameplay/Enemies";
	CHECK(FolderPaths(_level) == std::vector<std::string>({ "Gameplay", "Gameplay/Enemies", "Systems" }));
	CHECK(FolderExists(_level, "Gameplay") && !FolderExists(_level, "Game"));
	CHECK(IsInFolder("Gameplay/Enemies", "Gameplay") && !IsInFolder("GameplayX", "Gameplay") && IsInFolder("A", ""));
	CHECK(FolderParent("A/B/C") == "A/B" && FolderLeaf("A/B/C") == "C" && FolderParent("A").empty());
	CHECK(!CheckFolderName(_level, "", "Systems").empty());		// taken
	CHECK(!CheckFolderName(_level, "", "a/b").empty());
	CHECK(CheckFolderName(_level, "", "Systems", "Systems").empty());	// its own name
	CHECK(UniqueFolderName(_level, "") == "New Folder");
}

// Rows: folders before actors, a child under its parent (its own folder ignored), closed rows hide what is below.
TEST(Outliner_BuildRows)
{
	TestLevel _level;
	Actor* _player = _level.SpawnActor<EmptyActor>();	_player->SetName("Player");	_player->editorFolder = "Gameplay";
	Actor* _gun = _level.SpawnActor<EmptyActor>();		_gun->SetName("Sword");	_gun->editorFolder = "Elsewhere";
	_player->AddChild(_gun);
	Actor* _ground = _level.SpawnActor<EmptyActor>();	_ground->SetName("Ground");

	TreeState _state;
	BuildRows(_state, _level);
	CHECK(Kinds(_state) == std::vector<std::string>({ "S", "F:Gameplay", "A:Player@2", "A:Sword@3", "A:Ground@1", "H" }));

	_state.closed.insert(_player->GetId());
	BuildRows(_state, _level);
	CHECK(Kinds(_state) == std::vector<std::string>({ "S", "F:Gameplay", "A:Player@2", "A:Ground@1", "H" }));

	_state.closedFolders.insert("Gameplay");
	BuildRows(_state, _level);
	CHECK(Kinds(_state) == std::vector<std::string>({ "S", "F:Gameplay", "A:Ground@1", "H" }));

	View _view;
	_view.query = ParseQuery("sword");	// a search: the match under its parent and folder (dimmed), opened whatever was closed
	BuildRows(_state, _level, _view);
	CHECK(Kinds(_state) == std::vector<std::string>({ "S", "F:Gameplay", "A:Player@2", "A:Sword@3" }));
	CHECK(_state.rows[1].context && _state.rows[2].context && !_state.rows[3].context && _state.matches == 1);
	_view.flat = true;
	BuildRows(_state, _level, _view);
	CHECK(Kinds(_state) == std::vector<std::string>({ "A:Sword@0" }));

	// Sorting only changes the list: Ground before Player at the root once sorted by name, descending reverses.
	View _sorted;
	_sorted.sort = SortKey::Name;
	_level.editorFolders.clear();
	_player->editorFolder.clear();
	BuildRows(_state, _level, _sorted);
	CHECK(Kinds(_state) == std::vector<std::string>({ "S", "A:Ground@1", "A:Player@1", "H" }));
	_sorted.descending = true;
	BuildRows(_state, _level, _sorted);
	CHECK(Kinds(_state) == std::vector<std::string>({ "S", "A:Player@1", "A:Ground@1", "H" }));
	CHECK(_level.GetActorManager().GetActors()[0].get() == _player);	// the level's order is untouched
}

// The search words: keys, "-", quotes, mistakes said; fuzzy names and one typo.
TEST(Outliner_Search)
{
	const Query _query = ParseQuery("enemy -tag:Decoration name:\"Big Rock\" visible:true");
	CHECK(_query.terms.size() == 4 && _query.error.empty());
	CHECK(_query.terms[1].key == "tag" && _query.terms[1].negated && _query.terms[1].value == "Decoration");
	CHECK(_query.terms[2].key == "name" && _query.terms[2].value == "Big Rock");
	CHECK(!ParseQuery("colour:red").error.empty() && ParseQuery("colour:red").terms.empty());
	CHECK(!ParseQuery("visible:maybe").error.empty());

	CHECK(ApproxContains("PlayerActor", "plaier", 1) && !ApproxContains("PlayerActor", "plaierr", 1));
	CHECK(ApproxContains("Ground", "grund", 1));

	TestLevel _level;
	Actor* _player = _level.SpawnActor<EmptyActor>();	_player->SetName("PlayerActor");
	Actor* _enemy = _level.SpawnActor<EmptyActor>();	_enemy->SetName("Goblin");	_enemy->editorFolder = "Enemies";
	_enemy->AddComponent<GameplayTagComponent>();
	Actor* _hat = _level.SpawnActor<EmptyActor>();		_hat->SetName("Hat");
	_player->AddChild(_hat);
	_hat->editorHidden = true;

	const auto _matches = [](const std::string& _text, const Actor* _actor) { View _view; _view.query = ParseQuery(_text); return Matches(_view, *_actor); };
	CHECK(_matches("plyr", _player));					// letters in order
	CHECK(_matches("pleyer", _player));					// a typo
	CHECK(!_matches("plyr", _enemy));
	CHECK(_matches("enemies", _enemy));					// the folder, without a key
	CHECK(_matches("folder:enem", _enemy) && !_matches("folder:enem", _player));
	CHECK(_matches("component:tag", _enemy) && !_matches("component:tag", _player));
	CHECK(_matches("gameplaytag goblin", _enemy));		// every word, each anywhere
	CHECK(!_matches("gameplaytag player", _enemy));
	CHECK(_matches("-component:tag", _player));
	CHECK(_matches("class:EmptyActor", _player));
	CHECK(_matches("parent:player", _hat) && _matches("PlayerActor/Hat", _hat));	// the path
	CHECK(_matches("visible:false", _hat) && !_matches("visible:false", _player));

	View _filtered;
	_filtered.filters.components.insert("GameplayTagComponent");
	CHECK(Matches(_filtered, *_enemy) && !Matches(_filtered, *_player));
	_filtered.filters = Filters();
	_filtered.filters.states = Filter_Child | Filter_Hidden;	// both must hold
	CHECK(Matches(_filtered, *_hat) && !Matches(_filtered, *_player));
	_filtered.filters.classes.insert("SomeOtherClass");
	CHECK(!Matches(_filtered, *_hat));

	const std::vector<bool> _mask = NameHighlight(ParseQuery("ply"), "PlayerActor");
	CHECK(_mask[0] && _mask[1] && !_mask[2] && _mask[3] && !_mask[4]);
	const std::vector<bool> _exact = NameHighlight(ParseQuery("act"), "PlayerActor");
	CHECK(!_exact[5] && _exact[6] && _exact[7] && _exact[8] && !_exact[9]);
}

// Moving and removing folders never deletes an actor: they follow or go up.
TEST(Outliner_MoveAndRemoveFolders)
{
	TestLevel _level;
	_level.editorFolders = { { "A/B", Color(1, 2, 3) }, { "A/B/C" } };
	Actor* _inB = _level.SpawnActor<EmptyActor>();	_inB->editorFolder = "A/B";
	Actor* _inC = _level.SpawnActor<EmptyActor>();	_inC->editorFolder = "A/B/C";

	MoveFolder(_level, "A/B", "X");
	CHECK(_inB->editorFolder == "X" && _inC->editorFolder == "X/C");
	CHECK(FolderColor(_level, "X").r == 1);
	MoveFolder(_level, "X", "X/C/Inside");	// into itself: refused
	CHECK(_inB->editorFolder == "X");

	RemoveFolderKeepContents(_level, "X");
	CHECK(_inB->editorFolder.empty() && _inC->editorFolder == "C");
	CHECK(FolderPaths(_level) == std::vector<std::string>({ "C" }));
	CHECK(_level.GetActorManager().GetActors().size() == 2);

	// An attached actor moved to a folder leaves its parent and keeps its place in the world.
	Actor* _parent = _level.SpawnActor<EmptyActor>();
	_parent->SetPosition(FVector2(10.f, 0.f));
	_inC->SetPosition(FVector2(15.f, 5.f));
	_parent->AddChild(_inC);
	MoveActorToFolder(_inC, "Props");
	CHECK(!_inC->GetParent() && _inC->editorFolder == "Props");
	CHECK(_inC->GetPosition().x == 15.f && _inC->GetPosition().y == 5.f);
	CHECK(ActorsInFolder(_level, "Props", false).size() == 1);
}

// The eye and lock of a folder reach its actors (and subfolders, and children) without touching their own flags.
TEST(Outliner_FolderEyeAndLock)
{
	TestLevel _level;
	Actor* _goblin = _level.SpawnActor<EmptyActor>();	_goblin->editorFolder = "Enemies/Small";
	Actor* _sword = _level.SpawnActor<EmptyActor>();	_goblin->AddChild(_sword);
	Actor* _tree = _level.SpawnActor<EmptyActor>();		_tree->editorFolder = "Props";
	_goblin->editorHidden = true;	// its own eye, closed before the folder's

	FindFolder(_level, "Enemies", true)->hidden = true;
	FindFolder(_level, "Props", true)->locked = true;
	ApplyFolderStates(_level);
	CHECK(FolderHidden(_level, "Enemies/Small") && !FolderHidden(_level, "Props"));
	CHECK(_goblin->IsHiddenInEditor() && _sword->IsHiddenInEditor() && !_tree->IsHiddenInEditor());
	CHECK(_tree->IsLockedInEditor() && !_goblin->IsLockedInEditor());
	CHECK(!_sword->editorFolderHidden);	// a child follows its parent, it is not marked itself

	FindFolder(_level, "Enemies", false)->hidden = false;
	ApplyFolderStates(_level);
	CHECK(_goblin->editorHidden && _goblin->IsHiddenInEditor());	// its own eye came back as it was
	_goblin->editorHidden = false;
	CHECK(!_goblin->IsHiddenInEditor() && !_sword->IsHiddenInEditor());
	CHECK(FindFolder(_level, "Nowhere", false) == nullptr);
}

// Selection groups: members in the level's order, deleted actors skipped; names made unique.
TEST(Outliner_SelectionGroups)
{
	TestLevel _level;
	Actor* _a = _level.SpawnActor<EmptyActor>();
	Actor* _b = _level.SpawnActor<EmptyActor>();
	_level.selectionGroups = { { "Group", { _b->GetId(), _a->GetId(), 999999 } } };
	CHECK(GroupMembers(_level, _level.selectionGroups[0]) == std::vector<Actor*>({ _a, _b }));
	_b->Destroy();
	CHECK(GroupMembers(_level, _level.selectionGroups[0]) == std::vector<Actor*>({ _a }));
	CHECK(UniqueGroupName(_level, "Enemies") == "Enemies");
	CHECK(UniqueGroupName(_level, "Group") == "Group 2");
	_level.selectionGroups.push_back({ "Group 2", {} });
	CHECK(UniqueGroupName(_level, "Group") == "Group 3");
}

// What the Outliner remembers of a scene: written, read back the same; unknown lines and bad values skipped.
TEST(Outliner_ViewMemory)
{
	TreeState _tree;
	_tree.closed = { 0x1234, 0xABCDEF0123456789ull };
	_tree.closedFolders = { "Gameplay", "Gameplay/Enemies" };
	_tree.hudClosed = true;
	std::string _search = "class:Enemy goblin";
	View _view;
	_view.sort = SortKey::Name;
	_view.descending = true;
	_view.filters.classes = { "EmptyActor" };
	_view.filters.components = { "PhysicsComponent" };
	_view.filters.states = 5;
	const std::string _text = WriteViewMemory(ViewMemory{ &_tree, &_search, &_view, 240.f });
	CHECK(WriteViewMemory(ViewMemory{ &_tree, &_search, &_view, 240.f }) == _text);	// same state, same file

	TreeState _readTree;
	_readTree.closed = { 99 };	// replaced, not added to
	std::string _readSearch = "old";
	View _readView;
	_readView.flat = true;
	ViewMemory _memory{ &_readTree, &_readSearch, &_readView };
	ReadViewMemory(_text + "future-key something\nclosed nothex\nsort 999\n", _memory);
	CHECK(_readTree.closed == _tree.closed && _readTree.closedFolders == _tree.closedFolders);
	CHECK(_readTree.hudClosed && !_readTree.sceneClosed);
	CHECK(_readSearch == _search && !_readView.query.Empty());
	CHECK(_readView.sort == SortKey::Name && _readView.descending && !_readView.flat);
	CHECK(_readView.filters.classes == _view.filters.classes && _readView.filters.components == _view.filters.components && _readView.filters.states == 5);
	CHECK(_memory.scroll == 240.f);

	ReadViewMemory("", _memory);	// an empty file: everything open, no search
	CHECK(_readTree.closed.empty() && _readSearch.empty() && _readView.sort == SortKey::Natural && _memory.scroll == 0.f);
}

// The columns show what the actor really has.
TEST(Outliner_ColumnText)
{
	TestLevel _level;
	Actor* _plain = _level.SpawnActor<EmptyActor>();
	Actor* _enemy = _level.SpawnActor<EmptyActor>();
	GameplayTagComponent* _tags = _enemy->AddComponent<GameplayTagComponent>();
	_tags->AddTag(GameplayTag::Request("Team.Red"));
	_tags->AddTag(GameplayTag::Request("Enemy"));
	CHECK(ColumnText(*_plain, Column::Class) == "EmptyActor");
	CHECK(ColumnText(*_plain, Column::Components).empty() && ColumnText(*_plain, Column::Tags).empty() && ColumnText(*_plain, Column::Network).empty());
	CHECK(ColumnText(*_enemy, Column::Components) == "1: GameplayTagComponent");
	CHECK(ColumnText(*_enemy, Column::Tags) == "Enemy, Team.Red");	// the container keeps them sorted by name
	CHECK(ColumnText(*_plain, Column::Active) == "On");
	_plain->SetActive(false);
	CHECK(ColumnText(*_plain, Column::Active) == "Off");
}

// The cost of one frame's list on a big scene (printed, so a slowdown shows): 10 000 actors in 100 folders, some attached.
TEST(Outliner_BigScene)
{
	TestLevel _level;
	std::vector<Actor*> _actors;
	for (int _i = 0; _i < 10000; ++_i)
	{
		Actor* _actor = _level.SpawnActor<EmptyActor>();
		_actor->SetName("Actor_" + std::to_string(_i));
		if (_i % 10 == 0 || _actors.empty()) _actor->editorFolder = "Zone" + std::to_string(_i % 100) + "/Props";
		else _actors[_i - 1 - (_i - 1) % 10]->AddChild(_actor);	// nine children under every tenth actor
		_actors.push_back(_actor);
	}
	TreeState _tree;
	const auto _time = [&](const View& _view)
		{
			const auto _start = std::chrono::steady_clock::now();
			BuildRows(_tree, _level, _view);
			ApplyFolderStates(_level);
			return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - _start).count();
		};
	const double _plain = _time(View());
	CHECK(_tree.rows.size() > 10000);	// scene + folders + actors + HUD
	View _search;
	_search.query = ParseQuery("actor_99");
	const double _searching = _time(_search);
	const int _found = _tree.matches;
	CHECK(_found >= 111);	// at least Actor_99, Actor_990..999, Actor_9900..9999 (the fuzzy search may add more)
	const double _cached = _time(_search);	// the next frame: answers kept
	CHECK(_tree.matches == _found);
	_actors[5]->SetName("actor_99_renamed");	// a change is seen at once: the same answer as without any kept answer
	_actors[990]->SetName("Nothing");
	_time(_search);
	TreeState _fresh;
	BuildRows(_fresh, _level, _search);
	CHECK(_tree.matches == _fresh.matches && _tree.rows.size() == _fresh.rows.size());
	CHECK(Matches(_search, *_actors[5]) && !Matches(_search, *_actors[990]));
	std::printf("    Outliner, 10000 actors: list %.1f ms, first search frame %.1f ms, next frames %.1f ms\n", _plain, _searching, _cached);
	CHECK(_plain < 500.0 && _searching < 1000.0 && _cached < _searching);	// a Debug build on a slow machine stays far below
}

// Batch Rename names: same inputs, same names; tokens, find / replace, prefix, suffix, case.
TEST(Outliner_BatchName)
{
	BatchRename _options;
	_options.pattern = "Enemy_{index:03}";
	CHECK(BatchName(_options, "Goblin", "EmptyActor", 0) == "Enemy_001");
	CHECK(BatchName(_options, "Goblin", "EmptyActor", 2) == "Enemy_003");
	_options.start = 10;
	_options.step = 5;
	CHECK(BatchName(_options, "Goblin", "EmptyActor", 1) == "Enemy_015");

	BatchRename _edit;
	_edit.find = "old";
	CHECK(BatchName(_edit, "OldTreeOLD", "", 0) == "Tree");			// removed, case ignored
	_edit.matchCase = true;
	CHECK(BatchName(_edit, "OldTreeold", "", 0) == "OldTree");
	_edit.replace = "new";
	_edit.prefix = "P_";
	_edit.suffix = "_S";
	_edit.pattern = "{class}-{name}-{foo}";								// {foo} is not a token: kept
	CHECK(BatchName(_edit, "old", "Rock", 0) == "P_Rock-new-{foo}_S");
	_edit.casing = BatchRename::Case::Upper;
	CHECK(BatchName(_edit, "old", "Rock", 0) == "P_ROCK-NEW-{FOO}_S");
}

// A rename points the event list calls that named the old name at the new one, unless that name was shared.
TEST(Outliner_RenameKeepsEventLists)
{
	TestLevel _level;
	Actor* _door = _level.SpawnActor<EmptyActor>();		_door->SetName("Door");
	Actor* _twinA = _level.SpawnActor<EmptyActor>();	_twinA->SetName("Twin");
	Actor* _twinB = _level.SpawnActor<EmptyActor>();	_twinB->SetName("Twin");
	Actor* _switch = _level.SpawnActor<EmptyActor>();	_switch->SetName("Switch");
	GameplayTagComponent* _tags = _switch->AddComponent<GameplayTagComponent>();
	_tags->onTagAddedCalls.calls = { { "A:Door", "", "Open" }, { "A:Twin", "", "Open" }, { "A:Other", "", "Open" } };

	const RenameResult _result = RenameObjects(_level, { { _door, nullptr, "MainDoor" }, { _twinA, nullptr, "TwinA" } });
	CHECK(_result.renamed == 2 && _result.retargeted == 1 && _result.ambiguous == 1);
	CHECK(_door->GetName() == "MainDoor" && _twinA->GetName() == "TwinA");
	CHECK(_tags->onTagAddedCalls.calls[0].target == "A:MainDoor");
	CHECK(_tags->onTagAddedCalls.calls[1].target == "A:Twin");		// shared: left alone (it now means the other Twin)
	CHECK(_tags->onTagAddedCalls.calls[2].target == "A:Other");
}
