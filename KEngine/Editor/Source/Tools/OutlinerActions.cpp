#include "OutlinerPanel.h"
#include "EditorAssets.h"
#include "EditorNotifications.h"
#include "EditorTheme.h"
#include "Reflection/Reflection.h"
#include "Actors/Actor.h"
#include "UI/Widgets/Widget.h"
#include "UI/Widgets/WidgetComponents/WidgetComponent.h"

// The undoable changes of the World Outliner and its drag and drop: a drop says what it will do in a tooltip before the button is
// released, and changes nothing until then.

using namespace Krampus;
using namespace Krampus::Outliner;

namespace
{
	constexpr const char*	DRAG_ACTOR	= "KRAMPUS_ACTOR";		// Actor* (the Inspector's actor fields take it too)
	constexpr const char*	DRAG_WIDGET	= "KRAMPUS_WIDGET";		// Widget*
	constexpr const char*	DRAG_FOLDER	= "KRAMPUS_FOLDER";		// the folder path, with its '\0'

	std::string JoinFolder(const std::string& _parent, const std::string& _name) { return _parent.empty() ? _name : _parent + "/" + _name; }
	std::string FolderLabel(const std::string& _folder) { return _folder.empty() ? std::string("the scene root") : FolderLeaf(_folder); }

	template <typename T>
	bool IsAbove(const T* _above, const T* _object)	// _above is _object or one of its parents
	{
		for (const T* _current = _object; _current; _current = _current->GetParent())
			if (_current == _above) return true;
		return false;
	}

	// The open / closed and selected states follow a folder that moves.
	void FolderMoved(const std::string& _from, const std::string& _to)
	{
		std::unordered_set<std::string> _closed;
		for (const std::string& _path : panel.tree.closedFolders)
			_closed.insert(IsInFolder(_path, _from) ? _to + _path.substr(_from.size()) : _path);
		panel.tree.closedFolders = std::move(_closed);
		if (IsInFolder(panel.selectedFolder, _from) && !panel.selectedFolder.empty()) panel.selectedFolder = _to + panel.selectedFolder.substr(_from.size());
	}

	// What dropping something on a target would do: shown while the mouse is over it, applied on release.
	struct Drop
	{
		std::string					text;					// "Attach A to B", or why it cannot
		bool						ok		= false;
		std::function<void()>		apply;
	};

	/// <returns>What a drag of _dragged carries: the selected actors without a selected parent (their children follow them) when
	/// _dragged is selected, else _dragged alone.</returns>
	std::vector<Actor*> DraggedActors(EditorContext& _context, Actor* _dragged)
	{
		if (!_context.IsSelected(_dragged)) return { _dragged };
		std::vector<Actor*> _roots = _context.SelectedRoots();
		if (std::find(_roots.begin(), _roots.end(), _dragged) == _roots.end()) return { _dragged };
		return _roots;
	}

	std::string Count(const std::vector<Actor*>& _actors)
	{
		return _actors.size() == 1 ? _actors.front()->GetName() : std::to_string(_actors.size()) + " actors";
	}

	Drop DropActors(EditorContext& _context, const std::vector<Actor*>& _dragged, const Row* _target)
	{
		Drop _drop;
		for (Actor* _moved : _dragged)
			if (_moved->IsLockedInEditor())
			{
				_drop.text = _moved->GetName() + " is locked: unlock it to move it (the menus and the Inspector still can)";
				return _drop;
			}
		if (_target && _target->kind == RowKind::Actor)
		{
			Actor* _parent = _target->actor;
			for (Actor* _moved : _dragged)
				if (IsAbove<Actor>(_moved, _parent))
				{
					_drop.text = "Cannot attach " + _moved->GetName() + " to " + (_moved == _parent ? std::string("itself") : "its own child " + _parent->GetName());
					return _drop;
				}
			std::vector<Actor*> _moving;
			for (Actor* _moved : _dragged)
				if (_moved->GetParent() != _parent) _moving.push_back(_moved);
			if (_moving.empty()) { _drop.text = Count(_dragged) + (_dragged.size() == 1 ? " is" : " are") + " already attached to " + _parent->GetName(); return _drop; }

			// Keeps its place in the world, or (Alt held, or the other way with the keepLocalOffset preference) its local offset.
			const bool _keepLocal = ImGui::GetIO().KeyAlt != Prefs().keepLocalOffset;
			const std::string _text = "Attach " + Count(_moving) + " to " + _parent->GetName();
			_drop.ok = true;
			_drop.text = _text + (_keepLocal ? " (keeps the local offset: it moves; Alt: keep its place)" : " (keeps its place in the world; Alt: keep the local offset)");
			_drop.apply = [&_context, _moving, _parent, _keepLocal, _text]()
				{
					_context.history.Record(_context, _text);
					for (Actor* _moved : _moving)
					{
						const Transform _local = _moved->GetLocalTransform();
						_parent->AddChild(_moved);							// keeps the world transform
						if (_keepLocal) _moved->SetLocalTransform(_local);	// the offset it had from its old parent (or the world)
						_moved->editorFolder.clear();						// a child is listed under its parent, not in a folder
					}
					panel.tree.closed.erase(_parent->GetId());				// shows where they went
					for (Actor* _moved : _moving) Flash("a" + std::to_string(_moved->GetId()));
					LOG(VerbosityType::Log, "Outliner: " + _text + (_keepLocal ? " (local offsets kept)" : ""));
				};
			return _drop;
		}

		if (_target && (_target->kind == RowKind::Hud || _target->kind == RowKind::Widget)) { _drop.text = "An actor cannot go in the HUD (only widgets)"; return _drop; }

		// A folder, the scene row or the empty area: the actors go to that folder (attached ones are detached, they keep their place).
		const std::string _folder = _target && _target->kind == RowKind::Folder ? _target->folder : std::string();
		std::vector<Actor*> _moving;
		int _detached = 0;
		for (Actor* _moved : _dragged)
			if (_moved->GetParent() || _moved->editorFolder != _folder)
			{
				_moving.push_back(_moved);
				_detached += _moved->GetParent() ? 1 : 0;
			}
		if (_moving.empty()) { _drop.text = Count(_dragged) + (_dragged.size() == 1 ? " is" : " are") + " already in " + FolderLabel(_folder); return _drop; }
		_drop.ok = true;
		if (_moving.size() == 1 && _detached == 1)
			_drop.text = "Detach " + _moving.front()->GetName() + " from " + _moving.front()->GetParent()->GetName() + " and move it to " + FolderLabel(_folder);
		else
			_drop.text = "Move " + Count(_moving) + " to " + FolderLabel(_folder) + (_detached > 0 ? " (" + std::to_string(_detached) + " detached from their parent)" : "");
		_drop.apply = [&_context, _moving, _folder, _text = _drop.text]()
			{
				_context.history.Record(_context, _text);
				for (Actor* _moved : _moving) { MoveActorToFolder(_moved, _folder); Flash("a" + std::to_string(_moved->GetId())); }
				for (std::string _open = _folder; !_open.empty(); _open = FolderParent(_open)) panel.tree.closedFolders.erase(_open);
				LOG(VerbosityType::Log, "Outliner: " + _text);
			};
		return _drop;
	}

	Drop DropWidget(EditorContext& _context, Widget* _moved, const Row* _target)
	{
		Drop _drop;
		const std::string _name = _moved->GetName();
		Widget* _parent = _target && _target->kind == RowKind::Widget ? _target->widget : nullptr;
		if (_target && _target->kind != RowKind::Widget && _target->kind != RowKind::Hud) { _drop.text = "A HUD widget stays in the HUD: drop it on a widget or on the HUD row"; return _drop; }
		if (_parent && IsAbove<Widget>(_moved, _parent)) { _drop.text = "Cannot attach " + _name + " to " + (_moved == _parent ? std::string("itself") : "its own child " + _parent->GetName()); return _drop; }
		if (_moved->GetParent() == _parent) { _drop.text = _parent ? _name + " is already attached to " + _parent->GetName() : _name + " is already at the root of the HUD"; return _drop; }
		_drop.ok = true;
		_drop.text = _parent ? "Attach " + _name + " to " + _parent->GetName() : "Detach " + _name + " from " + _moved->GetParent()->GetName();
		_drop.apply = [&_context, _moved, _parent, _text = _drop.text]()
			{
				_context.history.Record(_context, _text);
				if (Widget* _old = _moved->GetParent()) _old->RemoveChild(_moved);
				if (_parent) _parent->AddChild(_moved);
				Flash("w" + std::to_string(_moved->GetId()));
				LOG(VerbosityType::Log, "Outliner: " + _text);
			};
		return _drop;
	}

	Drop DropFolder(EditorContext& _context, Level& _level, const std::string& _path, const Row* _target)
	{
		Drop _drop;
		if (_target && _target->kind != RowKind::Folder && _target->kind != RowKind::Scene) { _drop.text = "A folder goes in another folder or at the scene root"; return _drop; }
		const std::string _parent = _target && _target->kind == RowKind::Folder ? _target->folder : std::string();
		if (IsInFolder(_parent, _path) && !_parent.empty()) { _drop.text = "Cannot move " + FolderLeaf(_path) + " into itself"; return _drop; }
		if (FolderParent(_path) == _parent) { _drop.text = FolderLeaf(_path) + " is already in " + FolderLabel(_parent); return _drop; }
		if (FolderExists(_level, JoinFolder(_parent, FolderLeaf(_path)))) { _drop.text = FolderLabel(_parent) + " already has a folder named " + FolderLeaf(_path); return _drop; }
		_drop.ok = true;
		_drop.text = "Move folder " + FolderLeaf(_path) + " to " + FolderLabel(_parent);
		_drop.apply = [&_context, &_level, _path, _parent]() { MoveFolderInto(_context, _level, _path, _parent); };
		return _drop;
	}

	Drop DropAsset(EditorContext& _context, const std::filesystem::path& _file, const Row* _target)
	{
		Drop _drop;
		if (_context.playing) { _drop.text = "Stop the game to add actors"; return _drop; }
		if (_target && _target->kind != RowKind::Folder && _target->kind != RowKind::Scene) { _drop.text = "Drop a file on a folder, the scene row or the empty space to make an actor from it"; return _drop; }
		const std::string _folder = _target && _target->kind == RowKind::Folder ? _target->folder : std::string();
		_drop.ok = true;
		_drop.text = "Make an actor from " + _file.filename().string() + " in " + FolderLabel(_folder);
		_drop.apply = [&_context, _file, _folder]()
			{
				if (Actor* _actor = SpawnFromAsset(_context, _file, _context.cameraCenter)) _actor->editorFolder = _folder;	// it recorded the undo step
			};
		return _drop;
	}

	// Says what a drop would do, highlights the target, and applies it on release.
	void HandleTarget(EditorContext& _context, Level& _level, const Row* _target, const ImVec2& _min, const ImVec2& _max)
	{
		const ImGuiPayload* _payload = ImGui::GetDragDropPayload();
		if (!_payload) return;
		Drop _drop;
		if (_payload->IsDataType(DRAG_ACTOR))		_drop = DropActors(_context, DraggedActors(_context, *static_cast<Actor**>(_payload->Data)), _target);
		else if (_payload->IsDataType(DRAG_WIDGET))	_drop = DropWidget(_context, *static_cast<Widget**>(_payload->Data), _target);
		else if (_payload->IsDataType(DRAG_FOLDER))	_drop = DropFolder(_context, _level, static_cast<const char*>(_payload->Data), _target);
		else if (_payload->IsDataType(DRAG_ASSET))	_drop = DropAsset(_context, static_cast<const char*>(_payload->Data), _target);
		else return;

		panel.dropHint = _drop.text;
		panel.dropHintOk = _drop.ok;
		panel.dropHintFrame = ImGui::GetFrameCount();
		if (_payload->IsDataType(DRAG_ASSET)) ImGui::SetTooltip("%s", _drop.text.c_str());	// dragged from the Content browser: no preview of ours
		const bool _attach = _target && (_target->kind == RowKind::Actor || _target->kind == RowKind::Widget);
		const ImU32 _color = !_drop.ok ? ImGui::GetColorU32(ImGuiCol_TextDisabled, 0.5f) : _attach ? EditorTheme::GetU32(EditorTheme::Custom::Selection) : EditorTheme::GetU32(EditorTheme::Custom::OutlinerFolder);
		ImGui::GetWindowDrawList()->AddRect(_min, _max, _color, 3.f, 0, 2.f);
		if (!_drop.ok) return;
		if (ImGui::AcceptDragDropPayload(_payload->DataType, ImGuiDragDropFlags_AcceptNoDrawDefaultRect)) panel.deferred.push_back(_drop.apply);
	}
}

// ---- Actions

Actor* Outliner::AddActor(EditorContext& _context, Level& _level, const ClassInfo* _class, const std::string& _folder)
{
	_context.history.Record(_context, "Add " + _class->name);
	Actor* _actor = _class->factory(&_level);
	_actor->SetPosition(_context.cameraCenter);	// where the Viewport looks
	_actor->editorFolder = _folder;
	_context.Select(_actor);
	panel.selectedFolder.clear();
	Flash("a" + std::to_string(_actor->GetId()));
	LOG(VerbosityType::Log, "Outliner: added actor " + _class->name + (_folder.empty() ? std::string() : " in " + _folder));
	return _actor;
}

void Outliner::AddWidget(EditorContext& _context, Level& _level, const ClassInfo* _class)
{
	_context.history.Record(_context, "Add " + _class->name);
	Widget* _widget = _class->widgetFactory(&_level);
	_context.Select(nullptr);
	_context.selectedWidget = _widget;
	panel.selectedFolder.clear();
	panel.tree.hudClosed = false;
	Flash("w" + std::to_string(_widget->GetId()));
	LOG(VerbosityType::Log, "Outliner: added widget " + _class->name);
}

void Outliner::CreateFolder(EditorContext& _context, Level& _level, const std::string& _parent)
{
	const std::string _path = JoinFolder(_parent, UniqueFolderName(_level, _parent));
	_context.history.Record(_context, "Create Folder");
	AddFolder(_level, _path);
	for (std::string _open = _parent; !_open.empty(); _open = FolderParent(_open)) panel.tree.closedFolders.erase(_open);
	panel.tree.sceneClosed = false;
	_context.Select(nullptr);
	_context.selectedWidget = nullptr;
	panel.selectedFolder = _path;
	StartRenameFolder(_path);
	panel.renameIsNew = true;
	Flash("f" + _path);
	LOG(VerbosityType::Log, "Outliner: folder " + _path + " created");
}

void Outliner::CreateFolderFromSelection(EditorContext& _context, Level& _level)
{
	const std::vector<Actor*> _roots = _context.SelectedRoots();
	if (_roots.empty()) return;
	Actor* _first = _roots.front();
	while (_first->GetParent()) _first = _first->GetParent();
	const std::string _parent = _first->editorFolder;
	const std::string _path = JoinFolder(_parent, UniqueFolderName(_level, _parent));

	_context.history.Record(_context, "Create Folder From Selection");
	AddFolder(_level, _path);
	int _moved = 0, _attached = 0;
	for (Actor* _actor : _roots)
		if (_actor->GetParent()) ++_attached;	// stays with its parent: organizing never changes parenting
		else { _actor->editorFolder = _path; ++_moved; }
	for (std::string _open = _parent; !_open.empty(); _open = FolderParent(_open)) panel.tree.closedFolders.erase(_open);
	_context.Select(nullptr);
	panel.selectedFolder = _path;
	StartRenameFolder(_path);
	panel.renameIsNew = true;
	if (_attached > 0) Notify(std::to_string(_attached) + " attached actor(s) stay with their parent", NotifyType::Warning);
	LOG(VerbosityType::Log, "Outliner: folder " + _path + " created with " + std::to_string(_moved) + " actor(s)");
}

void Outliner::MoveSelectionToFolder(EditorContext& _context, Level& _level, const std::string& _folder)
{
	std::vector<Actor*> _moving;
	int _attached = 0;
	for (Actor* _actor : _context.SelectedRoots())
		if (_actor->GetParent()) ++_attached;
		else if (_actor->editorFolder != _folder) _moving.push_back(_actor);
	if (_attached > 0) Notify(std::to_string(_attached) + " attached actor(s) stay with their parent (detach them first)", NotifyType::Warning);
	if (_moving.empty()) return;

	const std::string _text = (_moving.size() == 1 ? "Move " + _moving.front()->GetName() : "Move " + std::to_string(_moving.size()) + " actors") + " to " + FolderLabel(_folder);
	_context.history.Record(_context, _text);
	if (!_folder.empty()) AddFolder(_level, _folder);
	for (Actor* _actor : _moving) _actor->editorFolder = _folder;
	if (_moving.size() > 1) Notify(std::to_string(_moving.size()) + " actors moved to " + FolderLabel(_folder), NotifyType::Success);
	LOG(VerbosityType::Log, "Outliner: " + _text);
}

void Outliner::MoveSelectionToRoot(EditorContext& _context, Level& _level)
{
	std::vector<Actor*> _moving;
	for (Actor* _actor : _context.SelectedRoots())
		if (_actor->GetParent() || !_actor->editorFolder.empty()) _moving.push_back(_actor);
	if (_moving.empty()) { Notify("The selection is already at the scene root", NotifyType::Info); return; }
	const std::string _text = "Move " + Count(_moving) + " to the scene root";
	_context.history.Record(_context, _text);
	for (Actor* _actor : _moving) MoveActorToFolder(_actor, "");
	LOG(VerbosityType::Log, "Outliner: " + _text);
}

void Outliner::SelectBelow(EditorContext& _context, Actor* _actor, const bool& _recursive)
{
	std::vector<Actor*> _below;
	const std::function<void(Actor*)> _collect = [&](Actor* _parent)
		{
			for (Actor* _child : _parent->GetChildren())
			{
				if (_child->IsPendingDestroy()) continue;
				_below.push_back(_child);
				if (_recursive) _collect(_child);
			}
		};
	_collect(_actor);
	if (_below.empty()) return;
	_context.Select(_below.front());
	for (Actor* _child : _below) _context.AddToSelection(_child);
	_context.AddToSelection(_below.front());	// the first one stays the one the Inspector shows
	panel.tree.closed.erase(_actor->GetId());
	panel.selectedFolder.clear();
	panel.clickedHere = true;
}

// ---- Eyes, locks, isolation

void Outliner::SetSelectionHidden(EditorContext& _context, Level& _level, const bool& _hidden)
{
	std::vector<Actor*> _changing;
	for (Actor* _actor : _context.selection)
		if (_actor->editorHidden != _hidden) _changing.push_back(_actor);
	if (_changing.empty()) return;
	const std::string _text = (_hidden ? "Hide " : "Show ") + Count(_changing);
	_context.history.Record(_context, _text);
	for (Actor* _actor : _changing) _actor->editorHidden = _hidden;
	LOG(VerbosityType::Log, "Outliner: " + _text);
}

void Outliner::HideUnselected(EditorContext& _context, Level& _level)
{
	// Kept visible: the selected actors, what is attached below them, and their parents (hiding a parent hides its children).
	std::unordered_set<const Actor*> _keep;
	for (Actor* _actor : _context.selection)
		for (const Actor* _up = _actor; _up; _up = _up->GetParent()) _keep.insert(_up);
	const auto _underSelected = [&_context](const Actor* _actor)
		{
			for (const Actor* _up = _actor->GetParent(); _up; _up = _up->GetParent())
				if (_context.IsSelected(_up)) return true;
			return false;
		};
	std::vector<Actor*> _hiding;
	for (const std::unique_ptr<Actor>& _actor : _level.GetActorManager().GetActors())
		if (!_actor->IsPendingDestroy() && !_actor->editorHidden && !_keep.contains(_actor.get()) && !_underSelected(_actor.get())) _hiding.push_back(_actor.get());
	if (_hiding.empty()) return;
	_context.history.Record(_context, "Hide Unselected");
	for (Actor* _actor : _hiding) _actor->editorHidden = true;
	Notify(std::to_string(_hiding.size()) + " actor(s) hidden (Show All brings them back)", NotifyType::Info);
	LOG(VerbosityType::Log, "Outliner: hid " + std::to_string(_hiding.size()) + " unselected actor(s)");
}

namespace
{
	// Clears one editor flag on every actor, widget and folder of the level, as one undo step.
	void ClearEverywhere(EditorContext& _context, Level& _level, Bool SceneObject<Actor, Component>::* _actorFlag, Bool SceneObject<Widget, WidgetComponent>::* _widgetFlag,
		Bool Level::EditorFolder::* _folderFlag, const std::string& _label)
	{
		int _count = 0;
		for (const std::unique_ptr<Actor>& _actor : _level.GetActorManager().GetActors()) _count += (*_actor).*_actorFlag ? 1 : 0;
		for (const std::unique_ptr<Widget>& _widget : _level.GetHUD().GetWidgets()) _count += (*_widget).*_widgetFlag ? 1 : 0;
		for (const Level::EditorFolder& _folder : _level.editorFolders) _count += _folder.*_folderFlag ? 1 : 0;
		if (_count == 0) return;
		_context.history.Record(_context, _label);
		for (const std::unique_ptr<Actor>& _actor : _level.GetActorManager().GetActors()) (*_actor).*_actorFlag = false;
		for (const std::unique_ptr<Widget>& _widget : _level.GetHUD().GetWidgets()) (*_widget).*_widgetFlag = false;
		for (Level::EditorFolder& _folder : _level.editorFolders) _folder.*_folderFlag = false;
		LOG(VerbosityType::Log, "Outliner: " + _label + " (" + std::to_string(_count) + ")");
	}
}

void Outliner::ShowAll(EditorContext& _context, Level& _level)
{
	ClearEverywhere(_context, _level, &SceneObject<Actor, Component>::editorHidden, &SceneObject<Widget, WidgetComponent>::editorHidden, &Level::EditorFolder::hidden, "Show All");
}

void Outliner::UnlockAll(EditorContext& _context, Level& _level)
{
	ClearEverywhere(_context, _level, &SceneObject<Actor, Component>::editorLocked, &SceneObject<Widget, WidgetComponent>::editorLocked, &Level::EditorFolder::locked, "Unlock All");
}

void Outliner::SetSelectionLocked(EditorContext& _context, Level& _level, const bool& _locked)
{
	std::vector<Actor*> _changing;
	for (Actor* _actor : _context.selection)
		if (_actor->editorLocked != _locked) _changing.push_back(_actor);
	if (_changing.empty()) return;
	const std::string _text = (_locked ? "Lock " : "Unlock ") + Count(_changing);
	_context.history.Record(_context, _text);
	for (Actor* _actor : _changing) _actor->editorLocked = _locked;
	LOG(VerbosityType::Log, "Outliner: " + _text);
}

void Outliner::SetFolderFlag(EditorContext& _context, Level& _level, const std::string& _path, const bool& _eye, const bool& _value)
{
	const std::string _text = std::string(_eye ? (_value ? "Hide" : "Show") : (_value ? "Lock" : "Unlock")) + " Folder " + FolderLeaf(_path);
	_context.history.Record(_context, _text);
	Level::EditorFolder* _folder = FindFolder(_level, _path, true);
	(_eye ? _folder->hidden : _folder->locked) = _value;
	ApplyFolderStates(_level);	// at once: the Viewport of this frame sees it
	LOG(VerbosityType::Log, "Outliner: " + _text);
}

void Outliner::Isolate(EditorContext& _context, const std::vector<Actor*>& _actors, const std::string& _what)
{
	if (!_context.isolated) return;
	if (_actors.empty()) { Notify("Nothing to isolate", NotifyType::Warning); return; }
	_context.isolated->clear();
	for (const Actor* _actor : _actors) _context.isolated->insert(_actor->GetId());
	LOG(VerbosityType::Log, "Outliner: isolation of " + _what + " (" + std::to_string(_actors.size()) + " actor(s))");
}

void Outliner::ExitIsolation(EditorContext& _context)
{
	if (!_context.isolated || _context.isolated->empty()) return;
	_context.isolated->clear();	// editorIsolatedOut is computed again each frame: nothing else to restore
	LOG(VerbosityType::Log, "Outliner: isolation off");
}

bool Outliner::IsIsolating(const EditorContext& _context) { return _context.isolated && !_context.isolated->empty(); }

void Outliner::RenameFolder(EditorContext& _context, Level& _level, const std::string& _path, const std::string& _name, const bool& _record)
{
	const std::string _parent = FolderParent(_path);
	if (_name == FolderLeaf(_path)) return;
	if (const std::string _error = CheckFolderName(_level, _parent, _name, _path); !_error.empty()) { Notify(_error, NotifyType::Warning); return; }
	const std::string _to = JoinFolder(_parent, _name);
	if (_record) _context.history.Record(_context, "Rename Folder " + FolderLeaf(_path));
	MoveFolder(_level, _path, _to);
	FolderMoved(_path, _to);
	LOG(VerbosityType::Log, "Outliner: folder " + _path + " renamed " + _to);
}

void Outliner::MoveFolderInto(EditorContext& _context, Level& _level, const std::string& _path, const std::string& _parent)
{
	const std::string _to = JoinFolder(_parent, FolderLeaf(_path));
	if (_to == _path || IsInFolder(_parent, _path) || FolderExists(_level, _to)) return;	// DropFolder said why
	_context.history.Record(_context, "Move Folder " + FolderLeaf(_path));
	MoveFolder(_level, _path, _to);
	FolderMoved(_path, _to);
	for (std::string _open = _parent; !_open.empty(); _open = FolderParent(_open)) panel.tree.closedFolders.erase(_open);
	LOG(VerbosityType::Log, "Outliner: folder " + _path + " moved to " + _to);
}

void Outliner::DeleteFolder(EditorContext& _context, Level& _level, const std::string& _path, const bool& _withContents)
{
	if (!_withContents)
	{
		_context.history.Record(_context, "Delete Folder " + FolderLeaf(_path));
		RemoveFolderKeepContents(_level, _path);
		LOG(VerbosityType::Log, "Outliner: folder " + _path + " deleted, its contents moved to " + FolderLabel(FolderParent(_path)));
	}
	else
	{
		const std::vector<Actor*> _roots = ActorsInFolder(_level, _path, true);
		_context.history.Record(_context, "Delete Folder " + FolderLeaf(_path) + " and its actors");
		std::vector<Actor*> _doomed;
		const std::function<void(Actor*)> _collect = [&](Actor* _actor) { _doomed.push_back(_actor); for (Actor* _child : _actor->GetChildren()) _collect(_child); };
		for (Actor* _actor : _roots) _collect(_actor);
		_context.Select(nullptr);
		for (Actor* _actor : _doomed) _actor->Destroy();
		std::erase_if(_level.editorFolders, [&](const Level::EditorFolder& _folder) { return IsInFolder(_folder.path, _path); });
		Notify("Folder " + FolderLeaf(_path) + " and " + std::to_string(_doomed.size()) + " actor(s) deleted (Ctrl+Z brings them back)", NotifyType::Info);
		LOG(VerbosityType::Log, "Outliner: folder " + _path + " deleted with " + std::to_string(_doomed.size()) + " actor(s)");
	}
	if (IsInFolder(panel.selectedFolder, _path)) panel.selectedFolder.clear();
}

void Outliner::SelectFolderContents(EditorContext& _context, Level& _level, const std::string& _path, const bool& _recursive)
{
	const std::vector<Actor*> _actors = ActorsInFolder(_level, _path, _recursive);
	_context.Select(nullptr);
	_context.selectedWidget = nullptr;
	panel.selectedFolder.clear();
	for (Actor* _actor : _actors) _context.AddToSelection(_actor);
	panel.clickedHere = true;	// they are in the folder the user looks at
}

void Outliner::SetOpenBelow(Level& _level, const std::string& _folder, const bool& _open)
{
	TreeState& _tree = panel.tree;
	for (const std::string& _path : FolderPaths(_level))
		if (IsInFolder(_path, _folder) && (_folder.empty() || _path != _folder || _open))
		{
			if (_open) _tree.closedFolders.erase(_path); else _tree.closedFolders.insert(_path);
		}
	const std::function<void(Actor*)> _walk = [&](Actor* _actor)
		{
			if (_open) _tree.closed.erase(_actor->GetId()); else if (!_actor->GetChildren().empty()) _tree.closed.insert(_actor->GetId());
			for (Actor* _child : _actor->GetChildren()) _walk(_child);
		};
	for (Actor* _actor : ActorsInFolder(_level, _folder, true)) _walk(_actor);
	if (_folder.empty())
	{
		_tree.sceneClosed = false;	// the scene row stays open: closing it would hide what was just opened or closed
		const std::function<void(Widget*)> _walkWidget = [&](Widget* _widget)
			{
				if (_open) _tree.closed.erase(_widget->GetId()); else if (!_widget->GetChildren().empty()) _tree.closed.insert(_widget->GetId());
				for (Widget* _child : _widget->GetChildren()) _walkWidget(_child);
			};
		for (const std::unique_ptr<Widget>& _widget : _level.GetHUD().GetWidgets())
			if (!_widget->GetParent()) _walkWidget(_widget.get());
	}
}

// ---- Drag and drop

void Outliner::DragAndDrop(EditorContext& _context, Level& _level, const Row& _row, const ImVec2& _rowMin, const float& _rowWidth)
{
	if (ImGui::BeginDragDropSource())
	{
		panel.pendingClick = nullptr;	// a drag, not a click
		switch (_row.kind)
		{
		case RowKind::Actor:
		{
			ImGui::SetDragDropPayload(DRAG_ACTOR, &_row.actor, sizeof(Actor*));
			const size_t _count = DraggedActors(_context, _row.actor).size();
			if (_count > 1) ImGui::Text("%s  (+%d)", _row.actor->GetName().c_str(), static_cast<int>(_count - 1));
			else ImGui::TextUnformatted(_row.actor->GetName().c_str());
			break;
		}
		case RowKind::Widget:	ImGui::SetDragDropPayload(DRAG_WIDGET, &_row.widget, sizeof(Widget*)); ImGui::TextUnformatted(_row.widget->GetName().c_str()); break;
		case RowKind::Folder:	ImGui::SetDragDropPayload(DRAG_FOLDER, _row.folder.c_str(), _row.folder.size() + 1); ImGui::Text("Folder %s", FolderLeaf(_row.folder).c_str()); break;
		default:				ImGui::TextDisabled("The %s row cannot be moved", _row.kind == RowKind::Scene ? "scene" : "HUD"); break;
		}
		// What the drop would do (the target of this frame or of the last one): green when it can, grey with a cross when not.
		if (ImGui::GetFrameCount() - panel.dropHintFrame <= 1 && !panel.dropHint.empty())
		{
			if (panel.dropHintOk) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::NotifySuccess), "%s", panel.dropHint.c_str());
			else ImGui::TextDisabled("%s %s", EditorTheme::Symbol("\xE2\x9C\x95", "x"), panel.dropHint.c_str());
		}
		ImGui::EndDragDropSource();
	}
	if (ImGui::BeginDragDropTarget())
	{
		HandleTarget(_context, _level, &_row, _rowMin, ImVec2(_rowMin.x + _rowWidth, _rowMin.y + ImGui::GetItemRectSize().y));
		ImGui::EndDragDropTarget();
	}
}

void Outliner::EmptyAreaDrop(EditorContext& _context, Level& _level)
{
	if (!ImGui::BeginDragDropTarget()) return;
	// The empty area is the scene root for actors and folders, the HUD root for widgets.
	Row _root;
	const ImGuiPayload* _payload = ImGui::GetDragDropPayload();
	_root.kind = _payload && _payload->IsDataType(DRAG_WIDGET) ? RowKind::Hud : RowKind::Scene;
	HandleTarget(_context, _level, &_root, ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
	ImGui::EndDragDropTarget();
}
