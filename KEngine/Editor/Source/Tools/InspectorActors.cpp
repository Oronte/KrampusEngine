#include "EditorContext.h"
#include "EditorTools.h"
#include "EditorPanels.h"
#include "EditorWidgets.h"
#include "EditorThumbnails.h"
#include "Reflection/Reflection.h"
#include "Graphics/Resources/Animation.h"
#include "UI/Widgets/Widget.h"
#include "Actors/Actor.h"
#include "Components/InputComponent.h"
#include "Managers/InputManager.h"
#include "Graphics/Shapes/ShapeAssets.h"
#include "Graphics/Shaders/ShaderMaterial.h"
#include "EditorTheme.h"
#include "GameplayTagWidgets.h"
#include "Components/GameplayTagComponent.h"
#include <imgui.h>
#include <algorithm>
#include <functional>
#include "InspectorInternal.h"
#include "EditorIcons.h"
#include "InspectorSearch.h"
#include "InspectorTools.h"
#include "InspectorSettings.h"
#include <imgui_internal.h>
#include "Shortcuts.h"

using namespace Krampus;
using namespace Krampus::InspectorInternal;

namespace
{
	template <typename C>
	bool HasComponentOfClass(const std::vector<std::unique_ptr<C>>& _components, const std::string& _className)
	{
		for (const std::unique_ptr<C>& _component : _components)
			if (ClassNameOf(*_component) == _className)
				return true;
		return false;
	}



	// ---- The panel: a header (icon, name, active, class), the list of components, the search, the details, a status bar.
	// One Inspector for now: its state lives here (phase 8 may give each Inspector its own).
	struct InspectorState
	{
		char			search[128]	= "";
		bool			focusSearch	= false;	// Ctrl+F: the search field takes the keyboard next frame
		bool			showAll		= true;		// the actor and every component; off: only the row picked in the list
		std::string		focus;					// the row picked in the list: "" the actor itself, else a component class
		std::string		scrollTo;				// a section to bring into view next frame ("#actor" or a component class)
		PropertySearch	search_;				// what DrawProperties filters with while a search is typed
		bool			pasteAsNew	= false;	// the self row's menu asked to add the copied component (done after the list)
		std::vector<Actor*>	others;				// multi-selection: the other selected actors (edits go to them too)
		std::vector<Actor*>	otherRoots;			// the same without those whose parent is selected (moved once, by the parent)
		// Copy of a component's values (right click: Copy values), pasted on a component of the same class.
		std::string		copiedClass;
		std::vector<std::pair<std::string, PropertyValue>>	copiedValues;
	} state;

	IGameObject* ComponentOn(Actor& _actor, const std::string& _class)
	{
		for (const std::unique_ptr<Component>& _component : _actor.GetComponents())
			if (ClassNameOf(*_component) == _class) return _component.get();
		return nullptr;
	}

	// The same component on every other selected actor, or empty when one of them lacks it (or only one actor is selected).
	std::vector<IGameObject*> PeersOf(const std::string& _class)
	{
		std::vector<IGameObject*> _peers;
		for (Actor* _other : state.others)
			if (IGameObject* _component = ComponentOn(*_other, _class)) _peers.push_back(_component);
		return _peers;
	}

	bool OnAllOthers(const std::string& _class) { return PeersOf(_class).size() == state.others.size(); }

	// Right click of a component (list row and section header): Copy / Paste values, Reset, Remove. Changes go to every selected actor.
	template <typename C>
	void DrawComponentMenuItems(C& _component, C*& _toRemove)
	{
		const std::string _class = ClassNameOf(_component);
		const ClassInfo* _info = ClassRegistry::Find(_class);
		std::vector<IGameObject*> _targets{ &_component };
		if constexpr (std::is_base_of_v<Component, C>) for (IGameObject* _peer : PeersOf(_class)) _targets.push_back(_peer);
		const std::string _all = _targets.size() > 1 ? " (" + std::to_string(_targets.size()) + " actors)" : "";

		if (ImGui::MenuItem("Copy values") && _info)
		{
			state.copiedClass = _class;
			state.copiedValues.clear();
			for (const PropertyInfo* _property : _info->GetProperties())
				if (!_property->readOnly) state.copiedValues.emplace_back(_property->name, _property->get(&_component));
		}
		EditorUI::Tooltip("Keeps every value of this component, to paste them on a component of the same class (this actor or another).");
		if (ImGui::MenuItem(("Paste values" + _all).c_str(), nullptr, false, state.copiedClass == _class && _info))
		{
			RecordEdit("Paste " + _class);
			for (IGameObject* _target : _targets)
				for (const auto& [_name, _value] : state.copiedValues)
					for (const PropertyInfo* _property : _info->GetProperties())
						if (_property->name == _name) _property->set(_target, _value);
			Flash("section." + _class);
		}
		EditorUI::Tooltip(state.copiedClass.empty() ? "Copy the values of a component first." : state.copiedClass == _class ? "Puts the copied values here." : ("The copy is of a " + state.copiedClass + ".").c_str());
		if (ImGui::MenuItem(("Reset to defaults" + _all).c_str()))
		{
			RecordEdit("Reset " + _class);
			for (IGameObject* _target : _targets)
				if (!ResetToDefaults(*_target)) { Notify("No default values known for " + _class, NotifyType::Warning); break; }
			Flash("section." + _class);
		}
		EditorUI::Tooltip("Back to the values of a new component of this class (references are kept). Ctrl+Z undoes it.");
		ImGui::Separator();
		if (ImGui::MenuItem(("Remove Component" + _all).c_str())) _toRemove = &_component;
		EditorUI::Tooltip("Removes this component from the object (and from the other selected actors). Ctrl+Z puts it back.");
	}

	const char* IconOfClass(const std::string& _class)
	{
		const ClassInfo* _info = ClassRegistry::Find(_class);
		return _info ? Icons::Find(_info->icon) : "";
	}

	// The icon of an actor or a widget: the one of its first component that has one (a camera, a light...), else an actor.
	template <typename Owner>
	const char* IconOfOwner(Owner& _owner)
	{
		for (const auto& _component : _owner.GetComponents())
			if (const char* _icon = IconOfClass(ClassNameOf(*_component)); *_icon) return _icon;
		return Icons::Find("Actor");
	}

	template <typename Owner>
	void DrawHeader(EditorContext& _context, Owner& _owner, const char* _kind)
	{
		if (const char* _icon = IconOfOwner(_owner); *_icon)
		{
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(_icon);
			ImGui::SameLine();
		}
		const bool _several = !state.others.empty();
		// The name is applied on Enter or when the field is left: references and event lists find objects by name.
		char _name[128];
		std::snprintf(_name, sizeof(_name), "%s", _several ? (std::to_string(state.others.size() + 1) + " actors").c_str() : _owner.GetName().c_str());
		ImGui::SetNextItemWidth(-(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x));
		ImGui::BeginDisabled(_several);	// one name per actor: renamed one at a time
		const bool _entered = ImGui::InputText("##name", _name, sizeof(_name), ImGuiInputTextFlags_EnterReturnsTrue);
		ImGui::EndDisabled();
		if (!_several && (_entered || ImGui::IsItemDeactivatedAfterEdit()) && _owner.GetName() != _name)
		{
			RecordEdit("Rename", KeyOf(&_owner, "name"));
			_owner.SetName(String(_name));
		}
		EditorUI::Tooltip(_several ? "Several actors are selected: rename them one at a time (F2 in the World Outliner)."
			: "The name of the object, applied with Enter or when you leave the field. Event lists, scripts and network ids find objects by name: keep it unique.");
		ImGui::SameLine();
		bool _active = _owner.IsActive();
		bool _mixed = false;
		if constexpr (std::is_base_of_v<Actor, Owner>) for (Actor* _other : state.others) _mixed |= _other->IsActive() != _active;
		if (_mixed) ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, true);
		const bool _toggled = ImGui::Checkbox("##active", &_active);
		if (_mixed) ImGui::PopItemFlag();
		if (_toggled)
		{
			LOG(VerbosityType::Verbose, "Inspector: " + _owner.GetName() + (_active ? " activated" : " deactivated"));
			RecordEdit(_active ? "Activate" : "Deactivate");
			_owner.SetActive(_active);
			if constexpr (std::is_base_of_v<Actor, Owner>) for (Actor* _other : state.others) _other->SetActive(_active);
		}
		EditorUI::Tooltip(_mixed ? "Active on some of the selected actors only. A click sets it on all."
			: "Active. Off: the object and its components are not updated nor drawn (it stays in the scene).");

		bool _sameClass = true;
		if constexpr (std::is_base_of_v<Actor, Owner>) for (Actor* _other : state.others) _sameClass &= ClassNameOf(*_other) == ClassNameOf(_owner);
		ImGui::TextDisabled("%s  %s", _several ? "Actors" : _kind, _sameClass ? ClassNameOf(_owner).c_str() : "(several classes)");
		EditorUI::Tooltip(_sameClass ? "The C++ class of the object." : "The selected actors are of different classes: only what they share is shown.");
		if (_several)
		{
			ImGui::SameLine();
			ImGui::TextDisabled("  |  edits go to all %d", static_cast<int>(state.others.size()) + 1);
			EditorUI::Tooltip("Several actors are selected: the values shown are the last clicked one's (\"Multiple Values\" where they differ), and a change goes to all of them in one undo step.");
		}
	}

	// The rows of the list: the actor itself, then its components. A click picks a row: shows only it, or scrolls to it (Show all).
	template <typename Owner, typename C>
	C* DrawComponentList(Owner& _owner, const std::vector<std::unique_ptr<C>>& _components)
	{
		C* _toRemove = nullptr;
		// Several actors: only the components they all have (the others cannot be edited together).
		std::vector<C*> _shown;
		for (const std::unique_ptr<C>& _component : _components)
			if (state.others.empty() || OnAllOthers(ClassNameOf(*_component))) _shown.push_back(_component.get());
		const int _hidden = static_cast<int>(_components.size() - _shown.size());
		ImGui::AlignTextToFramePadding();
		if (state.others.empty()) ImGui::TextDisabled("Components (%d)", static_cast<int>(_components.size()));
		else
		{
			ImGui::TextDisabled("Common components (%d)", static_cast<int>(_shown.size()));
			if (_hidden > 0) EditorUI::Tooltip((std::to_string(_hidden) + " component(s) of the shown actor are not on every selected actor: hidden.").c_str());
		}
		const float _toggleWidth = ImGui::CalcTextSize("Show all").x + ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x;
		ImGui::SameLine(ImGui::GetContentRegionMax().x - _toggleWidth);
		ImGui::Checkbox("Show all", &state.showAll);
		EditorUI::Tooltip("On: the actor and all its components below, a click in the list scrolls to one. Off: only the row picked in the list.");

		std::vector<std::string> _ids{ "" };
		for (C* _component : _shown) _ids.push_back(ClassNameOf(*_component));
		const auto _pick = [](const std::string& _id) { state.focus = _id; state.scrollTo = _id.empty() ? "#actor" : _id; };

		const float _rowHeight = ImGui::GetFrameHeight();
		const int _visibleRows = std::min(static_cast<int>(_ids.size()), static_cast<int>(InspectorPrefs().componentListRows));
		ImGui::BeginChild("##componentList", ImVec2(0.f, _visibleRows * (_rowHeight + ImGui::GetStyle().ItemSpacing.y) + ImGui::GetStyle().WindowPadding.y * 2.f), ImGuiChildFlags_Borders);
		if (ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput)
		{
			const auto _at = std::find(_ids.begin(), _ids.end(), state.focus);
			const int _index = _at == _ids.end() ? 0 : static_cast<int>(_at - _ids.begin());
			if (Shortcuts::Pressed("Inspector: Previous Component", true) && _index > 0) _pick(_ids[_index - 1]);
			if (Shortcuts::Pressed("Inspector: Next Component", true) && _index + 1 < static_cast<int>(_ids.size())) _pick(_ids[_index + 1]);
		}

		for (size_t _i = 0; _i < _ids.size(); ++_i)
		{
			C* _component = _i == 0 ? nullptr : _shown[_i - 1];
			const std::string& _id = _ids[_i];
			ImGui::PushID(_i == 0 ? "#actor" : _id.c_str());
			const ImVec2 _start = ImGui::GetCursorPos();
			if (ImGui::Selectable("##row", state.focus == _id, ImGuiSelectableFlags_AllowOverlap, ImVec2(0.f, _rowHeight))) _pick(_id);
			if (_component && ImGui::BeginPopupContextItem("##rowMenu"))
			{
				if (ImGui::MenuItem("Show only this")) { state.showAll = false; _pick(_id); }
				EditorUI::Tooltip("Turns Show all off and shows this component alone.");
				ImGui::Separator();
				DrawComponentMenuItems(*_component, _toRemove);
				ImGui::EndPopup();
			}
			if (!_component && ImGui::BeginPopupContextItem("##selfMenu"))
			{
				// A copied component this actor lacks: added with the copied values.
				const bool _canPaste = !state.copiedClass.empty() && !HasComponentOfClass(_components, state.copiedClass);
				if (ImGui::MenuItem(("Paste as new component" + (state.copiedClass.empty() ? std::string() : " (" + state.copiedClass + ")")).c_str(), nullptr, false, _canPaste))
					state.pasteAsNew = true;
				EditorUI::Tooltip(state.copiedClass.empty() ? "Copy the values of a component first (right click on it)."
					: _canPaste ? "Adds the copied component with its values." : "This object already has that component: paste its values on it instead.");
				ImGui::EndPopup();
			}
			if (state.focus == _id && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY();

			ImGui::SetCursorPos(ImVec2(_start.x, _start.y));
			if (_component)
			{
				bool _on = _component->IsActive();
				std::vector<C*> _same{ _component };
				if constexpr (std::is_base_of_v<Component, C>)
					for (IGameObject* _peer : PeersOf(_id)) _same.push_back(static_cast<C*>(dynamic_cast<Component*>(_peer)));
				const bool _mixed = std::any_of(_same.begin(), _same.end(), [&](C* _other) { return _other->IsActive() != _on; });
				if (_mixed) ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, true);
				if (ImGui::Checkbox("##on", &_on))
				{
					RecordEdit(_on ? "Activate " + _id : "Deactivate " + _id);
					for (C* _other : _same) _other->SetActive(_on);
				}
				if (_mixed) ImGui::PopItemFlag();
				EditorUI::Tooltip(_mixed ? "Active on some of the selected actors only. A click sets it on all." : "Active. Off: this component is not updated nor drawn.");
			}
			else ImGui::Dummy(ImVec2(ImGui::GetFrameHeight(), ImGui::GetFrameHeight()));
			ImGui::SameLine();
			ImGui::AlignTextToFramePadding();
			const char* _icon = _component ? IconOfClass(_id) : IconOfOwner(_owner);
			const std::string _shown = _component ? Reflection::ReadableName(_id) : _owner.GetName() + " (self)";
			ImGui::Text("%s%s%s", _icon, *_icon ? "  " : "", _shown.c_str());
			if (_component && HasProblem(*_component))
			{
				ImGui::SameLine();
				ImGui::TextColored(EditorUI::StateColor(NotifyType::Warning), "%s", Icons::Get(Icons::Warning, "!"));
				EditorUI::Tooltip("A value of this component has a problem: see under the property.");
			}
			const std::string _class = _component ? _id : ClassNameOf(_owner);
			if (InspectorPrefs().showCppNames)
			{
				ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(_class.c_str()).x));
				ImGui::TextDisabled("%s", _class.c_str());
			}
			ImGui::PopID();
		}
		ImGui::EndChild();
		return _toRemove;
	}

	// One component: a header (icon, name; right click: Remove), its properties, and what some classes add (material, animations).
	template <typename C>
	void DrawComponentSection(C& _component, C*& _toRemove)
	{
		const std::string _class = ClassNameOf(_component);
		ImGui::PushID(_class.c_str());
		if (state.scrollTo == _class) { ScrollHere(); Flash("section." + _class); state.scrollTo.clear(); }
		const char* _icon = IconOfClass(_class);
		if (g_search) ImGui::SetNextItemOpen(true);	// found by the search: open, under its own id (its state before is kept)
		const std::string _title = std::string(_icon) + (*_icon ? "  " : "") + Reflection::ReadableName(_class) + "###section" + (g_search ? g_search->idSuffix : "");
		const bool _open = ImGui::CollapsingHeader(_title.c_str(), ImGuiTreeNodeFlags_DefaultOpen);
		DrawFlash("section." + _class, ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
		if (const ClassInfo* _info = ClassRegistry::Find(_class); _info && !_info->description.empty()) EditorUI::Tooltip((_info->description + "\n\nC++ class: " + _class).c_str());
		if (ImGui::BeginPopupContextItem())
		{
			DrawComponentMenuItems(_component, _toRemove);
			ImGui::EndPopup();
		}
		if (_open)
		{
			if constexpr (std::is_base_of_v<Component, C>) g_peers = PeersOf(_class);
			DrawProperties(_component);
			g_peers.clear();
			// The tools of its class (InspectorTools: preview, live values, editors): one object at a time, not while searching.
			if (!g_search && g_historyContext && InspectorPrefs().showComponentTools && InspectorTools::HasTools(_component))
			{
				if (state.others.empty()) InspectorTools::DrawFor(*g_historyContext, _component);
				else ImGui::TextDisabled("Tools of this component (preview, material...): select one actor.");
			}
		}
		ImGui::PopID();
	}

	// The details: the actor's transform and properties, then its components (all, the one picked, or what the search finds).
	template <typename Owner, typename C>
	void DrawDetails(Owner& _owner, const std::vector<std::unique_ptr<C>>& _components, const char* _transformTitle, C*& _toRemove)
	{
		if (g_search || state.showAll || state.focus.empty())
		{
			if (state.scrollTo == "#actor") { ScrollHere(); state.scrollTo.clear(); }
			if (TransformMatches(_owner))
			{
				if (g_search) { ImGui::SetNextItemOpen(true); ++g_search->shown; }
				if (ImGui::CollapsingHeader((std::string(_transformTitle) + "###transform" + (g_search ? g_search->idSuffix : "")).c_str(), ImGuiTreeNodeFlags_DefaultOpen))
				{
					g_peers.assign(state.otherRoots.begin(), state.otherRoots.end());	// a child whose parent is selected moves with it
					DrawTransform(_owner);
					g_peers.clear();
				}
			}
			const ClassInfo* _class = ClassRegistry::Find(ClassNameOf(_owner));
			bool _sameClass = true;
			for (Actor* _other : state.others) _sameClass &= ClassNameOf(*_other) == ClassNameOf(_owner);
			const bool _hasProperties = _class && !_class->GetProperties().empty() && _sameClass;
			if (_hasProperties && (!g_search || CountMatches(_owner) > 0))
			{
				if (g_search) ImGui::SetNextItemOpen(true);
				if (ImGui::CollapsingHeader((Reflection::ReadableName(ClassNameOf(_owner)) + "###properties" + (g_search ? g_search->idSuffix : "")).c_str(), ImGuiTreeNodeFlags_DefaultOpen))
				{
					g_peers.assign(state.others.begin(), state.others.end());
					DrawProperties(_owner);
					g_peers.clear();
				}
				EditorUI::Tooltip("The properties of the object's own class (KPROPERTY).");
			}
		}
		for (const std::unique_ptr<C>& _component : _components)
		{
			if (!state.others.empty() && !OnAllOthers(ClassNameOf(*_component))) continue;	// not on every selected actor
			if (g_search) { if (CountMatches(*_component) == 0) continue; }
			else if (!state.showAll && state.focus != ClassNameOf(*_component)) continue;
			DrawComponentSection(*_component, _toRemove);
		}
	}

	template <typename Owner>
	void AddComponentTo(Owner& _owner, ClassInfo* _class)
	{
		if (!_class) return;
		LOG(VerbosityType::Log, "Inspector: adding " + _class->name + " to " + _owner.GetName());
		RecordEdit("Add " + _class->name);
		if constexpr (std::is_base_of_v<Actor, Owner>)
		{
			if (!HasComponentOfClass(_owner.GetComponents(), _class->name)) _class->componentFactory(&_owner);
			for (Actor* _other : state.others)	// and to the other selected actors that lack it
				if (!HasComponentOfClass(_other->GetComponents(), _class->name)) _class->componentFactory(_other);
		}
		else _class->widgetComponentFactory(&_owner);
		state.focus = _class->name;	// the new one is picked in the list and brought into view
		state.scrollTo = _class->name;
	}

	// The whole panel for an actor or a HUD widget.
	template <typename Owner>
	void DrawObjectInspector(EditorContext& _context, Owner& _owner, const char* _kind, const char* _transformTitle)
	{
		using C = typename std::remove_cvref_t<decltype(_owner.GetComponents())>::value_type::element_type;
		ImGui::PushID(&_owner);
		DrawHeader(_context, _owner, _kind);
		C* _toRemove = DrawComponentList(_owner, _owner.GetComponents());
		if constexpr (std::is_base_of_v<Actor, Owner>)
			AddComponentTo(_owner, DrawComponentPicker(ClassRegistry::GetComponentClasses(),
				[&_owner](const ClassInfo& _info) { return HasComponentOfClass(_owner.GetComponents(), _info.name) && OnAllOthers(_info.name); }));	// one per class
		else
			AddComponentTo(_owner, DrawComponentPicker(ClassRegistry::GetWidgetComponentClasses(),
				[&_owner](const ClassInfo& _info) { return HasComponentOfClass(_owner.GetComponents(), _info.name); }));

		// The search: every property of the object and its components whose name, category, component or help has the words.
		if (state.focusSearch) { ImGui::SetKeyboardFocusHere(); state.focusSearch = false; }
		ImGui::SetNextItemWidth(-FLT_MIN);
		EditorUI::SearchField("##propertySearch", "Search properties...", state.search, sizeof(state.search),
			"Finds properties by name (\"grav\", \"physics gravity\"), category, component or words of their help. Ctrl+F. Changes no value.");
		state.search_.words = InspectorSearch::Words(state.search);
		state.search_.shown = 0;
		state.search_.idSuffix = "#search";
		g_search = state.search_.words.empty() ? nullptr : &state.search_;

		const bool _statusBar = InspectorPrefs().showStatusBar;
		const float _statusHeight = _statusBar ? ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y : 0.f;
		ImGui::BeginChild("##details", ImVec2(0.f, -_statusHeight));
		DrawDetails(_owner, _owner.GetComponents(), _transformTitle, _toRemove);
		UpdateScroll();
		ImGui::EndChild();
		const bool _searching = g_search != nullptr;
		g_search = nullptr;

		// Status bar: only what helps now.
		if (_statusBar)
		{
			ImGui::Separator();
			const int _selected = std::max(1, static_cast<int>(_context.selection.size()));
			ImGui::TextDisabled("%d selected", _selected);
			if (_searching)
			{
				ImGui::SameLine();
				if (state.search_.shown == 0) EditorUI::Status(NotifyType::Warning, " no property matches");
				else ImGui::TextDisabled(" |  %d match%s", state.search_.shown, state.search_.shown > 1 ? "es" : "");
			}
			if (_context.playing)
			{
				ImGui::SameLine();
				ImGui::TextDisabled(" |  Play: changes are undone at Stop");
			}
		}

		if (_toRemove)	// once nothing walks the list any more
		{
			const std::string _class = ClassNameOf(*_toRemove);
			LOG(VerbosityType::Log, "Inspector: removing " + _class + " from " + _owner.GetName());
			RecordEdit("Remove " + _class);
			_owner.RemoveComponentInstance(_toRemove);
			if constexpr (std::is_base_of_v<Actor, Owner>)
				for (Actor* _other : state.others)
					if (Component* _same = dynamic_cast<Component*>(ComponentOn(*_other, _class))) _other->RemoveComponentInstance(_same);
			if (state.focus == _class) state.focus.clear();
		}
		if (state.pasteAsNew)
		{
			state.pasteAsNew = false;
			if (ClassInfo* _info = ClassRegistry::Find(state.copiedClass); _info && !HasComponentOfClass(_owner.GetComponents(), state.copiedClass)
				&& (std::is_base_of_v<Actor, Owner> ? _info->componentFactory != nullptr : _info->widgetComponentFactory != nullptr))
			{
				AddComponentTo(_owner, _info);	// one undo step with the values below (same frame: Record continues it)
				for (const std::unique_ptr<C>& _component : _owner.GetComponents())
					if (ClassNameOf(*_component) == state.copiedClass)
						for (const auto& [_name, _value] : state.copiedValues)
							for (const PropertyInfo* _property : _info->GetProperties())
								if (_property->name == _name) _property->set(_component.get(), _value);
			}
			else Notify("The copied component (" + state.copiedClass + ") cannot be added here", NotifyType::Warning);
		}
		ImGui::PopID();
	}
}

void Krampus::DrawInspectorPanel(EditorContext& _context)
{
	g_historyContext = &_context;
	InspectorSettings* _prefs = _context.inspectorSettings;
	if (_prefs) state.showAll = _prefs->showAllComponents;	// Show all is a preference: kept between sessions
	if (ImGui::Begin("Inspector"))
	{
		if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && Shortcuts::Pressed("Inspector: Search")) state.focusSearch = true;
		state.others.clear();
		state.otherRoots.clear();
		if (!_context.selectedWidget && _context.selected)
		{
			for (Actor* _actor : _context.selection) if (_actor && _actor != _context.selected) state.others.push_back(_actor);
			for (Actor* _actor : _context.SelectedRoots()) if (_actor && _actor != _context.selected) state.otherRoots.push_back(_actor);
		}
		if (_context.selectedWidget)
			DrawObjectInspector(_context, *_context.selectedWidget, "HUD widget", "Transform (HUD view)");
		else if (_context.selected)
			DrawObjectInspector(_context, *_context.selected, "Actor", "Transform");
		else
			ImGui::TextDisabled("Select an actor or a HUD widget in the World Outliner");
	}
	ImGui::End();
	if (_prefs && _prefs->showAllComponents != state.showAll)
	{
		_prefs->showAllComponents = state.showAll;
		if (_context.savePreferences) _context.savePreferences();
	}
	state.others.clear();	// raw pointers: never kept to the next frame
	state.otherRoots.clear();
	g_historyContext = nullptr;
}

void Krampus::DrawAssetObject(EditorContext& _context, IGameObject& _object, const bool _materialOnly)
{
	EditorContext* _previous = g_historyContext;
	g_historyContext = &_context;	// for the pickers (Edit buttons, levels); nothing is recorded in the scene history
	g_recordEdits = false;
	if (!_materialOnly) DrawProperties(_object);
	if (IShaded* _shaded = dynamic_cast<IShaded*>(&_object)) DrawMaterial(_context, *_shaded);
	g_recordEdits = true;
	g_historyContext = _previous;
}
