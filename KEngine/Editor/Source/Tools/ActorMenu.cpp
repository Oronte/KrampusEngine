#include "EditorLayer.h"
#include "EditorCommands.h"
#include "EditorBuild.h"
#include "EditorWidgets.h"
#include "Shortcuts.h"
#include "OutlinerPanel.h"
#include "ViewportInternal.h"
#include "GameFramework/Level.h"
#include "Actors/Actor.h"
#include "Reflection/Reflection.h"
#include <imgui.h>

using namespace Krampus;

// The Actor menu of the menu bar: the actions of the World Outliner and Viewport right click menus, on the selection. Everything
// that changes the scene is one undo step and is greyed in Play.
void EditorLayer::DrawActorMenu()
{
	Level* _level = context.GetLevel();
	Actor* _actor = context.selected;
	const bool _edit = _level && !context.playing;
	const bool _any = !context.selection.empty();
	const std::vector<Actor*> _selection = context.selection;
	const auto _item = [](const char* _label, const char* _shortcut, const bool& _enabled, const char* _tip)
	{
		const bool _clicked = ImGui::MenuItem(_label, _shortcut ? Shortcuts::Text(_shortcut).c_str() : nullptr, false, _enabled);
		EditorUI::Tooltip(_tip);
		return _clicked;
	};

	ImGui::TextDisabled("%s", !_any ? "Nothing selected" : _selection.size() == 1 ? _actor->GetName().c_str() : (std::to_string(_selection.size()) + " actors").c_str());

	ImGui::SeparatorText("Creation");
	if (ImGui::BeginMenu("Add Actor", _edit))
	{
		for (const ClassInfo* _class : ClassRegistry::GetActorClasses())
			if (ImGui::MenuItem(_class->name.c_str())) Outliner::AddActor(context, *_level, _class, "");
		ImGui::EndMenu();
	}
	EditorUI::Tooltip("A new actor of this class at the root of the scene, selected (engine and script classes).");

	ImGui::SeparatorText("Selection");
	if (_item("Select Parent", nullptr, _actor && _actor->GetParent(), "Selects the parent of the active actor.")) context.Select(_actor->GetParent());
	if (_item("Select Children", nullptr, _actor && !_actor->GetChildren().empty(), "Selects the actors attached directly to the active one."))
		Outliner::SelectBelow(context, _actor, false);
	if (_item("Select All Descendants", nullptr, _actor && !_actor->GetChildren().empty(), "Selects every actor attached below the active one."))
		Outliner::SelectBelow(context, _actor, true);
	if (_item("Focus Selection", "Focus Selection", _any, "Frames the selection in the Viewport.")) FocusSelection();
	if (_item("Reveal in Hierarchy", nullptr, _actor != nullptr, "Shows the active actor in the World Outliner."))
	{
		Outliner::panel.revealId = _actor->GetId();
		ImGui::SetWindowFocus("Hierarchy");
	}

	ImGui::SeparatorText("Editing");
	if (_item("Rename", "Rename Actor", _edit && _selection.size() == 1, "Types a new name in the World Outliner."))
	{
		Outliner::StartRename(Outliner::RowKind::Actor, _actor->GetId(), _actor->GetName());
		ImGui::SetWindowFocus("Hierarchy");
	}
	if (_item("Batch Rename...", nullptr, _edit && _any, "Renames all the selected actors at once: find and replace, prefix, suffix, numbering, case."))
		Outliner::OpenBatchRename(context);
	for (const char* _id : { "Duplicate", "Copy", "Paste", "Delete Selection" }) Commands::MenuItem(_id, context);

	ImGui::SeparatorText("Hierarchy");
	const bool _attached = std::any_of(_selection.begin(), _selection.end(), [](const Actor* _a) { return _a->GetParent() != nullptr; });
	if (_item("Detach", nullptr, _edit && _attached, "Takes the selected actors off their parents: they stay where they are in the world, in their parent's folder."))
	{
		context.history.Record(context, "Detach");
		for (Actor* _child : _selection)
			if (Actor* _parent = _child->GetParent())
			{
				_parent->RemoveChild(_child);	// keeps its world transform
				_child->editorFolder = _parent->editorFolder;
			}
	}
	if (_item("Move To Root", nullptr, _edit && _any, "Detaches the selected actors and takes them out of their folders. They stay where they are in the world."))
		Outliner::MoveSelectionToRoot(context, *_level);

	ImGui::SeparatorText("Transform");
	// Relative to the parent (the local transform), like the Inspector: a child keeps following its parent.
	const auto _reset = [&](const char* _label, const auto& _apply)
	{
		context.history.Record(context, _label);
		for (Actor* _selected : _selection) _apply(_selected);
	};
	if (_item("Reset Transform", nullptr, _edit && _any, "Position 0, rotation 0, scale 1, relative to the parent."))
		_reset("Reset Transform", [](Actor* _a) { _a->SetLocalTransform(Transform()); });
	if (_item("Reset Position", nullptr, _edit && _any, "Position 0, relative to the parent."))
		_reset("Reset Position", [](Actor* _a) { _a->SetLocalPosition(FVector2::Zero()); });
	if (_item("Reset Rotation", nullptr, _edit && _any, "Rotation 0, relative to the parent."))
		_reset("Reset Rotation", [](Actor* _a) { _a->SetLocalRotation(Angle(0.f)); });
	if (_item("Reset Scale", nullptr, _edit && _any, "Scale 1, relative to the parent."))
		_reset("Reset Scale", [](Actor* _a) { _a->SetLocalScale(FVector2(1.f)); });
	const float _grid = static_cast<float>(std::max(editorSettings.gridSize, 1));
	if (_item("Align to Grid", nullptr, _edit && _any, "Moves the selected actors (their roots) to the nearest grid point."))
	{
		context.history.Record(context, "Align to Grid");
		for (Actor* _root : context.SelectedRoots()) _root->SetPosition(FVector2(std::round(_root->GetPosition().x / _grid) * _grid, std::round(_root->GetPosition().y / _grid) * _grid));
	}
	if (_item("Align to Pixels", nullptr, _edit && _any, "Moves the selected actors (their roots) to whole pixels."))
	{
		context.history.Record(context, "Align to Pixels");
		for (Actor* _root : context.SelectedRoots()) _root->SetPosition(FVector2(std::round(_root->GetPosition().x), std::round(_root->GetPosition().y)));
	}

	ImGui::SeparatorText("Development");
	const std::filesystem::path _script = _actor ? Viewport::ScriptOf(ClassNameOf(*_actor)) : std::filesystem::path();
	if (_item("Open Actor Class", nullptr, !_script.empty(), _actor ? "The header of its script class in Visual Studio (greyed: an engine class, not a script)."
		: "The header of the active actor's script class in Visual Studio."))
		OpenSolution(_script);
}
