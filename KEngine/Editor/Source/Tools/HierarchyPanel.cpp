#include "EditorContext.h"
#include "EditorScene.h"
#include "EditorPanels.h"
#include "EditorWidgets.h"
#include "Reflection/Reflection.h"
#include "Scene/Scene.h"
#include "Managers/LevelManager.h"
#include "Components/CameraComponent.h"
#include "UI/Widgets/Widget.h"
#include "Shortcuts.h"
#include "EditorAssets.h"
#include "EditorTheme.h"
#include "Actors/Actor.h"
#include <imgui.h>

using namespace Krampus;

namespace
{

	constexpr const char*	DRAG_PAYLOAD	= "KRAMPUS_ACTOR";
	constexpr const char*	DRAG_WIDGET		= "KRAMPUS_WIDGET";

	// What the HUD tree asks for during a frame (done after it is drawn).
	struct WidgetOps
	{
		Widget*								toDelete	= nullptr;
		Widget*								dragged		= nullptr;
		Widget*								dropTarget	= nullptr;	// null with dragged set = make root
		std::unordered_map<Widget*, Widget*>	parentOf;
	};

	bool IsWidgetDescendantOf(const WidgetOps& _ops, Widget* _widget, Widget* _ancestor)
	{
		for (Widget* _current = _widget; _current; )
		{
			if (_current == _ancestor) return true;
			const auto _it = _ops.parentOf.find(_current);
			_current = _it == _ops.parentOf.end() ? nullptr : _it->second;
		}
		return false;
	}

	struct HierarchyState
	{
		EditorContext*									context;
		std::unordered_map<Actor*, Actor*>				parentOf;
		Actor*											toDelete	= nullptr;
		Actor*											dragged		= nullptr;
		Actor*											dropTarget	= nullptr;	// null with dragged set = make root
		std::vector<Actor*>								order;					// the actors as listed, top to bottom (Shift+click)
	};

	std::vector<Actor*>	g_lastOrder;	// the list of the frame before: a Shift+click selects what lies between two lines of it

	// What the Hierarchy remembers from one frame to the next.
	struct HierarchyMemory
	{
		Actor*						renaming		= nullptr;	// F2: its line shows a text field
		char						renameBuffer[128]	= "";
		bool						renameFocus		= false;	// give the field the keyboard on its first frame
		Actor*						lastSelected	= nullptr;
		bool						clickedHere		= false;	// the selection changed by a click in this panel: no need to scroll
		Actor*						reveal			= nullptr;	// selected elsewhere: open its parents and scroll to it
		std::unordered_set<Actor*>	revealPath;					// the parents of reveal, opened this frame
	} memory;

	// A small symbol before the name: what the actor is, from its components. The color comes from its class.
	void DrawActorIcon(Actor* _actor)
	{
		const char* _glyph = "\xE2\x97\x8F";	// a dot
		for (const auto& _component : _actor->GetComponents())
		{
			const std::string _class = _component->ClassName();
			if (_class.find("Camera") != std::string::npos)			{ _glyph = "\xE2\x97\x8E"; break; }	// a bullseye (the font only has 2190-21FF and 2500-26FF)
			if (_class.find("Light") != std::string::npos)			{ _glyph = "\xE2\x98\x80"; break; }	// a sun
			if (_class.find("Sound") != std::string::npos)			{ _glyph = "\xE2\x99\xAA"; break; }	// a note
			if (_class.find("Particle") != std::string::npos)		{ _glyph = "\xE2\x98\x84"; break; }	// a comet
			if (_class.find("Sprite") != std::string::npos)			_glyph = "\xE2\x96\xA0";			// a square, unless something above follows
		}
		// The same hue for every actor of a class, from its name.
		const float _hue = static_cast<float>(std::hash<std::string>{}(std::string(_actor->ClassName())) % 360) / 360.f;
		ImGui::TextColored(ImColor::HSV(_hue, 0.45f, 0.95f, _actor->IsHiddenInEditor() ? 0.4f : 1.f), "%s", EditorTheme::Symbol(_glyph, "-"));
		EditorUI::Tooltip(("Class " + std::string(_actor->ClassName())).c_str());
	}

	// The eye and the lock at the right of a line.
	void DrawActorToggles(EditorContext& _context, Actor* _actor)
	{
		const float _size = ImGui::GetTextLineHeight() + 4.f;	// as high as the text: the line keeps its height
		ImGui::SameLine(ImGui::GetContentRegionMax().x - _size * 2.f - ImGui::GetStyle().ItemSpacing.x);
		// _on / _off: the undo step and the log ("Hide" / "Show"); the first letter of _on stands for the symbol if the font lacks it.
		const auto _toggle = [&](const char* _id, const char* _glyph, Bool& _value, const std::string& _on, const std::string& _off, const char* _tip)
		{
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.f, 0.f));
			ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.f, 0.f, 0.f, 0.f));
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(_value ? ImGuiCol_Text : ImGuiCol_TextDisabled));
			const bool _clicked = ImGui::Button((std::string(EditorTheme::Symbol(_glyph, _on.substr(0, 1).c_str())) + _id).c_str(), ImVec2(_size, ImGui::GetTextLineHeight()));
			ImGui::PopStyleVar();
			if (_clicked)
			{
				const std::string _label = (_value ? _off : _on) + " " + _actor->GetName();
				_context.history.Record(_context, _label);
				_value = !_value;
				LOG(VerbosityType::Log, "Hierarchy: " + _label);
			}
			ImGui::PopStyleColor(2);
			EditorUI::Tooltip(_tip);
		};
		_toggle("##hidden", _actor->editorHidden ? "\xE2\x97\x8B" : "\xE2\x97\x89", _actor->editorHidden, "Hide", "Show",
			"Hidden in the editor: not drawn in the Viewport and not picked there (with its children). The game shows it. Saved in the scene.");
		ImGui::SameLine();
		_toggle("##locked", "\xE2\x9A\xBF", _actor->editorLocked, "Lock", "Unlock",
			"Locked: a click or a rectangle in the Viewport does not select it (nor its children). The Hierarchy still does. Saved in the scene.");
	}

	void StartRename(Actor* _actor)
	{
		memory.renaming = _actor;
		memory.renameFocus = true;
		std::snprintf(memory.renameBuffer, sizeof(memory.renameBuffer), "%s", _actor->GetName().c_str());
	}

	// The text field of the line being renamed: Enter or a click elsewhere keeps the name, Esc cancels.
	void DrawRenameField(EditorContext& _context, Actor* _actor)
	{
		if (memory.renameFocus) { ImGui::SetKeyboardFocusHere(); memory.renameFocus = false; }
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - (ImGui::GetTextLineHeight() + 4.f) * 2.f - ImGui::GetStyle().ItemSpacing.x * 2.f);
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, 0.f));	// keeps the line height
		const bool _enter = ImGui::InputText("##rename", memory.renameBuffer, sizeof(memory.renameBuffer), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
		ImGui::PopStyleVar();
		if (!_enter && !ImGui::IsItemDeactivated()) return;

		const std::string _name = memory.renameBuffer;
		if (!ImGui::IsKeyPressed(ImGuiKey_Escape) && !_name.empty() && _name != _actor->GetName())
		{
			_context.history.Record(_context, "Rename " + _actor->GetName());
			LOG(VerbosityType::Log, "Hierarchy: " + _actor->GetName() + " renamed " + _name);
			_actor->SetName(_name);
		}
		memory.renaming = nullptr;
	}

	// A click on an actor of the list: Ctrl adds or removes it, Shift selects from the one shown in the Inspector to it, else only it.
	void ClickActor(EditorContext& _context, Actor* _actor)
	{
		memory.clickedHere = true;
		const ImGuiIO& _io = ImGui::GetIO();
		if (_io.KeyCtrl) { _context.ToggleSelected(_actor); return; }
		if (_io.KeyShift && _context.selected)
		{
			const auto _from = std::find(g_lastOrder.begin(), g_lastOrder.end(), _context.selected);
			const auto _to = std::find(g_lastOrder.begin(), g_lastOrder.end(), _actor);
			if (_from != g_lastOrder.end() && _to != g_lastOrder.end())
			{
				const auto [_first, _last] = std::minmax(_from, _to);
				for (auto _it = _first; _it <= _last; ++_it) _context.AddToSelection(*_it);
				_context.AddToSelection(_actor);	// the clicked one is shown in the Inspector
				return;
			}
		}
		_context.Select(_actor);
	}

	/// <returns>True when _text has _needle in it, whatever the case (an empty needle is in everything).</returns>
	bool ContainsNoCase(const std::string& _text, const std::string& _needle)
	{
		return std::search(_text.begin(), _text.end(), _needle.begin(), _needle.end(),
			[](const char _a, const char _b) { return std::tolower(static_cast<unsigned char>(_a)) == std::tolower(static_cast<unsigned char>(_b)); }) != _text.end();
	}

	bool IsDescendantOf(const HierarchyState& _state, Actor* _actor, Actor* _ancestor)
	{
		for (Actor* _current = _actor; _current; )
		{
			if (_current == _ancestor) return true;
			const auto _it = _state.parentOf.find(_current);
			_current = _it == _state.parentOf.end() ? nullptr : _it->second;
		}
		return false;
	}

	void DrawWidgetNode(EditorContext& _context, Widget* _widget, WidgetOps& _ops)
	{
		ImGuiTreeNodeFlags _flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen;
		if (_widget->GetChildren().empty()) _flags |= ImGuiTreeNodeFlags_Leaf;
		if (_context.selectedWidget == _widget) _flags |= ImGuiTreeNodeFlags_Selected;

		const bool _open = ImGui::TreeNodeEx(_widget, _flags, "%s", _widget->GetName().c_str());

		if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
		{
			_context.selectedWidget = _widget;
			_context.selected = nullptr;
			LOG(VerbosityType::Verbose, "Hierarchy: selected widget " + _widget->GetName());
		}

		// Drag a widget onto another one to attach it (it then moves with it).
		if (ImGui::BeginDragDropSource())
		{
			ImGui::SetDragDropPayload(DRAG_WIDGET, &_widget, sizeof(Widget*));
			ImGui::Text("%s", _widget->GetName().c_str());
			ImGui::EndDragDropSource();
		}
		if (ImGui::BeginDragDropTarget())
		{
			if (const ImGuiPayload* _peek = ImGui::AcceptDragDropPayload(DRAG_WIDGET, ImGuiDragDropFlags_AcceptPeekOnly | ImGuiDragDropFlags_AcceptNoDrawDefaultRect))
			{
				Widget* _moved = *static_cast<Widget**>(_peek->Data);
				const bool _ok = !IsWidgetDescendantOf(_ops, _widget, _moved);
				ImGui::SetTooltip(_ok ? "Attach %s to %s" : "%s cannot be attached to %s (it would contain itself)", _moved->GetName().c_str(), _widget->GetName().c_str());
			}
			if (const ImGuiPayload* _payload = ImGui::AcceptDragDropPayload(DRAG_WIDGET))
			{
				_ops.dragged = *static_cast<Widget**>(_payload->Data);
				_ops.dropTarget = _widget;
			}
			ImGui::EndDragDropTarget();
		}

		if (ImGui::BeginPopupContextItem())
		{
			if (ImGui::MenuItem("Delete"))
				_ops.toDelete = _widget;
			if (_ops.parentOf.contains(_widget) && ImGui::MenuItem("Unparent"))
			{
				_ops.dragged = _widget;
				_ops.dropTarget = nullptr;
			}
			ImGui::EndPopup();
		}

		if (_open)
		{
			for (Widget* _child : _widget->GetChildren())
				DrawWidgetNode(_context, _child, _ops);
			ImGui::TreePop();
		}
	}

	void DrawActorNode(HierarchyState& _state, Actor* _actor)
	{
		ImGuiTreeNodeFlags _flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen;
		if (_actor->GetChildren().empty()) _flags |= ImGuiTreeNodeFlags_Leaf;
		if (_state.context->IsSelected(_actor)) _flags |= ImGuiTreeNodeFlags_Selected;
		_state.order.push_back(_actor);
		if (memory.revealPath.contains(_actor)) ImGui::SetNextItemOpen(true);

		// The name, the icon and the buttons are drawn over the line after it (the line still takes the clicks and drags).
		ImGui::SetNextItemAllowOverlap();
		const bool _open = ImGui::TreeNodeEx(_actor, _flags, "");
		if (memory.reveal == _actor)
		{
			if (!ImGui::IsItemVisible()) ImGui::SetScrollHereY(0.5f);
			memory.reveal = nullptr;
		}

		if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
		{
			ClickActor(*_state.context, _actor);
			LOG(VerbosityType::Verbose, "Hierarchy: selected actor " + _actor->GetName() + " (" + std::to_string(_state.context->selection.size()) + " selected)");
		}
		if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen())
			_state.context->focusRequested = true;	// the Viewport frames it

		if (ImGui::BeginDragDropSource())
		{
			ImGui::SetDragDropPayload(DRAG_PAYLOAD, &_actor, sizeof(Actor*));
			ImGui::TextUnformatted(_actor->GetName().c_str());
			ImGui::EndDragDropSource();
		}
		if (ImGui::BeginDragDropTarget())
		{
			// While the mouse is over this actor: say what the drop will do.
			if (const ImGuiPayload* _peek = ImGui::AcceptDragDropPayload(DRAG_PAYLOAD, ImGuiDragDropFlags_AcceptPeekOnly | ImGuiDragDropFlags_AcceptNoDrawDefaultRect))
			{
				Actor* _moved = *static_cast<Actor**>(_peek->Data);
				const bool _ok = !IsDescendantOf(_state, _actor, _moved);
				ImGui::SetTooltip(_ok ? "Attach %s to %s" : "%s cannot be attached to %s (it would contain itself)", _moved->GetName().c_str(), _actor->GetName().c_str());
			}
			if (const ImGuiPayload* _payload = ImGui::AcceptDragDropPayload(DRAG_PAYLOAD))
			{
				_state.dragged = *static_cast<Actor**>(_payload->Data);
				_state.dropTarget = _actor;
			}
			ImGui::EndDragDropTarget();
		}

		if (ImGui::BeginPopupContextItem())
		{
			if (ImGui::MenuItem("Rename", Shortcuts::Text("Rename Actor").c_str()))
				StartRename(_actor);
			if (ImGui::MenuItem("Delete"))
				_state.toDelete = _actor;
			if (_state.parentOf.contains(_actor) && ImGui::MenuItem("Unparent"))
			{
				_state.dragged = _actor;
				_state.dropTarget = nullptr;
			}
			ImGui::EndPopup();
		}

		ImGui::PushID(_actor);
		ImGui::SameLine();
		DrawActorIcon(_actor);
		ImGui::SameLine();
		if (memory.renaming == _actor)
			DrawRenameField(*_state.context, _actor);
		else if (_actor->IsHiddenInEditor())
			ImGui::TextDisabled("%s", _actor->GetName().c_str());
		else
			ImGui::TextUnformatted(_actor->GetName().c_str());
		DrawActorToggles(*_state.context, _actor);
		ImGui::PopID();

		if (_open)
		{
			// Copy: reparenting or deleting happens after the loop, but keep the draw safe anyway.
			const std::vector<Actor*> _children = _actor->GetChildren();
			for (Actor* _child : _children)
				DrawActorNode(_state, _child);
			ImGui::TreePop();
		}
	}
}

void Krampus::DrawHierarchyPanel(EditorContext& _context)
{
	if (ImGui::Begin("Hierarchy"))
	{
		if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && Shortcuts::Pressed("Delete Selection"))
			DeleteSelection(_context);

		Level* _level = _context.GetLevel();
		if (_level)
		{
			HierarchyState _state;
			_state.context = &_context;

			std::vector<Actor*> _actors;
			for (const std::unique_ptr<Actor>& _actor : _level->GetActorManager().GetActors())
				_actors.push_back(_actor.get());

			// A selection from before a level change or a delete must not be used.
			if (_context.selected && std::find(_actors.begin(), _actors.end(), _context.selected) == _actors.end())
				_context.selected = nullptr;

			for (Actor* _actor : _actors)
				for (Actor* _child : _actor->GetChildren())
					_state.parentOf[_child] = _actor;

			// Pointers kept from an earlier frame are only used while their actor is still in the level (undo reloads it).
			const auto _alive = [&](Actor* _actor) { return std::find(_actors.begin(), _actors.end(), _actor) != _actors.end(); };
			if (memory.renaming && !_alive(memory.renaming)) memory.renaming = nullptr;
			if (_context.selected != memory.lastSelected)
			{
				if (!memory.clickedHere && _context.selected) memory.reveal = _context.selected;	// picked in the Viewport
				memory.lastSelected = _context.selected;
			}
			memory.clickedHere = false;
			memory.revealPath.clear();
			if (memory.reveal && !_alive(memory.reveal)) memory.reveal = nullptr;
			if (memory.reveal)
				for (auto _parent = _state.parentOf.find(memory.reveal); _parent != _state.parentOf.end(); _parent = _state.parentOf.find(_parent->second))
					memory.revealPath.insert(_parent->second);

			if (_context.selected && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && Shortcuts::Pressed("Rename Actor"))
				StartRename(_context.selected);

			if (ImGui::Button("+ Add Actor"))
				ImGui::OpenPopup("AddActor");
			if (ImGui::BeginPopup("AddActor"))
			{
				for (ClassInfo* _class : ClassRegistry::GetActorClasses())
				{
					if (!ImGui::MenuItem(_class->name.c_str())) continue;

					_context.history.Record(_context, "Add " + _class->name);
					Actor* _actor = _class->factory(_level);
					LOG(VerbosityType::Log, "Hierarchy: added actor " + _class->name);
					_actor->SetPosition(_context.cameraCenter); // where the Viewport looks
					_context.Select(_actor);
				}
				ImGui::EndPopup();
			}

			// Search: the actors whose name has the text, in a flat list (their parents may not match).
			static char _search[64] = "";
			ImGui::SameLine();
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::InputTextWithHint("##actorSearch", "Search actors...", _search, sizeof(_search));
			EditorUI::Tooltip("Shows only the actors whose name contains this text.");
			ImGui::Separator();

			if (_search[0] != '\0')
			{
				int _shown = 0;
				for (Actor* _actor : _actors)
				{
					const std::string _name = _actor->GetName();
					if (!ContainsNoCase(_name, _search)) continue;
					++_shown;
					ImGui::PushID(_actor);
					_state.order.push_back(_actor);
					if (ImGui::Selectable(_name.c_str(), _context.IsSelected(_actor)))
						ClickActor(_context, _actor);
					ImGui::PopID();
				}
				if (_shown == 0) ImGui::TextDisabled("No actor named like \"%s\"", _search);
			}
			else
			{
				for (Actor* _actor : _actors)
					if (!_state.parentOf.contains(_actor))
						DrawActorNode(_state, _actor);
				if (_actors.empty())
					ImGui::TextDisabled("The scene is empty: + Add Actor");
			}
			g_lastOrder = _state.order;
			memory.reveal = nullptr;	// not drawn (a search is on): forgotten

			// HUD: the screen widgets of the level (drawn in the HUD view, not in the world).
			ImGui::Separator();
			WidgetOps _widgetOps;
			if (ImGui::CollapsingHeader("HUD", ImGuiTreeNodeFlags_DefaultOpen))
			{
				if (ImGui::Button("+ Add Widget"))
					ImGui::OpenPopup("AddWidget");
				if (ImGui::BeginPopup("AddWidget"))
				{
					for (ClassInfo* _class : ClassRegistry::GetWidgetClasses())
					{
						if (!ImGui::MenuItem(_class->name.c_str())) continue;
						_context.history.Record(_context, "Add " + _class->name);
						_context.selectedWidget = _class->widgetFactory(_level);
						LOG(VerbosityType::Log, "Hierarchy: added widget " + _class->name);
						_context.selected = nullptr;
					}
					ImGui::EndPopup();
				}

				std::vector<Widget*> _widgets;
				std::unordered_set<Widget*> _childWidgets;
				for (const std::unique_ptr<Widget>& _widget : _level->GetHUD().GetWidgets())
				{
					_widgets.push_back(_widget.get());
					for (Widget* _child : _widget->GetChildren())
						_childWidgets.insert(_child);
					for (Widget* _child : _widget->GetChildren())
						_widgetOps.parentOf[_child] = _widget.get();
				}

				// A selection from before a level change must not be used.
				if (_context.selectedWidget && std::find(_widgets.begin(), _widgets.end(), _context.selectedWidget) == _widgets.end())
					_context.selectedWidget = nullptr;

				for (Widget* _widget : _widgets)
					if (!_childWidgets.contains(_widget))
						DrawWidgetNode(_context, _widget, _widgetOps);
				if (_widgets.empty())
					ImGui::TextDisabled("No widget in this level");

				if (_widgetOps.toDelete)
				{
					Widget* _widgetToDelete = _widgetOps.toDelete;
					_context.history.Record(_context, "Delete " + _widgetToDelete->GetName());
					LOG(VerbosityType::Log, "Hierarchy: deleting widget " + _widgetToDelete->GetName());
					if (_context.selectedWidget == _widgetToDelete) _context.selectedWidget = nullptr;
					for (const std::unique_ptr<Widget>& _other : _level->GetHUD().GetWidgets())
						_other->RemoveChild(_widgetToDelete);
					_widgetToDelete->Destroy();
				}
			}

			// Empty area below the tree: drop here to make an actor a root again.
			const ImVec2 _rest = ImGui::GetContentRegionAvail();
			ImGui::InvisibleButton("##root_drop", ImVec2(_rest.x, std::max(_rest.y, 24.f)));
			if (ImGui::BeginDragDropTarget())
			{
				if (const ImGuiPayload* _payload = ImGui::AcceptDragDropPayload(DRAG_PAYLOAD))
				{
					_state.dragged = *static_cast<Actor**>(_payload->Data);
					_state.dropTarget = nullptr;
				}
				if (const ImGuiPayload* _widgetPayload = ImGui::AcceptDragDropPayload(DRAG_WIDGET))
				{
					_widgetOps.dragged = *static_cast<Widget**>(_widgetPayload->Data);
					_widgetOps.dropTarget = nullptr;
				}
				// A file of the Content browser: an actor made from it, where the Viewport looks.
				std::filesystem::path _asset;
				if (const ImGuiPayload* _assetPayload = ImGui::AcceptDragDropPayload(DRAG_ASSET)) _asset = static_cast<const char*>(_assetPayload->Data);
				ImGui::EndDragDropTarget();
				if (!_asset.empty() && !_context.playing) SpawnFromAsset(_context, _asset, _context.cameraCenter);
			}

			// Widget dropped on a widget (attach) or on the empty area (detach).
			if (_widgetOps.dragged)
			{
				Widget* _moved = _widgetOps.dragged;
				const auto _oldParent = _widgetOps.parentOf.find(_moved);
				Widget* _currentParent = _oldParent == _widgetOps.parentOf.end() ? nullptr : _oldParent->second;
				const bool _cycle = _widgetOps.dropTarget && IsWidgetDescendantOf(_widgetOps, _widgetOps.dropTarget, _moved);
				if (!_cycle && _currentParent != _widgetOps.dropTarget)
				{
					_context.history.Record(_context, "Reparent " + _moved->GetName());
					LOG(VerbosityType::Log, "Hierarchy: widget " + _moved->GetName() + (_widgetOps.dropTarget ? " attached to " + _widgetOps.dropTarget->GetName() : std::string(" detached")));
					if (_currentParent) _currentParent->RemoveChild(_moved);
					if (_widgetOps.dropTarget) _widgetOps.dropTarget->AddChild(_moved);
				}
			}

			if (_state.dragged)
			{
				const auto _old = _state.parentOf.find(_state.dragged);
				const bool _cycle = _state.dropTarget && IsDescendantOf(_state, _state.dropTarget, _state.dragged);
				Actor* _currentParent = _old == _state.parentOf.end() ? nullptr : _old->second;
				if (!_cycle && _currentParent != _state.dropTarget)	// already attached there: nothing to do
				{
					_context.history.Record(_context, "Reparent " + _state.dragged->GetName());
					LOG(VerbosityType::Log, "Hierarchy: " + _state.dragged->GetName() + (_state.dropTarget ? " attached to " + _state.dropTarget->GetName() : std::string(" detached")));
					if (_old != _state.parentOf.end()) _old->second->RemoveChild(_state.dragged);
					if (_state.dropTarget) _state.dropTarget->AddChild(_state.dragged);
				}
			}

			if (_state.toDelete)
			{
				_context.history.Record(_context, "Delete " + _state.toDelete->GetName());
				LOG(VerbosityType::Log, "Hierarchy: deleting actor " + _state.toDelete->GetName());
				const auto _parent = _state.parentOf.find(_state.toDelete);
				if (_parent != _state.parentOf.end()) _parent->second->RemoveChild(_state.toDelete);
				if (_context.selected == _state.toDelete) _context.selected = nullptr;
				_state.toDelete->Destroy();
			}
		}
	}
	ImGui::End();
}
