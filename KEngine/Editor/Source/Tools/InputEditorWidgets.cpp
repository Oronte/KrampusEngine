#include "InputEditorInternal.h"
#include "EditorTools.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "Input/InputAssets.h"

using namespace Krampus;

namespace
{
	using Kind = InputSource::Kind;

	// The widgets of the parameters of a trigger or modifier.
	class ParamWidgets : public InputParamVisitor
	{
	public:
		bool	changed	= false;

		void FloatParam(const char* _name, const char* _tooltip, Float& _value, const Float _min, const Float _max) override
		{
			float _v = _value;
			if (ImGui::DragFloat(_name, &_v, 0.01f, _min, _max, "%.3f", ImGuiSliderFlags_AlwaysClamp))
			{
				_value = _v;
				changed = true;
			}
			EditorUI::Tooltip(_tooltip);
		}

		void IntParam(const char* _name, const char* _tooltip, int& _value, const int _min, const int _max) override
		{
			if (ImGui::DragInt(_name, &_value, 0.1f, _min, _max, "%d", ImGuiSliderFlags_AlwaysClamp)) changed = true;
			EditorUI::Tooltip(_tooltip);
		}

		void BoolParam(const char* _name, const char* _tooltip, Bool& _value) override
		{
			bool _v = _value;
			if (ImGui::Checkbox(_name, &_v))
			{
				_value = _v;
				changed = true;
			}
			EditorUI::Tooltip(_tooltip);
		}

		void TextParam(const char* _name, const char* _tooltip, std::string& _value) override
		{
			const std::string _label = _name;
			if (_label == "action")
			{
				// Another action: picked from the list.
				if (ImGui::BeginCombo(_name, _value.empty() ? "(none)" : _value.c_str(), ImGuiComboFlags_HeightLarge))
				{
					for (const std::string& _action : InputAssets::ListActions())
						if (ImGui::Selectable(_action.c_str(), _action == _value))
						{
							_value = _action;
							changed = true;
						}
					ImGui::EndCombo();
				}
				EditorUI::Tooltip(_tooltip);
				return;
			}
			char _buffer[256];
			std::snprintf(_buffer, sizeof(_buffer), "%s", _value.c_str());
			const bool _curve = _label == "curve";
			if (_curve) ImGui::SetNextItemWidth(ImGui::CalcItemWidth() - 50.f);
			if (ImGui::InputText(_name, _buffer, sizeof(_buffer)))
			{
				_value = _buffer;
				changed = true;
			}
			EditorUI::Tooltip(_tooltip);
			if (_curve)
			{
				ImGui::SameLine();
				if (ImGui::SmallButton("Edit")) OpenCurveEditor(_value);
				EditorUI::Tooltip("Opens this curve in the Curve Editor (Tools > Curve Editor), where it can be made or changed.");
			}
		}
	};
}

const char* InputEditor::DeviceTag(const InputSource& _source)
{
	switch (_source.kind)
	{
	case Kind::Key:
	case Kind::Scancode:		return "Keys";
	case Kind::MouseButton:
	case Kind::MouseWheel:		return "Mouse";
	case Kind::GamepadButton:
	case Kind::GamepadAxis:
	case Kind::GamepadStick:	return "Pad";
	default:					return "";
	}
}

void InputEditor::SourceLabel(const InputSource& _source)
{
	if (!_source.IsValid())
	{
		ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleError), "(none)");
		return;
	}
	const char* _tag = DeviceTag(_source);
	const EditorTheme::Custom _color = _tag[0] == 'K' ? EditorTheme::Custom::GizmoFree : _tag[0] == 'M' ? EditorTheme::Custom::GizmoY : EditorTheme::Custom::GizmoX;
	ImGui::TextColored(EditorTheme::Get(_color), "[%s]", _tag);
	ImGui::SameLine(0.f, 4.f);
	ImGui::TextUnformatted(_source.ToString().c_str());
}

void InputEditor::DrawStick(const FVector2& _value, const Float _deadZone, const float _size)
{
	const ImVec2 _at = ImGui::GetCursorScreenPos();
	ImGui::Dummy(ImVec2(_size, _size));
	ImDrawList* _draw = ImGui::GetWindowDrawList();
	const float _radius = _size * 0.5f - 2.f;
	const ImVec2 _center(_at.x + _size * 0.5f, _at.y + _size * 0.5f);
	_draw->AddCircle(_center, _radius, EditorTheme::GetU32(EditorTheme::Custom::Grid), 32, 1.5f);
	if (_deadZone > 0.f) _draw->AddCircleFilled(_center, _radius * std::min(_deadZone, 1.f), EditorTheme::Darken(EditorTheme::GetU32(EditorTheme::Custom::ConsoleWarning)), 24);
	_draw->AddLine(ImVec2(_center.x - _radius, _center.y), ImVec2(_center.x + _radius, _center.y), EditorTheme::GetU32(EditorTheme::Custom::Grid));
	_draw->AddLine(ImVec2(_center.x, _center.y - _radius), ImVec2(_center.x, _center.y + _radius), EditorTheme::GetU32(EditorTheme::Custom::Grid));
	const ImVec2 _dot(_center.x + std::clamp(_value.x, -1.f, 1.f) * _radius, _center.y + std::clamp(_value.y, -1.f, 1.f) * _radius);
	_draw->AddCircleFilled(_dot, 4.f, EditorTheme::GetU32(EditorTheme::Custom::Curve));
}

void InputEditor::DrawAxisBar(const Float _value, const Float _min, const Float _max, const Float _deadZone, const float _width)
{
	const float _height = ImGui::GetTextLineHeight();
	const ImVec2 _at = ImGui::GetCursorScreenPos();
	ImGui::Dummy(ImVec2(_width, _height));
	ImDrawList* _draw = ImGui::GetWindowDrawList();
	const auto _x = [&](const Float _v) { return _at.x + (std::clamp(_v, _min, _max) - _min) / (_max - _min) * _width; };
	_draw->AddRectFilled(_at, ImVec2(_at.x + _width, _at.y + _height), ImGui::GetColorU32(ImGuiCol_FrameBg));
	if (_deadZone > 0.f)
		_draw->AddRectFilled(ImVec2(_x(_min < 0.f ? -_deadZone : 0.f), _at.y), ImVec2(_x(_deadZone), _at.y + _height),
			EditorTheme::Darken(EditorTheme::GetU32(EditorTheme::Custom::ConsoleWarning)));
	const float _zero = _x(std::clamp(0.f, _min, _max));
	_draw->AddRectFilled(ImVec2(std::min(_zero, _x(_value)), _at.y + 2.f), ImVec2(std::max(_zero, _x(_value)), _at.y + _height - 2.f),
		EditorTheme::GetU32(EditorTheme::Custom::Curve));
}

void InputEditor::DrawResponse(const std::vector<std::shared_ptr<const InputModifier>>& _modifiers, const InputValueType _type, const ImVec2& _size, const Float _marker)
{
	constexpr int POINTS = 48;
	std::array<float, POINTS + 1> _out{};
	float _low = 0.f, _high = 1.f;
	std::vector<InputModifierMemory> _memories(_modifiers.size());
	for (int _i = 0; _i <= POINTS; ++_i)
	{
		std::fill(_memories.begin(), _memories.end(), InputModifierMemory{ });
		const Float _in = static_cast<float>(_i) / POINTS;
		const FVector2 _value = ApplyModifiers(_modifiers, FVector2(_in, 0.f), _type, _memories.data(), 1.f / 60.f);
		_out[static_cast<size_t>(_i)] = _type == InputValueType::Axis2D ? _value.Length() : _value.x;
		_low = std::min(_low, _out[static_cast<size_t>(_i)]);
		_high = std::max(_high, _out[static_cast<size_t>(_i)]);
	}

	const ImVec2 _at = ImGui::GetCursorScreenPos();
	ImGui::Dummy(_size);
	ImDrawList* _draw = ImGui::GetWindowDrawList();
	const ImVec2 _end(_at.x + _size.x, _at.y + _size.y);
	_draw->AddRectFilled(_at, _end, ImGui::GetColorU32(ImGuiCol_FrameBg));
	const auto _point = [&](const float _x, const float _y) { return ImVec2(_at.x + _x * _size.x, _end.y - (_y - _low) / (_high - _low) * _size.y); };
	_draw->AddLine(_point(0.f, 0.f), _point(1.f, 1.f), EditorTheme::GetU32(EditorTheme::Custom::Grid));	// output = input
	for (int _i = 0; _i < POINTS; ++_i)
		_draw->AddLine(_point(static_cast<float>(_i) / POINTS, _out[static_cast<size_t>(_i)]), _point(static_cast<float>(_i + 1) / POINTS, _out[static_cast<size_t>(_i + 1)]),
			EditorTheme::GetU32(EditorTheme::Custom::Curve), 2.f);
	if (_marker >= 0.f)
	{
		const float _m = std::clamp(_marker, 0.f, 1.f);
		_draw->AddCircleFilled(_point(_m, _out[static_cast<size_t>(std::lround(_m * POINTS))]), 4.f, EditorTheme::GetU32(EditorTheme::Custom::ConsoleWarning));
	}
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
		EditorUI::ShowTooltip("Response of the modifiers: how far the input is pushed (0 to 1, left to right) gives this value (bottom to top). The grey line is output = input.");
}

bool InputEditor::DrawParams(InputExtension& _extension, const char* _id)
{
	ImGui::PushID(_id);
	ParamWidgets _widgets;
	_extension.VisitParams(_widgets);
	ImGui::PopID();
	return _widgets.changed;
}

bool InputEditor::DrawContextsPicker(const char* _label, std::string& _contexts)
{
	// "A, B" -> { "A", "B" }
	std::vector<std::string> _names;
	for (size_t _start = 0; _start <= _contexts.size();)
	{
		const size_t _comma = std::min(_contexts.find(',', _start), _contexts.size());
		std::string _name = _contexts.substr(_start, _comma - _start);
		_name.erase(0, _name.find_first_not_of(' '));
		_name.erase(_name.find_last_not_of(' ') + 1);
		if (!_name.empty()) _names.push_back(_name);
		_start = _comma + 1;
	}

	bool _changed = false;
	ImGui::PushID(_label);
	ImGui::TextUnformatted(_label);
	EditorUI::Tooltip("Input contexts (Content/Input) the player gets while this actor plays: added when it starts, removed when it is destroyed.");
	int _remove = -1;
	for (size_t _i = 0; _i < _names.size(); ++_i)
	{
		ImGui::PushID(static_cast<int>(_i));
		const bool _missing = !InputAssets::GetContext(_names[_i]);
		if (_missing) ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Get(EditorTheme::Custom::ConsoleError));
		ImGui::Bullet();
		ImGui::SameLine();
		if (ImGui::SmallButton(_names[_i].c_str())) OpenInputMappingEditor("", _names[_i]);
		if (_missing) ImGui::PopStyleColor();
		EditorUI::Tooltip(_missing ? "No such context in Content/Input: the player will not get it." : "Opens this context in the Input Mapping Editor.");
		ImGui::SameLine();
		if (ImGui::SmallButton("x")) _remove = static_cast<int>(_i);
		EditorUI::Tooltip("Removes this context from the list.");
		ImGui::PopID();
	}
	if (_remove >= 0)
	{
		_names.erase(_names.begin() + _remove);
		_changed = true;
	}
	if (ImGui::BeginCombo("##add", "+ Add context", ImGuiComboFlags_HeightLarge))
	{
		const std::vector<std::string> _all = InputAssets::ListContexts();
		for (const std::string& _name : _all)
			if (std::find(_names.begin(), _names.end(), _name) == _names.end() && ImGui::Selectable(_name.c_str()))
			{
				_names.push_back(_name);
				_changed = true;
			}
		if (_all.empty()) ImGui::TextDisabled("No context yet: Tools > Input Mapping Editor");
		ImGui::EndCombo();
	}
	EditorUI::Tooltip("Adds a context of Content/Input to the list (made in Tools > Input Mapping Editor).");
	ImGui::PopID();

	if (_changed)
	{
		_contexts.clear();
		for (const std::string& _name : _names) _contexts += (_contexts.empty() ? "" : ", ") + _name;
	}
	return _changed;
}
