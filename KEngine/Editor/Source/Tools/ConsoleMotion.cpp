#include "ConsoleInternal.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include <imgui_internal.h>
#include <cmath>

// Small transitions of the Console, on the editor's motion system (EditorUI::Fade / MotionSeconds: Settings > Editor > Animations,
// speed, Reduced Motion) and the Console's own "animations" and "smoothScrolling" preferences. They only change how things look:
// every action has already happened when its animation starts, nothing waits, nothing clickable moves. Only the rows on screen
// animate (hover, selection): a burst of new lines costs nothing more.

using namespace Krampus;
using namespace Krampus::Console;

namespace
{
	constexpr float HOVER_SECONDS		= 0.10f;
	constexpr float SELECT_SECONDS		= 0.12f;
	constexpr float TOGGLE_SECONDS		= 0.10f;
	constexpr float MENU_SECONDS		= 0.12f;
	constexpr float FLASH_SECONDS		= 0.35f;	// a line reached by F3 / F4 / a bookmark: longer than a hover, or it is not seen
	constexpr float COMMAND_SECONDS		= 0.45f;	// the border of the command line after Enter
	constexpr float SCROLL_SHARPNESS	= 18.f;		// about 0.15 s to arrive

	ImU32 WithAlpha(ImGuiCol _color, float _alpha)
	{
		ImVec4 _value = ImGui::GetStyleColorVec4(_color);
		_value.w *= _alpha;
		return ImGui::GetColorU32(_value);
	}
}

bool Console::MotionOn()
{
	return panel.settings && panel.settings->animations && EditorUI::MotionSeconds(1.f) > 0.f;
}

float Console::Blend(ImGuiID _id, bool _target, float _seconds)
{
	return MotionOn() ? EditorUI::Fade(_id, _target, _seconds, _target) : (_target ? 1.f : 0.f);
}

float Console::Since(double _start, float _seconds)
{
	if (!MotionOn()) return 1.f;
	const float _duration = EditorUI::MotionSeconds(_seconds);
	return _duration <= 0.f ? 1.f : std::clamp(static_cast<float>(ImGui::GetTime() - _start) / _duration, 0.f, 1.f);
}

void Console::PushRowColors()
{
	// The Selectable draws nothing itself: DrawRowBackground fades its hover and selection.
	for (const ImGuiCol _color : { ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive }) ImGui::PushStyleColor(_color, ImVec4(0.f, 0.f, 0.f, 0.f));
}

void Console::PopRowColors()
{
	ImGui::PopStyleColor(3);
}

void Console::DrawRowBackground(uint64_t _position, uint32_t _line, bool _selected)
{
	const ImVec2 _min = ImGui::GetItemRectMin(), _max = ImGui::GetItemRectMax();
	const bool _hovered = ImGui::IsItemHovered();
	const std::string _key = std::to_string(_position) + ":" + std::to_string(_line);
	const float _hover = Blend(ImGui::GetID((_key + "#hover").c_str()), _hovered && !_selected, HOVER_SECONDS);
	const float _select = Blend(ImGui::GetID((_key + "#select").c_str()), _selected, SELECT_SECONDS);
	float _flash = 0.f;
	if (_position == panel.flashRow && MotionOn())
		if (const float _age = Since(panel.flashTime, FLASH_SECONDS); _age < 1.f) _flash = 1.f - _age;
	if (_hover <= 0.f && _select <= 0.f && _flash <= 0.f) return;

	ImGui::TablePushBackgroundChannel();	// under the text of every column
	ImDrawList* _draw = ImGui::GetWindowDrawList();
	if (_hover > 0.f) _draw->AddRectFilled(_min, _max, WithAlpha(ImGuiCol_HeaderHovered, _hover));
	if (_select > 0.f) _draw->AddRectFilled(_min, _max, WithAlpha(ImGuiCol_Header, _select));
	if (_flash > 0.f)
	{
		ImVec4 _color = EditorTheme::Get(EditorTheme::Custom::Selection);
		_color.w = 0.45f * _flash;
		_draw->AddRectFilled(_min, _max, ImGui::GetColorU32(_color));
	}
	ImGui::TablePopBackgroundChannel();
}

void Console::FlashRow(uint64_t _position)
{
	panel.flashRow = _position;
	panel.flashTime = ImGui::GetTime();
}

ImVec4 Console::ToggleColor(const char* _id, bool _on, const ImVec4& _onColor, const ImVec4& _offColor)
{
	const float _t = Blend(ImGui::GetID((std::string(_id) + "#tween").c_str()), _on, TOGGLE_SECONDS);
	return ImVec4(_offColor.x + (_onColor.x - _offColor.x) * _t, _offColor.y + (_onColor.y - _offColor.y) * _t,
		_offColor.z + (_onColor.z - _offColor.z) * _t, _offColor.w + (_onColor.w - _offColor.w) * _t);
}

float Console::MenuAlpha(ImGuiID _popup)
{
	return std::max(Blend(_popup, ImGui::IsPopupOpen(_popup, ImGuiPopupFlags_None), MENU_SECONDS), 0.05f);	// never fully invisible: no lost click
}

void Console::CommandDone(bool _ok)
{
	panel.commandTime = ImGui::GetTime();
	panel.commandOk = _ok;
}

void Console::DrawCommandFeedback()
{
	if (!MotionOn()) return;
	const float _age = Since(panel.commandTime, COMMAND_SECONDS);
	if (_age >= 1.f) return;
	ImVec4 _color = panel.commandOk ? EditorTheme::Get(EditorTheme::Custom::NotifySuccess) : EditorTheme::Get(EditorTheme::Custom::ConsoleError);
	_color.w *= 1.f - _age;
	ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), ImGui::GetColorU32(_color), ImGui::GetStyle().FrameRounding, 0, 1.5f);
}

bool Console::SmoothScrolling()
{
	return panel.settings && panel.settings->smoothScrolling && MotionOn() && EditorUI::MotionScale() > 0.f;	// a glide is a movement: off with Reduced Motion
}

void Console::ScrollTo(float _y, bool _smooth)
{
	if (_smooth && SmoothScrolling()) { panel.scrollTarget = std::max(0.f, _y); return; }	// clamped each frame: the list may grow meanwhile
	panel.scrollTarget = panel.scrollSet = -1.f;
	ImGui::SetScrollY(std::clamp(_y, 0.f, ImGui::GetScrollMaxY()));
}

void Console::UpdateScrolling(float _rowHeight)
{
	ImGuiWindow* _window = ImGui::GetCurrentWindow();	// the list's own scrolling window (inside the table)
	const ImGuiIO& _io = ImGui::GetIO();
	if (!SmoothScrolling()) { panel.scrollTarget = panel.scrollSet = -1.f; return; }
	_window->Flags |= ImGuiWindowFlags_NoScrollWithMouse;	// read by ImGui at the next frame's start: the wheel is handled below

	if (ImGui::IsWindowHovered() && !_io.KeyCtrl)
	{
		if (_io.MouseWheelH != 0.f || (_io.KeyShift && _io.MouseWheel != 0.f))	// sideways (Raw, Detailed, Table): at once
			ImGui::SetScrollX(ImGui::GetScrollX() - (_io.MouseWheelH != 0.f ? _io.MouseWheelH : _io.MouseWheel) * _rowHeight * 6.f);
		else if (_io.MouseWheel != 0.f)
		{
			const float _from = panel.scrollTarget >= 0.f ? std::min(panel.scrollTarget, ImGui::GetScrollMaxY()) : ImGui::GetScrollY();	// notches add up
			ScrollTo(_from - _io.MouseWheel * _rowHeight * 3.f, true);
		}
	}
	if (panel.scrollTarget < 0.f) return;

	// Moved by something else since the last frame (the scrollbar, a key, a jump): that wins at once.
	if (panel.scrollSet >= 0.f && std::abs(ImGui::GetScrollY() - panel.scrollSet) > 1.f) { panel.scrollTarget = panel.scrollSet = -1.f; return; }
	const float _y = ImGui::GetScrollY(), _goal = std::min(panel.scrollTarget, ImGui::GetScrollMaxY());
	// The same speed at any frame rate; at least a pixel a frame, or a high frame rate makes steps ImGui rounds away (never arrives).
	float _step = (_goal - _y) * (1.f - std::exp(-SCROLL_SHARPNESS * _io.DeltaTime));
	if (std::abs(_step) < 1.f) _step = std::copysign(std::min(1.f, std::abs(_goal - _y)), _goal - _y);
	float _next = _y + _step;
	if (std::abs(_goal - _next) < 1.f) { _next = _goal; panel.scrollTarget = -1.f; }
	ImGui::SetScrollY(_next);
	panel.scrollSet = panel.scrollTarget < 0.f ? -1.f : _next;
}

void Console::ShiftScroll(float _pixels)
{
	if (panel.scrollTarget >= 0.f) panel.scrollTarget = std::max(0.f, panel.scrollTarget + _pixels);
	if (panel.scrollSet >= 0.f) panel.scrollSet = std::max(0.f, panel.scrollSet + _pixels);
}
