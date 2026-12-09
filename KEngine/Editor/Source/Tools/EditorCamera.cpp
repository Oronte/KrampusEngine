#include "EditorLayer.h"
#include "Shortcuts.h"
#include "EditorTheme.h"
#include "EditorWidgets.h"
#include <imgui.h>
#include "GameFramework/Level.h"
#include "Actors/Actor.h"
#include "UI/Widgets/Widget.h"
#include "EditorScene.h"

using namespace Krampus;

namespace
{
	// Pixel Perfect zoom steps: ... 1/3, 1/2, 1, 2, 3 ... (index n: n >= 1 is n, below it is 1 / (2 - n)).
	float PixelZoom(const float& _zoom, const int& _step)
	{
		int _n = _zoom >= 1.f ? static_cast<int>(std::lround(_zoom)) : 2 - static_cast<int>(std::lround(1.f / std::max(_zoom, 0.001f)));
		_n += _step;
		return _n >= 1 ? static_cast<float>(_n) : 1.f / static_cast<float>(2 - _n);
	}
}

float EditorLayer::ClampZoom(const float& _zoom) const
{
	const float _low = std::min(viewportSettings.zoomMin, viewportSettings.zoomMax);
	const float _high = std::max(viewportSettings.zoomMin, viewportSettings.zoomMax);
	const float _zoomed = std::clamp(_zoom, _low, _high);
	return viewportSettings.pixelPerfect ? std::clamp(PixelZoom(_zoomed, 0), _low, _high) : _zoomed;
}

// The editor camera, like Unreal's: hold the right mouse button (or the middle one, or Space + left) and move the mouse to slide
// the view, turn the wheel to zoom where the mouse points, F (or a double click in the Hierarchy) to frame the selection, Home to
// frame the scene, Ctrl+1..9 to remember the view and 1..9 to go back to it. With smoothCamera it glides instead of jumping.
// With throwCamera, letting go of the drag while moving throws the view: it slides on and slows down. A right click that does not
// move the view opens the context menu.
void EditorLayer::MoveCamera(const ImVec2& _min, const ImVec2& _max)
{
	ImGuiIO& _io = ImGui::GetIO();
	if (context.playing || !context.cameraReady) { cameraDragging = false; cameraGliding = false; cameraThrown = false; return; }

	const sf::Vector2f	_windowSize(window.GetRenderWindow().getSize());
	const float			_pixels = (_max.x - _min.x) > 1.f ? _windowSize.x / (_max.x - _min.x) : 1.f;	// window pixels per screen pixel of the picture
	const bool			_over = viewport.pictureHovered;
	const bool			_keys = _over && !_io.WantTextInput;
	const bool			_space = viewportSettings.panWithSpace && _keys && ImGui::IsKeyDown(ImGuiKey_Space);

	// ---- Start: only when nothing else owns the mouse. Any direct move stops a glide or a throw at once.
	if (!cameraDragging && _over && CurrentInteraction() == Viewport::Interaction::None)
	{
		const bool _right = ImGui::IsMouseClicked(ImGuiMouseButton_Right);
		const bool _left = _space && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
		if (_right || _left || ImGui::IsMouseClicked(ImGuiMouseButton_Middle))
		{
			cameraDragging = true;
			cameraThrown = false;
			cameraGliding = false;
			cameraVelocity = FVector2();
			viewport.spacePan = _left;
			viewport.rightDown = _right;
			LOG(VerbosityType::VeryVerbose, "Camera: editor camera drag started");
		}
	}
	if (_space && !cameraDragging) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

	if (cameraDragging)
	{
		const bool _held = viewport.spacePan ? ImGui::IsMouseDown(ImGuiMouseButton_Left) : (ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle));
		if (!_held)
		{
			cameraDragging = false;
			// A right click that did not move: the context menu (where the button went down).
			if (viewport.rightDown && _io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] < 16.f)
			{
				viewport.openMenu = true;
				cameraVelocity = FVector2();
			}
			viewport.rightDown = false;
			// Thrown: only if the mouse was still moving when let go (the velocity falls to 0 when it stops before).
			const float _speed = std::sqrt(cameraVelocity.x * cameraVelocity.x + cameraVelocity.y * cameraVelocity.y) * context.cameraZoom;
			cameraThrown = editorSettings.throwCamera && _speed > 150.f;	// screen pixels per second
			LOG(VerbosityType::Verbose, "Camera: editor camera at (" + std::to_string(context.cameraCenter.x) + ", " + std::to_string(context.cameraCenter.y) + ") zoom " + std::to_string(context.cameraZoom));
		}
	}

	const float _zoom = std::max(context.cameraZoom, 0.001f);
	if (cameraDragging)
	{
		ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
		// Follows the mouse at once, in world units: the same feel at every zoom.
		const FVector2 _delta(-_io.MouseDelta.x * _pixels / _zoom, -_io.MouseDelta.y * _pixels / _zoom);
		context.cameraCenter = context.cameraCenter + _delta;
		glideCenter = glideCenter + _delta;	// a wheel zoom during the drag glides along
		glideAnchorWorld = glideAnchorWorld + _delta;

		// Speed of the last moments of the drag: smoothed, so one jerky frame does not decide the throw.
		if (_io.DeltaTime > 0.f)
		{
			const float _k = 1.f - std::exp(-20.f * _io.DeltaTime);
			cameraVelocity = FVector2(cameraVelocity.x + (_delta.x / _io.DeltaTime - cameraVelocity.x) * _k, cameraVelocity.y + (_delta.y / _io.DeltaTime - cameraVelocity.y) * _k);
		}
	}
	else if (cameraThrown)
	{
		// Slides on and slows down (friction), stops below a few pixels per second.
		const FVector2 _step(cameraVelocity.x * _io.DeltaTime, cameraVelocity.y * _io.DeltaTime);
		context.cameraCenter = context.cameraCenter + _step;
		const float _friction = std::exp(-viewportSettings.throwFriction * _io.DeltaTime);
		cameraVelocity = FVector2(cameraVelocity.x * _friction, cameraVelocity.y * _friction);
		if (std::sqrt(cameraVelocity.x * cameraVelocity.x + cameraVelocity.y * cameraVelocity.y) * _zoom < 5.f) cameraThrown = false;
	}

	if (_keys && _io.MouseWheel != 0.f)
	{
		// Zoom around the mouse: the point of the world under it stays under it, during the glide too. Multiplicative, and fast
		// wheel turns add up on the goal, not on where the glide is now.
		const ImVec2 _middle((_min.x + _max.x) * 0.5f, (_min.y + _max.y) * 0.5f);
		const FVector2 _offset((_io.MousePos.x - _middle.x) * _pixels, (_io.MousePos.y - _middle.y) * _pixels);
		const FVector2 _world(context.cameraCenter.x + _offset.x / _zoom, context.cameraCenter.y + _offset.y / _zoom);
		const float _from = cameraGliding ? glideZoom : _zoom;
		const float _newZoom = viewportSettings.pixelPerfect
			? ClampZoom(PixelZoom(_from, _io.MouseWheel > 0.f ? 1 : -1))
			: ClampZoom(_from * std::pow(viewportSettings.zoomStep, _io.MouseWheel));
		GlideCamera(FVector2(_world.x - _offset.x / _newZoom, _world.y - _offset.y / _newZoom), _newZoom);
		glideAnchored = cameraGliding;
		glideAnchorWorld = _world;
		glideAnchorOffset = _offset;
	}

	const bool _shortcuts = _keys && !cameraDragging;
	if (context.focusRequested || (_shortcuts && Shortcuts::Pressed("Focus Selection")))
	{
		context.focusRequested = false;
		FocusSelection();
	}
	if (_shortcuts && Shortcuts::Pressed("Frame Scene")) FrameScene();
	if (_shortcuts && Shortcuts::Pressed("Zoom 100%")) GlideCamera(context.cameraCenter, 1.f);

	if (_shortcuts)
	{
		for (int _i = 0; _i < 9; ++_i)
		{
			const std::string _number = std::to_string(_i + 1);
			if (Shortcuts::Pressed("Set Camera Bookmark " + _number)) SetBookmark(_i);
			else if (Shortcuts::Pressed("Camera Bookmark " + _number)) GoToBookmark(_i);
		}
		const bool _next = Shortcuts::Pressed("Next Camera Bookmark");
		if (_next || Shortcuts::Pressed("Previous Camera Bookmark"))
			for (int _k = 1; _k <= 9; ++_k)
			{
				const int _slot = ((viewport.lastBookmark < 0 ? (_next ? -1 : 9) : viewport.lastBookmark) + (_next ? _k : -_k) + 18) % 9;
				if (viewport.bookmarks[_slot]) { GoToBookmark(_slot); break; }
			}
	}

	if (cameraGliding)
	{
		// Exponential ease: the same feel whatever the frame rate. The zoom moves in log space, so zooming in and out feel alike.
		const float _t = 1.f - std::exp(-viewportSettings.cameraSharpness * _io.DeltaTime);
		const float _z = std::exp(std::log(_zoom) + (std::log(glideZoom) - std::log(_zoom)) * _t);
		context.cameraZoom = _z;
		if (glideAnchored)
			context.cameraCenter = FVector2(glideAnchorWorld.x - glideAnchorOffset.x / _z, glideAnchorWorld.y - glideAnchorOffset.y / _z);
		else
			context.cameraCenter = FVector2(context.cameraCenter.x + (glideCenter.x - context.cameraCenter.x) * _t, context.cameraCenter.y + (glideCenter.y - context.cameraCenter.y) * _t);

		const float _dx = (glideCenter.x - context.cameraCenter.x) * _z, _dy = (glideCenter.y - context.cameraCenter.y) * _z;
		if (std::fabs(std::log(_z / glideZoom)) < 0.002f && _dx * _dx + _dy * _dy < 0.25f)	// less than half a pixel away
		{
			context.cameraCenter = glideCenter;
			context.cameraZoom = glideZoom;
			cameraGliding = false;
		}
	}
}

void EditorLayer::GlideCamera(const FVector2& _center, const float& _zoom)
{
	cameraThrown = false;	// focus, bookmark, wheel: the throw stops
	glideCenter = _center;
	glideZoom = ClampZoom(_zoom);
	glideAnchored = false;
	cameraGliding = editorSettings.smoothCamera && viewportSettings.animations;
	if (cameraGliding) return;
	context.cameraCenter = glideCenter;
	context.cameraZoom = glideZoom;
}

void EditorLayer::FocusSelection()
{
	if (context.selectedWidget) return;	// HUD widgets are not in the world the editor camera looks at
	const std::vector<Actor*> _actors = context.selection.empty() && context.selected ? std::vector<Actor*>{ context.selected } : context.SelectedRoots();
	FocusOn(_actors, nullptr);
}

void EditorLayer::FrameScene()
{
	Level* _level = context.GetLevel();
	if (!_level) return;
	std::vector<Actor*> _actors;
	for (const std::unique_ptr<Actor>& _actor : _level->GetActorManager().GetActors())
		if (!_actor->IsHiddenInEditor()) _actors.push_back(_actor.get());
	FocusOn(_actors, "the scene");
}

// Centers the actors (and their children) and zooms so they fill the view minus the margin. The real outlines are used, so a turned
// or scaled sprite is framed whole; an actor with nothing to draw counts as its position. A lone point is only centered.
void EditorLayer::FocusOn(const std::vector<Actor*>& _actors, const char* _what)
{
	if (_actors.empty()) return;
	FVector2 _low, _high;
	if (!Viewport::BoundsOf(_actors, _low, _high, viewport.scratch, true))
	{
		_low = _high = _actors.front()->GetPosition();	// all hidden in the editor: their positions
		for (Actor* _actor : _actors)
		{
			const FVector2 _p = _actor->GetPosition();
			_low = FVector2(std::min(_low.x, _p.x), std::min(_low.y, _p.y));
			_high = FVector2(std::max(_high.x, _p.x), std::max(_high.y, _p.y));
		}
	}

	const sf::Vector2f _windowSize(window.GetRenderWindow().getSize());
	const float _width = _high.x - _low.x, _height = _high.y - _low.y;
	float _zoom = context.cameraZoom;
	if (_width > 1.f || _height > 1.f)
	{
		const float _fill = 1.f - std::clamp(viewportSettings.focusMargin, 0.f, 0.9f);
		_zoom = std::min(_fill * std::min(_windowSize.x / std::max(_width, 1.f), _windowSize.y / std::max(_height, 1.f)), std::min(viewportSettings.zoomMax, 8.f));
	}
	GlideCamera(FVector2((_low.x + _high.x) * 0.5f, (_low.y + _high.y) * 0.5f), _zoom);
	LOG(VerbosityType::Log, "Camera: editor camera on " + (_what ? std::string(_what) : _actors.size() == 1 ? _actors.front()->GetName() : std::to_string(_actors.size()) + " actors"));
}

void EditorLayer::SetBookmark(const int& _slot)
{
	if (_slot < 0 || _slot >= static_cast<int>(viewport.bookmarks.size())) return;
	Viewport::Bookmark _bookmark;
	_bookmark.name = viewport.bookmarks[_slot] ? viewport.bookmarks[_slot]->name : "Bookmark " + std::to_string(_slot + 1);
	_bookmark.center = context.cameraCenter;
	_bookmark.zoom = context.cameraZoom;
	viewport.bookmarks[_slot] = _bookmark;
	viewport.lastBookmark = _slot;
	Viewport::SaveBookmarks(viewport);
	Notify("Camera bookmark " + std::to_string(_slot + 1) + " set");
	LOG(VerbosityType::Log, "Camera: bookmark " + std::to_string(_slot + 1) + " set");
}

void EditorLayer::GoToBookmark(const int& _slot)
{
	if (_slot < 0 || _slot >= static_cast<int>(viewport.bookmarks.size()) || !viewport.bookmarks[_slot]) return;
	viewport.lastBookmark = _slot;
	GlideCamera(viewport.bookmarks[_slot]->center, viewport.bookmarks[_slot]->zoom);
}

// Lines every few world units, as wide apart as the zoom allows: a level of lines fades in as it gets room (adaptive grid), the
// lines of the next level stay. Strong lines every gridMajorEvery grid steps, the world axes in the gizmo colors, the origin marked.
// Only the visible part is drawn (about 2 x width / 8 lines at most). Pixel Perfect: a pixel grid when close.
void EditorLayer::DrawGrid(const ImVec2& _min, const ImVec2& _max)
{
	viewport.gridStep = 0.f;
	if (context.playing || !context.cameraReady) return;
	const Viewport::Mapping& _map = viewport.map;
	const ImVec2 _rect(_max.x - _min.x, _max.y - _min.y);
	if (_rect.x < 1.f || _rect.y < 1.f || _map.perUnit <= 0.f) return;

	const double _perUnit = _map.perUnit;
	const double _base = static_cast<double>(std::max(editorSettings.gridSize, 1));
	constexpr double MIN_GAP = 8.0, FULL_GAP = 24.0;	// screen pixels: a level of lines is hidden under MIN_GAP, full past FULL_GAP
	double _step = _base;
	bool _draw = editorSettings.showGrid;
	if (viewportSettings.gridAdaptive)
		while (_step * _perUnit < MIN_GAP) _step *= 4.0;
	else if (_step * _perUnit < 4.0)
		_draw = false;	// fixed size and too dense: hidden rather than a grey block
	const float _fineAlpha = viewportSettings.gridAdaptive ? static_cast<float>(std::clamp((_step * _perUnit - MIN_GAP) / (FULL_GAP - MIN_GAP), 0.0, 1.0)) : 1.f;
	if (_draw) viewport.gridStep = static_cast<float>(_step);

	const FVector2 _low = _map.WorldLow(), _high = _map.WorldHigh();
	const ImU32 _minor = EditorTheme::GetU32(EditorTheme::Custom::Grid);
	const ImU32 _alpha = std::min<ImU32>(255, ((_minor >> IM_COL32_A_SHIFT) & 0xFF) * 2);
	const ImU32 _major = (_minor & ~IM_COL32_A_MASK) | (_alpha << IM_COL32_A_SHIFT);
	const double _majorStep = _base * std::max(viewportSettings.gridMajorEvery, 2);
	const bool _majors = _majorStep > _step * 4.0;	// else every line would be a strong one
	const auto _color = [&](const long long& _i)
	{
		const double _at = static_cast<double>(_i) * _step;
		if (_majors && std::fmod(std::fabs(_at), _majorStep) < 0.5) return _major;
		if (viewportSettings.gridAdaptive && _i % 4 != 0) return Viewport::Fade(_minor, _fineAlpha);	// fades in as it gets room
		return _minor;
	};

	ImDrawList* _list = ImGui::GetWindowDrawList();
	_list->PushClipRect(_min, _max, true);

	// Pixel grid: one line per world unit, when a unit is 8 screen pixels or more.
	if (viewportSettings.pixelPerfect && viewportSettings.pixelGrid && _perUnit >= 8.0)
	{
		const ImU32 _pixel = Viewport::Fade(_minor, 0.6f);
		for (double _x = std::floor(_low.x); _x <= _high.x; _x += 1.0)
			_list->AddLine(ImVec2(_map.ToScreen(FVector2(static_cast<float>(_x), 0.f)).x, _min.y), ImVec2(_map.ToScreen(FVector2(static_cast<float>(_x), 0.f)).x, _max.y), _pixel);
		for (double _y = std::floor(_low.y); _y <= _high.y; _y += 1.0)
			_list->AddLine(ImVec2(_min.x, _map.ToScreen(FVector2(0.f, static_cast<float>(_y))).y), ImVec2(_max.x, _map.ToScreen(FVector2(0.f, static_cast<float>(_y))).y), _pixel);
	}

	if (_draw)
	{
		const double _cx = (_min.x + _max.x) * 0.5, _cy = (_min.y + _max.y) * 0.5;
		for (long long _i = static_cast<long long>(std::floor(_low.x / _step)); static_cast<double>(_i) * _step <= _high.x; ++_i)
		{
			if (_i == 0 && viewportSettings.showAxes) continue;
			const float _x = static_cast<float>(_cx + (static_cast<double>(_i) * _step - _map.center.x) * _perUnit);
			_list->AddLine(ImVec2(_x, _min.y), ImVec2(_x, _max.y), _color(_i));
		}
		for (long long _i = static_cast<long long>(std::floor(_low.y / _step)); static_cast<double>(_i) * _step <= _high.y; ++_i)
		{
			if (_i == 0 && viewportSettings.showAxes) continue;
			const float _y = static_cast<float>(_cy + (static_cast<double>(_i) * _step - _map.center.y) * _perUnit);
			_list->AddLine(ImVec2(_min.x, _y), ImVec2(_max.x, _y), _color(_i));
		}
	}

	if (viewportSettings.showAxes)
	{
		const auto _axis = [](const EditorTheme::Custom& _c) { return (EditorTheme::GetU32(_c) & ~IM_COL32_A_MASK) | (0x90u << IM_COL32_A_SHIFT); };
		const ImVec2 _origin = _map.ToScreen(FVector2(0.f, 0.f));
		_list->AddLine(ImVec2(_origin.x, _min.y), ImVec2(_origin.x, _max.y), _axis(EditorTheme::Custom::GizmoY), 1.5f);
		_list->AddLine(ImVec2(_min.x, _origin.y), ImVec2(_max.x, _origin.y), _axis(EditorTheme::Custom::GizmoX), 1.5f);
		if (_map.Contains(_origin))
		{
			_list->AddCircle(_origin, 5.f, IM_COL32(255, 255, 255, 150), 16, 1.5f);
			_list->AddText(ImVec2(_origin.x + 6.f, _origin.y + 3.f), IM_COL32(255, 255, 255, 110), "0,0");
		}
	}
	_list->PopClipRect();
}

// Arrow keys: the selection moves by one grid step (Shift: ten). Held, it goes on, as one Undo step.
void EditorLayer::NudgeSelection()
{
	if (context.playing || !viewportHovered || CurrentInteraction() != Viewport::Interaction::None || ImGui::GetIO().WantTextInput) return;
	if (!context.selected && !context.selectedWidget) return;

	static constexpr struct { const char* id; float x, y; } KEYS[8] = {
		{ "Nudge Left", -1.f, 0.f }, { "Nudge Right", 1.f, 0.f }, { "Nudge Up", 0.f, -1.f }, { "Nudge Down", 0.f, 1.f },
		{ "Nudge Left x10", -10.f, 0.f }, { "Nudge Right x10", 10.f, 0.f }, { "Nudge Up x10", 0.f, -10.f }, { "Nudge Down x10", 0.f, 10.f } };
	FVector2 _steps(0.f, 0.f);
	for (const auto& _key : KEYS)
		if (Shortcuts::Pressed(_key.id, true)) _steps = FVector2(_steps.x + _key.x, _steps.y + _key.y);
	if (_steps.x == 0.f && _steps.y == 0.f) return;

	const float _grid = static_cast<float>(std::max(editorSettings.gridSize, 1));
	const FVector2 _offset(_steps.x * _grid, _steps.y * _grid);
	context.history.Record(context, "Nudge", "Nudge");
	if (context.selectedWidget)
		context.selectedWidget->Move(_offset);
	else
		for (Actor* _actor : context.SelectedRoots())
			if (!_actor->IsLockedInEditor()) _actor->Move(_offset);	// the children follow; a locked actor stays
}
