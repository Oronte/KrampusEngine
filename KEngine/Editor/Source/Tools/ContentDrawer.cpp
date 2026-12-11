#include "EditorContext.h"
#include "EditorWidgets.h"
#include "EditorIcons.h"
#include "EditorTheme.h"
#include "EditorPanels.h"
#include "Shortcuts.h"
#include <imgui.h>
#include <imgui_internal.h>
#include "ContentBrowser.h"

// The Content Drawer (like Unreal's): a Content browser that slides up from the bottom of the editor and hides again, its folder,
// search, filters, selection and scroll kept. It is one of the browsers (BrowserState::drawer): it shares all their code.
using namespace Krampus;
using namespace Krampus::ContentInternal;

namespace
{
	struct DrawerState
	{
		bool	toggle			= false;	// asked by the shortcut, the command or the status bar button
		bool	focusNext		= false;
		bool	shown			= false;	// mirror for the status bar button
		bool	buttonHovered	= false;	// a press on the button is not a click outside
		bool	dock			= false;
	} state;

	constexpr float SLIDE_SECONDS = 0.22f;
	constexpr float GRIP = 6.f;
}

void Krampus::ToggleContentDrawer()
{
	state.toggle = true;
}

void Krampus::DrawContentDrawerButton()
{
	const bool _shown = state.shown;
	if (_shown) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
	const bool _pressed = ImGui::SmallButton(Icons::Label(Icons::Folder, "Content Drawer").c_str());
	if (_shown) ImGui::PopStyleColor();
	state.buttonHovered = ImGui::IsItemHovered();
	EditorUI::Tooltip(("Opens or hides the Content Drawer: the Content browser, sliding up from the bottom (" + Shortcuts::Text("Content Drawer") + ").").c_str());
	if (_pressed) ToggleContentDrawer();
}

bool ContentInternal::BeginDrawer(BrowserState& _browser)
{
	if (state.toggle)
	{
		state.toggle = false;
		_browser.drawerShown = !_browser.drawerShown;
		state.focusNext = _browser.drawerShown;
	}
	state.shown = _browser.drawerShown;
	const float _shown = EditorUI::Fade(ImHashStr("ContentDrawer"), _browser.drawerShown, SLIDE_SECONDS);
	if (_shown <= 0.f) return false;

	const ImGuiViewport* _viewport = ImGui::GetMainViewport();
	_browser.drawerHeight = std::clamp(_browser.drawerHeight, 120.f, std::max(120.f, _viewport->WorkSize.y * 0.9f));
	const float _slide = (1.f - _shown) * _browser.drawerHeight * EditorUI::MotionScale();	// Reduced Motion: a fade in place
	ImGui::SetNextWindowPos(ImVec2(_viewport->WorkPos.x, _viewport->WorkPos.y + _viewport->WorkSize.y - _browser.drawerHeight + _slide));
	ImGui::SetNextWindowSize(ImVec2(_viewport->WorkSize.x, _browser.drawerHeight));
	ImGui::SetNextWindowViewport(_viewport->ID);
	if (state.focusNext) { ImGui::SetNextWindowFocus(); state.focusNext = false; }
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, _shown);
	ImGui::Begin(_browser.WindowName().c_str(), nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize
		| ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);

	// The top edge: dragged, the height.
	const ImVec2 _top = ImGui::GetWindowPos();
	ImGui::SetCursorScreenPos(_top);
	ImGui::InvisibleButton("##height", ImVec2(ImGui::GetWindowWidth(), GRIP));
	const bool _grip = ImGui::IsItemHovered() || ImGui::IsItemActive();
	if (_grip) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
	if (ImGui::IsItemActive()) _browser.drawerHeight -= ImGui::GetIO().MouseDelta.y;
	EditorUI::Tooltip("Drag: the height of the drawer.");
	ImGui::GetWindowDrawList()->AddLine(ImVec2(_top.x, _top.y + 1.f), ImVec2(_top.x + ImGui::GetWindowWidth(), _top.y + 1.f),
		ImGui::GetColorU32(_grip ? ImGuiCol_SeparatorActive : ImGuiCol_Separator), _grip ? 3.f : 1.f);
	ImGui::SetCursorScreenPos(ImVec2(_top.x + ImGui::GetStyle().WindowPadding.x, _top.y + ImGui::GetStyle().WindowPadding.y));

	// Its own buttons, at the right of a title line.
	ImGui::AlignTextToFramePadding();
	ImGui::TextDisabled("Content Drawer");
	const float _buttons = ImGui::CalcTextSize("Dock in Layout").x + ImGui::GetFrameHeight() * 2.f + ImGui::GetStyle().FramePadding.x * 2.f + ImGui::GetStyle().ItemSpacing.x * 2.f;
	ImGui::SameLine(ImGui::GetContentRegionMax().x - _buttons);
	const bool _pinned = _browser.drawerPinned;	// the click changes it: the pop must match the push
	if (_pinned) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
	if (ImGui::Button(Icons::Get(Icons::Pin, "P"), ImVec2(ImGui::GetFrameHeight(), 0.f))) _browser.drawerPinned = !_pinned;
	if (_pinned) ImGui::PopStyleColor();
	EditorUI::Tooltip(_browser.drawerPinned ? "Pinned: stays open on a click outside and Escape. Click: unpin." : "Pin: stays open on a click outside and Escape.");
	ImGui::SameLine();
	if (ImGui::Button("Dock in Layout")) state.dock = true;
	EditorUI::Tooltip("Opens a Content browser panel on this folder (it docks like the others) and hides the drawer.");
	ImGui::SameLine();
	if (ImGui::Button(Icons::Get(Icons::Clear, "x"), ImVec2(ImGui::GetFrameHeight(), 0.f))) _browser.drawerShown = false;
	EditorUI::Tooltip(("Hides the drawer (" + Shortcuts::Text("Content Drawer") + "). Its folder, search and selection stay.").c_str());
	return true;
}

bool ContentInternal::EndDrawer(BrowserState& _browser)
{
	const bool _hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
	const bool _focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
	ImGui::End();
	ImGui::PopStyleVar();

	// Never closed while something of it is in progress: a menu or a window (rename, delete, import), a drag, the height.
	const bool _busy = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) || ImGui::GetDragDropPayload() != nullptr
		|| ImGui::IsMouseDragging(ImGuiMouseButton_Left) || state.buttonHovered;
	if (_browser.drawerShown && !_browser.drawerPinned && !_busy)
	{
		if (_focused && ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::GetIO().WantTextInput) _browser.drawerShown = false;
		if (!_hovered && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right))) _browser.drawerShown = false;
	}
	if (!state.dock) return false;
	state.dock = false;
	_browser.drawerShown = false;
	return true;
}
