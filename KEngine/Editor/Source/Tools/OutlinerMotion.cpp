#include "OutlinerPanel.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "Actors/Actor.h"
#include "UI/Widgets/Widget.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <cmath>

// Small transitions of the World Outliner, on the editor's own motion system (EditorUI::Fade, Settings > Editor > Animations,
// Reduced Motion) and the Outliner's "animations" preference. They only change how things look: every action has already
// happened when its animation starts, nothing waits, nothing clickable moves.

using namespace Krampus;
using namespace Krampus::Outliner;

namespace
{
	constexpr float HOVER_SECONDS	= 0.10f;
	constexpr float SELECT_SECONDS	= 0.12f;
	constexpr float ARROW_SECONDS	= 0.13f;
	constexpr float TOGGLE_SECONDS	= 0.10f;
	constexpr float FLASH_SECONDS	= 0.35f;	// a little longer than the 0.2 s of the brief: at 0.2 it is barely seen
	constexpr float SCROLL_SHARPNESS	= 18.f;	// about 0.15 s to arrive

	bool On() { return Prefs().animations && EditorUI::MotionSeconds(1.f) > 0.f; }

	// 0 -> 1 toward _target; at once when the Outliner's animations are off.
	float Blend(const ImGuiID& _id, const bool& _target, const float& _seconds) { return On() ? EditorUI::Fade(_id, _target, _seconds, _target) : (_target ? 1.f : 0.f); }

	ImU32 WithAlpha(const ImGuiCol& _color, const float& _alpha)
	{
		ImVec4 _value = ImGui::GetStyleColorVec4(_color);
		_value.w *= _alpha;
		return ImGui::GetColorU32(_value);
	}
}

std::string Outliner::RowKey(const Row& _row)
{
	switch (_row.kind)
	{
	case RowKind::Actor:	return "a" + std::to_string(_row.actor->GetId());
	case RowKind::Widget:	return "w" + std::to_string(_row.widget->GetId());
	case RowKind::Folder:	return "f" + _row.folder;
	case RowKind::Scene:	return "scene";
	case RowKind::Hud:		return "hud";
	}
	return "";
}

void Outliner::Flash(const std::string& _key)
{
	if (ImGui::GetTime() - panel.flashTime > FLASH_SECONDS) panel.flashKeys.clear();	// a new burst
	panel.flashKeys.insert(_key);
	panel.flashTime = ImGui::GetTime();
}

void Outliner::DrawRowBackground(const Row& _row, const ImVec2& _min, const ImVec2& _max, const bool& _selected)
{
	const std::string _key = RowKey(_row);
	const bool _hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseHoveringRect(_min, _max);
	const float _hover = Blend(ImGui::GetID((_key + "#hover").c_str()), _hovered && !_selected, HOVER_SECONDS);
	const float _select = Blend(ImGui::GetID((_key + "#select").c_str()), _selected, SELECT_SECONDS);
	ImDrawList* _draw = ImGui::GetWindowDrawList();
	if (_hover > 0.f) _draw->AddRectFilled(_min, _max, WithAlpha(ImGuiCol_HeaderHovered, _hover));
	if (_select > 0.f) _draw->AddRectFilled(_min, _max, WithAlpha(ImGuiCol_Header, _select));

	if (!On() || !panel.flashKeys.contains(_key)) return;
	const float _age = static_cast<float>(ImGui::GetTime() - panel.flashTime) / EditorUI::MotionSeconds(FLASH_SECONDS);
	if (_age >= 1.f) return;
	ImVec4 _flash = EditorTheme::Get(EditorTheme::Custom::Selection);
	_flash.w = 0.45f * (1.f - _age);
	_draw->AddRectFilled(_min, _max, ImGui::GetColorU32(_flash));
}

void Outliner::DrawOpenArrow(const Row& _row, const ImVec2& _position, const ImU32& _color)
{
	// A right-pointing triangle turned by 0 to 90 degrees (open).
	const float _turn = Blend(ImGui::GetID((RowKey(_row) + "#arrow").c_str()), _row.open, ARROW_SECONDS) * 1.5707964f;
	const float _size = ImGui::GetFontSize() * 0.7f * 0.5f;
	const ImVec2 _center(_position.x + ImGui::GetFontSize() * 0.5f, _position.y + ImGui::GetFontSize() * 0.5f);
	const float _cos = std::cos(_turn), _sin = std::sin(_turn);
	const auto _point = [&](const float& _x, const float& _y) { return ImVec2(_center.x + _x * _cos - _y * _sin, _center.y + _x * _sin + _y * _cos); };
	ImGui::GetWindowDrawList()->AddTriangleFilled(_point(_size * 0.75f, 0.f), _point(-_size * 0.5f, -_size * 0.85f), _point(-_size * 0.5f, _size * 0.85f), _color);
}

ImVec4 Outliner::ToggleColor(const char* _id, const bool& _on, const ImVec4& _onColor, const ImVec4& _offColor)
{
	const float _t = Blend(ImGui::GetID((std::string(_id) + "#tween").c_str()), _on, TOGGLE_SECONDS);
	return ImVec4(_offColor.x + (_onColor.x - _offColor.x) * _t, _offColor.y + (_onColor.y - _offColor.y) * _t,
		_offColor.z + (_onColor.z - _offColor.z) * _t, _offColor.w + (_onColor.w - _offColor.w) * _t);
}

float Outliner::MenuAlpha(const ImGuiID& _popup)
{
	return Blend(_popup, ImGui::IsPopupOpen(_popup, ImGuiPopupFlags_None), 0.12f);
}

void Outliner::ScrollTo(const float& _y, const bool& _smooth)
{
	const float _target = std::clamp(_y, 0.f, ImGui::GetScrollMaxY());
	if (_smooth && Prefs().smoothScrolling && On() && EditorUI::MotionScale() > 0.f) { panel.scrollTarget = _target; return; }
	panel.scrollTarget = -1.f;
	ImGui::SetScrollY(_target);
}

void Outliner::UpdateScrolling(const float& _rowH)
{
	const ImGuiIO& _io = ImGui::GetIO();
	// The wheel: the Outliner's own speed, gliding when smooth scrolling is on. Ctrl+wheel is left to whoever uses it.
	if (ImGui::IsWindowHovered() && _io.MouseWheel != 0.f && !_io.KeyCtrl)
	{
		const float _from = panel.scrollTarget >= 0.f ? panel.scrollTarget : ImGui::GetScrollY();	// notches add up
		ScrollTo(_from - _io.MouseWheel * _rowH * 3.f * Prefs().scrollSpeed, true);
	}
	if (panel.scrollTarget < 0.f) return;

	// Moved by something else since the last frame (the scrollbar, a drag near the edge, a jump): that wins at once.
	if (std::abs(ImGui::GetScrollY() - panel.scrollSet) > 1.f && panel.scrollSet >= 0.f) { panel.scrollTarget = -1.f; panel.scrollSet = -1.f; return; }
	const float _y = ImGui::GetScrollY(), _goal = std::clamp(panel.scrollTarget, 0.f, ImGui::GetScrollMaxY());
	// The same speed at any frame rate; at least a pixel a frame, or a high frame rate makes steps ImGui rounds away (never arrives).
	float _step = (_goal - _y) * (1.f - std::exp(-SCROLL_SHARPNESS * _io.DeltaTime));
	if (std::abs(_step) < 1.f) _step = std::copysign(std::min(1.f, std::abs(_goal - _y)), _goal - _y);
	float _next = _y + _step;
	if (std::abs(_goal - _next) < 1.f) { _next = _goal; panel.scrollTarget = -1.f; }
	ImGui::SetScrollY(_next);
	panel.scrollSet = panel.scrollTarget < 0.f ? -1.f : _next;
}
