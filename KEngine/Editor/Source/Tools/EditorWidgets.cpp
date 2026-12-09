#include "EditorWidgets.h"
#include "EditorIcons.h"
#include "EditorTheme.h"
#include <algorithm>
#include <cstdarg>
#include <imgui_internal.h>
#include <unordered_map>

using namespace Krampus;

namespace
{
	constexpr float TOOLTIP_FADE_SECONDS = 0.1f;

	struct Animation
	{
		float	progress	= 0.f;	// 0 hidden, 1 shown, moves at a constant speed (eased when read)
		int		lastFrame	= 0;	// the frame it was last asked for: forgotten once a frame went by without it
	};

	struct MotionState
	{
		bool									enabled		= true;
		float									speed		= 1.f;
		bool									reduced		= false;
		int										frame		= 0;
		std::unordered_map<ImGuiID, Animation>	animations;
	} state;

	float Ease(const float& _x)
	{
		return _x * _x * (3.f - 2.f * _x);
	}
}

void EditorUI::BeginMotionFrame(const bool& _enabled, const float& _speed, const bool& _reduced)
{
	state.enabled = _enabled;
	state.speed = std::clamp(_speed, 0.25f, 4.f);
	state.reduced = _reduced;
	++state.frame;
	std::erase_if(state.animations, [](const auto& _entry) { return _entry.second.lastFrame < state.frame - 1; });
}

float EditorUI::Fade(const ImGuiID& _id, const bool& _visible, const float& _seconds, const bool& _startVisible)
{
	const float _target = _visible ? 1.f : 0.f;
	const float _duration = MotionSeconds(_seconds);
	if (_duration <= 0.f)
	{
		state.animations.erase(_id);
		return _target;
	}

	const auto [_it, _new] = state.animations.try_emplace(_id, Animation { _startVisible ? 1.f : 0.f, state.frame });
	Animation& _animation = _it->second;
	_animation.lastFrame = state.frame;
	const float _step = ImGui::GetIO().DeltaTime / _duration;	// the same time at 30 or 240 frames per second
	_animation.progress = _target > _animation.progress ? std::min(_target, _animation.progress + _step) : std::max(_target, _animation.progress - _step);
	return Ease(_animation.progress);
}

float EditorUI::MotionScale()
{
	return state.enabled && !state.reduced ? 1.f : 0.f;
}

float EditorUI::MotionSeconds(const float& _seconds)
{
	return state.enabled ? _seconds / state.speed : 0.f;
}

void EditorUI::ShowTooltip(const char* _text, const ImGuiID& _id)
{
	if (!_text || !*_text) return;
	const float _alpha = _id ? Fade(_id, true, TOOLTIP_FADE_SECONDS) : 1.f;
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * _alpha);
	if (ImGui::BeginTooltip())
	{
		ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.f);
		ImGui::TextUnformatted(_text);
		ImGui::PopTextWrapPos();
		ImGui::EndTooltip();
	}
	ImGui::PopStyleVar();
}

void EditorUI::Tooltip(const char* _text)
{
	if (!ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) return;
	const ImGuiID _item = ImGui::GetItemID();
	ShowTooltip(_text, _item ? _item : ImGui::GetID(_text));	// a Text has no id: its tooltip text makes one
}

ImVec4 EditorUI::StateColor(const NotifyType& _type)
{
	switch (_type)
	{
	case NotifyType::Success:	return EditorTheme::Get(EditorTheme::Custom::NotifySuccess);
	case NotifyType::Warning:	return EditorTheme::Get(EditorTheme::Custom::ConsoleWarning);
	case NotifyType::Error:		return EditorTheme::Get(EditorTheme::Custom::ConsoleError);
	default:					return ImGui::GetStyleColorVec4(ImGuiCol_Text);
	}
}

const char* EditorUI::StateIcon(const NotifyType& _type)
{
	switch (_type)
	{
	case NotifyType::Success:	return Icons::Get(Icons::Success, "");
	case NotifyType::Warning:	return Icons::Get(Icons::Warning, "");
	case NotifyType::Error:		return Icons::Get(Icons::Error, "");
	default:					return Icons::Get(Icons::Info, "");
	}
}

void EditorUI::Status(const NotifyType& _type, const char* _format, ...)
{
	ImGui::PushStyleColor(ImGuiCol_Text, StateColor(_type));
	const char* _icon = StateIcon(_type);
	if (*_icon)
	{
		ImGui::TextUnformatted(_icon);
		ImGui::SameLine(0.f, 6.f);
	}
	va_list _args;
	va_start(_args, _format);
	ImGui::TextV(_format, _args);
	va_end(_args);
	ImGui::PopStyleColor();
}

void EditorUI::Spinner()
{
	const float _size = ImGui::GetTextLineHeight();
	const ImVec2 _corner = ImGui::GetCursorScreenPos();
	ImGui::Dummy(ImVec2(_size, _size));
	const ImVec2 _center(_corner.x + _size * 0.5f, _corner.y + _size * 0.5f);
	// Reduced Motion or animations off: the arc stands still, it still says "running"
	const float _start = MotionScale() > 0.f ? static_cast<float>(ImGui::GetTime()) * 6.f * state.speed : 0.f;
	ImDrawList* _draw = ImGui::GetWindowDrawList();
	_draw->PathArcTo(_center, _size * 0.36f, _start, _start + 4.4f, 20);
	_draw->PathStroke(ImGui::GetColorU32(ImGuiCol_Text), 0, std::max(1.5f, _size * 0.11f));
}

bool EditorUI::SearchField(const char* _id, const char* _hint, char* _buffer, const size_t& _size, const char* _tooltip)
{
	const float _width = ImGui::CalcItemWidth();	// takes the SetNextItemWidth of the caller
	const float _button = ImGui::GetFrameHeight();
	const float _spacing = ImGui::GetStyle().ItemInnerSpacing.x;
	ImGui::PushID(_id);
	const std::string _hintText = Icons::Label(Icons::Search, _hint);
	ImGui::SetNextItemWidth(std::max(_width - _button - _spacing, 40.f));
	bool _changed = ImGui::InputTextWithHint("##text", _hintText.c_str(), _buffer, _size, ImGuiInputTextFlags_EscapeClearsAll);
	Tooltip(_tooltip);
	ImGui::SameLine(0.f, _spacing);
	ImGui::BeginDisabled(_buffer[0] == 0);	// always there: the field keeps its width while typing
	if (ImGui::Button(Icons::Get(Icons::Clear, "x"), ImVec2(_button, _button)))
	{
		_buffer[0] = 0;
		_changed = true;
	}
	ImGui::EndDisabled();
	Tooltip("Clears the search (Escape in the field does too).");
	ImGui::PopID();
	return _changed;
}

bool EditorUI::IsWindowOpen(const char* _name)
{
	const ImGuiWindow* _window = ImGui::FindWindowByName(_name);
	if (!_window) _window = ImGui::FindWindowByName((std::string("###") + _name).c_str());
	return _window && _window->WasActive;
}
