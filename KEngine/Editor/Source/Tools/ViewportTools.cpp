#include "EditorLayer.h"
#include "Shortcuts.h"
#include "EditorTheme.h"
#include "EditorWidgets.h"
#include "EditorScene.h"
#include "EditorAssets.h"
#include "EditorBuild.h"
#include <imgui.h>
#include <imgui_internal.h>
#include "GameFramework/Level.h"
#include "Actors/Actor.h"
#include "Components/CameraComponent.h"
#include "Components/SpatialSoundComponent.h"
#include "Managers/TextureManager.h"
#include "Core/ContentPath.h"
#include "Reflection/Reflection.h"

using namespace Krampus;

// ---- Placement: a file of the Content browser dropped on the picture (SpawnFromAsset makes the actor), with a preview while dragged.

void EditorLayer::DropContentOnViewport(const ImVec2& _min, const ImVec2& _max)
{
	if (context.playing || !ImGui::BeginDragDropTarget()) return;
	const ImGuiPayload* _payload = ImGui::AcceptDragDropPayload(DRAG_ASSET);
	const std::filesystem::path _file(_payload ? static_cast<const char*>(_payload->Data) : "");	// before EndDragDropTarget: it frees the payload
	ImGui::EndDragDropTarget();
	if (_file.empty()) return;
	viewport.placing = false;
	// Where the mouse is, snapped as the preview showed it.
	SpawnFromAsset(context, _file, SnapPoint(viewport.map.ToWorld(ImGui::GetIO().MousePos)));
}

// While a file of the Content browser is dragged over the picture: a see-through preview where it will land (snapped), what it will
// make, or why it cannot be dropped. Nothing is created before the drop; Escape cancels the drag.
void EditorLayer::DrawPlacementPreview(const ImVec2& _min, const ImVec2& _max)
{
	const std::filesystem::path _file = context.playing ? std::filesystem::path() : DraggedAsset();
	viewport.placing = !_file.empty() && viewport.pictureHovered;
	if (!viewport.placing) return;
	if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
	{
		ImGui::ClearDragDrop();
		viewport.placing = false;
		LOG(VerbosityType::Verbose, "Viewport: placement canceled");
		return;
	}

	const ContentPath::Kind* _kind = ContentPath::KindOf(_file);
	const std::string _folder = _kind ? _kind->folder : "";
	const FVector2 _at = SnapPoint(viewport.map.ToWorld(ImGui::GetIO().MousePos));
	const ImVec2 _screen = viewport.map.ToScreen(_at);
	ImDrawList* _draw = ImGui::GetWindowDrawList();
	_draw->PushClipRect(_min, _max, true);

	std::string _what;
	bool _valid = true;
	if (_folder == "Textures")
	{
		_what = "Sprite actor";
		if (std::shared_ptr<sf::Texture> _texture = M_TEXTURE.GetSharedTexture(String(ContentPath::AssetNameOf(_file))))
		{
			const sf::Vector2u _size = _texture->getSize();
			const ImVec2 _half(_size.x * 0.5f * viewport.map.perUnit, _size.y * 0.5f * viewport.map.perUnit);
			const ImU32 _tint = IM_COL32(255, 255, 255, static_cast<int>(255.f * std::clamp(viewportSettings.ghostOpacity, 0.1f, 1.f)));
			_draw->AddImage(reinterpret_cast<ImTextureID>(static_cast<std::intptr_t>(_texture->getNativeHandle())),
				ImVec2(_screen.x - _half.x, _screen.y - _half.y), ImVec2(_screen.x + _half.x, _screen.y + _half.y), ImVec2(0.f, 0.f), ImVec2(1.f, 1.f), _tint);
			_draw->AddRect(ImVec2(_screen.x - _half.x, _screen.y - _half.y), ImVec2(_screen.x + _half.x, _screen.y + _half.y), Viewport::Fade(EditorTheme::GetU32(EditorTheme::Custom::Selection), 0.8f));
		}
		else { _what = "Picture not found"; _valid = false; }
	}
	else if (_folder == "Shapes") _what = "Sprite actor (polygon shape)";
	else if (_folder == "Animations") _what = "Animated sprite actor";
	else if (_folder == "Audio") _what = "Sound actor (SpatialSoundComponent)";
	else if (_folder == "Scenes") _what = "Opens the scene";
	else { _what = std::string(_kind ? _kind->label : "This file") + " makes no actor: drop it on a property in the Inspector"; _valid = false; }

	const ImU32 _mark = _valid ? EditorTheme::GetU32(EditorTheme::Custom::Selection) : EditorTheme::GetU32(EditorTheme::Custom::ConsoleError);
	_draw->AddLine(ImVec2(_screen.x - 8.f, _screen.y), ImVec2(_screen.x + 8.f, _screen.y), _mark, 1.5f);
	_draw->AddLine(ImVec2(_screen.x, _screen.y - 8.f), ImVec2(_screen.x, _screen.y + 8.f), _mark, 1.5f);
	char _where[48];
	std::snprintf(_where, sizeof(_where), "   X %.0f  Y %.0f", _at.x, _at.y);
	Viewport::Label(_draw, ImVec2(_screen.x + 12.f, _screen.y + 10.f), (_what + (_valid && _folder != "Scenes" ? _where : "") + "\nEscape: cancel").c_str(),
		_valid ? IM_COL32(255, 255, 255, 255) : EditorTheme::GetU32(EditorTheme::Custom::ConsoleError));
	_draw->PopClipRect();
}

// ---- Isolation: only the isolated actors (and their children) are drawn and picked in the Viewport. It changes nothing saved: the
// flag it sets (Actor::editorIsolatedOut) is applied again every frame and never written to the scene.

void EditorLayer::ToggleIsolation()
{
	if (!viewport.isolated.empty())
	{
		viewport.isolated.clear();
		LOG(VerbosityType::Log, "Viewport: isolation off");
		return;
	}
	for (Actor* _actor : context.selection) viewport.isolated.insert(_actor->GetId());
	if (context.selected) viewport.isolated.insert(context.selected->GetId());
	if (viewport.isolated.empty()) { Notify("Select actors to isolate first"); return; }
	LOG(VerbosityType::Log, "Viewport: isolation of " + std::to_string(viewport.isolated.size()) + " actor(s)");
}

// ---- Align and distribute the selected actors by their bounds (one undo step).

void EditorLayer::AlignSelection(const int& _how)
{
	std::vector<Actor*> _roots = context.SelectedRoots();
	if (_roots.size() < (_how >= 6 ? 3u : 2u)) return;
	struct Box { Actor* actor; FVector2 low, high; };
	std::vector<Box> _boxes;
	FVector2 _low(FLT_MAX, FLT_MAX), _high(-FLT_MAX, -FLT_MAX);
	for (Actor* _actor : _roots)
	{
		Box _box{ _actor };
		if (!Viewport::BoundsOf({ _actor }, _box.low, _box.high, viewport.scratch, true)) _box.low = _box.high = _actor->GetPosition();
		_low = FVector2(std::min(_low.x, _box.low.x), std::min(_low.y, _box.low.y));
		_high = FVector2(std::max(_high.x, _box.high.x), std::max(_high.y, _box.high.y));
		_boxes.push_back(_box);
	}
	static const char* NAMES[8] = { "Align Left", "Align Right", "Align Top", "Align Bottom", "Align Horizontal Centers", "Align Vertical Centers", "Distribute Horizontally", "Distribute Vertically" };
	context.history.Record(context, NAMES[_how]);

	if (_how < 6)
	{
		for (const Box& _box : _boxes)
		{
			FVector2 _offset;
			switch (_how)
			{
			case 0: _offset.x = _low.x - _box.low.x; break;
			case 1: _offset.x = _high.x - _box.high.x; break;
			case 2: _offset.y = _low.y - _box.low.y; break;
			case 3: _offset.y = _high.y - _box.high.y; break;
			case 4: _offset.x = (_low.x + _high.x) * 0.5f - (_box.low.x + _box.high.x) * 0.5f; break;
			default: _offset.y = (_low.y + _high.y) * 0.5f - (_box.low.y + _box.high.y) * 0.5f; break;
			}
			_box.actor->Move(_offset);
		}
	}
	else
	{
		// Equal gaps between the boxes, the first and the last stay.
		const bool _x = _how == 6;
		std::sort(_boxes.begin(), _boxes.end(), [&](const Box& _a, const Box& _b) { return _x ? _a.low.x + _a.high.x < _b.low.x + _b.high.x : _a.low.y + _a.high.y < _b.low.y + _b.high.y; });
		float _sizes = 0.f;
		for (const Box& _box : _boxes) _sizes += _x ? _box.high.x - _box.low.x : _box.high.y - _box.low.y;
		const float _span = _x ? _boxes.back().high.x - _boxes.front().low.x : _boxes.back().high.y - _boxes.front().low.y;
		const float _gap = (_span - _sizes) / static_cast<float>(_boxes.size() - 1);
		float _cursor = _x ? _boxes.front().low.x : _boxes.front().low.y;
		for (const Box& _box : _boxes)
		{
			const float _start = _x ? _box.low.x : _box.low.y;
			_box.actor->Move(_x ? FVector2(_cursor - _start, 0.f) : FVector2(0.f, _cursor - _start));
			_cursor += (_x ? _box.high.x - _box.low.x : _box.high.y - _box.low.y) + _gap;
		}
	}
	LOG(VerbosityType::Log, std::string("Viewport: ") + NAMES[_how] + " (" + std::to_string(_boxes.size()) + " actors)");
}

// ---- Context menu: a right click that did not move the view. On an actor (it gets selected), on a selection of several, or on
// nothing. Unavailable actions are greyed with the reason in their tooltip.

namespace
{
	// The asset names an actor uses (textures, sounds, shapes, animations...): string properties of an asset type, of every component.
	std::vector<std::string> AssetsOf(Actor* _actor)
	{
		std::vector<std::string> _assets;
		for (const std::unique_ptr<Component>& _component : _actor->GetComponents())
			if (const ClassInfo* _class = ClassRegistry::Find(ClassNameOf(*_component)))
				for (const PropertyInfo* _property : _class->GetProperties())
				{
					const PropertyType _type = _property->type;
					if (_type != PropertyType::Texture && _type != PropertyType::Sound && _type != PropertyType::Font && _type != PropertyType::Shape && _type != PropertyType::Asset) continue;
					const PropertyValue _value = _property->get(_component.get());
					if (const std::string* _text = std::get_if<std::string>(&_value); _text && !_text->empty()
						&& std::find(_assets.begin(), _assets.end(), *_text) == _assets.end()) _assets.push_back(*_text);
				}
		return _assets;
	}

	std::filesystem::path ScriptOf(const std::string& _className)
	{
		std::error_code _error;
		for (std::filesystem::recursive_directory_iterator _it(SCRIPTS_DIRECTORY, _error), _end; !_error && _it != _end; _it.increment(_error))
			if (_it->path().stem() == _className && _it->path().extension() == ".h") return _it->path();
		return { };
	}

	bool Item(const char* _label, const std::string& _shortcut = "", const bool& _enabled = true, const char* _whyNot = nullptr)
	{
		const bool _clicked = ImGui::MenuItem(_label, _shortcut.empty() ? nullptr : _shortcut.c_str(), false, _enabled);
		if (!_enabled && _whyNot) EditorUI::Tooltip(_whyNot);
		return _clicked;
	}
}

void EditorLayer::DrawViewportContextMenu()
{
	Level* _level = context.GetLevel();
	if (viewport.openMenu)
	{
		viewport.openMenu = false;
		const ImVec2 _at = ImGui::GetIO().MouseClickedPos[ImGuiMouseButton_Right];
		viewport.menuWorld = viewport.map.ToWorld(_at);

		// Measure tool: a right click on a line removes it, no menu.
		if (viewport.measureTool)
		{
			for (size_t _i = 0; _i < viewport.measures.size(); ++_i)
			{
				const ImVec2 _a = viewport.map.ToScreen(viewport.measures[_i].a), _b = viewport.map.ToScreen(viewport.measures[_i].b);
				const ImVec2 _ab(_b.x - _a.x, _b.y - _a.y);
				const float _t = std::clamp(((_at.x - _a.x) * _ab.x + (_at.y - _a.y) * _ab.y) / std::max(_ab.x * _ab.x + _ab.y * _ab.y, 0.001f), 0.f, 1.f);
				const float _dx = _a.x + _ab.x * _t - _at.x, _dy = _a.y + _ab.y * _t - _at.y;
				if (_dx * _dx + _dy * _dy < 64.f) { viewport.measures.erase(viewport.measures.begin() + _i); return; }
			}
		}

		viewport.menuUnder = context.playing ? std::vector<Actor*>() : ActorsUnder(_at);
		viewport.menuActor = viewport.menuUnder.empty() ? nullptr : viewport.menuUnder.front();
		if (viewport.menuActor && !context.IsSelected(viewport.menuActor)) context.Select(viewport.menuActor);
		ImGui::OpenPopup("##ViewportMenu");
	}

	if (!ImGui::BeginPopup("##ViewportMenu")) return;
	Viewport::CloseOnEscape();
	// The level may have been swapped (undo) since the menu opened: forget the actors then.
	if (!_level || context.playing) { ImGui::CloseCurrentPopup(); ImGui::EndPopup(); return; }
	Actor* _actor = viewport.menuActor && context.IsSelected(viewport.menuActor) ? viewport.menuActor : nullptr;
	const std::vector<Actor*> _roots = context.SelectedRoots();
	const bool _many = _roots.size() > 1;
	const FVector2 _here = SnapPoint(viewport.menuWorld);

	if (_actor && !_many)
	{
		ImGui::TextDisabled("%s  (%s)", _actor->GetName().c_str(), ClassNameOf(*_actor).c_str());
		ImGui::Separator();
	}
	else if (_many)
	{
		ImGui::TextDisabled("%d actors selected", static_cast<int>(_roots.size()));
		ImGui::Separator();
	}

	// Several actors under the mouse: pick one explicitly.
	if (viewport.menuUnder.size() > 1 && ImGui::BeginMenu("Select Under Mouse"))
	{
		for (Actor* _under : viewport.menuUnder)
			if (context.IsSelected(_under) || std::find_if(viewport.items.begin(), viewport.items.end(), [&](const Viewport::Item& _i) { return _i.actor == _under; }) != viewport.items.end())
				if (ImGui::MenuItem((_under->GetName() + "  (" + ClassNameOf(*_under) + ")").c_str(), nullptr, _under == context.selected)) context.Select(_under);
		ImGui::EndMenu();
	}

	if (_actor || _many)
	{
		if (Item(_many ? "Focus Selection" : "Focus Actor", Shortcuts::Text("Focus Selection"))) FocusSelection();
		if (_actor && !_many)
		{
			if (Item("Select Parent", "", _actor->GetParent() != nullptr, "This actor has no parent.")) context.Select(_actor->GetParent());
			if (Item("Select Children", "", !_actor->GetChildren().empty(), "This actor has no children."))
			{
				context.Select(nullptr);
				for (Actor* _child : _actor->GetChildren()) context.AddToSelection(_child);
			}
		}
		if (_actor && ImGui::BeginMenu("Select All With"))
		{
			const std::string _class = ClassNameOf(*_actor);
			if (ImGui::MenuItem(("Class " + _class).c_str()))
			{
				context.Select(nullptr);
				for (const std::unique_ptr<Actor>& _other : _level->GetActorManager().GetActors())
					if (!_other->IsHiddenInEditor() && !_other->IsLockedInEditor() && ClassNameOf(*_other) == _class) context.AddToSelection(_other.get());
			}
			const std::vector<std::string> _assets = AssetsOf(_actor);
			if (_assets.empty()) { ImGui::MenuItem("Same asset", nullptr, false, false); EditorUI::Tooltip("This actor uses no texture, sound, shape or other asset."); }
			for (const std::string& _asset : _assets)
				if (ImGui::MenuItem(("Asset " + _asset).c_str()))
				{
					context.Select(nullptr);
					for (const std::unique_ptr<Actor>& _other : _level->GetActorManager().GetActors())
					{
						if (_other->IsHiddenInEditor() || _other->IsLockedInEditor()) continue;
						const std::vector<std::string> _uses = AssetsOf(_other.get());
						if (std::find(_uses.begin(), _uses.end(), _asset) != _uses.end()) context.AddToSelection(_other.get());
					}
				}
			ImGui::Separator();
			for (const std::unique_ptr<Component>& _component : _actor->GetComponents())
			{
				const std::string _name = ClassNameOf(*_component);
				if (ImGui::MenuItem(("Component " + _name).c_str()))
				{
					context.Select(nullptr);
					for (const std::unique_ptr<Actor>& _other : _level->GetActorManager().GetActors())
					{
						if (_other->IsHiddenInEditor() || _other->IsLockedInEditor()) continue;
						for (const std::unique_ptr<Component>& _c : _other->GetComponents())
							if (ClassNameOf(*_c) == _name) { context.AddToSelection(_other.get()); break; }
					}
				}
			}
			ImGui::EndMenu();
		}
		ImGui::Separator();
		if (Item(_many ? "Duplicate Selection" : "Duplicate", Shortcuts::Text("Duplicate"))) DuplicateSelection(context);
		if (Item("Copy", Shortcuts::Text("Copy"))) CopySelection(context);
		if (Item("Paste Here", Shortcuts::Text("Paste"), CanPaste(), "Nothing copied yet."))
		{
			PasteActors(context);
			if (FVector2 _low, _high; Viewport::BoundsOf(context.SelectedRoots(), _low, _high, viewport.scratch, true))
				for (Actor* _pasted : context.SelectedRoots()) _pasted->Move(_here - FVector2((_low.x + _high.x) * 0.5f, (_low.y + _high.y) * 0.5f));
		}
		if (_actor && !_many && Item("Rename...", Shortcuts::Text("Rename Actor")))
		{
			std::snprintf(viewport.renameText, sizeof(viewport.renameText), "%s", _actor->GetName().c_str());
			viewport.renaming = -2;	// -2: an actor, 0..8: a bookmark
		}
		if (Item("Delete", Shortcuts::Text("Delete Selection"))) DeleteSelection(context);
		ImGui::Separator();
		if (Item(_many ? "Isolate Selection" : "Isolate", Shortcuts::Text("Isolate Selection"))) { viewport.isolated.clear(); ToggleIsolation(); }
		if (_actor && !_many)
		{
			if (Item("Reveal in Hierarchy")) ImGui::SetWindowFocus("Hierarchy");
			const std::filesystem::path _script = ScriptOf(ClassNameOf(*_actor));
			if (Item("Open Actor Class", "", !_script.empty(), "An engine class: its source is not a script of Content/Scripts.")) OpenSolution(_script);
		}
		const float _grid = static_cast<float>(std::max(editorSettings.gridSize, 1));
		if (Item("Align to Grid"))
		{
			context.history.Record(context, "Align to Grid");
			for (Actor* _root : _roots) _root->SetPosition(FVector2(std::round(_root->GetPosition().x / _grid) * _grid, std::round(_root->GetPosition().y / _grid) * _grid));
		}
		if (Item("Align to Pixels"))
		{
			context.history.Record(context, "Align to Pixels");
			for (Actor* _root : _roots) _root->SetPosition(FVector2(std::round(_root->GetPosition().x), std::round(_root->GetPosition().y)));
		}
		if (_many)
		{
			ImGui::Separator();
			static const char* ALIGN[6] = { "Align Left", "Align Right", "Align Top", "Align Bottom", "Align Horizontal Centers", "Align Vertical Centers" };
			for (int _i = 0; _i < 6; ++_i)
				if (Item(ALIGN[_i])) AlignSelection(_i);
			const bool _three = _roots.size() >= 3;
			if (Item("Distribute Horizontally", "", _three, "Needs 3 actors or more.")) AlignSelection(6);
			if (Item("Distribute Vertically", "", _three, "Needs 3 actors or more.")) AlignSelection(7);
		}
	}
	else
	{
		if (ImGui::BeginMenu("Place Actor"))
		{
			for (ClassInfo* _class : ClassRegistry::GetActorClasses())
				if (_class->factory && ImGui::MenuItem(_class->name.c_str()))
				{
					context.history.Record(context, "Add " + _class->name);
					if (Actor* _new = _class->factory(_level))
					{
						_new->SetPosition(_here);
						context.Select(_new);
					}
				}
			ImGui::EndMenu();
		}
		if (Item("Paste Here", Shortcuts::Text("Paste"), CanPaste(), "Nothing copied yet."))
		{
			PasteActors(context);
			if (FVector2 _low, _high; Viewport::BoundsOf(context.SelectedRoots(), _low, _high, viewport.scratch, true))
				for (Actor* _pasted : context.SelectedRoots()) _pasted->Move(_here - FVector2((_low.x + _high.x) * 0.5f, (_low.y + _high.y) * 0.5f));
		}
		if (Item("Frame Scene", Shortcuts::Text("Frame Scene"))) FrameScene();
		ImGui::Separator();
		if (ImGui::BeginMenu("Grid")) { DrawGridMenu(); ImGui::EndMenu(); }
		if (ImGui::BeginMenu("Camera Bookmarks")) { DrawBookmarksMenu(); ImGui::EndMenu(); }
		if (ImGui::BeginMenu("Show")) { DrawShowMenu(); ImGui::EndMenu(); }
		if (Item("Viewport Settings..."))
		{
			context.settingsOpen = true;
			context.settingsPage = static_cast<int>(context.engine->GetSettings().GetSections().size()) + 1;
		}
	}
	ImGui::EndPopup();
}

// ---- Measuring tool (M): drag to measure, drag an end to move it, right click a line to remove it. The points snap to the actors,
// the grid or the pixels (SnapPoint). The measures live in the editor only, until the tool is left.

void EditorLayer::DrawMeasureTool()
{
	const ImGuiIO& _io = ImGui::GetIO();
	if (context.playing) { viewport.measureTool = false; viewport.measureDrag = -1; }
	if (viewport.pictureHovered && !_io.WantTextInput && Shortcuts::Pressed("Measure Tool"))
	{
		viewport.measureTool = !viewport.measureTool;
		if (viewport.measureTool) { context.Select(nullptr); boxSelecting = false; }
	}
	if (viewport.measureTool && viewport.measureDrag < 0 && ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId))
		viewport.measureTool = false;
	if (!viewport.measureTool)
	{
		viewport.measures.clear();
		viewport.measureDrag = -1;
		return;
	}

	const ImVec2 _mouse = _io.MousePos;
	const FVector2 _point = SnapPoint(viewport.map.ToWorld(_mouse));
	if (viewport.pictureHovered && !(viewportSettings.panWithSpace && ImGui::IsKeyDown(ImGuiKey_Space)) && CurrentInteraction() == Viewport::Interaction::None)
	{
		ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
		if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		{
			// On an end: move it; else a new measure.
			for (size_t _i = 0; _i < viewport.measures.size() && viewport.measureDrag < 0; ++_i)
				for (int _end = 0; _end < 2; ++_end)
				{
					const ImVec2 _p = viewport.map.ToScreen(_end == 0 ? viewport.measures[_i].a : viewport.measures[_i].b);
					if ((_p.x - _mouse.x) * (_p.x - _mouse.x) + (_p.y - _mouse.y) * (_p.y - _mouse.y) < 81.f) { viewport.measureDrag = static_cast<int>(_i); viewport.measureEnd = _end; break; }
				}
			if (viewport.measureDrag < 0)
			{
				viewport.measures.push_back({ _point, _point });
				viewport.measureDrag = static_cast<int>(viewport.measures.size()) - 1;
				viewport.measureEnd = 1;
			}
		}
	}
	if (viewport.measureDrag >= 0)
	{
		if (viewport.measureDrag >= static_cast<int>(viewport.measures.size())) viewport.measureDrag = -1;
		else if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
			(viewport.measureEnd == 0 ? viewport.measures[viewport.measureDrag].a : viewport.measures[viewport.measureDrag].b) = _point;
		else
		{
			const Viewport::Measure& _m = viewport.measures[viewport.measureDrag];
			if (std::fabs(_m.b.x - _m.a.x) < 0.5f && std::fabs(_m.b.y - _m.a.y) < 0.5f) viewport.measures.erase(viewport.measures.begin() + viewport.measureDrag);
			viewport.measureDrag = -1;
		}
	}

	ImDrawList* _draw = ImGui::GetWindowDrawList();
	_draw->PushClipRect(viewport.map.min, viewport.map.max, true);
	const ImU32 _color = EditorTheme::GetU32(EditorTheme::Custom::Measure);
	for (const Viewport::Measure& _m : viewport.measures)
	{
		const ImVec2 _a = viewport.map.ToScreen(_m.a), _b = viewport.map.ToScreen(_m.b), _corner = viewport.map.ToScreen(FVector2(_m.b.x, _m.a.y));
		_draw->AddLine(_a, _corner, Viewport::Fade(_color, 0.35f), 1.f);	// the X and Y legs
		_draw->AddLine(_corner, _b, Viewport::Fade(_color, 0.35f), 1.f);
		_draw->AddLine(_a, _b, _color, 2.f);
		_draw->AddCircle(_a, 5.f, _color, 16, 2.f);
		_draw->AddCircle(_b, 5.f, _color, 16, 2.f);
		const float _dx = _m.b.x - _m.a.x, _dy = _m.b.y - _m.a.y;
		char _text[96];
		std::snprintf(_text, sizeof(_text), "%.1f px\ndX %.1f  dY %.1f\n%.1f\xC2\xB0", std::sqrt(_dx * _dx + _dy * _dy), _dx, _dy, std::atan2(_dy, _dx) * 180.f / 3.14159265f);
		Viewport::Label(_draw, ImVec2((_a.x + _b.x) * 0.5f + 10.f, (_a.y + _b.y) * 0.5f + 6.f), _text, _color);
	}
	// Where the next point will snap.
	if (viewport.pictureHovered)
	{
		const ImVec2 _p = viewport.map.ToScreen(_point);
		_draw->AddCircle(_p, 4.f, _color, 12, 1.5f);
	}
	_draw->PopClipRect();
}

// ---- Game resolution preview: the frame a camera of the level sees at the chosen resolution (its zoom kept), the rest darkened.
// The camera's view size follows the window (CameraManager): frame = resolution x (camera view width / window width).

void EditorLayer::DrawResolutionPreview()
{
	viewport.frameShown = false;
	Level* _level = context.GetLevel();
	if (context.playing || !viewportSettings.showResolution || !_level) return;

	std::vector<CameraComponent*> _cameras;
	for (const std::unique_ptr<Actor>& _actor : _level->GetActorManager().GetActors())
		if (CameraComponent* _camera = _actor->GetComponent<CameraComponent>(); _camera && _camera->GetView()) _cameras.push_back(_camera);
	if (_cameras.empty()) return;
	viewport.previewCamera = std::clamp(viewport.previewCamera, 0, static_cast<int>(_cameras.size()) - 1);
	CameraComponent* _camera = _cameras[viewport.previewCamera];

	static constexpr int SIZES[5][2] = { { 640, 360 }, { 1280, 720 }, { 1920, 1080 }, { 2560, 1440 }, { 3840, 2160 } };
	static constexpr float RATIOS[5] = { 16.f / 9.f, 16.f / 10.f, 4.f / 3.f, 21.f / 9.f, 9.f / 16.f };
	const sf::Vector2f _window(window.GetRenderWindow().getSize());
	const int _preset = std::clamp(viewportSettings.resolutionPreset, 0, 10);
	FVector2 _size;
	if (_preset < 5) _size = FVector2(static_cast<float>(SIZES[_preset][0]), static_cast<float>(SIZES[_preset][1]));
	else if (_preset < 10) _size = FVector2(_window.y * RATIOS[_preset - 5], _window.y);
	else _size = FVector2(static_cast<float>(std::max(viewportSettings.customWidth, 16)), static_cast<float>(std::max(viewportSettings.customHeight, 16)));

	const sf::View* _view = _camera->GetView();
	const float _zoom = _window.x > 0.f ? _view->getSize().x / _window.x : 1.f;
	const FVector2 _center(_view->getCenter().x, _view->getCenter().y);
	viewport.frameLow = FVector2(_center.x - _size.x * _zoom * 0.5f, _center.y - _size.y * _zoom * 0.5f);
	viewport.frameHigh = FVector2(_center.x + _size.x * _zoom * 0.5f, _center.y + _size.y * _zoom * 0.5f);
	viewport.frameShown = true;

	const ImVec2 _a = viewport.map.ToScreen(viewport.frameLow), _b = viewport.map.ToScreen(viewport.frameHigh);
	const ImVec2 _min = viewport.map.min, _max = viewport.map.max;
	ImDrawList* _draw = ImGui::GetWindowDrawList();
	_draw->PushClipRect(_min, _max, true);
	const ImU32 _shade = IM_COL32(0, 0, 0, 140);
	_draw->AddRectFilled(_min, ImVec2(_max.x, _a.y), _shade);
	_draw->AddRectFilled(ImVec2(_min.x, _b.y), _max, _shade);
	_draw->AddRectFilled(ImVec2(_min.x, std::max(_a.y, _min.y)), ImVec2(_a.x, std::min(_b.y, _max.y)), _shade);
	_draw->AddRectFilled(ImVec2(_b.x, std::max(_a.y, _min.y)), ImVec2(_max.x, std::min(_b.y, _max.y)), _shade);
	_draw->AddRect(_a, _b, EditorTheme::GetU32(EditorTheme::Custom::PlayMode), 0.f, 0, 2.f);
	if (viewportSettings.showSafeArea)
	{
		const ImVec2 _inset((_b.x - _a.x) * 0.05f, (_b.y - _a.y) * 0.05f);
		_draw->AddRect(ImVec2(_a.x + _inset.x, _a.y + _inset.y), ImVec2(_b.x - _inset.x, _b.y - _inset.y), IM_COL32(255, 255, 255, 90), 0.f, 0, 1.f);
	}
	char _text[96];
	std::snprintf(_text, sizeof(_text), "%.0f x %.0f  -  %s", _size.x, _size.y, _camera->GetOwner() ? _camera->GetOwner()->GetName().c_str() : "camera");
	Viewport::Label(_draw, ImVec2(_a.x + 6.f, _a.y + 6.f), _text, EditorTheme::GetU32(EditorTheme::Custom::PlayMode));
	_draw->PopClipRect();
}

// ---- Show menu overlays drawn in the world: names, pivots, bounds, camera frames, sound ranges. Visible actors only.

void EditorLayer::DrawWorldOverlays()
{
	if (context.playing) return;
	const ViewportSettings& _show = viewportSettings;
	if (!_show.showActorNames && !_show.showPivots && !_show.showBounds && !_show.showCameras && !_show.showAudioZones) return;

	ImDrawList* _draw = ImGui::GetWindowDrawList();
	_draw->PushClipRect(viewport.map.min, viewport.map.max, true);
	const ImU32 _faint = IM_COL32(255, 255, 255, 120);
	const ImU32 _camera = Viewport::Fade(EditorTheme::GetU32(EditorTheme::Custom::PlayMode), 0.7f);
	const ImU32 _sound = Viewport::Fade(EditorTheme::GetU32(EditorTheme::Custom::GizmoRing), 0.6f);
	for (const Viewport::Item& _item : viewport.items)
	{
		const ImVec2 _low = viewport.map.ToScreen(_item.low), _high = viewport.map.ToScreen(_item.high);
		if (_show.showBounds && _item.shaped) _draw->AddRect(_low, _high, _faint);
		if (_show.showPivots)
		{
			const ImVec2 _p = viewport.map.ToScreen(_item.actor->GetPosition());
			_draw->AddLine(ImVec2(_p.x - 5.f, _p.y), ImVec2(_p.x + 5.f, _p.y), _faint);
			_draw->AddLine(ImVec2(_p.x, _p.y - 5.f), ImVec2(_p.x, _p.y + 5.f), _faint);
		}
		if (_show.showActorNames) _draw->AddText(ImVec2(_low.x, _low.y - ImGui::GetFontSize() - 2.f), _faint, _item.actor->GetName().c_str());
		if (_show.showCameras)
			if (CameraComponent* _component = _item.actor->GetComponent<CameraComponent>(); _component && _component->GetView())
			{
				const sf::View* _view = _component->GetView();
				const FVector2 _half(_view->getSize().x * 0.5f, _view->getSize().y * 0.5f), _c(_view->getCenter().x, _view->getCenter().y);
				_draw->AddRect(viewport.map.ToScreen(_c - _half), viewport.map.ToScreen(_c + _half), _camera, 0.f, 0, 1.5f);
			}
		if (_show.showAudioZones)
			if (SpatialSoundComponent* _component = _item.actor->GetComponent<SpatialSoundComponent>())
			{
				// Full volume inside the first circle, half volume on the second (SFML's inverse distance model).
				const float _min = std::max(_component->GetSound().GetMinDistance(), 1.f), _attenuation = _component->GetAttenuation();
				const ImVec2 _p = viewport.map.ToScreen(_item.actor->GetPosition());
				_draw->AddCircle(_p, _min * viewport.map.perUnit, _sound, 48, 1.5f);
				if (_attenuation > 0.f) _draw->AddCircle(_p, (_min + _min / _attenuation) * viewport.map.perUnit, Viewport::Fade(_sound, 0.5f), 64, 1.f);
			}
	}
	_draw->PopClipRect();
}
