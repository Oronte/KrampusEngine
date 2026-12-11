#include "InspectorInternal.h"
#include "InspectorSettings.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <unordered_map>

// Small transitions of the Inspector, on the editor's motion system (EditorUI, Settings > Editor > Animations, Reduced Motion) and the
// Inspector's "animations" preference. They only change how things look: the edit has already happened, nothing waits.

using namespace Krampus;
using namespace Krampus::InspectorInternal;

namespace
{
	constexpr float FLASH_SECONDS		= 0.45f;
	constexpr float SCROLL_SHARPNESS	= 18.f;		// about 0.15 s to arrive

	struct MotionState
	{
		std::unordered_map<std::string, double>	flashes;		// key -> when it was flashed
		float									scrollTarget	= -1.f;
		float									scrollSet		= -1.f;	// what we set last frame: another change of the scroll wins
	} motionState;

	bool On() { return InspectorPrefs().animations && EditorUI::MotionSeconds(1.f) > 0.f; }
}

void Krampus::InspectorInternal::Flash(const std::string& _key)
{
	if (On()) motionState.flashes[_key] = ImGui::GetTime();
}

void Krampus::InspectorInternal::DrawFlash(const std::string& _key, const ImVec2& _min, const ImVec2& _max)
{
	const auto _found = motionState.flashes.find(_key);
	if (_found == motionState.flashes.end()) return;
	const float _age = static_cast<float>(ImGui::GetTime() - _found->second) / std::max(0.001f, EditorUI::MotionSeconds(FLASH_SECONDS));
	if (_age >= 1.f || !On()) { motionState.flashes.erase(_found); return; }
	ImVec4 _color = EditorTheme::Get(EditorTheme::Custom::Selection);
	_color.w = 0.4f * (1.f - _age) * (1.f - _age);	// eases out
	ImGui::GetWindowDrawList()->AddRectFilled(_min, _max, ImGui::GetColorU32(_color), ImGui::GetStyle().FrameRounding);
}

void Krampus::InspectorInternal::ScrollHere()
{
	// Same place as SetScrollHereY(0): the cursor at the top of the window.
	const float _target = std::clamp(ImGui::GetCursorPosY() - ImGui::GetStyle().ItemSpacing.y, 0.f, ImGui::GetScrollMaxY());
	if (On() && EditorUI::MotionScale() > 0.f) { motionState.scrollTarget = _target; motionState.scrollSet = -1.f; return; }
	motionState.scrollTarget = -1.f;
	ImGui::SetScrollHereY(0.f);
}

void Krampus::InspectorInternal::UpdateScroll()
{
	if (motionState.scrollTarget < 0.f) return;
	// Moved by something else since last frame (wheel, scrollbar): that wins at once.
	const float _y = ImGui::GetScrollY();
	if (motionState.scrollSet >= 0.f && std::abs(_y - motionState.scrollSet) > 1.f) { motionState.scrollTarget = -1.f; return; }
	const float _goal = std::min(motionState.scrollTarget, ImGui::GetScrollMaxY());
	float _next = _y + (_goal - _y) * (1.f - std::exp(-SCROLL_SHARPNESS * ImGui::GetIO().DeltaTime));	// same speed at any frame rate
	if (std::abs(_goal - _next) < 0.5f) { _next = _goal; motionState.scrollTarget = -1.f; }
	ImGui::SetScrollY(_next);
	motionState.scrollSet = _next;
}
