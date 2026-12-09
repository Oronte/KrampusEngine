#include "EditorLayer.h"
#include "OutlinerInternal.h"
#include "Shortcuts.h"
#include "EditorTheme.h"
#include "EditorIcons.h"
#include <imgui.h>
#include <imgui_internal.h>
#include "GameFramework/Level.h"
#include "Components/SpriteComponent.h"
#include "Components/PhysicsComponent.h"
#include "Components/BillboardComponent.h"
#include "Managers/TextureManager.h"
#include "Utilities/Debug/Debug.h"
#include "Utilities/Debug/Profiler.h"
#include "Actors/Actor.h"
#include "Reflection/Reflection.h"
#include "EditorScene.h"
#include "EditorWidgets.h"

using namespace Krampus;

// The Viewport window. In Immersive mode the docked window is still submitted (so the user's docking layout is never touched) and a
// second window covers the whole work area with the same contents.
void EditorLayer::DrawViewport()
{
	PROFILE_SCOPE("Viewport");
	// Set again below when the picture is visible; hidden tab = no picture to point at.
	window.ResetMouseViewport();
	viewportHovered = false;
	viewport.pictureHovered = false;

	const bool _textInput = ImGui::GetIO().WantTextInput;
	if (!_textInput && (Shortcuts::Pressed("Immersive Viewport") || (viewport.immersive && ImGui::IsKeyPressed(ImGuiKey_Escape, false)
		&& CurrentInteraction() == Viewport::Interaction::None && !viewport.measureTool && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId))))
	{
		viewport.immersive = !viewport.immersive;
		if (viewport.immersive) ImGui::SetNextWindowFocus();
		LOG(VerbosityType::Log, std::string("Viewport: immersive mode ") + (viewport.immersive ? "on" : "off"));
	}

	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
	if (ImGui::Begin("Viewport"))
	{
		if (!viewport.immersive) DrawViewportContents();
		else ImGui::TextDisabled("  The Viewport is maximized (%s or Escape to come back).", Shortcuts::Text("Immersive Viewport").c_str());
	}
	ImGui::End();

	if (viewport.immersive)
	{
		const ImGuiViewport* _main = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(_main->WorkPos);
		ImGui::SetNextWindowSize(_main->WorkSize);
		const ImGuiWindowFlags _flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove
			| ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings;
		if (ImGui::Begin("Viewport##Immersive", nullptr, _flags)) DrawViewportContents();
		ImGui::End();
	}
	ImGui::PopStyleVar();
}

void EditorLayer::DrawViewportContents()
{
	const sf::Clock _clock;
	DrawViewportToolbar();

	const ImVec2 _avail = ImGui::GetContentRegionAvail();
	const sf::Vector2f _texSize(viewportTexture.getSize());
	if (_avail.x <= 1.f || _avail.y <= 1.f || _texSize.x < 1.f || _texSize.y < 1.f) return;

	const float _scale = std::min(_avail.x / _texSize.x, _avail.y / _texSize.y);
	const sf::Vector2f _drawSize(_texSize.x * _scale, _texSize.y * _scale);
	Debug::displayScale = _scale > 0.f ? 1.f / _scale : 1.f;	// debug lines stay as thick on the screen (used from the next frame)
	viewportTexture.setSmooth(_scale < 1.f && !viewportSettings.pixelPerfect);	// made smaller: blended pixels instead of whole rows skipped

	// Center the picture in the panel.
	ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + (_avail.x - _drawSize.x) * 0.5f, ImGui::GetCursorPosY() + (_avail.y - _drawSize.y) * 0.5f));
	// The copy of the window comes out upside down: swap the V coordinates.
	ImGui::Image(reinterpret_cast<ImTextureID>(static_cast<std::intptr_t>(viewportTexture.getNativeHandle())),
		ImVec2(_drawSize.x, _drawSize.y), ImVec2(0.f, 1.f), ImVec2(1.f, 0.f));

	// Where the picture sits in the window, so the game sees the mouse as if it filled the window.
	const ImVec2 _min = ImGui::GetItemRectMin();
	const ImVec2 _max = ImGui::GetItemRectMax();
	window.SetMouseViewport(sf::FloatRect({ _min.x, _min.y }, { _max.x - _min.x, _max.y - _min.y }));
	viewportHovered = ImGui::IsItemHovered();
	RefreshViewportItems(_min, _max);
	HandleViewportShortcuts();
	DropContentOnViewport(_min, _max);	// right after the picture: the drop target is the last item
	MoveCamera(_min, _max);
	NudgeSelection();
	DrawGrid(_min, _max);
	DrawResolutionPreview();
	DrawWorldOverlays();
	DrawSelectionOutlines(_min, _max);
	DrawBillboards(_min, _max);	// under the gizmo
	DrawMeasureTool();			// before the gizmo and the pick: the tool takes the left button while it is on
	DrawGizmo(_min, _max);
	DrawSnapGuides();
	PickInViewport(_min, _max);	// after the gizmo: a click on one of its handles is not a pick
	BoxSelectInViewport(_min, _max);
	DrawDistances();
	DrawPlacementPreview(_min, _max);
	DrawViewportContextMenu();
	viewport.frameMs = _clock.getElapsedTime().asSeconds() * 1000.f;
	DrawViewportOverlay(_min, _max);
}

Viewport::Interaction EditorLayer::CurrentInteraction() const
{
	if (cameraDragging) return Viewport::Interaction::CameraPan;
	if (gizmoAxis >= 0) return Viewport::Interaction::Gizmo;
	if (boxSelecting) return Viewport::Interaction::BoxSelect;
	if (viewport.measureDrag >= 0) return Viewport::Interaction::Measure;
	if (viewport.placing) return Viewport::Interaction::Placement;
	return Viewport::Interaction::None;
}

// One pass over the level per frame: the visible actors and their bounds, reused by the hover, the pick, the rectangle, the snapping
// and the overlays (no other full pass of the scene per frame). Also applies the Isolation mode and follows the open scene for the
// camera bookmarks.
void EditorLayer::RefreshViewportItems(const ImVec2& _min, const ImVec2& _max)
{
	PROFILE_SCOPE("Viewport items");
	const sf::Vector2f _windowSize(window.GetRenderWindow().getSize());
	viewport.map.min = _min;
	viewport.map.max = _max;
	viewport.map.center = context.cameraCenter;
	viewport.map.perUnit = std::max(context.cameraZoom, 0.001f) * (_max.x - _min.x) / std::max(_windowSize.x, 1.f);
	viewport.pictureHovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(_min, _max);

	if (!viewport.bookmarksLoaded || viewport.bookmarksScene != context.scenePath)
	{
		const bool _keep = viewport.bookmarksLoaded && viewport.bookmarksScene.empty() && !context.scenePath.empty();	// a new scene saved: its bookmarks go with it
		if (_keep)
		{
			viewport.bookmarksScene = context.scenePath;
			Viewport::SaveBookmarks(viewport);
		}
		else Viewport::LoadBookmarks(viewport, context.scenePath);
	}

	viewport.items.clear();
	Level* _level = context.GetLevel();
	if (!_level || context.playing) { viewport.hovered = nullptr; return; }

	Outliner::ApplyFolderStates(*_level);	// the eyes and locks of the Outliner's folders, before anything reads IsHiddenInEditor
	const bool _isolating = !viewport.isolated.empty();
	const auto _isolated = [&](const Actor* _actor)
	{
		for (; _actor; _actor = _actor->GetParent())	// an isolated actor brings its children
			if (viewport.isolated.contains(_actor->GetId())) return true;
		return false;
	};

	const FVector2 _low = viewport.map.WorldLow(), _high = viewport.map.WorldHigh();
	const float _margin = 16.f / viewport.map.perUnit;	// shapeless actors are drawn as small marks: keep those at the edge
	for (const std::unique_ptr<Actor>& _owned : _level->GetActorManager().GetActors())
	{
		Actor* _actor = _owned.get();
		_actor->editorIsolatedOut = _isolating && !_isolated(_actor);
		if (!_actor->IsActive() || _actor->IsHiddenInEditor()) continue;

		Viewport::Item _item;
		_item.actor = _actor;
		Viewport::Bounds(_actor, _item.low, _item.high, viewport.scratch);
		if (_item.high.x < _low.x - _margin || _item.low.x > _high.x + _margin || _item.high.y < _low.y - _margin || _item.low.y > _high.y + _margin) continue;
		if (SpriteComponent* _sprite = _actor->GetComponent<SpriteComponent>())
		{
			_item.zOrder = _sprite->GetZOrder();
			_item.shaped = true;
		}
		_item.locked = _actor->IsLockedInEditor();
		viewport.items.push_back(_item);
	}

	// Hover: the actor in front under the mouse, none while something else owns the mouse.
	Actor* _hovered = nullptr;
	if (viewport.pictureHovered && CurrentInteraction() == Viewport::Interaction::None && !viewport.measureTool)
	{
		const std::vector<Actor*> _under = ActorsUnder(ImGui::GetIO().MousePos);
		if (!_under.empty()) _hovered = _under.front();
	}
	if (_hovered != viewport.hovered)
	{
		viewport.hovered = _hovered;
		viewport.hoveredSince = ImGui::GetTime();
		viewport.hoverFade = 0.f;
	}
	viewport.hoverFade = Viewport::Approach(viewport.hoverFade, _hovered ? 1.f : 0.f, viewportSettings.animations ? 0.1f : 0.f, ImGui::GetIO().DeltaTime);
}

// Front first: billboard icons (drawn over the scene, the way to reach actors nothing shows), then the highest draw order, then
// the actor made last (drawn last). Locked actors are left out. The PhysicsComponent shapes count as well as the sprite outline.
// The icons are those of the previous frame (drawn after the pick).
std::vector<Actor*> EditorLayer::ActorsUnder(const ImVec2& _screen)
{
	std::vector<Actor*> _order;
	for (auto _icon = billboardRects.rbegin(); _icon != billboardRects.rend(); ++_icon)
		if (!_icon->first->IsLockedInEditor() && _screen.x >= _icon->second.x && _screen.y >= _icon->second.y && _screen.x <= _icon->second.z && _screen.y <= _icon->second.w)
			_order.push_back(_icon->first);

	const FVector2 _point = viewport.map.ToWorld(_screen);
	const float _grow = 4.f / viewport.map.perUnit;
	struct Hit { Actor* actor; int zOrder; };
	std::vector<Hit> _hits;
	for (auto _item = viewport.items.rbegin(); _item != viewport.items.rend(); ++_item)	// made last first
	{
		if (_item->locked) continue;
		// Cheap test first: the bounds of the sprite, unless physics shapes (which may pass the sprite) are there.
		const bool _outside = _point.x < _item->low.x - _grow || _point.x > _item->high.x + _grow || _point.y < _item->low.y - _grow || _point.y > _item->high.y + _grow;
		if (_outside && !_item->actor->GetComponent<PhysicsComponent>()) continue;
		if (Viewport::Hit(_item->actor, _point, viewport.scratch)) _hits.push_back({ _item->actor, _item->zOrder });
	}
	std::stable_sort(_hits.begin(), _hits.end(), [](const Hit& _a, const Hit& _b) { return _a.zOrder > _b.zOrder; });
	for (const Hit& _hit : _hits)
		if (std::find(_order.begin(), _order.end(), _hit.actor) == _order.end()) _order.push_back(_hit.actor);
	return _order;
}

// A left click on the picture (not on the gizmo) selects the actor under the mouse. Clicking again at the same place goes to the next
// one behind. Ctrl (or Shift): in or out of the selection. A click on nothing clears the selection and may start a rectangle.
void EditorLayer::PickInViewport(const ImVec2& _min, const ImVec2& _max)
{
	if (context.playing || viewport.measureTool || CurrentInteraction() != Viewport::Interaction::None) return;
	if (!ImGui::IsMouseClicked(ImGuiMouseButton_Left) || !viewport.pictureHovered || ImGui::IsAnyItemHovered()) return;
	if (viewportSettings.panWithSpace && ImGui::IsKeyDown(ImGuiKey_Space)) return;
	if (!context.GetLevel()) return;

	const ImGuiIO& _io = ImGui::GetIO();
	const ImVec2 _mouse = _io.MousePos;
	const std::vector<Actor*> _order = ActorsUnder(_mouse);
	if (!context.actorPickKey.empty())	// the pipette of the Inspector: the actor goes to the reference, the selection stays
	{
		if (_order.empty()) return;
		context.actorPicked = Reflection::EncodeReference(_order.front());
		LOG(VerbosityType::Verbose, "Viewport: picked " + _order.front()->GetName() + " for " + context.actorPickLabel);
		return;
	}
	const bool _add = _io.KeyCtrl || _io.KeyShift;
	if (_order.empty())
	{
		// On nothing: a rectangle may start here (BoxSelectInViewport). Ctrl / Shift / Alt keep the selection to change it.
		if (!_add && !_io.KeyAlt)
		{
			context.Select(nullptr);
			context.selectedWidget = nullptr;
		}
		boxSelecting = true;
		boxStart = _mouse;
		return;
	}

	if (_add)
	{
		context.ToggleSelected(_order.front());
		LOG(VerbosityType::Verbose, "Viewport: " + std::to_string(context.selection.size()) + " actor(s) selected");
		return;
	}

	size_t _next = 0;
	for (size_t _i = 0; _i < _order.size(); ++_i)
		if (_order[_i] == context.selected) { _next = (_i + 1) % _order.size(); break; }
	context.Select(_order[_next]);
	LOG(VerbosityType::Verbose, "Viewport: selected actor " + context.selected->GetName());
}

// A drag that started on nothing draws a rectangle. While it is drawn, the actors it would take are outlined; on release they are
// selected (Ctrl or Shift: added, Alt: taken out). Touching or fully inside: Viewport settings. Escape cancels it.
void EditorLayer::BoxSelectInViewport(const ImVec2& _min, const ImVec2& _max)
{
	if (!boxSelecting) return;
	if (context.playing || !context.GetLevel() || gizmoAxis >= 0 || ImGui::IsKeyPressed(ImGuiKey_Escape)) { boxSelecting = false; return; }

	const ImGuiIO& _io = ImGui::GetIO();
	const ImVec2 _mouse = _io.MousePos;
	const ImVec2 _a(std::min(boxStart.x, _mouse.x), std::min(boxStart.y, _mouse.y)), _b(std::max(boxStart.x, _mouse.x), std::max(boxStart.y, _mouse.y));
	const bool _dragged = _b.x - _a.x > 4.f || _b.y - _a.y > 4.f;
	const FVector2 _low = viewport.map.ToWorld(_a), _high = viewport.map.ToWorld(_b);
	const bool _inside = viewportSettings.boxSelectInside;
	const auto _takes = [&](const Viewport::Item& _item)
	{
		if (_item.locked) return false;
		if (_inside) return _item.low.x >= _low.x && _item.high.x <= _high.x && _item.low.y >= _low.y && _item.high.y <= _high.y;
		return _item.high.x >= _low.x && _item.low.x <= _high.x && _item.high.y >= _low.y && _item.low.y <= _high.y;
	};

	if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
	{
		if (!_dragged) return;
		ImDrawList* _draw = ImGui::GetWindowDrawList();
		_draw->PushClipRect(_min, _max, true);
		const ImU32 _accent = _io.KeyAlt ? EditorTheme::GetU32(EditorTheme::Custom::ConsoleError) : EditorTheme::GetU32(EditorTheme::Custom::Selection);
		_draw->AddRectFilled(_a, _b, Viewport::Fade(_accent, 0.18f));
		_draw->AddRect(_a, _b, _accent, 0.f, 0, _inside ? 1.5f : 1.f);
		// Live preview of what the rectangle takes.
		for (const Viewport::Item& _item : viewport.items)
			if (_takes(_item))
				_draw->AddRect(viewport.map.ToScreen(_item.low), viewport.map.ToScreen(_item.high), Viewport::Fade(_accent, 0.8f), 2.f, 0, 1.f);
		const char* _hint = _io.KeyAlt ? "Remove" : (_io.KeyCtrl || _io.KeyShift) ? "Add" : (_inside ? "Fully inside" : "Touching");
		Viewport::Label(_draw, ImVec2(_b.x + 8.f, _b.y + 4.f), _hint, IM_COL32(255, 255, 255, 220), 0.9f);
		_draw->PopClipRect();
		return;
	}

	boxSelecting = false;
	if (!_dragged) return;
	if (!_io.KeyCtrl && !_io.KeyShift && !_io.KeyAlt) context.Select(nullptr);
	for (const Viewport::Item& _item : viewport.items)
	{
		if (!_takes(_item)) continue;
		if (_io.KeyAlt) { if (context.IsSelected(_item.actor)) context.ToggleSelected(_item.actor); }
		else if (!context.IsSelected(_item.actor)) context.AddToSelection(_item.actor);
	}
	LOG(VerbosityType::Verbose, "Viewport: " + std::to_string(context.selection.size()) + " actor(s) selected by rectangle");
}

// Every selected actor: the outline of its sprite (or a small square where it is), the active one thicker with a dark rim, always the
// same width on the screen. The actor under the mouse: a faint outline in the hover color that fades in, and its name after a delay.
void EditorLayer::DrawSelectionOutlines(const ImVec2& _min, const ImVec2& _max)
{
	if (context.playing) return;
	const Viewport::Mapping& _map = viewport.map;
	ImDrawList* _draw = ImGui::GetWindowDrawList();
	_draw->PushClipRect(_min, _max, true);
	std::vector<ImVec2>& _points = viewport.screenPoints;
	const auto _outline = [&](Actor* _actor, const ImU32& _color, const float& _thickness)
	{
		_points.clear();
		if (Viewport::Outline(_actor, viewport.scratch))
		{
			for (const FVector2& _point : viewport.scratch) _points.push_back(_map.ToScreen(_point));
			if (_points.size() >= 2) _draw->AddPolyline(_points.data(), static_cast<int>(_points.size()), _color, ImDrawFlags_Closed, _thickness);
		}
		else
		{
			const ImVec2 _center = _map.ToScreen(_actor->GetPosition());
			_draw->AddRect(ImVec2(_center.x - 6.f, _center.y - 6.f), ImVec2(_center.x + 6.f, _center.y + 6.f), _color, 0.f, 0, _thickness);
		}
	};

	// Hover first: the selection draws over it.
	Actor* _hovered = viewport.hovered;
	if (viewportSettings.showHoverOutline && _hovered && viewport.hoverFade > 0.f)
	{
		if (!context.IsSelected(_hovered)) _outline(_hovered, Viewport::Fade(EditorTheme::GetU32(EditorTheme::Custom::Hover), Viewport::EaseOut(viewport.hoverFade)), 1.5f);
		if (!context.IsSelected(_hovered) && ImGui::GetTime() - viewport.hoveredSince >= viewportSettings.hoverNameDelay)	// a selected one: the gizmo labels are there
		{
			const std::string _name = _hovered->GetName() + "  (" + ClassNameOf(*_hovered) + ")";
			const ImVec2 _mouse = ImGui::GetIO().MousePos;
			Viewport::Label(_draw, ImVec2(_mouse.x + 14.f, _mouse.y + 18.f), _name.c_str(), IM_COL32(235, 236, 240, 255), Viewport::EaseOut(viewport.hoverFade));
		}
	}

	if (viewportSettings.showSelectionOutline)
	{
		const ImU32 _accent = EditorTheme::GetU32(EditorTheme::Custom::Selection);
		for (Actor* _actor : context.selection)
		{
			if (_actor->IsHiddenInEditor()) continue;
			const bool _active = _actor == context.selected;
			if (_active) _outline(_actor, IM_COL32(0, 0, 0, 110), 4.5f);	// a dark rim: visible on light sprites too
			_outline(_actor, _active ? _accent : Viewport::Fade(_accent, 0.7f), _active ? 2.5f : 1.5f);
			if (viewportSettings.pixelPerfect && _active)
			{
				const FVector2 _p = _actor->GetPosition();
				if (std::fabs(_p.x - std::round(_p.x)) > 0.001f || std::fabs(_p.y - std::round(_p.y)) > 0.001f)
				{
					const ImVec2 _at = _map.ToScreen(_p);
					Viewport::Label(_draw, ImVec2(_at.x + 10.f, _at.y - 26.f), "Between pixels (right click > Align to Pixels)", EditorTheme::GetU32(EditorTheme::Custom::ConsoleWarning));
				}
			}
		}
	}

	// A locked actor under the mouse: say why it does not get selected.
	if (viewport.pictureHovered && !_hovered && CurrentInteraction() == Viewport::Interaction::None && !viewport.measureTool)
	{
		const FVector2 _point = _map.ToWorld(ImGui::GetIO().MousePos);
		for (auto _item = viewport.items.rbegin(); _item != viewport.items.rend(); ++_item)
			if (_item->locked && Viewport::Hit(_item->actor, _point, viewport.scratch))
			{
				const ImVec2 _mouse = ImGui::GetIO().MousePos;
				Viewport::Label(_draw, ImVec2(_mouse.x + 14.f, _mouse.y + 18.f), (_item->actor->GetName() + "  (locked in the Hierarchy)").c_str(), IM_COL32(200, 200, 205, 255), 0.9f);
				break;
			}
	}
	_draw->PopClipRect();
}

// The icons of the BillboardComponents, where their actor is, at the same size on the screen whatever the zoom. Only while
// editing: the game never draws them. Their rectangles are kept for ActorsUnder (an icon is clicked before any shape).
void EditorLayer::DrawBillboards(const ImVec2& _min, const ImVec2& _max)
{
	billboardRects.clear();
	if (context.playing || !editorSettings.showBillboards) return;

	// The drawn symbols, from Segoe UI Symbol (a letter when the font has none).
	static const char* GLYPHS[8][2] = {	// BillboardComponent::icon: Actor, Camera, Sound, Light, Effect, Spawn, Logic, Star
		{ Icons::Actor, "A" }, { Icons::Camera, "C" }, { Icons::Sound, "S" }, { Icons::Light, "L" },
		{ Icons::Effect, "E" }, { Icons::Spawn, "P" }, { Icons::Settings, "G" }, { Icons::Star, "*" } };
	static std::unordered_set<std::string> missingTextures;	// asked once: a missing file is not looked for every frame

	ImDrawList* _draw = ImGui::GetWindowDrawList();
	_draw->PushClipRect(_min, _max, true);
	const ImVec2 _mouse = ImGui::GetIO().MousePos;
	const bool _windowHovered = ImGui::IsWindowHovered();
	const ImU32 _accent = EditorTheme::GetU32(EditorTheme::Custom::Selection);

	for (const Viewport::Item& _item : viewport.items)	// visible, not hidden, already culled
	{
		Actor* _actor = _item.actor;
		BillboardComponent* _billboard = _actor->GetComponent<BillboardComponent>();
		if (!_billboard || !_billboard->IsActive()) continue;

		const ImVec2 _center = viewport.map.ToScreen(_actor->GetPosition());
		const float _half = std::clamp(_billboard->size, 8.f, 256.f) * 0.5f * editorSettings.uiScale;
		if (_center.x + _half < _min.x || _center.x - _half > _max.x || _center.y + _half < _min.y || _center.y - _half > _max.y) continue;

		const ImVec2 _a(_center.x - _half, _center.y - _half), _b(_center.x + _half, _center.y + _half);
		billboardRects.push_back({ _actor, ImVec4(_a.x, _a.y, _b.x, _b.y) });

		const bool _selected = context.IsSelected(_actor);
		const bool _hovered = _windowHovered && _mouse.x >= _a.x && _mouse.y >= _a.y && _mouse.x <= _b.x && _mouse.y <= _b.y;
		const Color& _tint = _billboard->tint;
		const ImU32 _color = IM_COL32(_tint.r, _tint.g, _tint.b, _tint.a);

		// A picture of Content/Textures, or a drawn icon.
		std::shared_ptr<sf::Texture> _texture;
		if (!_billboard->texture.empty() && !missingTextures.contains(_billboard->texture))
		{
			_texture = M_TEXTURE.GetSharedTexture(String(_billboard->texture));
			if (!_texture) missingTextures.insert(_billboard->texture);
		}

		if (_texture)
		{
			_draw->AddImage(reinterpret_cast<ImTextureID>(static_cast<std::intptr_t>(_texture->getNativeHandle())), _a, _b, ImVec2(0.f, 0.f), ImVec2(1.f, 1.f), _color);
			if (_selected || _hovered) _draw->AddRect(_a, _b, _selected ? _accent : IM_COL32(255, 255, 255, 140), 4.f, 0, _selected ? 2.f : 1.f);
		}
		else
		{
			_draw->AddCircleFilled(_center, _half, IM_COL32(18, 19, 22, _hovered ? 230 : 190), 24);
			_draw->AddCircle(_center, _half - 1.f, _selected ? _accent : _color, 24, _selected ? 2.5f : 1.5f);
			const int _icon = std::clamp(_billboard->icon, 0, 7);
			const char* _glyph = Icons::Get(GLYPHS[_icon][0], GLYPHS[_icon][1]);
			const float _fontSize = _half * 1.15f;
			const ImVec2 _textSize = ImGui::GetFont()->CalcTextSizeA(_fontSize, FLT_MAX, 0.f, _glyph);
			_draw->AddText(ImGui::GetFont(), _fontSize, ImVec2(_center.x - _textSize.x * 0.5f, _center.y - _textSize.y * 0.5f), _color, _glyph);
		}
	}
	_draw->PopClipRect();
}

// Play: a colored frame around the picture, so it is clear the game runs. Edit: the help line and the mouse coordinates, the stats,
// and a banner for the modes that change what is shown (Isolation, Measure), each with its way out.
void EditorLayer::DrawViewportOverlay(const ImVec2& _min, const ImVec2& _max)
{
	ImDrawList* _draw = ImGui::GetWindowDrawList();
	const float _scale = editorSettings.uiScale;

	if (context.playing)
	{
		const ImU32 _play = EditorTheme::GetU32(EditorTheme::Custom::PlayMode);
		_draw->AddRect(_min, _max, _play, 0.f, 0, 3.f * _scale);

		const std::string _text = context.engine->IsGamePaused()
			? "PAUSED  -  " + Shortcuts::Text("Pause / Resume") + ": resume   " + Shortcuts::Text("Next Frame") + ": next frame"
			: "PLAYING  -  " + Shortcuts::Text("Play / Stop") + " or Stop to go back to the scene";
		const char* _label = _text.c_str();
		const ImVec2 _size = ImGui::CalcTextSize(_label);
		const ImVec2 _at(_min.x + (_max.x - _min.x - _size.x) * 0.5f, _min.y + 8.f * _scale);
		_draw->AddRectFilled(ImVec2(_at.x - 10.f * _scale, _at.y - 4.f * _scale), ImVec2(_at.x + _size.x + 10.f * _scale, _at.y + _size.y + 4.f * _scale), _play, 4.f * _scale);
		_draw->AddText(_at, IM_COL32(20, 20, 20, 255), _label);
		return;
	}

	float _top = _min.y + 8.f * _scale;
	const auto _banner = [&](const std::string& _text, const char* _button, const ImU32& _color)
	{
		const ImVec2 _size = ImGui::CalcTextSize(_text.c_str());
		const float _buttonWidth = ImGui::CalcTextSize(_button).x + 2.f * ImGui::GetStyle().FramePadding.x + 10.f * _scale;
		const ImVec2 _at(_min.x + (_max.x - _min.x - _size.x - _buttonWidth) * 0.5f, _top);
		_draw->AddRectFilled(ImVec2(_at.x - 10.f * _scale, _at.y - 4.f * _scale), ImVec2(_at.x + _size.x + _buttonWidth + 10.f * _scale, _at.y + _size.y + 4.f * _scale), Viewport::Fade(_color, 0.92f), 4.f * _scale);
		_draw->AddText(_at, IM_COL32(20, 20, 20, 255), _text.c_str());
		ImGui::SetCursorScreenPos(ImVec2(_at.x + _size.x + 8.f * _scale, _at.y - 1.f * _scale));
		ImGui::PushID(_button);
		const bool _clicked = ImGui::SmallButton(_button);
		ImGui::PopID();
		_top += _size.y + 14.f * _scale;
		return _clicked;
	};
	if (!viewport.isolated.empty()
		&& _banner("ISOLATION  -  " + std::to_string(viewport.isolated.size()) + " actor(s) and their children   " + Shortcuts::Text("Isolate Selection") + " to leave",
			"Exit Isolation", EditorTheme::GetU32(EditorTheme::Custom::Guide)))
		ToggleIsolation();
	if (!context.actorPickKey.empty())
	{
		if (viewport.pictureHovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)
			|| _banner("PICK  -  click an actor for " + context.actorPickLabel + "   Escape to cancel", "Cancel", EditorTheme::GetU32(EditorTheme::Custom::Selection)))
			context.actorPickKey.clear();
	}
	if (viewport.measureTool
		&& _banner("MEASURE  -  drag to measure, drag an end to move it, right click a line to remove it   Escape or " + Shortcuts::Text("Measure Tool") + " to leave",
			"Exit", EditorTheme::GetU32(EditorTheme::Custom::Measure)))
		viewport.measureTool = false;

	if (viewportSettings.showStats)
	{
		char _stats[128];
		std::snprintf(_stats, sizeof(_stats), "%.0f fps   Viewport %.2f ms   %d visible   %d selected",
			ImGui::GetIO().Framerate, viewport.frameMs, static_cast<int>(viewport.items.size()), static_cast<int>(context.selection.size()));
		const ImVec2 _size = ImGui::CalcTextSize(_stats);
		Viewport::Label(_draw, ImVec2(_max.x - _size.x - 12.f * _scale, _max.y - _size.y - 12.f * _scale), _stats, IM_COL32(220, 222, 226, 255), 0.85f);
	}

	if (!viewportSettings.showHints) return;
	std::string _text = viewportSettings.panWithSpace ? "Right mouse or Space+drag: move   Wheel: zoom   " : "Right mouse: move   Wheel: zoom   ";
	_text += Shortcuts::Text("Focus Selection") + ": focus   Right click: menu   Alt+drag: duplicate   Alt: distances";
	if (viewportHovered && context.cameraReady)
	{
		const FVector2 _world = viewport.map.ToWorld(ImGui::GetIO().MousePos);
		char _where[64];
		std::snprintf(_where, sizeof(_where), "      X %.0f  Y %.0f", _world.x, _world.y);
		_text += _where;
	}
	const char* _hint = _text.c_str();
	const ImVec2 _size = ImGui::CalcTextSize(_hint);
	const ImVec2 _at(_min.x + 10.f * _scale, _max.y - _size.y - 10.f * _scale);
	_draw->AddRectFilled(ImVec2(_at.x - 6.f * _scale, _at.y - 3.f * _scale), ImVec2(_at.x + _size.x + 6.f * _scale, _at.y + _size.y + 3.f * _scale), IM_COL32(0, 0, 0, viewportHovered ? 150 : 90), 4.f * _scale);
	_draw->AddText(_at, viewportHovered ? IM_COL32(230, 232, 235, 255) : IM_COL32(230, 232, 235, 140), _hint);
}
