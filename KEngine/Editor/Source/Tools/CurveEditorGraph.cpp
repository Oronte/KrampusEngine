#include "CurveEditorInternal.h"
#include "EditorTheme.h"
#include "Curves/CurveAssets.h"

using namespace Krampus;
using namespace Krampus::CurveEditor;

// Curve Editor: the graph. Time goes right, values go up. The strip at the top holds the time labels and the time cursor.
//
//   Click a key: select (Ctrl: toggle, Shift: add)      Drag keys: move them (Shift: on one axis only)      Drag on empty: box select
//   Double click: add a key (on the curve when the mouse is near it)      Drag a tangent handle: shape the curve
//   Wheel: zoom (Ctrl: time only, Alt: values only)     Right / middle drag: move the view      Right click: menu
//   Click or drag in the top strip: move the time cursor
//   Vector / LinearColor: the other channels are drawn fainter; clicking one of their keys edits that channel.

namespace
{
	constexpr float RULER			= 22.f;		// height of the time strip
	constexpr float KEY_RADIUS		= 5.f;
	constexpr float PICK			= 8.f;		// pixels around a key or a handle that still catch the mouse
	constexpr float HANDLE_LENGTH	= 55.f;

	ImU32 Faded(const ImU32 _color, const float _alpha)
	{
		ImVec4 _value = ImGui::ColorConvertU32ToFloat4(_color);
		_value.w *= _alpha;
		return ImGui::ColorConvertFloat4ToU32(_value);
	}

	// Enough decimals to tell two grid lines apart.
	std::string Label(const float _value, const float _step)
	{
		const int _decimals = std::clamp(static_cast<int>(-std::floor(std::log10(_step))), 0, 6);
		char _text[32];
		std::snprintf(_text, sizeof(_text), "%.*f", _decimals, std::abs(_value) < _step * 1e-3f ? 0.f : _value);
		return _text;
	}

	float Length(const ImVec2& _a, const ImVec2& _b)
	{
		return std::hypot(_a.x - _b.x, _a.y - _b.y);
	}

	// The screen of the graph: where a time / value is drawn, and back.
	struct Mapping
	{
		ImVec2	min, max;		// the plot (under the time strip)
		float	timeMin, timeMax, valueMin, valueMax;

		float PixelsPerTime() const		{ return (max.x - min.x) / (timeMax - timeMin); }
		float PixelsPerValue() const	{ return (max.y - min.y) / (valueMax - valueMin); }
		float X(const float _time) const	{ return min.x + (_time - timeMin) * PixelsPerTime(); }
		float Y(const float _value) const	{ return max.y - (_value - valueMin) * PixelsPerValue(); }
		ImVec2 At(const CurveKey& _key) const { return ImVec2(X(_key.time), Y(_key.value)); }
		float Time(const float _x) const	{ return timeMin + (_x - min.x) / PixelsPerTime(); }
		float Value(const float _y) const	{ return valueMin + (max.y - _y) / PixelsPerValue(); }

		// Where the handle of a slope is drawn: HANDLE_LENGTH pixels from the key, after it (leave) or before it (arrive).
		ImVec2 Handle(const CurveKey& _key, const float _slope, const float _side) const
		{
			const float _dx = PixelsPerTime(), _dy = -_slope * PixelsPerValue();
			const float _length = std::max(std::hypot(_dx, _dy), 1e-6f);
			const ImVec2 _at = At(_key);
			return ImVec2(_at.x + _side * _dx / _length * HANDLE_LENGTH, _at.y + _side * _dy / _length * HANDLE_LENGTH);
		}

		// The slope a handle dragged to _mouse gives (it cannot go past the vertical).
		float Slope(const CurveKey& _key, const ImVec2& _mouse, const float _side) const
		{
			const ImVec2 _at = At(_key);
			const float _dx = std::max((_mouse.x - _at.x) * _side, 1.f) / PixelsPerTime();
			const float _dy = -(_mouse.y - _at.y) * _side / PixelsPerValue();
			return _dy / _dx;
		}
	};

	// Which tangents of key _i shape the curve: the arrive one when the segment before it is cubic (or for the first key),
	// the leave one when its own segment is cubic.
	bool HasArrive(const RichCurve& _curve, const size_t _i) { return _i == 0 ? _curve.keys[0].interp == CurveInterp::Cubic : _curve.keys[_i - 1].interp == CurveInterp::Cubic; }
	bool HasLeave(const RichCurve& _curve, const size_t _i) { return _curve.keys[_i].interp == CurveInterp::Cubic; }

	bool ShowsHandles(const State& _state, const size_t _i)
	{
		return _state.showAllTangents || IsSelected(static_cast<int>(_i));
	}

	void DrawGrid(ImDrawList* _draw, const Mapping& _map, const ImVec2& _top)
	{
		const ImU32 _minor = ImGui::GetColorU32(ImGuiCol_Border, 0.3f), _major = ImGui::GetColorU32(ImGuiCol_Border, 0.9f);
		const ImU32 _text = ImGui::GetColorU32(ImGuiCol_TextDisabled);

		const float _timeStep = GridStep(_map.timeMax - _map.timeMin, _map.max.x - _map.min.x);
		const float _timeFirst = std::floor(_map.timeMin / (_timeStep / 5.f)) * (_timeStep / 5.f);
		for (int _i = 0; _i < 400; ++_i)
		{
			const float _time = _timeFirst + _i * _timeStep / 5.f;
			if (_time > _map.timeMax) break;
			const float _x = _map.X(_time);
			const bool _labelled = std::abs(std::remainder(_time, _timeStep)) < _timeStep * 1e-3f;
			_draw->AddLine(ImVec2(_x, _map.min.y), ImVec2(_x, _map.max.y), _labelled ? _major : _minor);
			if (_labelled)
			{
				_draw->AddLine(ImVec2(_x, _top.y + RULER - 6.f), ImVec2(_x, _top.y + RULER), _text);
				_draw->AddText(ImVec2(_x + 3.f, _top.y + 3.f), _text, Label(_time, _timeStep).c_str());
			}
		}

		const float _valueStep = GridStep(_map.valueMax - _map.valueMin, _map.max.y - _map.min.y);
		const float _valueFirst = std::floor(_map.valueMin / (_valueStep / 5.f)) * (_valueStep / 5.f);
		for (int _i = 0; _i < 400; ++_i)
		{
			const float _value = _valueFirst + _i * _valueStep / 5.f;
			if (_value > _map.valueMax) break;
			const float _y = _map.Y(_value);
			const bool _labelled = std::abs(std::remainder(_value, _valueStep)) < _valueStep * 1e-3f;
			_draw->AddLine(ImVec2(_map.min.x, _y), ImVec2(_map.max.x, _y), _labelled ? _major : _minor);
			if (_labelled) _draw->AddText(ImVec2(_map.min.x + 4.f, _y - ImGui::GetTextLineHeight() - 1.f), _text, Label(_value, _valueStep).c_str());
		}

		// The axes: time 0 and value 0.
		if (_map.timeMin < 0.f && _map.timeMax > 0.f)
			_draw->AddLine(ImVec2(_map.X(0.f), _map.min.y), ImVec2(_map.X(0.f), _map.max.y), Faded(EditorTheme::GetU32(EditorTheme::Custom::GizmoY), 0.6f), 1.5f);
		if (_map.valueMin < 0.f && _map.valueMax > 0.f)
			_draw->AddLine(ImVec2(_map.min.x, _map.Y(0.f)), ImVec2(_map.max.x, _map.Y(0.f)), Faded(EditorTheme::GetU32(EditorTheme::Custom::GizmoX), 0.6f), 1.5f);
	}

	// _strong: the channel being edited (thicker); the others are fainter.
	void DrawCurve(ImDrawList* _draw, const Mapping& _map, const State& _state, const RichCurve& _curve, const ImU32 _color, const bool _strong)
	{

		// One sample every 2 pixels, plus both sides of every key: steps (Constant) are drawn straight up.
		std::vector<float> _times;
		for (float _x = _map.min.x; _x <= _map.max.x + 2.f; _x += 2.f) _times.push_back(_map.Time(_x));
		for (const CurveKey& _key : _curve.keys)
			if (_key.time > _map.timeMin && _key.time < _map.timeMax)
			{
				_times.push_back(std::nextafter(_key.time, -std::numeric_limits<float>::infinity()));
				_times.push_back(_key.time);
			}
		std::sort(_times.begin(), _times.end());

		float _first = 0.f, _last = 0.f;
		const bool _hasKeys = _curve.GetTimeRange(_first, _last);
		// Three parts: before the first key, between the keys, after the last one (extrapolated: fainter).
		std::vector<ImVec2> _parts[3];
		for (const float _time : _times)
		{
			const int _part = !_hasKeys ? 1 : _time < _first ? 0 : _time > _last ? 2 : 1;
			if (_part != 1 && !_state.showExtrapolation) continue;
			_parts[_part].emplace_back(_map.X(_time), _map.Y(_curve.Eval(_time)));
		}
		// The parts touch at the first and last keys.
		if (_hasKeys && !_parts[1].empty() && !_parts[0].empty()) _parts[0].push_back(_parts[1].front());
		if (_hasKeys && !_parts[1].empty() && !_parts[2].empty()) _parts[2].insert(_parts[2].begin(), _parts[1].back());
		for (int _i = 0; _i < 3; ++_i)
			if (_parts[_i].size() >= 2)
				_draw->AddPolyline(_parts[_i].data(), static_cast<int>(_parts[_i].size()), Faded(_color, (_i == 1 ? 1.f : 0.35f) * (_strong ? 1.f : 0.45f)),
					ImDrawFlags_None, _i == 1 && _strong ? 2.f : 1.5f);
	}
}

void CurveEditor::DrawGraph()
{
	State& _state = Get();
	RichCurve& _curve = _state.edit;
	std::vector<CurveKey>& _keys = _curve.keys;

	const ImVec2 _size = ImGui::GetContentRegionAvail();
	if (_size.x < 80.f || _size.y < 80.f) return;
	const ImVec2 _top = ImGui::GetCursorScreenPos();
	const ImVec2 _bottom(_top.x + _size.x, _top.y + _size.y);
	ImGui::InvisibleButton("CurveGraph", _size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
	const bool _hovered = ImGui::IsItemHovered();
	ImGuiIO& _io = ImGui::GetIO();
	ImDrawList* _draw = ImGui::GetWindowDrawList();

	_state.graphSize = ImVec2(_size.x, _size.y - RULER);
	if (_state.frameNext)
	{
		Frame();
		_state.frameNext = false;
	}
	const Mapping _map{ ImVec2(_top.x, _top.y + RULER), _bottom, _state.timeMin, _state.timeMax, _state.valueMin, _state.valueMax };
	const ImVec2 _mouse = _io.MousePos;
	const bool _inRuler = _mouse.y < _map.min.y;
	_state.graphHovered = _hovered;
	_state.mouseTime = _map.Time(_mouse.x);

	_draw->PushClipRect(_top, _bottom, true);
	_draw->AddRectFilled(_top, _bottom, ImGui::GetColorU32(ImGuiCol_FrameBg));
	_draw->AddRectFilled(_top, ImVec2(_bottom.x, _map.min.y), ImGui::GetColorU32(ImGuiCol_MenuBarBg));
	DrawGrid(_draw, _map, _top);
	const CurveType _type = _state.asset.type;
	const int _channels = static_cast<int>(_state.asset.channels.size());
	for (int _c = 0; _c < _channels; ++_c)
		if (_c != _state.channel && IsVisible(_c)) DrawCurve(_draw, _map, _state, Channel(_c), ChannelColor(_type, _c), false);
	DrawCurve(_draw, _map, _state, _curve, ChannelColor(_type, _state.channel), true);

	// ---- What is under the mouse: a tangent handle first (they sit over the keys' neighbours), then a key.
	int _hoverKey = -1, _hoverHandle = -1, _otherChannel = -1, _otherKey = -1;
	Drag _hoverHandleSide = Drag::None;
	if (_hovered && _state.drag == Drag::None && !_inRuler)
	{
		float _best = PICK;
		for (size_t _i = 0; _i < _keys.size(); ++_i)
		{
			if (!ShowsHandles(_state, _i)) continue;
			if (HasArrive(_curve, _i) && Length(_map.Handle(_keys[_i], _keys[_i].arriveTangent, -1.f), _mouse) < _best)
			{
				_best = Length(_map.Handle(_keys[_i], _keys[_i].arriveTangent, -1.f), _mouse);
				_hoverHandle = static_cast<int>(_i);
				_hoverHandleSide = Drag::Arrive;
			}
			if (HasLeave(_curve, _i) && Length(_map.Handle(_keys[_i], _keys[_i].leaveTangent, 1.f), _mouse) < _best)
			{
				_best = Length(_map.Handle(_keys[_i], _keys[_i].leaveTangent, 1.f), _mouse);
				_hoverHandle = static_cast<int>(_i);
				_hoverHandleSide = Drag::Leave;
			}
		}
		_best = PICK;
		for (size_t _i = 0; _i < _keys.size(); ++_i)
			if (Length(_map.At(_keys[_i]), _mouse) < _best)
			{
				_best = Length(_map.At(_keys[_i]), _mouse);
				_hoverKey = static_cast<int>(_i);
			}
		if (_hoverKey >= 0) _hoverHandle = -1;	// a key wins over a handle on it

		// A key of another channel shown: a click edits that channel.
		for (int _c = 0; _c < _channels && _hoverKey < 0 && _hoverHandle < 0; ++_c)
		{
			if (_c == _state.channel || !IsVisible(_c)) continue;
			const std::vector<CurveKey>& _others = Channel(_c).keys;
			for (size_t _i = 0; _i < _others.size(); ++_i)
				if (Length(_map.At(_others[_i]), _mouse) < _best)
				{
					_best = Length(_map.At(_others[_i]), _mouse);
					_otherChannel = _c;
					_otherKey = static_cast<int>(_i);
				}
		}
	}

	// ---- Mouse: start of a click.
	if (_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
	{
		if (_otherChannel >= 0)
		{
			SetChannel(_otherChannel);
			_hoverKey = _otherKey;
			_otherChannel = -1;
		}
		_state.dragStart = _mouse;
		_state.dragUndoPushed = false;
		if (_inRuler)
		{
			_state.drag = Drag::Scrub;
		}
		else if (_hoverHandle >= 0)
		{
			_state.drag = _hoverHandleSide;
			_state.dragKey = _hoverHandle;
		}
		else if (_hoverKey >= 0)
		{
			if (_io.KeyCtrl) _state.selected[_hoverKey] = !_state.selected[_hoverKey];
			else if (_io.KeyShift) _state.selected[_hoverKey] = 1;
			else if (!IsSelected(_hoverKey)) SelectOnly(_hoverKey);
			if (IsSelected(_hoverKey))
			{
				_state.drag = Drag::Keys;
				_state.dragKey = _hoverKey;
				_state.dragOrigin = _curve;
				_state.dragOriginSelected = _state.selected;
			}
		}
		else
		{
			_state.drag = Drag::Box;
			_state.dragOriginSelected = _state.selected;
		}
	}

	// ---- Mouse: while it is held.
	const bool _leftDown = ImGui::IsMouseDown(ImGuiMouseButton_Left);
	const bool _moved = Length(_mouse, _state.dragStart) > 3.f;
	// One undo step for a whole drag, taken when it starts moving (a click alone changes nothing).
	if (_moved && !_state.dragUndoPushed && (_state.drag == Drag::Keys || _state.drag == Drag::Arrive || _state.drag == Drag::Leave))
	{
		PushUndo();
		_state.dragUndoPushed = true;
	}
	switch (_state.drag)
	{
	case Drag::Scrub:
		_state.scrubTime = SnapTime(_map.Time(_mouse.x));
		break;
	case Drag::Arrive:
	case Drag::Leave:
		if (_moved && _state.dragKey < static_cast<int>(_keys.size()))
		{
			CurveKey& _key = _keys[_state.dragKey];
			const bool _leaving = _state.drag == Drag::Leave;
			const float _slope = _map.Slope(_key, _mouse, _leaving ? 1.f : -1.f);
			if (_key.tangentMode == CurveTangentMode::Auto) _key.tangentMode = CurveTangentMode::User;
			if (_key.tangentMode == CurveTangentMode::User) _key.arriveTangent = _key.leaveTangent = _slope;
			else (_leaving ? _key.leaveTangent : _key.arriveTangent) = _slope;
			_state.dirty = true;
		}
		break;
	case Drag::Keys:
		if (_moved && _state.dragKey < static_cast<int>(_state.dragOrigin.keys.size()))
		{
			// The grabbed key goes where the mouse is (snapped); the other selected keys move as much.
			const CurveKey& _grabbed = _state.dragOrigin.keys[_state.dragKey];
			float _time = _grabbed.time + (_mouse.x - _state.dragStart.x) / _map.PixelsPerTime();
			float _value = _grabbed.value - (_mouse.y - _state.dragStart.y) / _map.PixelsPerValue();
			if (_io.KeyShift)
			{
				if (std::abs(_mouse.x - _state.dragStart.x) > std::abs(_mouse.y - _state.dragStart.y)) _value = _grabbed.value;
				else _time = _grabbed.time;
			}
			const float _deltaTime = _time == _grabbed.time ? 0.f : SnapTime(_time) - _grabbed.time;		// the locked axis is not snapped
			const float _deltaValue = _value == _grabbed.value ? 0.f : SnapValue(_value) - _grabbed.value;
			_curve = _state.dragOrigin;
			_state.selected = _state.dragOriginSelected;
			for (size_t _i = 0; _i < _keys.size(); ++_i)
				if (_state.selected[_i])
				{
					_keys[_i].time += _deltaTime;
					_keys[_i].value += _deltaValue;
				}
			SortKeepSelection();
		}
		break;
	case Drag::Box:
		if (_moved)
		{
			const ImVec2 _a(std::min(_mouse.x, _state.dragStart.x), std::min(_mouse.y, _state.dragStart.y));
			const ImVec2 _b(std::max(_mouse.x, _state.dragStart.x), std::max(_mouse.y, _state.dragStart.y));
			_draw->AddRectFilled(_a, _b, Faded(EditorTheme::GetU32(EditorTheme::Custom::Selection), 0.15f));
			_draw->AddRect(_a, _b, EditorTheme::GetU32(EditorTheme::Custom::Selection));
			const bool _add = _io.KeyCtrl || _io.KeyShift;
			for (size_t _i = 0; _i < _keys.size(); ++_i)
			{
				const ImVec2 _at = _map.At(_keys[_i]);
				const bool _inside = _at.x >= _a.x && _at.x <= _b.x && _at.y >= _a.y && _at.y <= _b.y;
				_state.selected[_i] = _inside || (_add && _state.dragOriginSelected[_i]);
			}
		}
		break;
	default:
		break;
	}

	// ---- Mouse: release.
	if (_state.drag != Drag::None && !_leftDown)
	{
		if (_state.drag == Drag::Box && !_moved && !_io.KeyCtrl && !_io.KeyShift) ClearSelection();
		// A click (no move) on a key of a bigger selection keeps only that key.
		if (_state.drag == Drag::Keys && !_moved && !_io.KeyCtrl && !_io.KeyShift) SelectOnly(_state.dragKey);
		_state.drag = Drag::None;
		_state.dragKey = -1;
	}

	// ---- Double click: a new key. Near the curve it goes on the curve, else where the mouse is.
	if (_hovered && !_inRuler && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && _hoverKey < 0 && _hoverHandle < 0 && !_state.current.empty())
	{
		const float _time = SnapTime(_map.Time(_mouse.x));
		// Near the curve of another channel shown (and not of this one): the key goes to that channel.
		int _nearest = _state.channel;
		float _distance = std::abs(_map.Y(_curve.Eval(_time)) - _mouse.y);
		for (int _c = 0; _c < _channels; ++_c)
			if (_c != _state.channel && IsVisible(_c) && !Channel(_c).keys.empty() && std::abs(_map.Y(Channel(_c).Eval(_time)) - _mouse.y) < std::min(_distance, 10.f))
			{
				_nearest = _c;
				_distance = std::abs(_map.Y(Channel(_c).Eval(_time)) - _mouse.y);
			}
		SetChannel(_nearest);
		const float _onCurve = _curve.Eval(_time);
		const float _value = std::abs(_map.Y(_onCurve) - _mouse.y) < 10.f ? _onCurve : SnapValue(_map.Value(_mouse.y));
		PushUndo();
		AddKey(_time, _value);
		_state.drag = Drag::None;	// the release of this second click must not clear the selection (box select)
	}

	// ---- View: right / middle drag moves it, the wheel zooms around the mouse.
	if (_hovered && (ImGui::IsMouseDragging(ImGuiMouseButton_Right) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle)))
	{
		const float _dt = _io.MouseDelta.x / _map.PixelsPerTime(), _dv = _io.MouseDelta.y / _map.PixelsPerValue();
		_state.timeMin -= _dt;
		_state.timeMax -= _dt;
		_state.valueMin += _dv;
		_state.valueMax += _dv;
	}
	if (_hovered && _io.MouseWheel != 0.f)
	{
		const float _factor = std::pow(1.2f, -_io.MouseWheel);
		const float _time = _map.Time(_mouse.x), _value = _map.Value(_mouse.y);
		const auto _zoom = [_factor](float& _min, float& _max, const float _around)
		{
			const float _newMin = _around + (_min - _around) * _factor, _newMax = _around + (_max - _around) * _factor;
			if (_newMax - _newMin < 1e-4f || _newMax - _newMin > 1e7f) return;
			_min = _newMin;
			_max = _newMax;
		};
		if (!_io.KeyAlt) _zoom(_state.timeMin, _state.timeMax, _time);
		if (!_io.KeyCtrl) _zoom(_state.valueMin, _state.valueMax, _value);
	}

	// ---- Right click without moving: the menu (of the key under the mouse, or of the graph).
	if (_hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && _io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] < 16.f)
	{
		_state.menuKey = _hoverKey;
		_state.menuTime = _map.Time(_mouse.x);
		_state.menuValue = _map.Value(_mouse.y);
		if (_hoverKey >= 0 && !IsSelected(_hoverKey)) SelectOnly(_hoverKey);
		ImGui::OpenPopup("CurveGraphMenu");
	}

	// ---- Tangent handles, then keys, then the time cursor.
	const ImU32 _handleColor = ImGui::GetColorU32(ImGuiCol_TextDisabled);
	for (size_t _i = 0; _i < _keys.size(); ++_i)
	{
		if (!ShowsHandles(_state, _i)) continue;
		const ImVec2 _at = _map.At(_keys[_i]);
		const auto _handle = [&](const float _slope, const float _side, const Drag _which)
		{
			const ImVec2 _end = _map.Handle(_keys[_i], _slope, _side);
			const bool _hot = (_hoverHandle == static_cast<int>(_i) && _hoverHandleSide == _which) || (_state.drag == _which && _state.dragKey == static_cast<int>(_i));
			const ImU32 _color = _hot ? ImGui::GetColorU32(ImGuiCol_Text) : _handleColor;
			_draw->AddLine(_at, _end, _color, 1.f);
			_draw->AddRectFilled(ImVec2(_end.x - 3.5f, _end.y - 3.5f), ImVec2(_end.x + 3.5f, _end.y + 3.5f), _color);
		};
		if (HasArrive(_curve, _i)) _handle(_keys[_i].arriveTangent, -1.f, Drag::Arrive);
		if (HasLeave(_curve, _i)) _handle(_keys[_i].leaveTangent, 1.f, Drag::Leave);
	}
	for (int _c = 0; _c < _channels; ++_c)
	{
		if (_c == _state.channel || !IsVisible(_c)) continue;
		const ImU32 _color = Faded(ChannelColor(_type, _c), 0.7f);
		const std::vector<CurveKey>& _others = Channel(_c).keys;
		for (size_t _i = 0; _i < _others.size(); ++_i)
		{
			const ImVec2 _at = _map.At(_others[_i]);
			const bool _hot = _c == _otherChannel && static_cast<int>(_i) == _otherKey;
			_draw->AddCircle(_at, KEY_RADIUS - 1.f + (_hot ? 1.5f : 0.f), _hot ? ImGui::GetColorU32(ImGuiCol_Text) : _color, 0, 1.5f);
		}
	}
	const ImU32 _selection = EditorTheme::GetU32(EditorTheme::Custom::Selection);
	for (size_t _i = 0; _i < _keys.size(); ++_i)
	{
		const ImVec2 _at = _map.At(_keys[_i]);
		const bool _selected = IsSelected(static_cast<int>(_i));
		const ImU32 _fill = _selected ? _selection : ImGui::GetColorU32(ImGuiCol_Text);
		const ImU32 _color = static_cast<int>(_i) == _hoverKey ? EditorTheme::Lighten(_fill) : _fill;
		// The shape tells the interpolation: a diamond for Cubic, a square for Linear, a step for Constant.
		const float _r = KEY_RADIUS + (_selected ? 1.f : 0.f);
		switch (_keys[_i].interp)
		{
		case CurveInterp::Cubic:
			_draw->AddQuadFilled(ImVec2(_at.x, _at.y - _r), ImVec2(_at.x + _r, _at.y), ImVec2(_at.x, _at.y + _r), ImVec2(_at.x - _r, _at.y), _color);
			break;
		case CurveInterp::Linear:
			_draw->AddRectFilled(ImVec2(_at.x - _r * 0.8f, _at.y - _r * 0.8f), ImVec2(_at.x + _r * 0.8f, _at.y + _r * 0.8f), _color);
			break;
		default:
			_draw->AddRectFilled(ImVec2(_at.x - _r * 0.8f, _at.y - _r * 0.8f), ImVec2(_at.x + _r * 0.8f, _at.y), _color);
			_draw->AddRect(ImVec2(_at.x - _r * 0.8f, _at.y - _r * 0.8f), ImVec2(_at.x + _r * 0.8f, _at.y + _r * 0.8f), _color);
			break;
		}
	}
	{
		const ImU32 _cursor = EditorTheme::GetU32(EditorTheme::Custom::PlayMode);
		const float _x = _map.X(_state.scrubTime), _value = _curve.Eval(_state.scrubTime);
		_draw->AddLine(ImVec2(_x, _top.y), ImVec2(_x, _bottom.y), Faded(_cursor, 0.7f), 1.f);
		_draw->AddTriangleFilled(ImVec2(_x - 5.f, _top.y), ImVec2(_x + 5.f, _top.y), ImVec2(_x, _top.y + 7.f), _cursor);
		for (int _c = 0; _c < _channels; ++_c)
			if (_c != _state.channel && IsVisible(_c) && !Channel(_c).keys.empty())
				_draw->AddCircleFilled(ImVec2(_x, _map.Y(Channel(_c).Eval(_state.scrubTime))), 3.f, Faded(ChannelColor(_type, _c), 0.8f));
		_draw->AddCircleFilled(ImVec2(_x, _map.Y(_value)), 3.5f, _cursor);
		char _text[64];
		std::snprintf(_text, sizeof(_text), "%.3g", _value);
		_draw->AddText(ImVec2(_x + 6.f, _map.Y(_value) - ImGui::GetTextLineHeight() - 2.f), _cursor, _text);
	}

	// ---- Texts: where the mouse is, how to use the graph.
	if (_hovered)
	{
		char _text[64];
		std::snprintf(_text, sizeof(_text), "time %.3f   value %.3f", _map.Time(_mouse.x), _map.Value(_mouse.y));
		const ImVec2 _textSize = ImGui::CalcTextSize(_text);
		_draw->AddText(ImVec2(_bottom.x - _textSize.x - 6.f, _bottom.y - _textSize.y - 4.f), ImGui::GetColorU32(ImGuiCol_TextDisabled), _text);
	}
	if (_keys.empty())
	{
		const char* _hint = "Double click to add a key";
		const ImVec2 _hintSize = ImGui::CalcTextSize(_hint);
		_draw->AddText(ImVec2((_top.x + _bottom.x - _hintSize.x) * 0.5f, (_top.y + _bottom.y - _hintSize.y) * 0.5f), ImGui::GetColorU32(ImGuiCol_TextDisabled), _hint);
	}
	_draw->PopClipRect();

	if (_hovered && _hoverKey >= 0 && _state.drag == Drag::None)
		ImGui::SetTooltip("Key %d: time %.3f, value %.3f\n%s%s%s", _hoverKey, _keys[_hoverKey].time, _keys[_hoverKey].value, RichCurve::NameOf(_keys[_hoverKey].interp),
			_keys[_hoverKey].interp == CurveInterp::Cubic ? ", tangents " : "", _keys[_hoverKey].interp == CurveInterp::Cubic ? RichCurve::NameOf(_keys[_hoverKey].tangentMode) : "");
	else if (_hovered && _otherChannel >= 0 && _state.drag == Drag::None)
		ImGui::SetTooltip("%s, key %d: time %.3f, value %.3f\nClick to edit the %s channel", CurveAsset::ChannelName(_type, _otherChannel), _otherKey,
			Channel(_otherChannel).keys[_otherKey].time, Channel(_otherChannel).keys[_otherKey].value, CurveAsset::ChannelName(_type, _otherChannel));
	else if (_hovered && _hoverHandle >= 0 && _state.drag == Drag::None)
		ImGui::SetTooltip("Drag to change the slope (an Auto key becomes User; Break: each side on its own)");
	else if (_hovered && _inRuler && _state.drag == Drag::None)
		ImGui::SetTooltip("Click or drag: the time cursor (shows the value of the curve there)");

	DrawGraphMenu();
}
