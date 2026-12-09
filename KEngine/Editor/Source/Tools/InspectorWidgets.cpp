#include "EditorContext.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "EditorIcons.h"
#include "InspectorInternal.h"
#include "InspectorValues.h"
#include "InspectorMultiEdit.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <format>

using namespace Krampus;

// The number, vector, color and transform fields of the Inspector.
namespace Krampus::InspectorInternal
{
	namespace
	{
		// The field typed in: a click without moving (or Ctrl+click) turns a drag field into a text field that takes calculations.
		struct NumberEditState
		{
			ImGuiID		id		= 0;
			char		text[64] = "";
			bool		focus	= false;	// the field takes the keyboard next frame
			int			frame	= 0;		// when it started: a field that never got the keyboard gives up
		} numberEdit;

		struct TransformState
		{
			bool	scaleLocked	= false;	// x and y of the scale move together
		} transformState;

		const char* ResetGlyph() { return EditorTheme::Symbol("\xE2\x86\xBA", "R"); }	// an arrow turning back
	}

	bool g_numberDragged = false;

	bool DragNumber(const char* _id, double& _value, const float _speed, const double _min, const double _max, const char* _format, const bool _integer)
	{
		const ImGuiID _imguiId = ImGui::GetID(_id);
		const bool _limited = _min < _max;
		if (numberEdit.id == _imguiId)
		{
			if (numberEdit.focus) { ImGui::SetKeyboardFocusHere(); numberEdit.focus = false; }
			const bool _entered = ImGui::InputText(_id, numberEdit.text, sizeof(numberEdit.text), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
			EditorUI::Tooltip("A number or a calculation: 256/2, 10*3 + 4, -(1+2). Enter or a click elsewhere applies it, Esc cancels.");
			const bool _done = _entered || ImGui::IsItemDeactivated() || (!ImGui::IsItemActive() && ImGui::GetFrameCount() > numberEdit.frame + 2);
			if (!_done) return false;
			numberEdit.id = 0;
			if (ImGui::IsKeyPressed(ImGuiKey_Escape)) return false;
			const std::optional<double> _result = InspectorValues::Evaluate(numberEdit.text);
			if (!_result)
			{
				Notify(std::string("Not a number: ") + numberEdit.text, NotifyType::Warning);
				return false;
			}
			double _new = _integer ? std::round(*_result) : *_result;
			if (_limited) _new = std::clamp(_new, _min, _max);
			const bool _changed = _new != _value;
			_value = _new;
			return _changed;
		}

		std::string _format2 = _format;
		if (_integer) if (const size_t _at = _format2.find("%d"); _at != std::string::npos) _format2.replace(_at, 2, "%.0f");
		const double _before = _value;
		bool _changed = ImGui::DragScalar(_id, ImGuiDataType_Double, &_value, _speed, _limited ? &_min : nullptr, _limited ? &_max : nullptr, _format2.c_str(),
			ImGuiSliderFlags_NoInput | (_limited ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None));
		if (_integer) _value = std::round(_value);
		if (_changed) g_numberDragged = true;

		const ImGuiIO& _io = ImGui::GetIO();
		const bool _clickedWithCtrl = ImGui::IsItemClicked(ImGuiMouseButton_Left) && _io.KeyCtrl;
		const bool _clickedStill = ImGui::IsItemDeactivated() && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && ImGui::IsItemHovered()
			&& _io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < 16.f;
		if (_clickedWithCtrl || _clickedStill)
		{
			_value = _before;	// a click is not a drag
			_changed = false;
			numberEdit.id = _imguiId;
			numberEdit.focus = true;
			numberEdit.frame = ImGui::GetFrameCount();
			std::snprintf(numberEdit.text, sizeof(numberEdit.text), _integer ? "%.0f" : "%.9g", _value);
		}
		return _changed;
	}

	// The label of an ImGui id ("Position##x" -> "Position"), drawn after the fields like ImGui does.
	void DrawLabel(const char* _label)
	{
		const char* _end = ImGui::FindRenderedTextEnd(_label);
		if (_end == _label) return;
		ImGui::SameLine(0.f, ImGui::GetStyle().ItemInnerSpacing.x);
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(_label, _end);
	}

	bool DragAxes(const char* _label, double* _values, const int _count, const float _speed, const double _min, const double _max, const char* _format,
		const bool _integer, const float _rightReserve, const bool* _mixedAxes)
	{
		static const char* AXES[] = { "X", "Y", "Z", "W" };
		static const EditorTheme::Custom COLORS[] = { EditorTheme::Custom::GizmoX, EditorTheme::Custom::GizmoY };
		bool _changed = false;
		ImGui::PushID(_label);
		ImGui::BeginGroup();
		const float _spacing = ImGui::GetStyle().ItemInnerSpacing.x;
		const float _each = std::max(20.f, (ImGui::CalcItemWidth() - _rightReserve - _spacing * (_count - 1)) / _count);
		for (int _i = 0; _i < _count; ++_i)
		{
			if (_i > 0) ImGui::SameLine(0.f, _spacing);
			ImGui::SetNextItemWidth(_each);
			_changed |= DragNumber((std::string("##") + AXES[_i]).c_str(), _values[_i], _speed, _min, _max, _mixedAxes && _i < 2 && _mixedAxes[_i] ? "--" : _format, _integer);
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip) && !ImGui::IsItemActive()) EditorUI::ShowTooltip(AXES[_i]);
			// The axis, as on the gizmo: a colored edge on the left of its field (and its letter in the tooltip: never the color alone).
			if (_count >= 2 && _i < 2)
			{
				const ImVec2 _min2 = ImGui::GetItemRectMin(), _max2 = ImGui::GetItemRectMax();
				ImGui::GetWindowDrawList()->AddRectFilled(_min2, ImVec2(_min2.x + 3.f, _max2.y), EditorTheme::GetU32(COLORS[_i]), ImGui::GetStyle().FrameRounding, ImDrawFlags_RoundCornersLeft);
			}
		}
		ImGui::EndGroup();
		ImGui::PopID();
		return _changed;
	}

	bool DrawColorField(const char* _label, Color& _color)
	{
		bool _changed = false;
		ImGui::PushID(_label);
		ImGui::BeginGroup();
		float _components[4] = { _color.r / 255.f, _color.g / 255.f, _color.b / 255.f, _color.a / 255.f };
		const auto _toColor = [&]() {
			const auto _byte = [](const float _f) { return static_cast<std::uint8_t>(std::clamp(_f, 0.f, 1.f) * 255.f + 0.5f); };
			_color = Color(_byte(_components[0]), _byte(_components[1]), _byte(_components[2]), _byte(_components[3]));
		};
		// The swatch opens the picker (wheel, RGB / HSV / hex, alpha); the field takes "#RRGGBB" or "#RRGGBBAA".
		if (ImGui::ColorEdit4("##swatch", _components, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_NoOptions
			| ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf | ImGuiColorEditFlags_Uint8 | ImGuiColorEditFlags_DisplayRGB))
		{
			_toColor();
			_changed = true;
		}
		EditorUI::Tooltip("Click: the color picker (wheel, RGB, HSV, alpha).");
		ImGui::SameLine(0.f, ImGui::GetStyle().ItemInnerSpacing.x);
		char _hex[12];
		std::snprintf(_hex, sizeof(_hex), "%s", InspectorValues::HexOfColor({ _color.r, _color.g, _color.b, _color.a }).c_str());
		ImGui::SetNextItemWidth(std::max(40.f, ImGui::CalcItemWidth() - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemInnerSpacing.x));
		const bool _entered = ImGui::InputText("##hex", _hex, sizeof(_hex), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_CharsUppercase);
		if (_entered || ImGui::IsItemDeactivatedAfterEdit())
		{
			if (const auto _parsed = InspectorValues::ParseHexColor(_hex))
			{
				_color = Color(_parsed->r, _parsed->g, _parsed->b, _parsed->a);
				_changed = true;
			}
			else Notify(std::string("Not a color: ") + _hex + " (use #RRGGBB or #RRGGBBAA)", NotifyType::Warning);
		}
		EditorUI::Tooltip(std::format("Hexadecimal: #RRGGBB or #RRGGBBAA (alpha last).\nR {}  G {}  B {}  A {}", _color.r, _color.g, _color.b, _color.a).c_str());
		ImGui::EndGroup();
		ImGui::PopID();
		DrawLabel(_label);
		return _changed;
	}

	// A child shows (and edits) its place in its parent, like the gizmo moves it in the world.
	// Several actors selected (g_peers): a value that differs shows "--", a drag moves each by the same amount, a typed value is set
	// on the axis typed only, a reset resets all.
	void DrawTransform(ITransformable& _actor)
	{
		const bool _local = _actor.HasParentTransform();
		Transform _transform = _actor.GetLocalTransform();
		std::vector<ITransformable*> _peers;
		for (IGameObject* _peer : g_peers)
			if (ITransformable* _transformable = dynamic_cast<ITransformable*>(_peer); _transformable && _transformable != &_actor) _peers.push_back(_transformable);
		bool _mixedPosition[2] = { false, false }, _mixedRotation[1] = { false }, _mixedScale[2] = { false, false };
		for (ITransformable* _peer : _peers)
		{
			const Transform _other = _peer->GetLocalTransform();
			_mixedPosition[0] |= _other.position.x != _transform.position.x;
			_mixedPosition[1] |= _other.position.y != _transform.position.y;
			_mixedRotation[0] |= _other.rotation.ToDegrees() != _transform.rotation.ToDegrees();
			_mixedScale[0] |= _other.scale.x != _transform.scale.x;
			_mixedScale[1] |= _other.scale.y != _transform.scale.y;
		}
		const auto _mixedOf = [&](const bool* _axes) -> const bool* { return _peers.empty() ? nullptr : _axes; };
		// What the others get: the same move (drag) or the typed value, on what changed only (InspectorMultiEdit::EditedValue).
		const auto _vectorOn = [&](const FVector2& _before, const FVector2& _after, const FVector2& _own)
		{
			return std::get<FVector2>(InspectorMultiEdit::EditedValue(_before, _after, _own, g_numberDragged));
		};

		if (_local) ImGui::TextDisabled("In the parent (local)");
		const std::string _world = _local ? std::format("\nIn the world: {:.1f}, {:.1f}, rotation {:.1f}", _actor.GetPosition().x, _actor.GetPosition().y,
			static_cast<float>(_actor.GetRotation().ToDegrees())) : std::string();
		const std::string _several = _peers.empty() ? std::string() : std::format("\n{} actors: a drag moves each by the same amount, a typed value is set on all.", _peers.size() + 1);
		const float _button = ImGui::GetFrameHeight();
		const float _spacing = ImGui::GetStyle().ItemInnerSpacing.x;
		const auto _resetButton = [&](const char* _id, const bool _show, const char* _tooltip)
		{
			ImGui::SameLine(0.f, _spacing);
			if (!_show) { ImGui::Dummy(ImVec2(_button, _button)); return false; }	// keeps the labels aligned
			const bool _clicked = ImGui::Button((std::string(ResetGlyph()) + _id).c_str(), ImVec2(_button, _button));
			EditorUI::Tooltip(_tooltip);
			return _clicked;
		};
		const auto _forAll = [&](const auto& _change)	// the shown actor and the others
		{
			_change(_actor);
			for (ITransformable* _peer : _peers) _change(*_peer);
		};

		g_numberDragged = false;
		double _position[2] = { _transform.position.x, _transform.position.y };
		if (DragAxes("Position", _position, 2, 0.5f, 0.0, 0.0, "%.2f px", false, _button + _spacing, _mixedOf(_mixedPosition)))
		{
			RecordEdit("Move", KeyOf(&_actor, "position"));
			const FVector2 _before = _transform.position, _after(static_cast<float>(_position[0]), static_cast<float>(_position[1]));
			_forAll([&](ITransformable& _target) { Transform _t = _target.GetLocalTransform(); _t.position = _vectorOn(_before, _after, _t.position); _target.SetLocalTransform(_t); });
		}
		EditorUI::Tooltip(("Position in pixels (x right, y down)" + std::string(_local ? ", from the parent." : ".") + " Click a field to type a value or a calculation." + _world + _several).c_str());
		const bool _anyMoved = _transform.position.x != 0.f || _transform.position.y != 0.f || _mixedPosition[0] || _mixedPosition[1];
		if (_resetButton("##position", _anyMoved, "Back to 0, 0."))
		{
			RecordEdit("Reset position");
			_forAll([](ITransformable& _target) { Transform _t = _target.GetLocalTransform(); _t.position = FVector2(0.f, 0.f); _target.SetLocalTransform(_t); });
		}
		DrawLabel("Position");

		g_numberDragged = false;
		double _rotation[1] = { _transform.rotation.ToDegrees() };
		if (DragAxes("Rotation", _rotation, 1, 0.5f, 0.0, 0.0, "%.2f \xC2\xB0", false, _button + _spacing, _mixedOf(_mixedRotation)))
		{
			RecordEdit("Rotate", KeyOf(&_actor, "rotation"));
			const float _before = _transform.rotation.ToDegrees(), _after = static_cast<float>(_rotation[0]);
			_forAll([&](ITransformable& _target)
			{
				Transform _t = _target.GetLocalTransform();
				_t.rotation = Angle::FromDegrees(std::get<float>(InspectorMultiEdit::EditedValue(_before, _after, static_cast<float>(_t.rotation.ToDegrees()), g_numberDragged)));
				_target.SetLocalTransform(_t);
			});
		}
		EditorUI::Tooltip(("Rotation in degrees, clockwise (0 = facing right)" + std::string(_local ? ", added to the parent's." : ".") + _world + _several).c_str());
		if (_resetButton("##rotation", _rotation[0] != 0.0 || _mixedRotation[0], "Back to 0 degrees."))
		{
			RecordEdit("Reset rotation");
			_forAll([](ITransformable& _target) { Transform _t = _target.GetLocalTransform(); _t.rotation = Angle::FromDegrees(0.f); _target.SetLocalTransform(_t); });
		}
		DrawLabel("Rotation");

		g_numberDragged = false;
		double _scale[2] = { _transform.scale.x, _transform.scale.y };
		if (DragAxes("Scale", _scale, 2, 0.01f, 0.0, 0.0, "%.3f", false, (_button + _spacing) * 2.f, _mixedOf(_mixedScale)))
		{
			// Locked: the other axis follows in proportion (from 0 it takes the same value).
			if (transformState.scaleLocked)
			{
				const int _moved = _scale[0] != _transform.scale.x ? 0 : 1;
				const double _old = _moved == 0 ? _transform.scale.x : _transform.scale.y;
				const double _otherOld = _moved == 0 ? _transform.scale.y : _transform.scale.x;
				_scale[1 - _moved] = _old != 0.0 ? _otherOld * _scale[_moved] / _old : _scale[_moved];
			}
			RecordEdit("Scale", KeyOf(&_actor, "scale"));
			const FVector2 _before = _transform.scale, _after(static_cast<float>(_scale[0]), static_cast<float>(_scale[1]));
			_forAll([&](ITransformable& _target) { Transform _t = _target.GetLocalTransform(); _t.scale = _vectorOn(_before, _after, _t.scale); _target.SetLocalTransform(_t); });
		}
		EditorUI::Tooltip(("Size multiplier on x and y (1 = normal, -1 = mirrored). The components and the children are scaled too." + _world + _several).c_str());
		ImGui::SameLine(0.f, _spacing);
		if (ImGui::Button((std::string(Icons::Get(transformState.scaleLocked ? Icons::Lock : Icons::Unlock, transformState.scaleLocked ? "L" : "U")) + "##scaleLock").c_str(), ImVec2(_button, _button)))
			transformState.scaleLocked = !transformState.scaleLocked;
		EditorUI::Tooltip(transformState.scaleLocked ? "Proportions locked: x and y change together. Click to unlock." : "Click to lock the proportions: x and y change together.");
		if (_resetButton("##scale", _transform.scale.x != 1.f || _transform.scale.y != 1.f || _mixedScale[0] || _mixedScale[1], "Back to 1, 1."))
		{
			RecordEdit("Reset scale");
			_forAll([](ITransformable& _target) { Transform _t = _target.GetLocalTransform(); _t.scale = FVector2(1.f, 1.f); _target.SetLocalTransform(_t); });
		}
		DrawLabel("Scale");
	}
}
