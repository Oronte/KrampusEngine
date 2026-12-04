#include "EditorLayer.h"
#include "Shortcuts.h"
#include "EditorTheme.h"
#include "EditorWidgets.h"
#include <imgui.h>
#include "GameFramework/Level.h"
#include "Components/SpriteComponent.h"
#include "Utilities/Math/Polygon2D.h"
#include "Actors/Actor.h"
#include "UI/Widgets/Widget.h"
#include "Graphics/Shapes/ShapeAssets.h"

using namespace Krampus;

// The editor camera, like Unreal's: hold the right mouse button (or the middle one) and move the mouse to slide the view,
// turn the wheel to zoom where the mouse points, F (or a double click in the Hierarchy) to frame the selection,
// Ctrl+1..9 to remember the view and 1..9 to go back to it. With smoothCamera it glides instead of jumping. With throwCamera,
// letting go of the drag while moving throws the view: it slides on and slows down.
void EditorLayer::MoveCamera(const ImVec2& _min, const ImVec2& _max)
{
	ImGuiIO& _io = ImGui::GetIO();
	if (context.playing || !context.cameraReady) { cameraDragging = false; cameraGliding = false; cameraThrown = false; return; }

	const sf::Vector2f	_windowSize(window.GetRenderWindow().getSize());
	const float			_pixels = (_max.x - _min.x) > 1.f ? _windowSize.x / (_max.x - _min.x) : 1.f;	// window pixels per screen pixel of the picture
	const bool			_over = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(_min, _max);
	const bool			_keys = _over && !_io.WantTextInput;

	if (!cameraDragging && _over && gizmoAxis < 0 && (ImGui::IsMouseClicked(ImGuiMouseButton_Right) || ImGui::IsMouseClicked(ImGuiMouseButton_Middle)))
	{
		cameraDragging = true;
		cameraThrown = false;	// caught again
		cameraVelocity = FVector2();
		LOG(VerbosityType::VeryVerbose, "Camera: editor camera drag started");
	}
	if (cameraDragging && !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle))
	{
		cameraDragging = false;
		// Thrown: only if the mouse was still moving when let go (the velocity falls to 0 when it stops before).
		const float _speed = std::sqrt(cameraVelocity.x * cameraVelocity.x + cameraVelocity.y * cameraVelocity.y) * context.cameraZoom;
		cameraThrown = editorSettings.throwCamera && _speed > 150.f;	// screen pixels per second
		LOG(VerbosityType::Verbose, "Camera: editor camera at (" + std::to_string(context.cameraCenter.x) + ", " + std::to_string(context.cameraCenter.y) + ") zoom " + std::to_string(context.cameraZoom));
	}

	const float _zoom = std::max(context.cameraZoom, 0.01f);
	if (cameraDragging)
	{
		// Follows the mouse at once; a glide going on is moved by as much.
		const FVector2 _delta(-_io.MouseDelta.x * _pixels / _zoom, -_io.MouseDelta.y * _pixels / _zoom);
		context.cameraCenter = context.cameraCenter + _delta;
		glideCenter = glideCenter + _delta;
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
		glideCenter = glideCenter + _step;
		glideAnchorWorld = glideAnchorWorld + _step;
		const float _friction = std::exp(-4.f * _io.DeltaTime);
		cameraVelocity = FVector2(cameraVelocity.x * _friction, cameraVelocity.y * _friction);
		if (std::sqrt(cameraVelocity.x * cameraVelocity.x + cameraVelocity.y * cameraVelocity.y) * _zoom < 5.f) cameraThrown = false;
	}

	if (_keys && _io.MouseWheel != 0.f)
	{
		// Zoom around the mouse: the point of the world under it stays under it, during the glide too.
		const ImVec2 _middle((_min.x + _max.x) * 0.5f, (_min.y + _max.y) * 0.5f);
		const FVector2 _offset((_io.MousePos.x - _middle.x) * _pixels, (_io.MousePos.y - _middle.y) * _pixels);
		const FVector2 _world(context.cameraCenter.x + _offset.x / _zoom, context.cameraCenter.y + _offset.y / _zoom);
		const float _from = cameraGliding ? glideZoom : _zoom;	// fast wheel turns add up
		const float _newZoom = std::clamp(_from * std::pow(1.15f, _io.MouseWheel), 0.05f, 20.f);
		GlideCamera(FVector2(_world.x - _offset.x / _newZoom, _world.y - _offset.y / _newZoom), _newZoom);
		glideAnchored = true;
		glideAnchorWorld = _world;
		glideAnchorOffset = _offset;
	}

	if (context.focusRequested || (_keys && !cameraDragging && Shortcuts::Pressed("Focus Selection")))
	{
		context.focusRequested = false;
		FocusSelection();
	}

	if (_keys && !cameraDragging)
		for (int _i = 0; _i < 9; ++_i)
		{
			const std::string _number = std::to_string(_i + 1);
			if (Shortcuts::Pressed("Set Camera Bookmark " + _number))
			{
				cameraBookmarks[_i] = std::make_pair(context.cameraCenter, context.cameraZoom);
				LOG(VerbosityType::Log, "Camera: bookmark " + _number + " set");
			}
			else if (cameraBookmarks[_i] && Shortcuts::Pressed("Camera Bookmark " + _number))
				GlideCamera(cameraBookmarks[_i]->first, cameraBookmarks[_i]->second);
		}

	if (cameraGliding)
	{
		// Exponential ease: the same feel whatever the frame rate. The zoom moves in log space, so zooming in and out feel alike.
		const float _t = 1.f - std::exp(-15.f * _io.DeltaTime);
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
	glideZoom = std::clamp(_zoom, 0.05f, 20.f);
	glideAnchored = false;
	cameraGliding = editorSettings.smoothCamera;
	if (cameraGliding) return;
	context.cameraCenter = glideCenter;
	context.cameraZoom = glideZoom;
}

// Centers the selected actors and zooms so they fill about half of the view (sprite outlines, else their position).
void EditorLayer::FocusSelection()
{
	const std::vector<Actor*> _actors = context.selection.empty() && context.selected ? std::vector<Actor*>{ context.selected } : context.selection;
	if (_actors.empty()) return;

	FVector2 _low(FLT_MAX, FLT_MAX), _high(-FLT_MAX, -FLT_MAX);
	const auto _add = [&](const FVector2& _point)
	{
		_low = FVector2(std::min(_low.x, _point.x), std::min(_low.y, _point.y));
		_high = FVector2(std::max(_high.x, _point.x), std::max(_high.y, _point.y));
	};
	for (Actor* _actor : _actors)
	{
		_add(_actor->GetPosition());
		if (SpriteComponent* _sprite = _actor->GetComponent<SpriteComponent>())
			for (const FVector2& _point : Polygon2D::Transform(_sprite->GetShapeObject()->GetOutline().points, _sprite->GetPosition(), _sprite->GetRotation(), _sprite->GetScale()))
				_add(_point);
	}

	const sf::Vector2f _windowSize(window.GetRenderWindow().getSize());
	const float _width = _high.x - _low.x, _height = _high.y - _low.y;
	float _zoom = context.cameraZoom;	// a lone point: only centered
	if (_width > 1.f || _height > 1.f)
		_zoom = std::clamp(0.5f * std::min(_windowSize.x / std::max(_width, 1.f), _windowSize.y / std::max(_height, 1.f)), 0.05f, 4.f);

	GlideCamera(FVector2((_low.x + _high.x) * 0.5f, (_low.y + _high.y) * 0.5f), _zoom);
	LOG(VerbosityType::Log, "Camera: editor camera on " + (_actors.size() == 1 ? _actors.front()->GetName() : std::to_string(_actors.size()) + " actors"));
}

// Lines every gridSize world units; when they would be closer than 12 screen pixels, only every 4th one, and so on.
// Every 8th line is stronger, the world axes are drawn in the gizmo colors.
void EditorLayer::DrawGrid(const ImVec2& _min, const ImVec2& _max)
{
	if (context.playing || !editorSettings.showGrid || !context.cameraReady) return;
	const sf::Vector2f _windowSize(window.GetRenderWindow().getSize());
	const ImVec2 _rect(_max.x - _min.x, _max.y - _min.y);
	if (_windowSize.x < 1.f || _rect.x < 1.f || _rect.y < 1.f) return;

	const float _perUnit = std::max(context.cameraZoom, 0.01f) * _rect.x / _windowSize.x;	// screen pixels per world unit
	float _step = static_cast<float>(std::max(editorSettings.gridSize, 1));
	while (_step * _perUnit < 12.f) _step *= 4.f;

	const float _left = context.cameraCenter.x - _rect.x * 0.5f / _perUnit;
	const float _top = context.cameraCenter.y - _rect.y * 0.5f / _perUnit;
	const float _right = _left + _rect.x / _perUnit, _bottom = _top + _rect.y / _perUnit;

	const ImU32 _minor = EditorTheme::GetU32(EditorTheme::Custom::Grid);
	const ImU32 _alpha = std::min<ImU32>(255, ((_minor >> IM_COL32_A_SHIFT) & 0xFF) * 2);
	const ImU32 _major = (_minor & ~IM_COL32_A_MASK) | (_alpha << IM_COL32_A_SHIFT);
	const auto _axis = [](const EditorTheme::Custom& _color) { return (EditorTheme::GetU32(_color) & ~IM_COL32_A_MASK) | (0x70u << IM_COL32_A_SHIFT); };

	ImDrawList* _draw = ImGui::GetWindowDrawList();
	_draw->PushClipRect(_min, _max, true);
	for (long long _i = static_cast<long long>(std::floor(_left / _step)); _i * _step <= _right; ++_i)
	{
		const float _x = _min.x + (_i * _step - _left) * _perUnit;
		_draw->AddLine(ImVec2(_x, _min.y), ImVec2(_x, _max.y), _i == 0 ? _axis(EditorTheme::Custom::GizmoY) : (_i % 8 == 0 ? _major : _minor));
	}
	for (long long _i = static_cast<long long>(std::floor(_top / _step)); _i * _step <= _bottom; ++_i)
	{
		const float _y = _min.y + (_i * _step - _top) * _perUnit;
		_draw->AddLine(ImVec2(_min.x, _y), ImVec2(_max.x, _y), _i == 0 ? _axis(EditorTheme::Custom::GizmoX) : (_i % 8 == 0 ? _major : _minor));
	}
	_draw->PopClipRect();
}

// Top right of the Viewport: the grid and snap switches, and the grid size.
void EditorLayer::DrawViewportToolbar(const ImVec2& _min, const ImVec2& _max)
{
	if (context.playing) return;
	if (viewportHovered && !ImGui::GetIO().WantTextInput && Shortcuts::Pressed("Toggle Grid Snap"))
	{
		editorSettings.snapToGrid = !editorSettings.snapToGrid;
		settingsDirty = true;
	}

	const ImGuiStyle& _style = ImGui::GetStyle();
	const float _comboWidth = 64.f * editorSettings.uiScale;
	const float _width = ImGui::CalcTextSize("Grid").x + ImGui::CalcTextSize("Snap").x + 4.f * _style.FramePadding.x + 2.f * _style.ItemSpacing.x + _comboWidth;
	ImGui::SetCursorScreenPos(ImVec2(_max.x - _width - 8.f, _min.y + 8.f));

	const auto _toggle = [&](const char* _label, Bool& _value, const std::string& _tip)
	{
		const bool _on = _value;
		if (_on) ImGui::PushStyleColor(ImGuiCol_Button, EditorTheme::Get(EditorTheme::Custom::Selection));
		if (ImGui::SmallButton(_label)) { _value = !_value; settingsDirty = true; }
		if (_on) ImGui::PopStyleColor();
		EditorUI::Tooltip(_tip.c_str());
	};
	_toggle("Grid", editorSettings.showGrid, "Shows the grid. Its lines get wider apart when you zoom out.");
	ImGui::SameLine();
	_toggle("Snap", editorSettings.snapToGrid, "The gizmo snaps: position on the grid, rotation by 15 degrees, scale by 0.1. Shift does the opposite. Key "
		+ Shortcuts::Text("Toggle Grid Snap") + ".");
	ImGui::SameLine();

	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(_style.FramePadding.x, 0.f));
	ImGui::SetNextItemWidth(_comboWidth);
	if (ImGui::BeginCombo("##gridSize", std::to_string(editorSettings.gridSize).c_str()))
	{
		for (const int _size : { 1, 4, 8, 16, 32, 64, 128, 256 })
			if (ImGui::Selectable(std::to_string(_size).c_str(), editorSettings.gridSize == _size))
			{
				editorSettings.gridSize = _size;
				settingsDirty = true;
			}
		ImGui::EndCombo();
	}
	ImGui::PopStyleVar();
	EditorUI::Tooltip("Grid size in world units: the snap step and the step of the arrow keys (Shift: 10 steps). Any value in Settings > Editor.");
}

// Arrow keys: the selection moves by one grid step (Shift: ten). Held, it goes on, as one Undo step.
void EditorLayer::NudgeSelection()
{
	if (context.playing || !viewportHovered || cameraDragging || gizmoAxis >= 0 || ImGui::GetIO().WantTextInput) return;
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
		for (Actor* _actor : context.SelectedRoots()) _actor->Move(_offset);	// the children follow
}
