#include "EditorLayer.h"
#include "Shortcuts.h"
#include "EditorTheme.h"
#include <imgui.h>
#include "GameFramework/Level.h"
#include "Actors/Actor.h"
#include "UI/Widgets/Widget.h"
#include "EditorScene.h"

using namespace Krampus;

namespace
{
	constexpr float PI = 3.14159265f;
	enum Handle { MoveX = 0, MoveY = 1, MoveFree = 2, Ring = 3, ScaleX = 4, ScaleY = 5, ScaleAll = 6, HandleCount = 7 };

	float Dot(const ImVec2& _a, const ImVec2& _b) { return _a.x * _b.x + _a.y * _b.y; }
	float Length(const ImVec2& _a) { return std::sqrt(Dot(_a, _a)); }

	// Screen distance from a point to a segment.
	float SegmentDistance(const ImVec2& _p, const ImVec2& _a, const ImVec2& _b)
	{
		const ImVec2 _ab(_b.x - _a.x, _b.y - _a.y), _ap(_p.x - _a.x, _p.y - _a.y);
		const float _t = std::clamp(Dot(_ap, _ab) / std::max(Dot(_ab, _ab), 0.0001f), 0.f, 1.f);
		return Length(ImVec2(_ap.x - _ab.x * _t, _ap.y - _ab.y * _t));
	}

	FVector2 Turn(const FVector2& _v, const float& _radians)
	{
		const float _c = std::cos(_radians), _s = std::sin(_radians);
		return FVector2(_v.x * _c - _v.y * _s, _v.x * _s + _v.y * _c);
	}

	// Signed number with its sign always written: "+32", "-16".
	std::string Signed(const float& _value, const char* _format = "%+.0f")
	{
		char _text[32];
		std::snprintf(_text, sizeof(_text), _format, std::fabs(_value) < 0.005f ? 0.f : _value);
		return _text;
	}
}

// One gizmo on the selection (or the HUD widget) to move, rotate and scale it:
//   - the red and green arrows move on one axis, the yellow square moves freely;
//   - the ring turns it;
//   - the red and green boxes scale on one axis, the grey box scales both.
// Q W E R (and the toolbar) keep only one of the tools; Select shows none. The arrows follow the actor's rotation in Local space.
// Several actors turn and scale around the active one, the center of the selection, or each around itself (pivot mode).
// Snapping: grid / rotation step / scale step (Shift inverts), object snapping and smart guides while moving, whole pixels in
// Pixel Perfect. A whole drag is one undo step, recorded when it starts. Escape during the drag puts everything back.
// The handles are hit-tested by their shape (not ImGui buttons), so they stay exact when they turn with the actor.
void EditorLayer::DrawGizmo(const ImVec2& _min, const ImVec2& _max)
{
	if (context.playing || !editorSettings.showGizmo || gizmoMode == 4 || viewport.measureTool) { gizmoAxis = -1; return; }
	Level* _level = context.GetLevel();
	if (!_level) return;

	ITransformable* _target = nullptr;
	sf::View _view;
	if (context.selectedWidget)
	{
		_target = context.selectedWidget;
		_view = _level->GetHUD().GetView();
	}
	else if (context.selected && !context.selected->IsHiddenInEditor() && !context.selected->IsLockedInEditor())	// locked: no gizmo (the Inspector still edits it)
	{
		_target = context.selected;
		_view = context.GetCameraView(sf::Vector2f(window.GetRenderWindow().getSize()));
	}
	if (!_target) { gizmoAxis = -1; return; }
	if (gizmoAxis >= 0 && viewport.dragLevel != _level) { gizmoAxis = -1; viewport.dragStart.clear(); }	// an undo swapped the level

	const sf::Vector2f	_windowSize(window.GetRenderWindow().getSize());
	const ImVec2		_rectSize(_max.x - _min.x, _max.y - _min.y);
	if (_windowSize.x < 1.f || _windowSize.y < 1.f || _rectSize.x < 1.f || _rectSize.y < 1.f) return;
	ImGuiIO& _io = ImGui::GetIO();

	const auto _toWorld = [&](const ImVec2& _screen)
	{
		const float _x = (_screen.x - _min.x) * _windowSize.x / _rectSize.x;
		const float _y = (_screen.y - _min.y) * _windowSize.y / _rectSize.y;
		const sf::Vector2f _w = _view.getInverseTransform().transformPoint(sf::Vector2f(-1.f + 2.f * _x / _windowSize.x, 1.f - 2.f * _y / _windowSize.y));
		return FVector2(_w.x, _w.y);
	};
	const auto _toScreen = [&](const FVector2& _world)
	{
		const sf::Vector2i _pixel = window.GetRenderWindow().mapCoordsToPixel(sf::Vector2f(_world.x, _world.y), _view);
		return ImVec2(_min.x + _pixel.x * _rectSize.x / _windowSize.x, _min.y + _pixel.y * _rectSize.y / _windowSize.y);
	};

	const bool _move = gizmoMode == 0 || gizmoMode == 1;
	const bool _rotate = gizmoMode == 0 || gizmoMode == 2;
	const bool _scale = gizmoMode == 0 || gizmoMode == 3;

	// ---- The actors moved together: the selected roots (their children follow). A HUD widget is alone.
	std::vector<Actor*> _roots;
	if (!context.selectedWidget)
	{
		_roots = context.SelectedRoots();
		if (_roots.empty()) _roots.push_back(context.selected);
	}
	const int _pivotMode = _roots.size() > 1 ? viewportSettings.pivotMode : 0;

	// ---- Where the gizmo stands: the active actor, or the center of the selection (moved along during a drag).
	FVector2 _pivot = _target->GetPosition();
	if (_pivotMode == 1)
	{
		if (gizmoAxis >= 0) _pivot = gizmoAxis <= MoveFree ? viewport.pivotStart + (_target->GetPosition() - gizmoStartPosition) : viewport.pivotStart;
		else if (FVector2 _low, _high; Viewport::BoundsOf(_roots, _low, _high, viewport.scratch, true)) _pivot = FVector2((_low.x + _high.x) * 0.5f, (_low.y + _high.y) * 0.5f);
	}
	const ImVec2 _origin = _toScreen(_pivot);
	const bool _visible = _origin.x >= _min.x && _origin.x <= _max.x && _origin.y >= _min.y && _origin.y <= _max.y;
	if (!_visible && gizmoAxis < 0) return;

	// ---- Axes on the screen: the world axes, or the actor's own (Local).
	const float _axisAngle = gizmoAxis >= 0 ? viewport.dragAxisAngle : (viewportSettings.localSpace ? static_cast<float>(_target->GetRotation().ToRadians()) : 0.f);
	const ImVec2 _ax(std::cos(_axisAngle), std::sin(_axisAngle)), _ay(-std::sin(_axisAngle), std::cos(_axisAngle));
	const auto _along = [&](const ImVec2& _dir, const float& _length) { return ImVec2(_origin.x + _dir.x * _length, _origin.y + _dir.y * _length); };

	// ---- Sizes. In the full gizmo the ring is inside the arrows and the scale boxes are halfway on them.
	const float ARROW = editorSettings.gizmoSize;
	const float RING = gizmoMode == 2 ? ARROW : ARROW * 0.82f;
	const float SCALE_AT = gizmoMode == 3 ? ARROW : ARROW * 0.5f;
	const ImVec2 _scaleX = _along(_ax, SCALE_AT), _scaleY = _along(_ay, SCALE_AT);
	const ImVec2 _scaleAll = gizmoMode == 3 ? _origin : ImVec2(_origin.x + (_ax.x + _ay.x) * ARROW * 0.3f, _origin.y + (_ax.y + _ay.y) * ARROW * 0.3f);

	// ---- Which handle is under the mouse: the small ones first (they lie on the arrows), then the arrows, then the ring.
	int _over = -1;
	const ImVec2 _mouse = _io.MousePos;
	const bool _blocked = cameraDragging || (viewportSettings.panWithSpace && ImGui::IsKeyDown(ImGuiKey_Space)) || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
	if (gizmoAxis < 0 && viewport.pictureHovered && !_blocked && CurrentInteraction() == Viewport::Interaction::None)
	{
		const auto _near = [&](const ImVec2& _p, const float& _r) { return Length(ImVec2(_mouse.x - _p.x, _mouse.y - _p.y)) <= _r; };
		const float _distance = Length(ImVec2(_mouse.x - _origin.x, _mouse.y - _origin.y));
		if (_scale && _near(_scaleX, 9.f)) _over = ScaleX;
		else if (_scale && _near(_scaleY, 9.f)) _over = ScaleY;
		else if (_scale && _near(_scaleAll, 9.f)) _over = ScaleAll;
		else if (_move && std::fabs(_mouse.x - _origin.x) <= 9.f && std::fabs(_mouse.y - _origin.y) <= 9.f) _over = MoveFree;
		else if (_move && SegmentDistance(_mouse, _along(_ax, 12.f), _along(_ax, ARROW + 10.f)) <= 8.f) _over = MoveX;
		else if (_move && SegmentDistance(_mouse, _along(_ay, 12.f), _along(_ay, ARROW + 10.f)) <= 8.f) _over = MoveY;
		else if (_rotate && std::fabs(_distance - RING) < 7.f) _over = Ring;
	}
	if (_over >= 0) ImGui::SetMouseCursor(_over == Ring ? ImGuiMouseCursor_Hand : _over == MoveX ? ImGuiMouseCursor_ResizeEW : _over == MoveY ? ImGuiMouseCursor_ResizeNS : ImGuiMouseCursor_ResizeAll);

	// Shift does the opposite of the snap buttons: position (grid), rotation and scale each have their own.
	const bool _snapMove = editorSettings.snapToGrid != _io.KeyShift;
	const bool _snapTurn = viewportSettings.snapRotation != _io.KeyShift;
	const bool _snapScale = viewportSettings.snapScale != _io.KeyShift;
	const float _grid = static_cast<float>(std::max(editorSettings.gridSize, 1));

	// ---- Start of a drag: the state before it is the undo step.
	if (_over >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
	{
		viewport.dragDuplicated = false;
		// Alt: the selected actors are duplicated in place and the copies are dragged (one undo step: the duplicate).
		if (_io.KeyAlt && context.selected && !context.selectedWidget && _over != Ring)
		{
			const size_t _index = std::find(_roots.begin(), _roots.end(), context.selected) - _roots.begin();
			const std::vector<Actor*> _copies = DuplicateSelection(context, true);
			if (!_copies.empty())
			{
				if (_index < _copies.size()) context.AddToSelection(_copies[_index]);	// the copy of the dragged one leads
				_target = context.selected;
				_roots = context.SelectedRoots();
				viewport.dragDuplicated = true;
			}
		}
		viewport.dragLabel = _over == Ring ? "Rotate" : _over >= ScaleX ? "Scale" : "Move";
		if (!viewport.dragDuplicated) context.history.Record(context, viewport.dragLabel);
		gizmoAxis = _over;
		gizmoStartMouse = _io.MouseClickedPos[ImGuiMouseButton_Left];
		gizmoStartPosition = _target->GetPosition();
		gizmoStartRotation = _target->GetRotation().ToDegrees();
		gizmoStartScale = _target->GetScale();
		gizmoLastAngle = std::atan2(gizmoStartMouse.y - _origin.y, gizmoStartMouse.x - _origin.x);
		gizmoAccum = 0.f;
		viewport.pivotStart = _pivot;
		viewport.dragLevel = _level;
		viewport.dragAxisAngle = _axisAngle;
		viewport.lockX = viewport.lockY = Viewport::SnapLock();
		viewport.dragStart.clear();
		if (!context.selectedWidget)
			for (Actor* _actor : _roots) viewport.dragStart.push_back({ _actor, Transform(_actor->GetPosition(), _actor->GetRotation(), _actor->GetScale()) });
		if (context.selectedWidget || !Viewport::BoundsOf(_roots, viewport.dragLow, viewport.dragHigh, viewport.scratch, true))
			viewport.dragLow = viewport.dragHigh = _pivot;
		LOG(VerbosityType::VeryVerbose, "Gizmo: drag started on handle " + std::to_string(gizmoAxis));
	}

	// ---- During the drag: one move, one turn and one scale ratio, applied to every dragged actor around its pivot.
	FVector2 _moveBy;
	float _turnDegrees = 0.f;
	FVector2 _ratio(1.f, 1.f);
	std::string _snapNote;
	if (gizmoAxis >= 0 && ImGui::IsMouseDown(ImGuiMouseButton_Left))
	{
		const FVector2 _u(std::cos(viewport.dragAxisAngle), std::sin(viewport.dragAxisAngle)), _v(-_u.y, _u.x);
		const bool _worldAxes = std::fabs(viewport.dragAxisAngle) < 0.0001f;
		if (gizmoAxis <= MoveFree)
		{
			const FVector2 _delta = _toWorld(_mouse) - _toWorld(gizmoStartMouse);
			const bool _x = gizmoAxis != MoveY, _y = gizmoAxis != MoveX;
			if (gizmoAxis == MoveFree || _worldAxes)
			{
				_moveBy = gizmoAxis == MoveFree ? _delta : FVector2(_x ? _delta.x : 0.f, _y ? _delta.y : 0.f);
				if (_snapMove)
				{
					const FVector2 _at = viewport.pivotStart + _moveBy;
					if (_x) _moveBy.x = std::round(_at.x / _grid) * _grid - viewport.pivotStart.x;
					if (_y) _moveBy.y = std::round(_at.y / _grid) * _grid - viewport.pivotStart.y;
					_snapNote = "Snap " + std::to_string(static_cast<int>(_grid)) + " px";
				}
				if (!context.selectedWidget)
				{
					const FVector2 _snapped = SnapMove(_moveBy, _x, _y);
					if (_snapped.x != _moveBy.x || _snapped.y != _moveBy.y) _snapNote = "Snap: aligned";
					_moveBy = _snapped;
				}
			}
			else
			{
				// Along a turned axis: the distance on it, snapped to the grid step.
				const FVector2 _axis = gizmoAxis == MoveX ? _u : _v;
				float _distance = _delta.x * _axis.x + _delta.y * _axis.y;
				if (_snapMove) { _distance = std::round(_distance / _grid) * _grid; _snapNote = "Snap " + std::to_string(static_cast<int>(_grid)) + " px"; }
				_moveBy = FVector2(_axis.x * _distance, _axis.y * _distance);
			}
		}
		else if (gizmoAxis == Ring)
		{
			// Added up from one frame to the next, so that more than half a turn works.
			const float _angle = std::atan2(_mouse.y - _origin.y, _mouse.x - _origin.x);
			float _step = _angle - gizmoLastAngle;
			while (_step > PI) _step -= 2.f * PI;
			while (_step < -PI) _step += 2.f * PI;
			gizmoAccum += _step;
			gizmoLastAngle = _angle;
			_turnDegrees = gizmoAccum * 180.f / PI;
			if (_snapTurn)
			{
				const float _stepDegrees = std::max(viewportSettings.rotationSnap, 0.1f);
				_turnDegrees = _pivotMode == 0
					? std::round((gizmoStartRotation + _turnDegrees) / _stepDegrees) * _stepDegrees - gizmoStartRotation	// the angle itself lands on the step
					: std::round(_turnDegrees / _stepDegrees) * _stepDegrees;
				char _note[32];
				std::snprintf(_note, sizeof(_note), "Snap %g\xC2\xB0", _stepDegrees);
				_snapNote = _note;
			}
		}
		else
		{
			// A drag of SCALE_AT pixels along the box's axis doubles the scale.
			const ImVec2 _delta(_mouse.x - gizmoStartMouse.x, _mouse.y - gizmoStartMouse.y);
			const float _reach = std::max(1.f, SCALE_AT);
			const float _step = std::max(viewportSettings.scaleSnap, 0.001f);
			const auto _factor = [&](const float& _pixels)
			{
				float _f = std::max(0.01f, 1.f + _pixels / _reach);
				if (_snapScale) _f = std::max(_step, std::round(_f / _step) * _step);
				return _f;
			};
			if (gizmoAxis == ScaleX) _ratio.x = _factor(Dot(_delta, _ax));
			if (gizmoAxis == ScaleY) _ratio.y = _factor(Dot(_delta, _ay));
			if (gizmoAxis == ScaleAll) _ratio.x = _ratio.y = _factor((Dot(_delta, _ax) + Dot(_delta, _ay)) * 0.7071f);
			if (_snapScale) { char _note[32]; std::snprintf(_note, sizeof(_note), "Snap %g", _step); _snapNote = _note; }
		}

		// Apply: position around the pivot (scaled on the active actor's axes, then turned), rotation and scale.
		const float _turn = _turnDegrees * PI / 180.f;
		const float _frame = gizmoStartRotation * PI / 180.f;
		const auto _apply = [&](ITransformable* _object, const Transform& _start)
		{
			const FVector2 _pivotOf = _pivotMode == 2 ? _start.position : viewport.pivotStart;
			FVector2 _offset = Turn(_start.position - _pivotOf, -_frame);
			_offset = Turn(FVector2(_offset.x * _ratio.x, _offset.y * _ratio.y), _frame + _turn);
			FVector2 _position = _pivotOf + _moveBy + _offset;
			if (viewportSettings.pixelPerfect) _position = FVector2(std::round(_position.x), std::round(_position.y));
			_object->SetPosition(_position);
			if (gizmoAxis == Ring) _object->SetRotation(Angle(static_cast<float>(_start.rotation.ToRadians()) + _turn));
			if (gizmoAxis >= ScaleX) _object->SetScale(FVector2(_start.scale.x * _ratio.x, _start.scale.y * _ratio.y));
		};
		if (context.selectedWidget)
			_apply(context.selectedWidget, Transform(gizmoStartPosition, Angle::FromDegrees(gizmoStartRotation), gizmoStartScale));
		else
			for (const auto& [_actor, _start] : viewport.dragStart)
				if (context.IsSelected(_actor)) _apply(_actor, _start);	// a deleted actor has left the selection
	}

	// ---- Escape: everything back where it was, and no undo step.
	if (gizmoAxis >= 0 && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
	{
		if (viewport.dragDuplicated)
			context.history.Undo(context);	// the copies go away
		else
		{
			if (context.selectedWidget)
			{
				context.selectedWidget->SetPosition(gizmoStartPosition);
				context.selectedWidget->SetRotation(Angle::FromDegrees(gizmoStartRotation));
				context.selectedWidget->SetScale(gizmoStartScale);
			}
			for (const auto& [_actor, _start] : viewport.dragStart)
				if (context.IsSelected(_actor)) _actor->SetTransform(_start);
			context.history.DropLast(context, viewport.dragLabel ? viewport.dragLabel : "");
		}
		LOG(VerbosityType::Log, "Gizmo: drag canceled");
		gizmoAxis = -1;
		viewport.dragStart.clear();
		viewport.guides.clear();
		return;
	}

	// ---- End of a drag.
	if (gizmoAxis >= 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
	{
		const FVector2 _endPosition = _target->GetPosition();
		const FVector2 _endScale = _target->GetScale();
		if (gizmoAxis == Ring)
			LOG(VerbosityType::Log, "Gizmo: rotated from " + std::to_string(gizmoStartRotation) + " to " + std::to_string(static_cast<float>(_target->GetRotation().ToDegrees())) + " degrees");
		else if (gizmoAxis >= ScaleX)
			LOG(VerbosityType::Log, "Gizmo: scaled from (" + std::to_string(gizmoStartScale.x) + ", " + std::to_string(gizmoStartScale.y) + ") to (" + std::to_string(_endScale.x) + ", " + std::to_string(_endScale.y) + ")");
		else
			LOG(VerbosityType::Log, "Gizmo: moved from (" + std::to_string(gizmoStartPosition.x) + ", " + std::to_string(gizmoStartPosition.y) + ") to (" + std::to_string(_endPosition.x) + ", " + std::to_string(_endPosition.y) + ")");
		// A click on a handle that moved nothing leaves no undo step (the scene stays saved).
		if (!viewport.dragDuplicated && _endPosition == gizmoStartPosition && _endScale == gizmoStartScale
			&& static_cast<float>(_target->GetRotation().ToDegrees()) == gizmoStartRotation)
			context.history.DropLast(context, viewport.dragLabel ? viewport.dragLabel : "");
		gizmoAxis = -1;
		viewport.dragStart.clear();
	}

	// ---- Drawing. The handle under the mouse or being dragged is lighter and thicker; during a drag the others fade.
	ImDrawList* _draw = ImGui::GetWindowDrawList();
	_draw->PushClipRect(_min, _max, true);
	const auto _hot = [&](const int& _id) { return _over == _id || gizmoAxis == _id; };
	const auto _tint = [&](const int& _id, const ImU32& _base)
	{
		if (_hot(_id)) return EditorTheme::Lighten(_base);
		return gizmoAxis >= 0 ? Viewport::Fade(_base, 0.25f) : _base;
	};
	const ImU32 _black = IM_COL32(0, 0, 0, gizmoAxis >= 0 ? 60 : 200);
	const ImU32 _red = EditorTheme::GetU32(EditorTheme::Custom::GizmoX);
	const ImU32 _green = EditorTheme::GetU32(EditorTheme::Custom::GizmoY);

	if (_rotate)
	{
		const ImU32 _ring = _tint(Ring, EditorTheme::GetU32(EditorTheme::Custom::GizmoRing));
		_draw->AddCircle(_origin, RING, IM_COL32(0, 0, 0, gizmoAxis >= 0 && gizmoAxis != Ring ? 30 : 120), 72, 5.f);
		_draw->AddCircle(_origin, RING, _ring, 72, _hot(Ring) ? 3.f : 2.f);

		// Where the selection points now.
		const float _rotation = _target->GetRotation().ToRadians();
		const ImVec2 _tick(_origin.x + std::cos(_rotation) * RING, _origin.y + std::sin(_rotation) * RING);
		_draw->AddCircleFilled(_tick, 4.f, _ring);
		_draw->AddCircle(_tick, 4.f, _black);

		if (gizmoAxis == Ring)
		{
			const float _start = gizmoLastAngle - gizmoAccum;
			const float _end = _start + _turnDegrees * PI / 180.f;
			_draw->PathLineTo(_origin);
			_draw->PathArcTo(_origin, RING, _start, _end, 48);
			_draw->PathFillConvex(Viewport::Fade(EditorTheme::GetU32(EditorTheme::Custom::GizmoFree), 0.3f));
			_draw->AddLine(_origin, _mouse, Viewport::Fade(EditorTheme::GetU32(EditorTheme::Custom::GizmoFree), 0.8f), 1.5f);
		}
	}

	if (_move)
	{
		const auto _arrow = [&](const ImVec2& _dir, const int& _id, const ImU32& _base)
		{
			const ImU32 _color = _tint(_id, _base);
			const ImVec2 _end = _along(_dir, ARROW);
			const ImVec2 _side(-_dir.y, _dir.x);
			_draw->AddLine(_origin, _end, _color, _hot(_id) ? 4.f : 3.f);
			_draw->AddTriangleFilled(ImVec2(_end.x + _dir.x * 10.f, _end.y + _dir.y * 10.f),
				ImVec2(_end.x - _dir.x * 4.f + _side.x * 6.f, _end.y - _dir.y * 4.f + _side.y * 6.f),
				ImVec2(_end.x - _dir.x * 4.f - _side.x * 6.f, _end.y - _dir.y * 4.f - _side.y * 6.f), _color);
		};
		_arrow(_ax, MoveX, _red);
		_arrow(_ay, MoveY, _green);
		const ImU32 _yellow = _tint(MoveFree, EditorTheme::GetU32(EditorTheme::Custom::GizmoFree));
		const float _half = _hot(MoveFree) ? 7.f : 6.f;
		_draw->AddRectFilled(ImVec2(_origin.x - _half, _origin.y - _half), ImVec2(_origin.x + _half, _origin.y + _half), _yellow, 2.f);
		_draw->AddRect(ImVec2(_origin.x - _half, _origin.y - _half), ImVec2(_origin.x + _half, _origin.y + _half), _black, 2.f);
	}

	if (_scale)
	{
		const auto _box = [&](const ImVec2& _at, const int& _id, const ImU32& _color)
		{
			const float _half = _hot(_id) ? 6.f : 5.f;
			_draw->AddRectFilled(ImVec2(_at.x - _half, _at.y - _half), ImVec2(_at.x + _half, _at.y + _half), _color);
			_draw->AddRect(ImVec2(_at.x - _half, _at.y - _half), ImVec2(_at.x + _half, _at.y + _half), _black);
		};
		const ImU32 _redBox = _hot(ScaleX) ? EditorTheme::Lighten(_red) : _tint(ScaleX, EditorTheme::Darken(_red));
		const ImU32 _greenBox = _hot(ScaleY) ? EditorTheme::Lighten(_green) : _tint(ScaleY, EditorTheme::Darken(_green));
		const ImU32 _greyBox = _hot(ScaleAll) ? IM_COL32(255, 255, 255, 255) : _tint(ScaleAll, IM_COL32(190, 190, 200, 255));
		if (gizmoMode == 3)	// alone, the scale tool needs its own axes
		{
			_draw->AddLine(_origin, _scaleX, _redBox, 2.f);
			_draw->AddLine(_origin, _scaleY, _greenBox, 2.f);
		}
		_box(_scaleX, ScaleX, _redBox);
		_box(_scaleY, ScaleY, _greenBox);
		_box(_scaleAll, ScaleAll, _greyBox);
	}

	// Tooltip of the handle under the mouse (what it does), only before a drag.
	if (_over >= 0 && gizmoAxis < 0)
	{
		static const char* HELP[HandleCount] = { "Move on X", "Move on Y", "Move freely (Alt: duplicate)", "Rotate", "Scale X", "Scale Y", "Scale both" };
		Viewport::Label(_draw, ImVec2(_mouse.x + 16.f, _mouse.y + 14.f), HELP[_over], IM_COL32(235, 236, 240, 255), 0.85f);
	}

	// ---- What the drag does, next to the mouse: the change and the result.
	if (gizmoAxis >= 0)
	{
		std::string _text;
		char _line[128];
		if (gizmoAxis == Ring)
		{
			std::snprintf(_line, sizeof(_line), "Rotation %.1f\xC2\xB0  (%s\xC2\xB0)", static_cast<float>(_target->GetRotation().ToDegrees()), Signed(_turnDegrees, "%+.1f").c_str());
			_text = _line;
		}
		else if (gizmoAxis >= ScaleX)
		{
			const FVector2 _now = _target->GetScale();
			std::snprintf(_line, sizeof(_line), "Scale %.0f%% x %.0f%%   (%.2f, %.2f)", _ratio.x * 100.f, _ratio.y * 100.f, _now.x, _now.y);
			_text = _line;
			if (FVector2 _low, _high; context.selected && !context.selectedWidget && Viewport::BoundsOf({ context.selected }, _low, _high, viewport.scratch, false))
			{
				std::snprintf(_line, sizeof(_line), "\nSize %.0f x %.0f px", _high.x - _low.x, _high.y - _low.y);
				_text += _line;
			}
		}
		else
		{
			const FVector2 _now = _target->GetPosition();
			_text = "dX " + Signed(_moveBy.x) + " px   dY " + Signed(_moveBy.y) + " px";
			std::snprintf(_line, sizeof(_line), "\nX %.1f   Y %.1f", _now.x, _now.y);
			_text += _line;
		}
		if (!_snapNote.empty()) _text += "\n" + _snapNote;
		if (_pivotMode == 1 && gizmoAxis >= Ring) _text += "\nAround the selection center";
		if (_pivotMode == 2 && gizmoAxis >= Ring) _text += "\nEach around itself";
		_text += "\nEscape: cancel";
		Viewport::Label(_draw, ImVec2(_mouse.x + 18.f, _mouse.y + 10.f), _text.c_str());
	}
	_draw->PopClipRect();
}
