#pragma once
#include <imgui.h>
#include "EditorNotifications.h"

namespace Krampus::EditorUI
{
	// Sliders of the editor: drag as usual, but a simple click (no movement) turns the slider into a text field to type the value
	// (ImGui only does it with Ctrl+click). The value is left unchanged by the click. Enter validates, Escape cancels.
	// The DragXXX widgets do it by themselves (io.ConfigDragClickToInputText, EditorLayer.cpp).

	namespace Detail
	{
		inline ImGuiID& PendingType()
		{
			static ImGuiID _id = 0;
			return _id;
		}

		// Runs the slider. _before is the value before the click (put back when the click was not a drag).
		template <typename T, typename Slider>
		bool ClickToType(const char* _label, T* _value, Slider _slider)
		{
			ImGuiID& _pending = PendingType();
			const ImGuiID _id = ImGui::GetID(_label);
			if (_pending == _id)
			{
				_pending = 0;
				ImGui::SetKeyboardFocusHere();	// a slider that gets the keyboard focus is a text field
			}

			const T _before = *_value;
			bool _changed = _slider();

			const ImGuiIO& _io = ImGui::GetIO();
			if (ImGui::IsItemDeactivated() && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && ImGui::IsItemHovered()
				&& _io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < 16.f && !_io.KeyCtrl)
			{
				*_value = _before;
				_changed = false;
				_pending = _id;
			}
			return _changed;
		}
	}

	inline bool SliderFloat(const char* _label, float* _value, const float _min, const float _max, const char* _format = "%.3f", const ImGuiSliderFlags _flags = 0)
	{
		return Detail::ClickToType(_label, _value, [&]() { return ImGui::SliderFloat(_label, _value, _min, _max, _format, _flags); });
	}

	inline bool SliderInt(const char* _label, int* _value, const int _min, const int _max, const char* _format = "%d", const ImGuiSliderFlags _flags = 0)
	{
		return Detail::ClickToType(_label, _value, [&]() { return ImGui::SliderInt(_label, _value, _min, _max, _format, _flags); });
	}

	// ---- Motion (EditorWidgets.cpp): short transitions of the editor, set by Settings > Editor > Animations.
	// An animation only changes how a thing looks: the action it shows has already happened, and nothing waits for it.

	/// <summary>Every frame, before the windows: the preferences of the editor, and the states of the last frame not used are dropped.</summary>
	void BeginMotionFrame(const bool& _enabled, const float& _speed, const bool& _reduced);

	/// <returns>
	/// 0 (hidden) to 1 (shown), eased, moving toward _visible in _seconds (times the speed setting). Kept per id while it is asked for
	/// each frame; a change of mind halfway goes back from where it is. Animations off: _visible at once.
	/// </returns>
	float Fade(const ImGuiID& _id, const bool& _visible, const float& _seconds, const bool& _startVisible = false);

	/// <returns>1, or 0 with Reduced Motion: multiplies a movement (slide), never a fade or a color.</returns>
	float MotionScale();

	/// <returns>The time an animation of _seconds lasts with the speed setting (0 when animations are off).</returns>
	float MotionSeconds(const float& _seconds);

	// ---- Tooltips: every value the user can edit has one (English). A long text is wrapped, and it fades in.

	/// <summary>Shows _text now, in a wrapped tooltip. _id: the item it is about (its fade), 0 for none.</summary>
	void ShowTooltip(const char* _text, const ImGuiID& _id = 0);

	/// <summary>The tooltip of the last item (the widget just drawn), after the usual short delay. Works on disabled items too.</summary>
	void Tooltip(const char* _text);

	// ---- States: Info / Success / Warning / Error look the same everywhere, an icon with the color (never the color alone).

	/// <returns>The text color of a state: the text color for Info, else the theme's (Settings > Colors).</returns>
	ImVec4 StateColor(const NotifyType& _type);
	/// <returns>The icon of a state (EditorIcons.h), or "" when the icon font is missing.</returns>
	const char* StateIcon(const NotifyType& _type);

	/// <summary>A message line in its state: its icon, then the text (printf format) in its color.</summary>
	void Status(const NotifyType& _type, const char* _format, ...) IM_FMTARGS(2);

	/// <summary>Something is running (a build, a load): a turning arc as high as the text, still with Reduced Motion.</summary>
	void Spinner();

	// ---- Search fields: the same everywhere, a search icon in the hint, a clear button, Escape empties it.

	/// <summary>A search field as wide as the next item width (SetNextItemWidth, or the default), its clear button included.</summary>
	/// <returns>True when the text changed (typed, cleared).</returns>
	bool SearchField(const char* _id, const char* _hint, char* _buffer, const size_t& _size, const char* _tooltip);

	/// <returns>True when the window titled _name (or "...###_name") was drawn last frame: it is open.</returns>
	bool IsWindowOpen(const char* _name);
}
