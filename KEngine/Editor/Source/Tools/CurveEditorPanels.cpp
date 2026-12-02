#include "CurveEditorInternal.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "Shortcuts.h"
#include "Curves/CurveAssets.h"

using namespace Krampus;
using namespace Krampus::CurveEditor;

// Curve Editor: the panel right of the graph (channels, extrapolations, the selected key, every key), and the small
// pictures of the curves (Inspector, Content browser).

ImU32 CurveEditor::ChannelColor(const CurveType _type, const int _channel)
{
	if (_type == CurveType::Float) return EditorTheme::GetU32(EditorTheme::Custom::Curve);
	switch (_channel)
	{
	case 0:		return EditorTheme::GetU32(EditorTheme::Custom::GizmoX);
	case 1:		return EditorTheme::GetU32(EditorTheme::Custom::GizmoY);
	case 2:		return EditorTheme::GetU32(EditorTheme::Custom::GizmoRing);
	default:	return ImGui::GetColorU32(ImGuiCol_Text);
	}
}

void CurveEditor::DrawPreview(ImDrawList* _draw, const ImVec2& _min, const ImVec2& _max, const std::string& _name)
{
	if (_name.empty()) _draw->AddRectFilled(_min, _max, ImGui::GetColorU32(ImGuiCol_FrameBg), 3.f);
	else DrawPreview(_draw, _min, _max, CurveAssets::Get(_name));
}

void CurveEditor::DrawPreview(ImDrawList* _draw, const ImVec2& _min, const ImVec2& _max, const CurveAsset& _curve)
{
	_draw->AddRectFilled(_min, _max, ImGui::GetColorU32(ImGuiCol_FrameBg), 3.f);

	// The times and values of every channel that has keys.
	float _timeMin = 0.f, _timeMax = 0.f, _valueMin = 0.f, _valueMax = 0.f;
	bool _any = false;
	for (const RichCurve& _channel : _curve.channels)
	{
		float _t0 = 0.f, _t1 = 0.f, _v0 = 0.f, _v1 = 0.f;
		if (!_channel.GetTimeRange(_t0, _t1) || !_channel.GetValueRange(_v0, _v1)) continue;
		_timeMin = _any ? std::min(_timeMin, _t0) : _t0;
		_timeMax = _any ? std::max(_timeMax, _t1) : _t1;
		_valueMin = _any ? std::min(_valueMin, _v0) : _v0;
		_valueMax = _any ? std::max(_valueMax, _v1) : _v1;
		_any = true;
	}
	if (!_any) return;
	if (_timeMax - _timeMin < 1e-6f) _timeMax = _timeMin + 1.f;
	if (_valueMax - _valueMin < 1e-6f) { _valueMin -= 1.f; _valueMax += 1.f; }

	constexpr int SAMPLES = 40;
	if (_curve.type == CurveType::LinearColor)
	{
		// A checkerboard (for the alpha), then the gradient in strips.
		const float _cell = std::max((_max.y - _min.y) * 0.5f, 3.f);
		for (float _x = _min.x; _x < _max.x; _x += _cell)
			for (int _row = 0; _row < 2; ++_row)
				if ((static_cast<int>((_x - _min.x) / _cell) + _row) % 2 == 0)
					_draw->AddRectFilled(ImVec2(_x, _min.y + _row * (_max.y - _min.y) * 0.5f), ImVec2(std::min(_x + _cell, _max.x), _min.y + (_row + 1) * (_max.y - _min.y) * 0.5f),
						ImGui::GetColorU32(ImGuiCol_FrameBgHovered));
		const auto _colorAt = [&](const float _s)
		{
			const float _time = _timeMin + (_timeMax - _timeMin) * _s;
			return ImGui::ColorConvertFloat4ToU32(ImVec4(std::clamp(_curve.Eval(0, _time), 0.f, 1.f), std::clamp(_curve.Eval(1, _time), 0.f, 1.f),
				std::clamp(_curve.Eval(2, _time), 0.f, 1.f), std::clamp(_curve.Eval(3, _time, 1.f), 0.f, 1.f)));
		};
		for (int _i = 0; _i < SAMPLES; ++_i)
		{
			const float _s0 = static_cast<float>(_i) / SAMPLES, _s1 = static_cast<float>(_i + 1) / SAMPLES;
			const ImU32 _left = _colorAt(_s0), _right = _colorAt(_s1);
			_draw->AddRectFilledMultiColor(ImVec2(_min.x + (_max.x - _min.x) * _s0, _min.y), ImVec2(_min.x + (_max.x - _min.x) * _s1, _max.y), _left, _right, _right, _left);
		}
		_draw->AddRect(_min, _max, ImGui::GetColorU32(ImGuiCol_Border), 3.f);
		return;
	}

	constexpr float MARGIN = 3.f;
	for (int _c = 0; _c < static_cast<int>(_curve.channels.size()); ++_c)
	{
		if (_curve.channels[_c].keys.empty()) continue;
		ImVec2 _points[SAMPLES + 1];
		for (int _i = 0; _i <= SAMPLES; ++_i)
		{
			const float _s = static_cast<float>(_i) / SAMPLES;
			const float _value = (_curve.channels[_c].Eval(_timeMin + (_timeMax - _timeMin) * _s) - _valueMin) / (_valueMax - _valueMin);
			_points[_i] = ImVec2(_min.x + MARGIN + (_max.x - _min.x - 2.f * MARGIN) * _s, _max.y - MARGIN - (_max.y - _min.y - 2.f * MARGIN) * _value);
		}
		_draw->AddPolyline(_points, SAMPLES + 1, ChannelColor(_curve.type, _c), ImDrawFlags_None, 1.5f);
	}
}

namespace
{
	// The keys of an editor action for a menu item ("Ctrl+V"), as set in Settings > Shortcuts. Valid until the next call.
	const char* Keys(const char* _action)
	{
		static std::string _text;
		_text = Shortcuts::Text(_action);
		return _text.c_str();
	}

	// Combo of an extrapolation; true when it changed (the undo step is taken).
	bool ExtrapolationCombo(const char* _label, CurveExtrapolation& _value, const char* _help)
	{
		bool _changed = false;
		if (ImGui::BeginCombo(_label, RichCurve::NameOf(_value)))
		{
			for (int _i = 0; _i <= static_cast<int>(CurveExtrapolation::Oscillate); ++_i)
			{
				const CurveExtrapolation _mode = static_cast<CurveExtrapolation>(_i);
				if (ImGui::Selectable(RichCurve::NameOf(_mode), _value == _mode) && _value != _mode)
				{
					PushUndo();
					_value = _mode;
					_changed = true;
				}
			}
			ImGui::EndCombo();
		}
		EditorUI::Tooltip(_help);
		return _changed;
	}

	// A float field of the selected key: one undo step per edit.
	bool KeyField(const char* _label, float& _value, const float _speed, const char* _help)
	{
		const bool _changed = ImGui::DragFloat(_label, &_value, _speed, 0.f, 0.f, "%.4g");
		if (ImGui::IsItemActivated()) PushUndo();
		EditorUI::Tooltip(_help);
		return _changed;
	}

	// LinearColor: the gradient (a click picks the time), the time, and the color at that time (picking one sets keys there).
	void DrawColorAtTime()
	{
		State& _state = Get();
		const CurveAsset _whole = Snapshot();
		ImGui::SeparatorText("Color at a time");

		// The gradient covers the keys of every channel (0 to 1 when there is none), like its preview.
		float _timeMin = 0.f, _timeMax = 1.f;
		bool _any = false;
		for (const RichCurve& _channel : _whole.channels)
		{
			float _t0 = 0.f, _t1 = 0.f;
			if (!_channel.GetTimeRange(_t0, _t1)) continue;
			_timeMin = _any ? std::min(_timeMin, _t0) : _t0;
			_timeMax = _any ? std::max(_timeMax, _t1) : _t1;
			_any = true;
		}
		if (_timeMax - _timeMin < 1e-6f) _timeMax = _timeMin + 1.f;

		const float _height = ImGui::GetFrameHeight() * 1.2f;
		const ImVec2 _at = ImGui::GetCursorScreenPos();
		const float _width = ImGui::GetContentRegionAvail().x;
		ImGui::InvisibleButton("##gradient", ImVec2(_width, _height));
		if (ImGui::IsItemActive())
			_state.scrubTime = SnapTime(_timeMin + std::clamp((ImGui::GetIO().MousePos.x - _at.x) / _width, 0.f, 1.f) * (_timeMax - _timeMin));
		EditorUI::Tooltip("The gradient the curve gives between its first and last keys (over a checkerboard: alpha). Click or drag: the time to pick a color at.");
		ImDrawList* _draw = ImGui::GetWindowDrawList();
		DrawPreview(_draw, _at, ImVec2(_at.x + _width, _at.y + _height), _whole);
		// The times of the keys (ticks under the gradient), and the time cursor.
		for (const RichCurve& _channel : _whole.channels)
			for (const CurveKey& _key : _channel.keys)
			{
				const float _x = _at.x + (_key.time - _timeMin) / (_timeMax - _timeMin) * _width;
				_draw->AddLine(ImVec2(_x, _at.y + _height - 4.f), ImVec2(_x, _at.y + _height), ImGui::GetColorU32(ImGuiCol_Text), 1.f);
			}
		if (_state.scrubTime >= _timeMin && _state.scrubTime <= _timeMax)
		{
			const float _x = _at.x + (_state.scrubTime - _timeMin) / (_timeMax - _timeMin) * _width;
			const ImU32 _cursor = EditorTheme::GetU32(EditorTheme::Custom::PlayMode);
			_draw->AddLine(ImVec2(_x, _at.y), ImVec2(_x, _at.y + _height), _cursor, 2.f);
			_draw->AddTriangleFilled(ImVec2(_x - 5.f, _at.y - 1.f), ImVec2(_x + 5.f, _at.y - 1.f), ImVec2(_x, _at.y + 6.f), _cursor);
		}

		ImGui::PushItemWidth(-90.f);
		ImGui::InputFloat("Time", &_state.scrubTime, 0.f, 0.f, "%.4g");
		EditorUI::Tooltip("The exact time to read or set the color at (the time cursor of the graph).");

		float _rgba[4] = { std::clamp(_whole.Eval(0, _state.scrubTime), 0.f, 1.f), std::clamp(_whole.Eval(1, _state.scrubTime), 0.f, 1.f),
			std::clamp(_whole.Eval(2, _state.scrubTime), 0.f, 1.f), std::clamp(_whole.Eval(3, _state.scrubTime, 1.f), 0.f, 1.f) };
		if (!ImGui::IsAnyItemActive()) _state.colorUndoPushed = false;	// one undo step for each pick
		if (ImGui::ColorEdit4("Color", _rgba, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf | ImGuiColorEditFlags_Float))
		{
			if (!_state.colorUndoPushed) PushUndo();
			_state.colorUndoPushed = true;
			SetColorAt(_state.scrubTime, _rgba);
		}
		EditorUI::Tooltip("The color the curve gives at this time. Changing it sets a key on R, G, B and A at this time (the keys already there are changed).");
		ImGui::PopItemWidth();
	}

	// The channels of a Vector or LinearColor curve: the one edited, the ones shown, their values at the time cursor.
	void DrawChannels()
	{
		State& _state = Get();
		const CurveType _type = _state.asset.type;
		const int _count = static_cast<int>(_state.asset.channels.size());
		if (_count < 2) return;

		ImGui::SeparatorText("Channels");
		for (int _c = 0; _c < _count; ++_c)
		{
			ImGui::PushID(_c);
			bool _shown = IsVisible(_c);
			ImGui::BeginDisabled(_c == _state.channel);
			if (ImGui::Checkbox("##shown", &_shown)) _state.hidden[_c] = _shown ? 0 : 1;
			ImGui::EndDisabled();
			EditorUI::Tooltip("Shows this channel in the graph (the edited one is always shown).");
			ImGui::SameLine();
			ImGui::PushStyleColor(ImGuiCol_Text, ChannelColor(_type, _c));
			const std::string _label = std::string(CurveAsset::ChannelName(_type, _c)) + "  (" + std::to_string(Channel(_c).keys.size()) + " keys)";
			if (ImGui::Selectable(_label.c_str(), _c == _state.channel, ImGuiSelectableFlags_AllowOverlap, ImVec2(ImGui::GetContentRegionAvail().x - 70.f, 0.f)))
				SetChannel(_c);
			ImGui::PopStyleColor();
			EditorUI::Tooltip("Edits the keys of this channel (or click one of its keys in the graph).");
			ImGui::SameLine();
			const RichCurve& _channel = Channel(_c);
			ImGui::TextDisabled("%.4g", _channel.keys.empty() ? (_type == CurveType::LinearColor && _c == 3 ? 1.f : 0.f) : _channel.Eval(_state.scrubTime));
			ImGui::PopID();
		}

		if (_type == CurveType::LinearColor) DrawColorAtTime();
	}
}

void CurveEditor::DrawDetails()
{
	State& _state = Get();
	RichCurve& _curve = _state.edit;
	DrawChannels();
	ImGui::PushItemWidth(-90.f);

	ImGui::SeparatorText(_state.asset.channels.size() > 1 ? (std::string("Channel ") + CurveAsset::ChannelName(_state.asset.type, _state.channel)).c_str() : "Curve");
	ExtrapolationCombo("Before", _curve.preInfinity, "What the curve gives before its first key: the first value (Constant), its slope (Linear), "
		"the curve again (Cycle), again and shifted (CycleWithOffset), or back and forth (Oscillate).");
	ExtrapolationCombo("After", _curve.postInfinity, "What the curve gives after its last key (same choices as Before).");
	float _timeMin = 0.f, _timeMax = 0.f, _valueMin = 0.f, _valueMax = 0.f;
	if (_curve.GetTimeRange(_timeMin, _timeMax) && _curve.GetValueRange(_valueMin, _valueMax))
		ImGui::TextDisabled("%d keys, time %.3g to %.3g, values %.3g to %.3g", static_cast<int>(_curve.keys.size()), _timeMin, _timeMax, _valueMin, _valueMax);
	ImGui::DragFloat("Time cursor", &_state.scrubTime, (_state.timeMax - _state.timeMin) / 400.f, 0.f, 0.f, "%.4g");
	EditorUI::Tooltip("A time to read the curve at (also: click in the top strip of the graph).");
	ImGui::Text("Value there: %.5g", _curve.Eval(_state.scrubTime));

	ImGui::SeparatorText("Selected keys");
	const int _count = SelectedCount();
	const float _timeSpeed = (_state.timeMax - _state.timeMin) / 400.f, _valueSpeed = (_state.valueMax - _state.valueMin) / 400.f;
	if (_count == 0)
		ImGui::TextDisabled("Click a key in the graph or the list below.");
	else if (_count > 1)
		ImGui::TextDisabled("%d keys: the mode buttons above change them all; drag them in the graph.", _count);
	else
	{
		const int _index = static_cast<int>(std::find(_state.selected.begin(), _state.selected.end(), 1) - _state.selected.begin());
		CurveKey& _key = _curve.keys[_index];
		if (KeyField("Time", _key.time, _timeSpeed, "When the key is (keys stay in time order).")) SortKeepSelection();
		if (KeyField("Value", _key.value, _valueSpeed, "The value of the curve at that time.")) _curve.AutoSetTangents();

		int _interp = static_cast<int>(_key.interp);
		if (ImGui::Combo("Interpolation", &_interp, "Constant\0Linear\0Cubic\0"))
		{
			PushUndo();
			_key.interp = static_cast<CurveInterp>(_interp);
			_curve.AutoSetTangents();
		}
		EditorUI::Tooltip("How the curve goes from this key to the next one: steps (Constant), a straight line (Linear), smooth (Cubic).");

		ImGui::BeginDisabled(_key.interp != CurveInterp::Cubic && (_index == 0 || _curve.keys[_index - 1].interp != CurveInterp::Cubic));
		int _mode = static_cast<int>(_key.tangentMode);
		if (ImGui::Combo("Tangents", &_mode, "Auto\0User\0Break\0"))
		{
			PushUndo();
			_key.tangentMode = static_cast<CurveTangentMode>(_mode);
			if (_key.tangentMode == CurveTangentMode::User) _key.arriveTangent = _key.leaveTangent;
			_curve.AutoSetTangents();
		}
		EditorUI::Tooltip("Auto: computed (smooth, no overshoot). User: one slope set by hand. Break: a slope on each side (a corner).");
		const float _slopeSpeed = std::max(_valueSpeed / std::max(_timeSpeed, 1e-6f) * 0.5f, 0.001f);
		ImGui::BeginDisabled(_key.tangentMode == CurveTangentMode::Auto);
		if (KeyField("Arrive slope", _key.arriveTangent, _slopeSpeed, "Slope of the curve coming into the key (value per unit of time). Set the tangents to User or Break to change it.")
			&& _key.tangentMode == CurveTangentMode::User)
			_key.leaveTangent = _key.arriveTangent;
		if (KeyField("Leave slope", _key.leaveTangent, _slopeSpeed, "Slope of the curve going out of the key (value per unit of time).")
			&& _key.tangentMode == CurveTangentMode::User)
			_key.arriveTangent = _key.leaveTangent;
		ImGui::EndDisabled();
		ImGui::EndDisabled();
	}
	ImGui::PopItemWidth();

	// Every key: click to select (Ctrl: add or remove).
	ImGui::SeparatorText("Keys");
	if (ImGui::BeginTable("CurveKeys", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV, ImVec2(0.f, 0.f)))
	{
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 22.f);
		ImGui::TableSetupColumn("Time");
		ImGui::TableSetupColumn("Value");
		ImGui::TableSetupColumn("Mode");
		ImGui::TableHeadersRow();
		for (size_t _i = 0; _i < _curve.keys.size(); ++_i)
		{
			const CurveKey& _key = _curve.keys[_i];
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::PushID(static_cast<int>(_i));
			if (ImGui::Selectable(std::to_string(_i).c_str(), IsSelected(static_cast<int>(_i)), ImGuiSelectableFlags_SpanAllColumns))
			{
				if (ImGui::GetIO().KeyCtrl) _state.selected[_i] = !_state.selected[_i];
				else SelectOnly(static_cast<int>(_i));
			}
			ImGui::PopID();
			ImGui::TableNextColumn();
			ImGui::Text("%.4g", _key.time);
			ImGui::TableNextColumn();
			ImGui::Text("%.4g", _key.value);
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(_key.interp == CurveInterp::Cubic ? RichCurve::NameOf(_key.tangentMode) : RichCurve::NameOf(_key.interp));
		}
		ImGui::EndTable();
	}
}

void CurveEditor::DrawGraphMenu()
{
	State& _state = Get();
	RichCurve& _curve = _state.edit;
	const std::vector<CurveKey>& _keys = _curve.keys;
	const int _menuKey = _state.menuKey;
	const float _menuTime = _state.menuTime, _menuValue = _state.menuValue;
	if (ImGui::BeginPopup("CurveGraphMenu"))
	{
		if (_menuKey >= 0 && _menuKey < static_cast<int>(_keys.size()))
		{
			ImGui::TextDisabled("%d key%s", SelectedCount(), SelectedCount() > 1 ? "s" : "");
			if (ImGui::MenuItem("Cubic (Auto)", Keys("Curve: Cubic Auto")))		SetMode(KeyMode::Auto);
			if (ImGui::MenuItem("Cubic (User)", Keys("Curve: Cubic User")))		SetMode(KeyMode::User);
			if (ImGui::MenuItem("Cubic (Break)", Keys("Curve: Cubic Break")))		SetMode(KeyMode::Break);
			if (ImGui::MenuItem("Linear", Keys("Curve: Linear")))				SetMode(KeyMode::Linear);
			if (ImGui::MenuItem("Constant", Keys("Curve: Constant")))			SetMode(KeyMode::Constant);
			ImGui::Separator();
			if (ImGui::MenuItem("Flatten tangents"))		FlattenTangents();
			if (ImGui::MenuItem("Straighten tangents"))	StraightenTangents();
			ImGui::Separator();
			if (ImGui::MenuItem("Copy keys", Keys("Copy")))	CopySelected();
			if (ImGui::MenuItem("Delete keys", Keys("Delete Selection")))	DeleteSelected();
		}
		else
		{
			if (ImGui::MenuItem("Add key here"))
			{
				PushUndo();
				AddKey(SnapTime(_menuTime), SnapValue(_menuValue));
			}
			if (ImGui::MenuItem("Add key on the curve"))
			{
				PushUndo();
				AddKey(SnapTime(_menuTime), _curve.Eval(SnapTime(_menuTime)));
			}
			if (ImGui::MenuItem("Paste keys here", Keys("Paste")))	PasteAt(_menuTime);
			ImGui::Separator();
			if (ImGui::MenuItem("Select all keys", Keys("Curve: Select All")))	SelectAll();
			if (ImGui::MenuItem("Frame", Keys("Focus Selection")))					{ ClearSelection(); Frame(); }
			ImGui::Separator();
			const auto _extrapolationMenu = [](const char* _label, CurveExtrapolation& _value)
			{
				if (!ImGui::BeginMenu(_label)) return;
				for (int _i = 0; _i <= static_cast<int>(CurveExtrapolation::Oscillate); ++_i)
				{
					const CurveExtrapolation _mode = static_cast<CurveExtrapolation>(_i);
					if (ImGui::MenuItem(RichCurve::NameOf(_mode), nullptr, _value == _mode) && _value != _mode)
					{
						PushUndo();
						_value = _mode;
					}
				}
				ImGui::EndMenu();
			};
			_extrapolationMenu("Before the first key", _curve.preInfinity);
			_extrapolationMenu("After the last key", _curve.postInfinity);
		}
		ImGui::EndPopup();
	}
}
