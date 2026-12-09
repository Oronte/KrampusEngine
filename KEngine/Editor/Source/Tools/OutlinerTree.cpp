#include "OutlinerInternal.h"
#include "Actors/Actor.h"
#include "UI/Widgets/Widget.h"
#include <set>
#include <sstream>
#include <charconv>
#include <format>

using namespace Krampus;

namespace
{
	using namespace Krampus::Outliner;

	template <typename T>
	bool Less(const View& _view, const T* _a, const T* _b)
	{
		switch (_view.sort)
		{
		case SortKey::Name:
		{
			const std::string _x = _a->GetName(), _y = _b->GetName();
			return std::lexicographical_compare(_x.begin(), _x.end(), _y.begin(), _y.end(),
				[](const char _l, const char _r) { return std::tolower(static_cast<unsigned char>(_l)) < std::tolower(static_cast<unsigned char>(_r)); });
		}
		case SortKey::Class:		return std::string_view(_a->ClassName()) < std::string_view(_b->ClassName());
		case SortKey::Components:	return _a->GetComponents().size() < _b->GetComponents().size();
		case SortKey::Active:		return _a->IsActive() > _b->IsActive();	// active first
		default:					return false;
		}
	}

	/// <summary>Sorts siblings for the list only: the level, its update and draw order are not touched. Equal ones keep their order.</summary>
	template <typename T>
	void SortSiblings(const View& _view, std::vector<T*>& _objects)
	{
		if (_view.sort != SortKey::Natural)
			std::stable_sort(_objects.begin(), _objects.end(), [&_view](const T* _a, const T* _b) { return Less(_view, _a, _b); });
		if (_view.descending) std::reverse(_objects.begin(), _objects.end());
	}

	// One frame of BuildRows: what each folder holds, and with a search what is shown.
	struct Builder
	{
		TreeState&														state;
		const View&														view;
		bool															filtering	= false;
		std::unordered_set<const Actor*>								matched, shown;			// filtering: the matches, and them with their parents
		std::unordered_set<const Widget*>								matchedWidgets, shownWidgets;
		std::unordered_map<std::string, std::vector<std::string>>		subfolders;		// parent path -> its folders, sorted
		std::unordered_map<std::string, std::vector<Actor*>>			actorsIn;		// folder path -> its actors without a parent

		bool Closed(const std::uint64_t& _id) const { return (filtering ? state.closedFiltered : state.closed).contains(_id); }
		bool FolderClosed(const std::string& _path) const { return (filtering ? state.closedFoldersFiltered : state.closedFolders).contains(_path); }

		bool FolderHasChildren(const std::string& _path) const
		{
			const auto _sub = subfolders.find(_path);
			const auto _actors = actorsIn.find(_path);
			return (_sub != subfolders.end() && !_sub->second.empty()) || (_actors != actorsIn.end() && !_actors->second.empty());
		}

		template <typename T>
		std::vector<T*> Children(const T* _object, const std::unordered_set<const T*>& _shown) const
		{
			std::vector<T*> _children;
			for (T* _child : _object->GetChildren())
				if (!_child->IsPendingDestroy() && (!filtering || _shown.contains(_child))) _children.push_back(_child);
			SortSiblings(view, _children);
			return _children;
		}

		void EmitActor(Actor* _actor, const int& _depth)
		{
			const std::vector<Actor*> _children = Children(_actor, shown);
			Row& _row = state.rows.emplace_back();
			_row.kind = RowKind::Actor;
			_row.depth = _depth;
			_row.actor = _actor;
			_row.context = filtering && !matched.contains(_actor);
			_row.hasChildren = !_children.empty();
			_row.open = _row.hasChildren && !Closed(_actor->GetId());
			if (!_row.open) return;	// _row is not used after this: the vector may grow below
			for (Actor* _child : _children) EmitActor(_child, _depth + 1);
		}

		void EmitFolderContents(const std::string& _path, const int& _depth)
		{
			if (const auto _sub = subfolders.find(_path); _sub != subfolders.end())
				for (const std::string& _folder : _sub->second)
				{
					Row& _row = state.rows.emplace_back();
					_row.kind = RowKind::Folder;
					_row.depth = _depth;
					_row.folder = _folder;
					_row.context = filtering;
					_row.hasChildren = FolderHasChildren(_folder);
					_row.open = _row.hasChildren && !FolderClosed(_folder);
					if (_row.open) EmitFolderContents(_folder, _depth + 1);
				}
			if (const auto _actors = actorsIn.find(_path); _actors != actorsIn.end())
				for (Actor* _actor : _actors->second) EmitActor(_actor, _depth);
		}

		void EmitWidget(Widget* _widget, const int& _depth)
		{
			const std::vector<Widget*> _children = Children(_widget, shownWidgets);
			Row& _row = state.rows.emplace_back();
			_row.kind = RowKind::Widget;
			_row.depth = _depth;
			_row.widget = _widget;
			_row.context = filtering && !matchedWidgets.contains(_widget);
			_row.hasChildren = !_children.empty();
			_row.open = _row.hasChildren && !Closed(_widget->GetId());
			if (!_row.open) return;
			for (Widget* _child : _children) EmitWidget(_child, _depth + 1);
		}
	};
}

void Outliner::BuildRows(TreeState& _state, Level& _level, const View& _view)
{
	_state.rows.clear();
	_state.matches = 0;
	const auto& _actors = _level.GetActorManager().GetActors();
	const auto& _widgets = _level.GetHUD().GetWidgets();

	Builder _builder{ _state, _view, _view.Filtering() };
	if (_builder.filtering)
	{
		if (const std::string _key = ViewKey(_view); _key != _state.matchView || _state.matchCache.size() > 2 * (_actors.size() + _widgets.size()) + 64)
		{
			_state.matchCache.clear();	// another search, or many objects gone
			_state.matchView = _key;
		}
		const auto Matches = [&_state, &_view](const auto& _object, const std::uint64_t& _id)
			{
				const std::size_t _signature = MatchSignature(_view, _object);
				auto [_entry, _new] = _state.matchCache.try_emplace(_id, _signature, false);
				if (_new || _entry->second.first != _signature) _entry->second = { _signature, Outliner::Matches(_view, _object) };
				return _entry->second.second;
			};
		for (const std::unique_ptr<Actor>& _actor : _actors)
			if (!_actor->IsPendingDestroy() && Matches(*_actor, _actor->GetId()))
			{
				_builder.matched.insert(_actor.get());
				for (const Actor* _shown = _actor.get(); _shown && _builder.shown.insert(_shown).second; _shown = _shown->GetParent()) {}	// stops at a parent known
			}
		for (const std::unique_ptr<Widget>& _widget : _widgets)
			if (!_widget->IsPendingDestroy() && Matches(*_widget, _widget->GetId() | (1ull << 63)))
			{
				_builder.matchedWidgets.insert(_widget.get());
				for (const Widget* _shown = _widget.get(); _shown && _builder.shownWidgets.insert(_shown).second; _shown = _shown->GetParent()) {}
			}
		_state.matches = static_cast<int>(_builder.matched.size() + _builder.matchedWidgets.size());

		if (_view.flat)	// the matches one under the other, in the order of the level (or the sort)
		{
			std::vector<Actor*> _list;
			for (const std::unique_ptr<Actor>& _actor : _actors)
				if (_builder.matched.contains(_actor.get())) _list.push_back(_actor.get());
			SortSiblings(_view, _list);
			for (Actor* _actor : _list) { Row& _row = _state.rows.emplace_back(); _row.kind = RowKind::Actor; _row.actor = _actor; }
			std::vector<Widget*> _widgetList;
			for (const std::unique_ptr<Widget>& _widget : _widgets)
				if (_builder.matchedWidgets.contains(_widget.get())) _widgetList.push_back(_widget.get());
			SortSiblings(_view, _widgetList);
			for (Widget* _widget : _widgetList) { Row& _row = _state.rows.emplace_back(); _row.kind = RowKind::Widget; _row.widget = _widget; }
			return;
		}
	}

	if (_builder.filtering)	// only the folders that lead to a match
	{
		std::set<std::string> _paths;
		for (const Actor* _actor : _builder.shown)
			if (!_actor->GetParent())
				for (std::string _path = _actor->editorFolder; !_path.empty() && _paths.insert(_path).second; _path = FolderParent(_path)) {}
		for (const std::string& _folder : _paths) _builder.subfolders[FolderParent(_folder)].push_back(_folder);
	}
	else
		for (const std::string& _folder : FolderPaths(_level))
			_builder.subfolders[FolderParent(_folder)].push_back(_folder);	// sorted: FolderPaths is
	for (const std::unique_ptr<Actor>& _actor : _actors)
		if (!_actor->IsPendingDestroy() && !_actor->GetParent() && (!_builder.filtering || _builder.shown.contains(_actor.get())))
			_builder.actorsIn[_actor->editorFolder].push_back(_actor.get());
	for (auto& [_folder, _list] : _builder.actorsIn) SortSiblings(_view, _list);

	Row& _scene = _state.rows.emplace_back();
	_scene.kind = RowKind::Scene;
	_scene.hasChildren = _builder.FolderHasChildren("");
	_scene.open = !_state.sceneClosed || _builder.filtering;
	if (_scene.open) _builder.EmitFolderContents("", 1);

	std::vector<Widget*> _roots;
	for (const std::unique_ptr<Widget>& _widget : _widgets)
		if (!_widget->IsPendingDestroy() && !_widget->GetParent() && (!_builder.filtering || _builder.shownWidgets.contains(_widget.get()))) _roots.push_back(_widget.get());
	if (_builder.filtering && _roots.empty()) return;	// no widget matches: no HUD row
	SortSiblings(_view, _roots);
	Row& _hud = _state.rows.emplace_back();
	_hud.kind = RowKind::Hud;
	_hud.hasChildren = !_roots.empty();
	_hud.open = !_state.hudClosed || _builder.filtering;
	if (_hud.open)
		for (Widget* _widget : _roots) _builder.EmitWidget(_widget, 1);
}

// ---- Folders

std::string Outliner::FolderParent(const std::string& _path)
{
	const size_t _slash = _path.rfind('/');
	return _slash == std::string::npos ? std::string() : _path.substr(0, _slash);
}

std::string Outliner::FolderLeaf(const std::string& _path)
{
	const size_t _slash = _path.rfind('/');
	return _slash == std::string::npos ? _path : _path.substr(_slash + 1);
}

std::vector<std::string> Outliner::FolderPaths(const Level& _level)
{
	std::set<std::string> _paths;
	const auto _add = [&](std::string _path)
	{
		for (; !_path.empty() && _paths.insert(_path).second; _path = FolderParent(_path)) {}	// the parents too (stops at one known)
	};
	for (const Level::EditorFolder& _folder : _level.editorFolders) _add(_folder.path);
	for (const std::unique_ptr<Actor>& _actor : const_cast<Level&>(_level).GetActorManager().GetActors())
		if (!_actor->GetParent() && !_actor->editorFolder.empty()) _add(_actor->editorFolder);
	return { _paths.begin(), _paths.end() };
}

bool Outliner::FolderExists(const Level& _level, const std::string& _path)
{
	if (_path.empty()) return true;	// the scene root
	const std::vector<std::string> _paths = FolderPaths(_level);
	return std::binary_search(_paths.begin(), _paths.end(), _path);
}

bool Outliner::IsInFolder(const std::string& _path, const std::string& _folder)
{
	if (_folder.empty()) return true;
	return _path == _folder || (_path.size() > _folder.size() && _path.compare(0, _folder.size(), _folder) == 0 && _path[_folder.size()] == '/');
}

std::string Outliner::CheckFolderName(const Level& _level, const std::string& _parent, const std::string& _name, const std::string& _current)
{
	if (_name.empty() || _name.find_first_not_of(' ') == std::string::npos) return "A folder needs a name";
	if (_name.find('/') != std::string::npos) return "A folder name cannot have a '/'";
	const std::string _path = _parent.empty() ? _name : _parent + "/" + _name;
	if (_path != _current && FolderExists(_level, _path)) return "There is already a folder named " + _name + " here";
	return "";
}

std::string Outliner::UniqueFolderName(const Level& _level, const std::string& _parent)
{
	for (int _i = 1; ; ++_i)
	{
		const std::string _name = _i == 1 ? "New Folder" : "New Folder " + std::to_string(_i);
		if (CheckFolderName(_level, _parent, _name).empty()) return _name;
	}
}

void Outliner::AddFolder(Level& _level, const std::string& _path)
{
	if (_path.empty()) return;
	for (const Level::EditorFolder& _folder : _level.editorFolders)
		if (_folder.path == _path) return;
	_level.editorFolders.push_back({ _path });
}

void Outliner::MoveFolder(Level& _level, const std::string& _from, const std::string& _to)
{
	if (_from.empty() || _from == _to || IsInFolder(_to, _from)) return;	// not into itself
	const auto _moved = [&](const std::string& _path) { return _to + _path.substr(_from.size()); };
	for (Level::EditorFolder& _folder : _level.editorFolders)
		if (IsInFolder(_folder.path, _from)) _folder.path = _moved(_folder.path);
	for (const std::unique_ptr<Actor>& _actor : _level.GetActorManager().GetActors())
		if (IsInFolder(_actor->editorFolder, _from)) _actor->editorFolder = _moved(_actor->editorFolder);
	AddFolder(_level, _to);	// it stays even when empty
}

void Outliner::RemoveFolderKeepContents(Level& _level, const std::string& _path)
{
	if (_path.empty()) return;
	const std::string _parent = FolderParent(_path);
	const auto _lifted = [&](const std::string& _inside)	// "A/B/C" without "B" (_path = "A/B") is "A/C"
	{
		const std::string _rest = _inside.size() > _path.size() ? _inside.substr(_path.size() + 1) : std::string();
		if (_rest.empty()) return _parent;
		return _parent.empty() ? _rest : _parent + "/" + _rest;
	};
	std::erase_if(_level.editorFolders, [&](const Level::EditorFolder& _folder) { return _folder.path == _path; });
	for (Level::EditorFolder& _folder : _level.editorFolders)
		if (IsInFolder(_folder.path, _path)) _folder.path = _lifted(_folder.path);
	for (const std::unique_ptr<Actor>& _actor : _level.GetActorManager().GetActors())
		if (IsInFolder(_actor->editorFolder, _path)) _actor->editorFolder = _lifted(_actor->editorFolder);
	// Two folders may now have the same path (a subfolder named like a folder of the parent): they merge, the first color stays.
	std::unordered_set<std::string> _seen;
	std::erase_if(_level.editorFolders, [&](const Level::EditorFolder& _folder) { return !_seen.insert(_folder.path).second; });
}

std::vector<Actor*> Outliner::ActorsInFolder(Level& _level, const std::string& _path, const bool& _recursive)
{
	std::vector<Actor*> _found;
	for (const std::unique_ptr<Actor>& _actor : _level.GetActorManager().GetActors())
		if (!_actor->IsPendingDestroy() && !_actor->GetParent() && (_recursive ? IsInFolder(_actor->editorFolder, _path) : _actor->editorFolder == _path))
			_found.push_back(_actor.get());
	return _found;
}

void Outliner::MoveActorToFolder(Actor* _actor, const std::string& _folder)
{
	if (Actor* _parent = _actor->GetParent()) _parent->RemoveChild(_actor);	// keeps its world transform
	_actor->editorFolder = _folder;
}

Color Outliner::FolderColor(const Level& _level, const std::string& _path)
{
	for (const Level::EditorFolder& _folder : _level.editorFolders)
		if (_folder.path == _path) return _folder.color;
	return Color::Transparent();
}

void Outliner::SetFolderColor(Level& _level, const std::string& _path, const Color& _color)
{
	AddFolder(_level, _path);
	for (Level::EditorFolder& _folder : _level.editorFolders)
		if (_folder.path == _path) _folder.color = _color;
}

Level::EditorFolder* Outliner::FindFolder(Level& _level, const std::string& _path, const bool& _create)
{
	if (_path.empty()) return nullptr;
	for (Level::EditorFolder& _folder : _level.editorFolders)
		if (_folder.path == _path) return &_folder;
	if (!_create) return nullptr;
	return &_level.editorFolders.emplace_back(Level::EditorFolder{ _path });
}

namespace
{
	bool AnyFolderUp(const Level& _level, std::string _path, Bool Level::EditorFolder::* _flag)
	{
		for (; !_path.empty(); _path = Outliner::FolderParent(_path))
			for (const Level::EditorFolder& _folder : _level.editorFolders)
				if (_folder.path == _path && _folder.*_flag) return true;
		return false;
	}
}

bool Outliner::FolderHidden(const Level& _level, const std::string& _path) { return AnyFolderUp(_level, _path, &Level::EditorFolder::hidden); }
bool Outliner::FolderLocked(const Level& _level, const std::string& _path) { return AnyFolderUp(_level, _path, &Level::EditorFolder::locked); }

void Outliner::ApplyFolderStates(Level& _level)
{
	// The folders with a closed eye or a lock: usually none, then it is one pass that clears the flags.
	std::vector<std::string> _hidden, _locked;
	for (const Level::EditorFolder& _folder : _level.editorFolders)
	{
		if (_folder.hidden) _hidden.push_back(_folder.path);
		if (_folder.locked) _locked.push_back(_folder.path);
	}
	const auto _inAny = [](const std::string& _path, const std::vector<std::string>& _folders)
		{
			return std::any_of(_folders.begin(), _folders.end(), [&_path](const std::string& _folder) { return IsInFolder(_path, _folder); });
		};
	for (const std::unique_ptr<Actor>& _actor : _level.GetActorManager().GetActors())
	{
		const bool _root = !_actor->GetParent() && !_actor->editorFolder.empty();	// children follow their parent through IsHiddenInEditor
		_actor->editorFolderHidden = _root && !_hidden.empty() && _inAny(_actor->editorFolder, _hidden);
		_actor->editorFolderLocked = _root && !_locked.empty() && _inAny(_actor->editorFolder, _locked);
	}
}

std::vector<Actor*> Outliner::GroupMembers(Level& _level, const Level::SelectionGroup& _group)
{
	const std::unordered_set<std::uint64_t> _ids(_group.ids.begin(), _group.ids.end());
	std::vector<Actor*> _members;
	for (const std::unique_ptr<Actor>& _actor : _level.GetActorManager().GetActors())	// in the level's order
		if (!_actor->IsPendingDestroy() && _ids.contains(_actor->GetId())) _members.push_back(_actor.get());
	return _members;
}

std::string Outliner::UniqueGroupName(const Level& _level, const std::string& _name)
{
	const auto _taken = [&_level](const std::string& _candidate)
		{
			return std::any_of(_level.selectionGroups.begin(), _level.selectionGroups.end(), [&_candidate](const Level::SelectionGroup& _group) { return _group.name == _candidate; });
		};
	if (!_taken(_name)) return _name;
	for (int _n = 2;; ++_n)
		if (std::string _candidate = _name + " " + std::to_string(_n); !_taken(_candidate)) return _candidate;
}

std::string Outliner::WriteViewMemory(const ViewMemory& _memory)
{
	std::string _text = "# World Outliner state of one scene (editor only, safe to delete)\n";
	const auto _line = [&_text](const std::string& _key, const std::string& _value) { _text += _key + " " + _value + "\n"; };
	const TreeState& _tree = *_memory.tree;
	if (_tree.sceneClosed) _line("scene", "closed");
	if (_tree.hudClosed) _line("hud", "closed");
	std::vector<std::uint64_t> _closed(_tree.closed.begin(), _tree.closed.end());
	std::sort(_closed.begin(), _closed.end());	// same state, same file
	for (const std::uint64_t _id : _closed) _line("closed", std::format("{:016x}", _id));
	for (const std::string& _path : std::set<std::string>(_tree.closedFolders.begin(), _tree.closedFolders.end())) _line("folder", _path);
	if (!_memory.search->empty()) _line("search", *_memory.search);
	const View& _view = *_memory.view;
	if (_view.sort != SortKey::Natural) _line("sort", std::to_string(static_cast<int>(_view.sort)));
	if (_view.descending) _line("descending", "1");
	if (_view.flat) _line("flat", "1");
	for (const std::string& _class : _view.filters.classes) _line("class", _class);
	for (const std::string& _component : _view.filters.components) _line("component", _component);
	for (const GameplayTag& _tag : _view.filters.tags) _line("tag", _tag.GetName());
	if (_view.filters.states != 0) _line("states", std::to_string(_view.filters.states));
	if (_memory.scroll > 0.f) _line("scroll", std::to_string(_memory.scroll));
	return _text;
}

void Outliner::ReadViewMemory(const std::string& _text, ViewMemory& _memory)
{
	TreeState& _tree = *_memory.tree;
	View& _view = *_memory.view;
	_tree.closed.clear();
	_tree.closedFolders.clear();
	_tree.sceneClosed = _tree.hudClosed = false;
	*_memory.search = "";
	_view.filters = Filters();
	_view.sort = SortKey::Natural;
	_view.descending = _view.flat = false;
	_memory.scroll = 0.f;

	std::istringstream _lines(_text);
	std::string _line;
	while (std::getline(_lines, _line))
	{
		if (!_line.empty() && _line.back() == '\r') _line.pop_back();
		const size_t _space = _line.find(' ');
		if (_line.empty() || _line[0] == '#' || _space == std::string::npos) continue;
		const std::string _key = _line.substr(0, _space), _value = _line.substr(_space + 1);
		const auto _number = [&_value](const int& _base) -> std::uint64_t
			{
				std::uint64_t _result = 0;
				std::from_chars(_value.data(), _value.data() + _value.size(), _result, _base);
				return _result;
			};
		if (_key == "scene") _tree.sceneClosed = true;
		else if (_key == "hud") _tree.hudClosed = true;
		else if (_key == "closed") { if (const std::uint64_t _id = _number(16); _id != 0) _tree.closed.insert(_id); }
		else if (_key == "folder") _tree.closedFolders.insert(_value);
		else if (_key == "search") *_memory.search = _value;
		else if (_key == "sort") { if (const std::uint64_t _sort = _number(10); _sort <= static_cast<int>(SortKey::Active)) _view.sort = static_cast<SortKey>(_sort); }
		else if (_key == "descending") _view.descending = true;
		else if (_key == "flat") _view.flat = true;
		else if (_key == "class") _view.filters.classes.insert(_value);
		else if (_key == "component") _view.filters.components.insert(_value);
		else if (_key == "tag") { if (const GameplayTag _tag = GameplayTag::Request(_value); !_tag.IsNone()) _view.filters.tags.push_back(_tag); }
		else if (_key == "states") _view.filters.states = static_cast<std::uint32_t>(_number(10));
		else if (_key == "scroll") _memory.scroll = std::max(0.f, std::strtof(_value.c_str(), nullptr));
	}
	_view.query = ParseQuery(*_memory.search);
}
