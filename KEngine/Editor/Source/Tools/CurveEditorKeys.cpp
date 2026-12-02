#include "CurveEditorInternal.h"

using namespace Krampus;

// Curve Editor: what is done to the keys (selection, modes, copy / paste, undo) and the view (frame, grid, snap).

namespace
{
	CurveEditor::State state;

	void FitSelection()
	{
		state.selected.resize(state.edit.keys.size(), 0);
	}
}

CurveEditor::State& CurveEditor::Get()
{
	FitSelection();
	return state;
}

CurveAsset CurveEditor::Snapshot()
{
	CurveAsset _asset = state.asset;
	if (state.channel < static_cast<int>(_asset.channels.size())) _asset.channels[state.channel] = state.edit;
	return _asset;
}

void CurveEditor::Restore(const CurveAsset& _asset)
{
	state.asset = _asset;
	state.channel = std::clamp(state.channel, 0, static_cast<int>(_asset.channels.size()) - 1);
	state.edit = _asset.channels[state.channel];
	state.hidden.resize(_asset.channels.size(), 0);
	ClearSelection();
}

void CurveEditor::SetChannel(const int _channel)
{
	if (_channel == state.channel || _channel < 0 || _channel >= static_cast<int>(state.asset.channels.size())) return;
	state.asset.channels[state.channel] = state.edit;
	state.channel = _channel;
	state.edit = state.asset.channels[_channel];
	state.hidden[_channel] = 0;
	ClearSelection();
}

const RichCurve& CurveEditor::Channel(const int _channel)
{
	return _channel == state.channel ? state.edit : state.asset.channels[_channel];
}

bool CurveEditor::IsVisible(const int _channel)
{
	return _channel == state.channel || _channel >= static_cast<int>(state.hidden.size()) || !state.hidden[_channel];
}

void CurveEditor::PushUndo()
{
	state.undo.push_back(Snapshot());
	if (state.undo.size() > 200) state.undo.erase(state.undo.begin());
	state.redo.clear();
	state.dirty = true;
}

bool CurveEditor::IsSelected(const int _index)
{
	return _index >= 0 && _index < static_cast<int>(state.selected.size()) && state.selected[_index];
}

int CurveEditor::SelectedCount()
{
	FitSelection();
	return static_cast<int>(std::count(state.selected.begin(), state.selected.end(), 1));
}

void CurveEditor::SelectOnly(const int _index)
{
	state.selected.assign(state.edit.keys.size(), 0);
	if (_index >= 0 && _index < static_cast<int>(state.selected.size())) state.selected[_index] = 1;
}

void CurveEditor::ClearSelection()
{
	state.selected.assign(state.edit.keys.size(), 0);
}

void CurveEditor::SelectAll()
{
	state.selected.assign(state.edit.keys.size(), 1);
}

void CurveEditor::SortKeepSelection()
{
	FitSelection();
	std::vector<std::pair<CurveKey, char>> _pairs;
	for (size_t _i = 0; _i < state.edit.keys.size(); ++_i) _pairs.emplace_back(state.edit.keys[_i], state.selected[_i]);
	std::stable_sort(_pairs.begin(), _pairs.end(), [](const auto& _a, const auto& _b) { return _a.first.time < _b.first.time; });
	for (size_t _i = 0; _i < _pairs.size(); ++_i)
	{
		state.edit.keys[_i] = _pairs[_i].first;
		state.selected[_i] = _pairs[_i].second;
	}
	state.edit.AutoSetTangents();
}

int CurveEditor::AddKey(const float _time, const float _value)
{
	// The new key continues the interpolation of the key before it (steps stay steps).
	CurveInterp _interp = CurveInterp::Cubic;
	for (const CurveKey& _key : state.edit.keys)
		if (_key.time <= _time) _interp = _key.interp;
	const int _index = state.edit.AddKey(_time, _value, _interp);
	SelectOnly(_index);
	return _index;
}

void CurveEditor::SetColorAt(const float _time, const float _rgba[4])
{
	CurveAsset _asset = Snapshot();
	for (int _c = 0; _c < 4 && _c < static_cast<int>(_asset.channels.size()); ++_c)
	{
		RichCurve& _channel = _asset.channels[_c];
		const auto _same = std::find_if(_channel.keys.begin(), _channel.keys.end(), [_time](const CurveKey& _key) { return std::abs(_key.time - _time) < 1e-4f; });
		if (_same != _channel.keys.end())
		{
			_same->value = _rgba[_c];
			_channel.AutoSetTangents();
			continue;
		}
		// A new key continues the interpolation of the key before it, like a key added in the graph.
		CurveInterp _interp = CurveInterp::Cubic;
		for (const CurveKey& _key : _channel.keys)
			if (_key.time <= _time) _interp = _key.interp;
		_channel.AddKey(_time, _rgba[_c], _interp);
	}
	const std::vector<char> _selected = state.selected;
	Restore(_asset);
	if (_selected.size() == state.selected.size()) state.selected = _selected;	// no key added in this channel: the selection stays
	state.dirty = true;
}

void CurveEditor::SetMode(const KeyMode _mode)
{
	if (SelectedCount() == 0) return;
	PushUndo();
	for (size_t _i = 0; _i < state.edit.keys.size(); ++_i)
	{
		if (!state.selected[_i]) continue;
		CurveKey& _key = state.edit.keys[_i];
		switch (_mode)
		{
		case KeyMode::Auto:		_key.interp = CurveInterp::Cubic; _key.tangentMode = CurveTangentMode::Auto; break;
		case KeyMode::User:		_key.interp = CurveInterp::Cubic; _key.tangentMode = CurveTangentMode::User; _key.arriveTangent = _key.leaveTangent; break;
		case KeyMode::Break:	_key.interp = CurveInterp::Cubic; _key.tangentMode = CurveTangentMode::Break; break;
		case KeyMode::Linear:	_key.interp = CurveInterp::Linear; break;
		case KeyMode::Constant:	_key.interp = CurveInterp::Constant; break;
		default: break;
		}
	}
	state.edit.AutoSetTangents();
}

void CurveEditor::FlattenTangents()
{
	if (SelectedCount() == 0) return;
	PushUndo();
	for (size_t _i = 0; _i < state.edit.keys.size(); ++_i)
	{
		if (!state.selected[_i]) continue;
		CurveKey& _key = state.edit.keys[_i];
		if (_key.tangentMode == CurveTangentMode::Auto) _key.tangentMode = CurveTangentMode::User;
		_key.arriveTangent = _key.leaveTangent = 0.f;
	}
}

void CurveEditor::StraightenTangents()
{
	if (SelectedCount() == 0) return;
	PushUndo();
	for (size_t _i = 0; _i < state.edit.keys.size(); ++_i)
	{
		if (!state.selected[_i]) continue;
		CurveKey& _key = state.edit.keys[_i];
		if (_key.tangentMode == CurveTangentMode::Break) _key.tangentMode = CurveTangentMode::User;
		_key.arriveTangent = _key.leaveTangent = (_key.arriveTangent + _key.leaveTangent) * 0.5f;
	}
}

void CurveEditor::DeleteSelected()
{
	if (SelectedCount() == 0) return;
	PushUndo();
	std::vector<CurveKey> _kept;
	for (size_t _i = 0; _i < state.edit.keys.size(); ++_i)
		if (!state.selected[_i]) _kept.push_back(state.edit.keys[_i]);
	state.edit.keys = std::move(_kept);
	ClearSelection();
	state.edit.AutoSetTangents();
}

void CurveEditor::CopySelected()
{
	RichCurve _copy;
	for (size_t _i = 0; _i < state.edit.keys.size(); ++_i)
		if (state.selected[_i]) _copy.keys.push_back(state.edit.keys[_i]);
	if (_copy.keys.empty()) return;
	ImGui::SetClipboardText(_copy.Encode().c_str());	// the text of a .kcurve: it can be pasted in another curve, or in a file
}

void CurveEditor::PasteAt(const float _time)
{
	const char* _text = ImGui::GetClipboardText();
	RichCurve _pasted;
	if (!_text || !RichCurve::Decode(_text, _pasted) || _pasted.keys.empty()) return;

	// The first pasted key lands at _time, the others keep their distance to it.
	PushUndo();
	ClearSelection();
	const float _shift = SnapTime(_time) - _pasted.keys.front().time;
	for (CurveKey _key : _pasted.keys)
	{
		_key.time += _shift;
		state.edit.keys.push_back(_key);
		state.selected.push_back(1);
	}
	SortKeepSelection();
}

void CurveEditor::Frame()
{
	const RichCurve& _curve = state.edit;
	float _timeMin = 0.f, _timeMax = 1.f, _valueMin = 0.f, _valueMax = 1.f;
	if (SelectedCount() > 0)
	{
		bool _first = true;
		for (size_t _i = 0; _i < _curve.keys.size(); ++_i)
		{
			if (!state.selected[_i]) continue;
			const CurveKey& _key = _curve.keys[_i];
			_timeMin = _first ? _key.time : std::min(_timeMin, _key.time);
			_timeMax = _first ? _key.time : std::max(_timeMax, _key.time);
			_valueMin = _first ? _key.value : std::min(_valueMin, _key.value);
			_valueMax = _first ? _key.value : std::max(_valueMax, _key.value);
			_first = false;
		}
	}
	else
	{
		// Every channel shown.
		bool _first = true;
		for (int _c = 0; _c < static_cast<int>(state.asset.channels.size()); ++_c)
		{
			float _t0 = 0.f, _t1 = 0.f, _v0 = 0.f, _v1 = 0.f;
			if (!IsVisible(_c) || !Channel(_c).GetTimeRange(_t0, _t1) || !Channel(_c).GetValueRange(_v0, _v1)) continue;
			_timeMin = _first ? _t0 : std::min(_timeMin, _t0);
			_timeMax = _first ? _t1 : std::max(_timeMax, _t1);
			_valueMin = _first ? _v0 : std::min(_valueMin, _v0);
			_valueMax = _first ? _v1 : std::max(_valueMax, _v1);
			_first = false;
		}
	}

	// A single time or value gets some room around it; then a margin so that the keys are not on the border.
	if (_timeMax - _timeMin < 1e-4f) { _timeMin -= 0.5f; _timeMax += 0.5f; }
	if (_valueMax - _valueMin < 1e-4f)
	{
		const float _room = std::max(0.5f, std::abs(_valueMin) * 0.25f);
		_valueMin -= _room;
		_valueMax += _room;
	}
	const float _timeMargin = (_timeMax - _timeMin) * 0.08f, _valueMargin = (_valueMax - _valueMin) * 0.12f;
	state.timeMin = _timeMin - _timeMargin;
	state.timeMax = _timeMax + _timeMargin;
	state.valueMin = _valueMin - _valueMargin;
	state.valueMax = _valueMax + _valueMargin;
}

float CurveEditor::GridStep(const float _range, const float _pixels)
{
	// 1, 2 or 5 times a power of 10, with about 90 pixels between two labelled lines.
	const float _raw = _range * 90.f / std::max(_pixels, 1.f);
	const float _power = std::pow(10.f, std::floor(std::log10(std::max(_raw, 1e-6f))));
	const float _mantissa = _raw / _power;
	return (_mantissa <= 1.f ? 1.f : _mantissa <= 2.f ? 2.f : _mantissa <= 5.f ? 5.f : 10.f) * _power;
}

float CurveEditor::SnapTime(const float _time)
{
	if (!state.snap) return _time;
	const float _step = GridStep(state.timeMax - state.timeMin, state.graphSize.x) / 5.f;
	return std::round(_time / _step) * _step;
}

float CurveEditor::SnapValue(const float _value)
{
	if (!state.snap) return _value;
	const float _step = GridStep(state.valueMax - state.valueMin, state.graphSize.y) / 5.f;
	return std::round(_value / _step) * _step;
}
