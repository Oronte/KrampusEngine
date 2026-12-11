#include "OutlinerPanel.h"
#include "EditorCommands.h"
#include "EditorNotifications.h"
#include "EditorWidgets.h"
#include "EditorPanels.h"
#include "EditorTheme.h"
#include "Shortcuts.h"
#include "Reflection/Reflection.h"
#include "Actors/Actor.h"
#include "UI/Widgets/Widget.h"

// The header (Add, New Folder, search), the renames, the right click menus, the status bar and the questions of the World Outliner.

using namespace Krampus;
using namespace Krampus::Outliner;

namespace
{
	// The folder colors offered first: what the main kinds of a 2D scene are often given (Environment green, Gameplay blue...).
	struct FolderSwatch { const char* name; Color color; };
	const FolderSwatch SWATCHES[] =
	{
		{ "Green",	Color(95, 185, 95) },	{ "Blue",	Color(80, 140, 230) },	{ "Violet",	Color(160, 110, 225) },	{ "Orange",	Color(235, 145, 60) },
		{ "Red",	Color(220, 80, 80) },	{ "Yellow",	Color(225, 200, 70) },	{ "Cyan",	Color(70, 195, 205) },	{ "Grey",	Color(150, 150, 155) },
	};

	Actor* FindActor(Level& _level, const std::uint64_t& _id)
	{
		for (const std::unique_ptr<Actor>& _actor : _level.GetActorManager().GetActors())
			if (_actor->GetId() == _id && !_actor->IsPendingDestroy()) return _actor.get();
		return nullptr;
	}

	Widget* FindWidget(Level& _level, const std::uint64_t& _id)
	{
		for (const std::unique_ptr<Widget>& _widget : _level.GetHUD().GetWidgets())
			if (_widget->GetId() == _id && !_widget->IsPendingDestroy()) return _widget.get();
		return nullptr;
	}

	void AddActorMenu(EditorContext& _context, Level& _level, const std::string& _folder)
	{
		if (!ImGui::BeginMenu("Add Actor", !_context.playing)) return;
		for (const ClassInfo* _class : ClassRegistry::GetActorClasses())
			if (ImGui::MenuItem(_class->name.c_str()))
			{
				const ClassInfo* _chosen = _class;
				panel.deferred.push_back([&_context, &_level, _chosen, _folder]() { AddActor(_context, _level, _chosen, _folder); });
			}
		ImGui::EndMenu();
	}

	void AddWidgetMenu(EditorContext& _context, Level& _level)
	{
		if (!ImGui::BeginMenu("Add Widget", !_context.playing)) return;
		for (const ClassInfo* _class : ClassRegistry::GetWidgetClasses())
			if (ImGui::MenuItem(_class->name.c_str()))
			{
				const ClassInfo* _chosen = _class;
				panel.deferred.push_back([&_context, &_level, _chosen]() { AddWidget(_context, _level, _chosen); });
			}
		ImGui::EndMenu();
	}

	void ExpandItems(Level& _level, const std::string& _folder)
	{
		if (ImGui::MenuItem("Expand All")) SetOpenBelow(_level, _folder, true);
		EditorUI::Tooltip("Opens every folder and actor below, to see all of it.");
		if (ImGui::MenuItem("Collapse All")) SetOpenBelow(_level, _folder, false);
		EditorUI::Tooltip("Closes every folder and actor below (only how the list looks: nothing in the scene changes).");
	}

	void MoveToFolderMenu(EditorContext& _context, Level& _level)
	{
		if (!ImGui::BeginMenu("Move To Folder")) return;
		if (ImGui::MenuItem("Scene Root")) panel.deferred.push_back([&_context, &_level]() { MoveSelectionToFolder(_context, _level, ""); });
		EditorUI::Tooltip("Takes the selected actors out of their folder.");
		const std::vector<std::string> _folders = FolderPaths(_level);
		if (!_folders.empty()) ImGui::Separator();
		for (const std::string& _folder : _folders)
		{
			const std::string _label = std::string(static_cast<size_t>(std::count(_folder.begin(), _folder.end(), '/')) * 3, ' ') + FolderLeaf(_folder) + "##" + _folder;
			if (ImGui::MenuItem(_label.c_str())) panel.deferred.push_back([&_context, &_level, _folder]() { MoveSelectionToFolder(_context, _level, _folder); });
		}
		ImGui::EndMenu();
	}

	void FolderColorMenu(EditorContext& _context, Level& _level, const std::string& _path)
	{
		if (!ImGui::BeginMenu("Set Folder Color")) return;
		const Color _current = FolderColor(_level, _path);
		for (const FolderSwatch& _swatch : SWATCHES)
		{
			ImGui::ColorButton(_swatch.name, ImVec4(_swatch.color.r / 255.f, _swatch.color.g / 255.f, _swatch.color.b / 255.f, 1.f), ImGuiColorEditFlags_NoTooltip, ImVec2(ImGui::GetTextLineHeight(), ImGui::GetTextLineHeight()));
			ImGui::SameLine();
			if (ImGui::MenuItem(_swatch.name, nullptr, _current.a != 0 && _current.r == _swatch.color.r && _current.g == _swatch.color.g && _current.b == _swatch.color.b))
			{
				const Color _color = _swatch.color;
				panel.deferred.push_back([&_context, &_level, _path, _color]() { _context.history.Record(_context, "Set Folder Color"); SetFolderColor(_level, _path, _color); });
			}
		}
		ImGui::Separator();
		float _rgb[3] = { (_current.a ? _current.r : 217) / 255.f, (_current.a ? _current.g : 164) / 255.f, (_current.a ? _current.b : 65) / 255.f };
		if (ImGui::ColorEdit3("Custom", _rgb, ImGuiColorEditFlags_NoInputs))
		{
			const Color _color(static_cast<std::uint8_t>(_rgb[0] * 255.f), static_cast<std::uint8_t>(_rgb[1] * 255.f), static_cast<std::uint8_t>(_rgb[2] * 255.f));
			panel.deferred.push_back([&_context, &_level, _path, _color]() { _context.history.Record(_context, "Set Folder Color", "folderColor:" + _path); SetFolderColor(_level, _path, _color); });
		}
		EditorUI::Tooltip("Any color for this folder (only the editor shows it).");
		if (ImGui::MenuItem("Reset", nullptr, false, _current.a != 0))
			panel.deferred.push_back([&_context, &_level, _path]() { _context.history.Record(_context, "Reset Folder Color"); SetFolderColor(_level, _path, Color::Transparent()); });
		EditorUI::Tooltip("Back to the folder color of the theme (Settings > Colors > Outliner: folder).");
		ImGui::EndMenu();
	}

	// Eyes and locks of the whole scene or of the selection (editor only: the game never sees them).
	void VisibilityMenus(EditorContext& _context, Level& _level)
	{
		const bool _any = !_context.selection.empty();
		if (ImGui::BeginMenu("Visibility"))
		{
			if (ImGui::MenuItem("Hide Selection", nullptr, false, _any)) panel.deferred.push_back([&_context, &_level]() { SetSelectionHidden(_context, _level, true); });
			EditorUI::Tooltip("Closes the eye of the selected actors (their children follow). Editor only: the game still shows them.");
			if (ImGui::MenuItem("Show Selection", nullptr, false, _any)) panel.deferred.push_back([&_context, &_level]() { SetSelectionHidden(_context, _level, false); });
			EditorUI::Tooltip("Opens the eye of the selected actors. A parent or a folder that is hidden still hides them.");
			if (ImGui::MenuItem("Hide Unselected", nullptr, false, _any)) panel.deferred.push_back([&_context, &_level]() { HideUnselected(_context, _level); });
			EditorUI::Tooltip("Closes the eye of every other actor (the parents of the selection stay visible). Show All brings them back.");
			if (ImGui::MenuItem("Show All")) panel.deferred.push_back([&_context, &_level]() { ShowAll(_context, _level); });
			EditorUI::Tooltip("Opens every eye: actors, HUD widgets and folders. One undo step.");
			ImGui::EndMenu();
		}
		EditorUI::Tooltip("The eye: what the Viewport draws and picks. Not the game's visibility, not Active.");
		if (ImGui::BeginMenu("Lock"))
		{
			if (ImGui::MenuItem("Lock Selection", nullptr, false, _any)) panel.deferred.push_back([&_context, &_level]() { SetSelectionLocked(_context, _level, true); });
			EditorUI::Tooltip("Protects the selected actors from the Viewport: no picking, no gizmo, no arrows, no dragging here. The Inspector still edits them.");
			if (ImGui::MenuItem("Unlock Selection", nullptr, false, _any)) panel.deferred.push_back([&_context, &_level]() { SetSelectionLocked(_context, _level, false); });
			EditorUI::Tooltip("Removes the lock of the selected actors. A locked parent or folder still locks them.");
			if (ImGui::MenuItem("Unlock All")) panel.deferred.push_back([&_context, &_level]() { UnlockAll(_context, _level); });
			EditorUI::Tooltip("Removes every lock: actors, HUD widgets and folders. One undo step.");
			ImGui::EndMenu();
		}
		EditorUI::Tooltip("The lock: protection against moving things by accident in the editor. The game ignores it.");
	}

	// Opens or closes the selected actors and everything attached below them (only the list: nothing in the scene changes).
	void SetSelectionOpenBelow(const EditorContext& _context, const bool& _open)
	{
		const std::function<void(const Actor*)> _walk = [&](const Actor* _actor)
			{
				if (_open) panel.tree.closed.erase(_actor->GetId()); else if (!_actor->GetChildren().empty()) panel.tree.closed.insert(_actor->GetId());
				for (const Actor* _child : _actor->GetChildren()) _walk(_child);
			};
		for (const Actor* _actor : _context.selection) _walk(_actor);
	}

	void RevealItem(const EditorContext& _context)
	{
		if (ImGui::MenuItem("Reveal Selection", nullptr, false, _context.selected != nullptr)) panel.revealId = _context.selected->GetId();
		EditorUI::Tooltip("Opens the folders and parents that hold the selected actor and scrolls to it.");
	}

	Actor* HierarchyRoot(Actor* _actor)
	{
		while (_actor->GetParent()) _actor = _actor->GetParent();
		return _actor;
	}

	void IsolateMenu(EditorContext& _context, Actor* _actor)
	{
		if (!ImGui::BeginMenu("Isolate")) return;
		if (ImGui::MenuItem("Isolate Actor")) { const std::string _name = _actor->GetName(); Isolate(_context, { _actor }, _name); }
		EditorUI::Tooltip("The Viewport shows and picks only this actor and its children until you leave Isolation. Nothing is saved.");
		if (ImGui::MenuItem("Isolate Selection", Shortcuts::Text("Isolate Selection").c_str(), false, !_context.selection.empty())) Isolate(_context, _context.selection, "the selection");
		EditorUI::Tooltip("Only the selected actors (and their children) in the Viewport.");
		if (ImGui::MenuItem("Isolate Hierarchy", nullptr, false, _actor->GetParent() != nullptr)) { Actor* _root = HierarchyRoot(_actor); Isolate(_context, { _root }, _root->GetName() + "'s hierarchy"); }
		EditorUI::Tooltip("Only the topmost parent of this actor and everything attached below it.");
		ImGui::Separator();
		if (ImGui::MenuItem("Exit Isolation", nullptr, false, IsIsolating(_context))) ExitIsolation(_context);
		EditorUI::Tooltip("Shows everything again, as it was before.");
		ImGui::EndMenu();
	}

	void ActorMenuItems(EditorContext& _context, Level& _level, const Row& _row)
	{
		if (ImGui::MenuItem("Focus", Shortcuts::Text("Focus Selection").c_str())) _context.focusRequested = true;
		EditorUI::Tooltip("Frames the selection in the Viewport.");
		if (ImGui::MenuItem("Rename", Shortcuts::Text("Rename Actor").c_str())) StartRename(RowKind::Actor, _row.actor->GetId(), _row.actor->GetName());
		EditorUI::Tooltip("Types a new name in the line.");
		if (ImGui::MenuItem("Show Logs")) ShowConsole("actor:" + std::to_string(_row.actor->GetId()));
		EditorUI::Tooltip("Shows in the Console the lines logged about this actor (KLOG_OBJECT), by its id: a renamed actor keeps them.");
		Commands::MenuItem("Duplicate", _context);
		Commands::MenuItem("Copy", _context);
		Commands::MenuItem("Paste", _context);
		ImGui::Separator();
		MoveToFolderMenu(_context, _level);
		if (ImGui::MenuItem("Create Folder From Selection", nullptr, false, !_context.selection.empty()))
			panel.deferred.push_back([&_context, &_level]() { CreateFolderFromSelection(_context, _level); });
		EditorUI::Tooltip("A new folder next to the selected actors, with them in it. Their parents and transforms do not change.");
		if (Actor* _parent = _row.actor->GetParent(); _parent && ImGui::MenuItem("Detach"))
		{
			Actor* _actor = _row.actor;
			panel.deferred.push_back([&_context, _actor, _parent]()
				{
					_context.history.Record(_context, "Detach " + _actor->GetName());
					_parent->RemoveChild(_actor);	// keeps its world transform
					_actor->editorFolder = _parent->editorFolder;
					LOG(VerbosityType::Log, "Outliner: " + _actor->GetName() + " detached from " + _parent->GetName());
				});
		}
		EditorUI::Tooltip("Takes it off its parent: it stays where it is in the world, in its parent's folder.");
		if (ImGui::MenuItem("Move To Root")) panel.deferred.push_back([&_context, &_level]() { MoveSelectionToRoot(_context, _level); });
		EditorUI::Tooltip("Detaches the selected actors from their parents and takes them out of their folders. They stay where they are in the world.");
		ImGui::Separator();
		if (ImGui::BeginMenu("Select"))
		{
			Actor* _actor = _row.actor;
			if (ImGui::MenuItem("Parent", nullptr, false, _actor->GetParent() != nullptr))
				panel.deferred.push_back([&_context, _actor]() { _context.Select(_actor->GetParent()); panel.revealId = _actor->GetParent()->GetId(); });
			EditorUI::Tooltip("Selects the parent of this actor.");
			if (ImGui::MenuItem("Children", nullptr, false, !_actor->GetChildren().empty()))
				panel.deferred.push_back([&_context, _actor]() { SelectBelow(_context, _actor, false); });
			EditorUI::Tooltip("Selects the actors attached directly to this one.");
			if (ImGui::MenuItem("All Descendants", nullptr, false, !_actor->GetChildren().empty()))
				panel.deferred.push_back([&_context, _actor]() { SelectBelow(_context, _actor, true); });
			EditorUI::Tooltip("Selects every actor attached to this one, and to them, all the way down.");
			ImGui::EndMenu();
		}
		EditorUI::Tooltip("Selects actors related to this one.");
		if (ImGui::MenuItem("Expand Recursively", nullptr, false, !_row.actor->GetChildren().empty())) SetSelectionOpenBelow(_context, true);
		EditorUI::Tooltip("Opens the selected actors and everything attached below them, in this list only.");
		if (ImGui::MenuItem("Collapse Recursively", nullptr, false, !_row.actor->GetChildren().empty())) SetSelectionOpenBelow(_context, false);
		EditorUI::Tooltip("Closes the selected actors and everything attached below them, in this list only.");
		if (ImGui::MenuItem("Batch Rename...", nullptr, false, !_context.selection.empty())) OpenBatchRename(_context);
		EditorUI::Tooltip("Renames all the selected actors at once: find and replace, prefix, suffix, numbering ({index:03}), case. Previewed before.");
		ImGui::Separator();
		VisibilityMenus(_context, _level);
		IsolateMenu(_context, _row.actor);
		SelectionGroupsMenu(_context, _level);
		ImGui::Separator();
		Commands::MenuItem("Delete Selection", _context);
	}

	void FolderMenuItems(EditorContext& _context, Level& _level, const Row& _row)
	{
		const std::string _path = _row.folder;
		if (ImGui::MenuItem("Rename", Shortcuts::Text("Rename Actor").c_str())) StartRenameFolder(_path);
		EditorUI::Tooltip("Types a new name in the line. The folders and actors in it follow.");
		FolderColorMenu(_context, _level, _path);
		ImGui::Separator();
		if (ImGui::MenuItem("Create Subfolder")) panel.deferred.push_back([&_context, &_level, _path]() { CreateFolder(_context, _level, _path); });
		EditorUI::Tooltip("A new folder inside this one.");
		AddActorMenu(_context, _level, _path);
		ImGui::Separator();
		if (ImGui::MenuItem("Select Folder Contents")) panel.deferred.push_back([&_context, &_level, _path]() { SelectFolderContents(_context, _level, _path, false); });
		EditorUI::Tooltip("Selects the actors directly in this folder (with their children, which follow them).");
		if (ImGui::MenuItem("Select Recursively")) panel.deferred.push_back([&_context, &_level, _path]() { SelectFolderContents(_context, _level, _path, true); });
		EditorUI::Tooltip("Selects the actors of this folder and of every folder inside it.");
		ExpandItems(_level, _path);
		ImGui::Separator();
		const Level::EditorFolder* _entry = FindFolder(_level, _path, false);
		const bool _hidden = _entry && _entry->hidden, _locked = _entry && _entry->locked;
		if (ImGui::MenuItem(_hidden ? "Show Folder" : "Hide Folder")) panel.deferred.push_back([&_context, &_level, _path, _hidden]() { SetFolderFlag(_context, _level, _path, true, !_hidden); });
		EditorUI::Tooltip("The eye of the folder: hides its actors and those of its subfolders in the editor. Their own eyes are kept.");
		if (ImGui::MenuItem(_locked ? "Unlock Folder" : "Lock Folder")) panel.deferred.push_back([&_context, &_level, _path, _locked]() { SetFolderFlag(_context, _level, _path, false, !_locked); });
		EditorUI::Tooltip("The lock of the folder: locks its actors and those of its subfolders. Their own locks are kept.");
		if (ImGui::MenuItem("Isolate Folder")) Isolate(_context, ActorsInFolder(_level, _path, true), "folder " + FolderLeaf(_path));
		EditorUI::Tooltip("The Viewport shows and picks only the actors of this folder (and subfolders) until you leave Isolation.");
		ImGui::Separator();
		if (ImGui::MenuItem("Delete Folder...", Shortcuts::Text("Delete Selection").c_str())) panel.askDeleteFolder = _path;
		EditorUI::Tooltip("Asks whether to keep what is in it (it goes to the parent folder) or to delete it too.");
	}

	void WidgetMenuItems(EditorContext& _context, const Row& _row)
	{
		Widget* _widget = _row.widget;
		if (ImGui::MenuItem("Rename", Shortcuts::Text("Rename Actor").c_str())) StartRename(RowKind::Widget, _widget->GetId(), _widget->GetName());
		if (ImGui::MenuItem("Show Logs")) ShowConsole("actor:" + std::to_string(_widget->GetId()));
		EditorUI::Tooltip("Shows in the Console the lines logged about this widget (KLOG_OBJECT).");
		EditorUI::Tooltip("Types a new name in the line.");
		if (Widget* _parent = _widget->GetParent(); _parent && ImGui::MenuItem("Detach"))
			panel.deferred.push_back([&_context, _widget, _parent]()
				{
					_context.history.Record(_context, "Detach " + _widget->GetName());
					_parent->RemoveChild(_widget);
				});
		EditorUI::Tooltip("Takes it off its parent widget: it becomes a root of the HUD.");
		ImGui::Separator();
		Commands::MenuItem("Delete Selection", _context);
	}
}

// ---- Rename

void Outliner::StartRename(const RowKind& _kind, const std::uint64_t& _id, const std::string& _name)
{
	panel.renaming = true;
	panel.renameKind = _kind;
	panel.renameId = _id;
	panel.renameFocus = true;
	panel.renameIsNew = false;
	std::snprintf(panel.renameBuffer, sizeof(panel.renameBuffer), "%s", _name.c_str());
}

void Outliner::StartRenameFolder(const std::string& _path)
{
	StartRename(RowKind::Folder, 0, FolderLeaf(_path));
	panel.renameFolder = _path;
}

bool Outliner::IsRenaming(const Row& _row)
{
	if (!panel.renaming || _row.kind != panel.renameKind) return false;
	switch (_row.kind)
	{
	case RowKind::Folder:	return _row.folder == panel.renameFolder;
	case RowKind::Actor:	return _row.actor->GetId() == panel.renameId;
	case RowKind::Widget:	return _row.widget->GetId() == panel.renameId;
	default:				return false;
	}
}

void Outliner::DrawRenameField(EditorContext& _context, Level& _level, const ImVec2& _position, const float& _width)
{
	ImGui::SetCursorScreenPos(ImVec2(_position.x, _position.y + 1.f));
	if (panel.renameFocus) { ImGui::SetKeyboardFocusHere(); panel.renameFocus = false; }
	ImGui::SetNextItemWidth(std::max(_width, 40.f));
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, 2.f));
	const bool _enter = ImGui::InputText("##rename", panel.renameBuffer, sizeof(panel.renameBuffer), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
	ImGui::PopStyleVar();
	if (!_enter && !ImGui::IsItemDeactivated()) return;

	panel.renaming = false;
	const std::string _name = panel.renameBuffer;
	if (ImGui::IsKeyPressed(ImGuiKey_Escape) || _name.empty()) return;
	const RowKind _kind = panel.renameKind;
	const std::uint64_t _id = panel.renameId;
	const std::string _folder = panel.renameFolder;
	const bool _isNew = panel.renameIsNew;
	panel.deferred.push_back([&_context, &_level, _kind, _id, _folder, _name, _isNew]()
		{
			if (_kind == RowKind::Folder) { RenameFolder(_context, _level, _folder, _name, !_isNew); return; }
			Renaming _renaming;
			if (_kind == RowKind::Actor) _renaming.actor = FindActor(_level, _id); else _renaming.widget = FindWidget(_level, _id);
			IGameObject* _object = _renaming.actor ? static_cast<IGameObject*>(_renaming.actor) : static_cast<IGameObject*>(_renaming.widget);
			if (!_object || _object->GetName() == _name) return;
			_renaming.name = _name;
			_context.history.Record(_context, "Rename " + _object->GetName());
			LOG(VerbosityType::Log, "Outliner: " + _object->GetName() + " renamed " + _name);
			SayRenameResult(RenameObjects(_level, { _renaming }));
			Flash(_renaming.actor ? "a" + std::to_string(_id) : "w" + std::to_string(_id));
		});
}

// ---- Header, status bar, menus

void Outliner::DrawHeader(EditorContext& _context, Level& _level)
{
	if (ImGui::Button("+ Add")) ImGui::OpenPopup("##addMenu");
	EditorUI::Tooltip("Adds an actor (in the selected folder) or a HUD widget.");
	if (ImGui::BeginPopup("##addMenu"))
	{
		AddActorMenu(_context, _level, panel.selectedFolder);
		AddWidgetMenu(_context, _level);
		ImGui::EndPopup();
	}
	ImGui::SameLine();
	if (ImGui::Button("+ Folder")) panel.deferred.push_back([&_context, &_level]() { CreateFolder(_context, _level, panel.selectedFolder); });
	EditorUI::Tooltip("A new folder (inside the selected one). Folders only organize this list: they never move an actor or change the game.");
	ImGui::SameLine();
	DrawSearchBar(_context);
	if (IsIsolating(_context))
	{
		ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Get(EditorTheme::Custom::OutlinerMatch));
		ImGui::Text("ISOLATION  %d actor(s)", static_cast<int>(_context.isolated->size()));
		ImGui::PopStyleColor();
		EditorUI::Tooltip("The Viewport shows and picks only the isolated actors and their children. Dim lines are out of it. Nothing is saved.");
		ImGui::SameLine();
		if (ImGui::SmallButton("Exit")) ExitIsolation(_context);
		EditorUI::Tooltip("Leaves Isolation: everything is shown again, as it was.");
	}	DrawColumnHeader(_context);
}

void Outliner::DrawStatusBar(EditorContext& _context, Level& _level)
{
	int _actors = 0, _hidden = 0, _locked = 0;
	for (const std::unique_ptr<Actor>& _actor : _level.GetActorManager().GetActors())
	{
		if (_actor->IsPendingDestroy()) continue;
		++_actors;
		_hidden += _actor->editorHidden ? 1 : 0;
		_locked += _actor->editorLocked ? 1 : 0;
	}
	std::string _text;
	if (panel.view.Filtering()) _text = std::to_string(panel.tree.matches) + " of " + std::to_string(_actors + static_cast<int>(_level.GetHUD().GetWidgets().size())) + " match";
	else _text = std::to_string(_actors) + (_actors == 1 ? " actor" : " actors");
	if (!_context.selection.empty()) _text += "  \xC2\xB7  " + std::to_string(_context.selection.size()) + " selected";
	if (_hidden > 0) _text += "  \xC2\xB7  " + std::to_string(_hidden) + " hidden";
	if (_locked > 0) _text += "  \xC2\xB7  " + std::to_string(_locked) + " locked";
	ImGui::Separator();
	ImGui::TextDisabled("%s", _text.c_str());
}

void Outliner::RowMenu(EditorContext& _context, Level& _level, const Row& _row)
{
	// A right click on an actor that is not selected selects only it first: the menu acts on what is highlighted.
	if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
	{
		if (_row.kind == RowKind::Actor && !_context.IsSelected(_row.actor)) { _context.Select(_row.actor); panel.selectedFolder.clear(); panel.clickedHere = true; }
		if (_row.kind == RowKind::Widget) { _context.Select(nullptr); _context.selectedWidget = _row.widget; panel.selectedFolder.clear(); }
		if (_row.kind == RowKind::Folder) { _context.Select(nullptr); _context.selectedWidget = nullptr; panel.selectedFolder = _row.folder; }
	}
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::max(MenuAlpha(ImGui::GetID("##rowMenu")), 0.05f));	// fades in (never fully invisible: no lost click)
	if (!ImGui::BeginPopupContextItem("##rowMenu")) { ImGui::PopStyleVar(); return; }
	switch (_row.kind)
	{
	case RowKind::Scene:	SceneMenuItems(_context, _level, ""); break;
	case RowKind::Folder:	FolderMenuItems(_context, _level, _row); break;
	case RowKind::Actor:	ActorMenuItems(_context, _level, _row); break;
	case RowKind::Hud:		AddWidgetMenu(_context, _level); break;
	case RowKind::Widget:	WidgetMenuItems(_context, _row); break;
	}
	ImGui::EndPopup();
	ImGui::PopStyleVar();
}

void Outliner::SceneMenuItems(EditorContext& _context, Level& _level, const std::string& _folder)
{
	AddActorMenu(_context, _level, _folder);
	if (ImGui::MenuItem("Create Folder")) panel.deferred.push_back([&_context, &_level, _folder]() { CreateFolder(_context, _level, _folder); });
	EditorUI::Tooltip("A new folder at the root of the scene. Folders only organize this list.");
	Commands::MenuItem("Paste", _context);
	ImGui::Separator();
	VisibilityMenus(_context, _level);
	SelectionGroupsMenu(_context, _level);
	RevealItem(_context);
	if (ImGui::MenuItem("Exit Isolation", nullptr, false, IsIsolating(_context))) ExitIsolation(_context);
	EditorUI::Tooltip("Shows everything in the Viewport again, as it was before.");
	ImGui::Separator();
	ExpandItems(_level, _folder);
}

void Outliner::DrawPopups(EditorContext& _context, Level& _level)
{
	if (!panel.askDeleteFolder.empty() && !ImGui::IsPopupOpen("Delete Folder")) ImGui::OpenPopup("Delete Folder");
	if (!ImGui::BeginPopupModal("Delete Folder", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

	const std::string _path = panel.askDeleteFolder;
	const size_t _count = ActorsInFolder(_level, _path, true).size();
	ImGui::Text("Delete the folder %s?", FolderLeaf(_path).c_str());
	ImGui::TextDisabled("It holds %zu actor(s) (with its subfolders).", _count);
	ImGui::Spacing();
	const auto _close = [&]() { panel.askDeleteFolder.clear(); ImGui::CloseCurrentPopup(); };
	if (ImGui::Button("Keep Contents")) { panel.deferred.push_back([&_context, &_level, _path]() { DeleteFolder(_context, _level, _path, false); }); _close(); }
	EditorUI::Tooltip("Removes only the folder: its actors and subfolders go to the folder above it. Nothing in the scene is deleted.");
	ImGui::SameLine();
	ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Get(EditorTheme::Custom::ConsoleError));
	const bool _destroy = ImGui::Button(_count > 0 ? ("Delete Folder and " + std::to_string(_count) + " Actor(s)").c_str() : "Delete Folder");
	ImGui::PopStyleColor();
	if (_destroy) { panel.deferred.push_back([&_context, &_level, _path]() { DeleteFolder(_context, _level, _path, true); }); _close(); }
	EditorUI::Tooltip("Deletes the folder, its subfolders, their actors and the children of those actors. Ctrl+Z brings them back.");
	ImGui::SameLine();
	if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) _close();
	ImGui::EndPopup();
}
