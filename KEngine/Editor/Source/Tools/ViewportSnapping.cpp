#include "EditorLayer.h"
#include "EditorTheme.h"
#include <imgui.h>
#include "GameFramework/Level.h"
#include "Actors/Actor.h"

using namespace Krampus;

namespace
{
	// The four lines of a box on one axis that snap: low edge, center, high edge, and the pivot (index 3).
	struct Lines { float at[4]; };

	Lines LinesOf(const float& _low, const float& _high, const float& _pivot)
	{
		return { { _low, (_low + _high) * 0.5f, _high, _pivot } };
	}

	bool Dragged(const Actor* _actor, const std::vector<std::pair<Actor*, Transform>>& _dragged)
	{
		for (; _actor; _actor = _actor->GetParent())	// the children of a dragged actor move with it
			for (const auto& [_moving, _start] : _dragged)
				if (_moving == _actor) return true;
		return false;
	}
}

// Object snapping and smart guides for a gizmo move, on the axes being moved. The dragged selection's edges, center and pivot meet
// those of the visible actors, the world origin and the resolution frame. Deterministic: the closest wins, the first one found on a tie.
// Hysteresis: a target is kept while it stays within 1.5 x the snap distance, so it does not flicker between two near candidates.
// Equal gaps (Figma): with no edge lock on an axis, the selection sticks where its gap to its neighbor equals the next gap.
// One pass over the visible actors of this frame (Viewport::State::items), no pass over the whole level.
FVector2 EditorLayer::SnapMove(const FVector2& _move, const bool& _axisX, const bool& _axisY)
{
	viewport.guides.clear();
	const bool _stick = viewportSettings.objectSnap, _show = viewportSettings.smartGuides;
	if ((!_stick && !_show) || viewport.dragStart.empty()) { viewport.lockX = viewport.lockY = Viewport::SnapLock(); return _move; }

	const float _threshold = viewportSettings.snapDistance / std::max(viewport.map.perUnit, 0.0001f);
	const FVector2 _low = viewport.dragLow + _move, _high = viewport.dragHigh + _move, _pivot = viewport.pivotStart + _move;
	const Lines _movingX = LinesOf(_low.x, _high.x, _pivot.x), _movingY = LinesOf(_low.y, _high.y, _pivot.y);

	struct Best { float distance = FLT_MAX; float value = 0.f; int edge = 0; float spanLow = 0.f, spanHigh = 0.f; };
	Best _bestX, _bestY;
	const auto _consider = [&](Best& _best, const Lines& _moving, const Lines& _target, const float& _spanLow, const float& _spanHigh)
	{
		for (int _m = 0; _m < 4; ++_m)
			for (int _t = 0; _t < 4; ++_t)
			{
				if ((_m == 3) != (_t == 3)) continue;	// pivots meet pivots, edges and centers meet edges and centers
				const float _distance = std::fabs(_target.at[_t] - _moving.at[_m]);
				if (_distance < _best.distance) _best = { _distance, _target.at[_t], _m, _spanLow, _spanHigh };
			}
	};

	// Targets: the world origin, the resolution frame, every visible actor that is not dragged.
	_consider(_bestX, _movingX, LinesOf(0.f, 0.f, 0.f), -1e9f, 1e9f);
	_consider(_bestY, _movingY, LinesOf(0.f, 0.f, 0.f), -1e9f, 1e9f);
	if (viewport.frameShown)
	{
		_consider(_bestX, _movingX, LinesOf(viewport.frameLow.x, viewport.frameHigh.x, (viewport.frameLow.x + viewport.frameHigh.x) * 0.5f), viewport.frameLow.y, viewport.frameHigh.y);
		_consider(_bestY, _movingY, LinesOf(viewport.frameLow.y, viewport.frameHigh.y, (viewport.frameLow.y + viewport.frameHigh.y) * 0.5f), viewport.frameLow.x, viewport.frameHigh.x);
	}
	// Neighbors for the equal gaps: the nearest boxes left / right (overlapping in Y) and above / below (overlapping in X).
	const Viewport::Item* _left = nullptr; const Viewport::Item* _right = nullptr; const Viewport::Item* _up = nullptr; const Viewport::Item* _down = nullptr;
	for (const Viewport::Item& _item : viewport.items)
	{
		if (Dragged(_item.actor, viewport.dragStart)) continue;
		const FVector2 _p = _item.actor->GetPosition();
		_consider(_bestX, _movingX, LinesOf(_item.low.x, _item.high.x, _p.x), _item.low.y, _item.high.y);
		_consider(_bestY, _movingY, LinesOf(_item.low.y, _item.high.y, _p.y), _item.low.x, _item.high.x);
		if (!_item.shaped) continue;
		if (_item.high.y > _low.y && _item.low.y < _high.y)
		{
			if (_item.high.x <= _low.x + _threshold && (!_left || _item.high.x > _left->high.x)) _left = &_item;
			if (_item.low.x >= _high.x - _threshold && (!_right || _item.low.x < _right->low.x)) _right = &_item;
		}
		if (_item.high.x > _low.x && _item.low.x < _high.x)
		{
			if (_item.high.y <= _low.y + _threshold && (!_up || _item.high.y > _up->high.y)) _up = &_item;
			if (_item.low.y >= _high.y - _threshold && (!_down || _item.low.y < _down->low.y)) _down = &_item;
		}
	}

	const auto _decide = [&](Viewport::SnapLock& _lock, const Best& _best, const Lines& _moving)
	{
		if (_lock.active && std::fabs(_moving.at[_lock.edge] - _lock.value) < _threshold * 1.5f) return;	// kept: hysteresis
		_lock = Viewport::SnapLock();
		if (_best.distance < _threshold) _lock = { true, _best.value, _best.edge, _best.spanLow, _best.spanHigh };
	};
	if (_axisX) _decide(viewport.lockX, _bestX, _movingX); else viewport.lockX = Viewport::SnapLock();
	if (_axisY) _decide(viewport.lockY, _bestY, _movingY); else viewport.lockY = Viewport::SnapLock();

	// Shown (guides) when aligned within half a screen pixel even when not sticking.
	FVector2 _result = _move;
	const float _half = 0.5f / std::max(viewport.map.perUnit, 0.0001f);
	const bool _alignedX = viewport.lockX.active && (_stick || std::fabs(_movingX.at[viewport.lockX.edge] - viewport.lockX.value) < _half);
	const bool _alignedY = viewport.lockY.active && (_stick || std::fabs(_movingY.at[viewport.lockY.edge] - viewport.lockY.value) < _half);
	if (_stick && viewport.lockX.active) _result.x += viewport.lockX.value - _movingX.at[viewport.lockX.edge];
	if (_stick && viewport.lockY.active) _result.y += viewport.lockY.value - _movingY.at[viewport.lockY.edge];

	// Equal gaps, on an axis with no edge lock.
	struct Gap { bool found = false; float shift = 0.f; float a1, a2, b1, b2, across; };
	const auto _equalGap = [&](const Viewport::Item* _near, const bool& _before, const bool& _horizontal) -> Gap
	{
		Gap _gap;
		if (!_near) return _gap;
		// The neighbor of the neighbor, on the same side.
		const Viewport::Item* _far = nullptr;
		for (const Viewport::Item& _item : viewport.items)
		{
			if (&_item == _near || !_item.shaped || Dragged(_item.actor, viewport.dragStart)) continue;
			const bool _overlap = _horizontal ? (_item.high.y > _near->low.y && _item.low.y < _near->high.y) : (_item.high.x > _near->low.x && _item.low.x < _near->high.x);
			if (!_overlap) continue;
			const float _itemEnd = _horizontal ? (_before ? _item.high.x : _item.low.x) : (_before ? _item.high.y : _item.low.y);
			const float _nearStart = _horizontal ? (_before ? _near->low.x : _near->high.x) : (_before ? _near->low.y : _near->high.y);
			if (_before ? _itemEnd > _nearStart : _itemEnd < _nearStart) continue;
			const float _farEnd = !_far ? 0.f : _horizontal ? (_before ? _far->high.x : _far->low.x) : (_before ? _far->high.y : _far->low.y);
			if (!_far || (_before ? _itemEnd > _farEnd : _itemEnd < _farEnd)) _far = &_item;
		}
		if (!_far) return _gap;
		const float _farEnd = _horizontal ? (_before ? _far->high.x : _far->low.x) : (_before ? _far->high.y : _far->low.y);
		const float _nearStart = _horizontal ? (_before ? _near->low.x : _near->high.x) : (_before ? _near->low.y : _near->high.y);
		const float _nearEnd = _horizontal ? (_before ? _near->high.x : _near->low.x) : (_before ? _near->high.y : _near->low.y);
		const float _wanted = std::fabs(_nearStart - _farEnd);
		const float _movingStart = _horizontal ? (_before ? _low.x : _high.x) : (_before ? _low.y : _high.y);
		const float _now = std::fabs(_movingStart - _nearEnd);
		if (std::fabs(_now - _wanted) >= _threshold) return _gap;
		_gap.found = true;
		_gap.shift = (_before ? 1.f : -1.f) * (_wanted - _now);
		_gap.a1 = _farEnd; _gap.a2 = _nearStart; _gap.b1 = _nearEnd; _gap.b2 = _nearEnd + (_before ? _wanted : -_wanted);
		_gap.across = _horizontal ? (_low.y + _high.y) * 0.5f : (_low.x + _high.x) * 0.5f;
		return _gap;
	};
	const ImU32 _color = EditorTheme::GetU32(EditorTheme::Custom::Guide);
	const auto _addGap = [&](const Gap& _gap, const bool& _horizontal)
	{
		for (int _i = 0; _i < 2; ++_i)
		{
			const float _from = _i == 0 ? _gap.a1 : _gap.b1, _to = _i == 0 ? _gap.a2 : _gap.b2;
			Viewport::Guide _guide;
			_guide.gap = true;
			_guide.a = viewport.map.ToScreen(_horizontal ? FVector2(_from, _gap.across) : FVector2(_gap.across, _from));
			_guide.b = viewport.map.ToScreen(_horizontal ? FVector2(_to, _gap.across) : FVector2(_gap.across, _to));
			std::snprintf(_guide.label, sizeof(_guide.label), "%.0f", std::fabs(_to - _from));
			viewport.guides.push_back(_guide);
		}
	};
	if (_axisX && !viewport.lockX.active)
	{
		Gap _gap = _equalGap(_left, true, true);
		if (!_gap.found) _gap = _equalGap(_right, false, true);
		if (_gap.found) { if (_stick) _result.x += _gap.shift; if (_show) _addGap(_gap, true); }
	}
	if (_axisY && !viewport.lockY.active)
	{
		Gap _gap = _equalGap(_up, true, false);
		if (!_gap.found) _gap = _equalGap(_down, false, false);
		if (_gap.found) { if (_stick) _result.y += _gap.shift; if (_show) _addGap(_gap, false); }
	}

	// Alignment guides: a line through the shared coordinate, over both boxes, with the gap between them.
	if (_show)
	{
		const FVector2 _newLow = viewport.dragLow + _result, _newHigh = viewport.dragHigh + _result;
		const auto _line = [&](const Viewport::SnapLock& _lock, const bool& _vertical)
		{
			const float _spanLow = std::max(-1e7f, std::min(_lock.spanLow, _vertical ? _newLow.y : _newLow.x));
			const float _spanHigh = std::min(1e7f, std::max(_lock.spanHigh, _vertical ? _newHigh.y : _newHigh.x));
			Viewport::Guide _guide;
			_guide.a = viewport.map.ToScreen(_vertical ? FVector2(_lock.value, _spanLow) : FVector2(_spanLow, _lock.value));
			_guide.b = viewport.map.ToScreen(_vertical ? FVector2(_lock.value, _spanHigh) : FVector2(_spanHigh, _lock.value));
			const float _gap = _vertical
				? std::max(_lock.spanLow - _newHigh.y, _newLow.y - _lock.spanHigh)
				: std::max(_lock.spanLow - _newHigh.x, _newLow.x - _lock.spanHigh);
			if (_gap > 0.5f && _gap < 1e6f) std::snprintf(_guide.label, sizeof(_guide.label), "%.0f", _gap);
			viewport.guides.push_back(_guide);
		};
		if (_alignedX) _line(viewport.lockX, true);
		if (_alignedY) _line(viewport.lockY, false);
	}
	return _result;
}

// The guides of this frame, constant width on the screen, fading in quickly (60 to 100 ms) when they appear.
void EditorLayer::DrawSnapGuides()
{
	const float _dt = ImGui::GetIO().DeltaTime;
	if (gizmoAxis < 0) viewport.guides.clear();
	viewport.guideFade = Viewport::Approach(viewport.guideFade, viewport.guides.empty() ? 0.f : 1.f, viewportSettings.animations ? 0.08f : 0.f, _dt);
	if (viewport.guides.empty() || context.playing) return;

	ImDrawList* _draw = ImGui::GetWindowDrawList();
	_draw->PushClipRect(viewport.map.min, viewport.map.max, true);
	const ImU32 _color = Viewport::Fade(EditorTheme::GetU32(EditorTheme::Custom::Guide), Viewport::EaseOut(viewport.guideFade));
	for (const Viewport::Guide& _guide : viewport.guides)
	{
		_draw->AddLine(_guide.a, _guide.b, _color, 1.f);
		if (_guide.gap)
		{
			// End ticks across the gap.
			const ImVec2 _d(_guide.b.x - _guide.a.x, _guide.b.y - _guide.a.y);
			const float _length = std::max(std::sqrt(_d.x * _d.x + _d.y * _d.y), 0.001f);
			const ImVec2 _n(-_d.y / _length * 5.f, _d.x / _length * 5.f);
			_draw->AddLine(ImVec2(_guide.a.x - _n.x, _guide.a.y - _n.y), ImVec2(_guide.a.x + _n.x, _guide.a.y + _n.y), _color, 1.f);
			_draw->AddLine(ImVec2(_guide.b.x - _n.x, _guide.b.y - _n.y), ImVec2(_guide.b.x + _n.x, _guide.b.y + _n.y), _color, 1.f);
		}
		else
		{
			_draw->AddCircleFilled(_guide.a, 2.5f, _color);
			_draw->AddCircleFilled(_guide.b, 2.5f, _color);
		}
		if (_guide.label[0])
		{
			const ImVec2 _middle((_guide.a.x + _guide.b.x) * 0.5f, (_guide.a.y + _guide.b.y) * 0.5f);
			const ImVec2 _size = ImGui::CalcTextSize(_guide.label);
			const ImVec2 _at(_middle.x - _size.x * 0.5f, _middle.y - _size.y * 0.5f);
			_draw->AddRectFilled(ImVec2(_at.x - 3.f, _at.y - 1.f), ImVec2(_at.x + _size.x + 3.f, _at.y + _size.y + 1.f), _color, 3.f);
			_draw->AddText(_at, IM_COL32(255, 255, 255, 255), _guide.label);
		}
	}
	_draw->PopClipRect();
}

// Hold Alt with actors selected: the gaps from the selection to the actor under the mouse (or to its edges when one holds the
// other), else to the world origin, and the size of the selection. In world units (pixels at 100 %).
void EditorLayer::DrawDistances()
{
	if (context.playing || !viewportSettings.showDistances || !ImGui::GetIO().KeyAlt || !viewport.pictureHovered) return;
	if (CurrentInteraction() != Viewport::Interaction::None || context.selectedWidget || context.selection.empty()) return;
	FVector2 _aLow, _aHigh;
	if (!Viewport::BoundsOf(context.SelectedRoots(), _aLow, _aHigh, viewport.scratch, true)) return;

	ImDrawList* _draw = ImGui::GetWindowDrawList();
	_draw->PushClipRect(viewport.map.min, viewport.map.max, true);
	const ImU32 _color = EditorTheme::GetU32(EditorTheme::Custom::Guide);
	const auto _measure = [&](const FVector2& _from, const FVector2& _to)
	{
		const float _length = std::sqrt((_to.x - _from.x) * (_to.x - _from.x) + (_to.y - _from.y) * (_to.y - _from.y));
		if (_length < 0.5f) return;
		const ImVec2 _a = viewport.map.ToScreen(_from), _b = viewport.map.ToScreen(_to);
		_draw->AddLine(_a, _b, _color, 1.f);
		_draw->AddCircleFilled(_a, 2.5f, _color);
		_draw->AddCircleFilled(_b, 2.5f, _color);
		char _text[24];
		std::snprintf(_text, sizeof(_text), "%.0f", _length);
		const ImVec2 _size = ImGui::CalcTextSize(_text);
		const ImVec2 _at((_a.x + _b.x - _size.x) * 0.5f, (_a.y + _b.y - _size.y) * 0.5f);
		_draw->AddRectFilled(ImVec2(_at.x - 3.f, _at.y - 1.f), ImVec2(_at.x + _size.x + 3.f, _at.y + _size.y + 1.f), _color, 3.f);
		_draw->AddText(_at, IM_COL32(255, 255, 255, 255), _text);
	};

	// The selection's box and size.
	_draw->AddRect(viewport.map.ToScreen(_aLow), viewport.map.ToScreen(_aHigh), Viewport::Fade(_color, 0.6f));
	char _sizeText[48];
	std::snprintf(_sizeText, sizeof(_sizeText), "%.0f x %.0f", _aHigh.x - _aLow.x, _aHigh.y - _aLow.y);
	const ImVec2 _below = viewport.map.ToScreen(FVector2((_aLow.x + _aHigh.x) * 0.5f, _aHigh.y));
	Viewport::Label(_draw, ImVec2(_below.x - ImGui::CalcTextSize(_sizeText).x * 0.5f, _below.y + 6.f), _sizeText, IM_COL32(255, 255, 255, 255));

	Actor* _other = viewport.hovered;
	FVector2 _bLow, _bHigh;
	if (_other && !context.IsSelected(_other) && Viewport::BoundsOf({ _other }, _bLow, _bHigh, viewport.scratch, false))
	{
		_draw->AddRect(viewport.map.ToScreen(_bLow), viewport.map.ToScreen(_bHigh), Viewport::Fade(_color, 0.6f));
		const float _midY = (std::max(_aLow.y, _bLow.y) + std::min(_aHigh.y, _bHigh.y)) * 0.5f;
		const float _midX = (std::max(_aLow.x, _bLow.x) + std::min(_aHigh.x, _bHigh.x)) * 0.5f;
		const bool _inside = _aLow.x >= _bLow.x && _aHigh.x <= _bHigh.x && _aLow.y >= _bLow.y && _aHigh.y <= _bHigh.y;
		if (_inside)
		{
			// Held by the other: the four margins.
			const float _cx = (_aLow.x + _aHigh.x) * 0.5f, _cy = (_aLow.y + _aHigh.y) * 0.5f;
			_measure(FVector2(_bLow.x, _cy), FVector2(_aLow.x, _cy));
			_measure(FVector2(_aHigh.x, _cy), FVector2(_bHigh.x, _cy));
			_measure(FVector2(_cx, _bLow.y), FVector2(_cx, _aLow.y));
			_measure(FVector2(_cx, _aHigh.y), FVector2(_cx, _bHigh.y));
		}
		else
		{
			const float _y = _aHigh.y > _bLow.y && _aLow.y < _bHigh.y ? _midY : (_aLow.y + _aHigh.y) * 0.5f;
			const float _x = _aHigh.x > _bLow.x && _aLow.x < _bHigh.x ? _midX : (_aLow.x + _aHigh.x) * 0.5f;
			if (_bLow.x >= _aHigh.x) _measure(FVector2(_aHigh.x, _y), FVector2(_bLow.x, _y));
			if (_bHigh.x <= _aLow.x) _measure(FVector2(_bHigh.x, _y), FVector2(_aLow.x, _y));
			if (_bLow.y >= _aHigh.y) _measure(FVector2(_x, _aHigh.y), FVector2(_x, _bLow.y));
			if (_bHigh.y <= _aLow.y) _measure(FVector2(_x, _bHigh.y), FVector2(_x, _aLow.y));
		}
		// Pivot to pivot.
		const FVector2 _pa = context.selected ? context.selected->GetPosition() : _aLow;
		const FVector2 _pb = _other->GetPosition();
		_draw->AddLine(viewport.map.ToScreen(_pa), viewport.map.ToScreen(_pb), Viewport::Fade(_color, 0.35f), 1.f);
		char _pivots[64];
		std::snprintf(_pivots, sizeof(_pivots), "Pivots: dX %.0f  dY %.0f", _pb.x - _pa.x, _pb.y - _pa.y);
		const ImVec2 _mouse = ImGui::GetIO().MousePos;
		Viewport::Label(_draw, ImVec2(_mouse.x + 14.f, _mouse.y + 36.f), _pivots, IM_COL32(255, 255, 255, 255));
	}
	else if (context.selected)
	{
		// Nothing under the mouse: from the world origin.
		const FVector2 _p = context.selected->GetPosition();
		_measure(FVector2(0.f, _p.y), _p);
		_measure(FVector2(_p.x, 0.f), _p);
	}
	_draw->PopClipRect();
}

// A point for the measuring tool and the placement: an edge, corner, center or pivot of a visible actor within the snap distance
// (object snapping on), else the grid (snap on), else a whole pixel in Pixel Perfect.
FVector2 EditorLayer::SnapPoint(const FVector2& _world) const
{
	if (viewportSettings.objectSnap)
	{
		const float _threshold = viewportSettings.snapDistance / std::max(viewport.map.perUnit, 0.0001f);
		float _best = _threshold * _threshold;
		FVector2 _found = _world;
		bool _any = false;
		for (const Viewport::Item& _item : viewport.items)
		{
			const FVector2 _c((_item.low.x + _item.high.x) * 0.5f, (_item.low.y + _item.high.y) * 0.5f);
			const FVector2 _points[10] = { _item.low, _item.high, FVector2(_item.low.x, _item.high.y), FVector2(_item.high.x, _item.low.y), _c,
				FVector2(_c.x, _item.low.y), FVector2(_c.x, _item.high.y), FVector2(_item.low.x, _c.y), FVector2(_item.high.x, _c.y), _item.actor->GetPosition() };
			for (const FVector2& _p : _points)
			{
				const float _d = (_p.x - _world.x) * (_p.x - _world.x) + (_p.y - _world.y) * (_p.y - _world.y);
				if (_d < _best) { _best = _d; _found = _p; _any = true; }
			}
		}
		if (_any) return _found;
	}
	if (editorSettings.snapToGrid != ImGui::GetIO().KeyShift)
	{
		const float _grid = static_cast<float>(std::max(editorSettings.gridSize, 1));
		return FVector2(std::round(_world.x / _grid) * _grid, std::round(_world.y / _grid) * _grid);
	}
	if (viewportSettings.pixelPerfect) return FVector2(std::round(_world.x), std::round(_world.y));
	return _world;
}
