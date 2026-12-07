#pragma once
#include "Utilities/Math/Vector2D.h"
#include "Managers/InputState.h"

namespace Krampus
{

	/// <summary>The kind of value an action gives: a button, one axis or two.</summary>
	enum class InputValueType : std::uint8_t { Bool, Axis1D, Axis2D };

	/// <summary>
	/// The value of an action. Stored as a vector whatever the type: Bool and Axis1D use x only.
	/// Ranges: Bool 0 or 1, axes [-1, 1] (a trigger [0, 1]) once the bindings are summed and clamped.
	/// </summary>
	struct InputActionValue
	{
		InputValueType	type	= InputValueType::Bool;
		FVector2		value;

		/// <summary>Length for Axis2D, |x| otherwise: how much the action is actuated.</summary>
		[[nodiscard]] Float Magnitude() const { return type == InputValueType::Axis2D ? value.Length() : std::abs(value.x); }
		[[nodiscard]] Bool IsNonZero() const { return Magnitude() > 0.f; }

		/// <summary>The value as Bool (actuated), Float (x) or FVector2. Any type can be read as any other, without surprise:
		/// a Bool read as Float is 0 or 1, an Axis1D read as FVector2 is (x, 0).</summary>
		template<typename T> [[nodiscard]] T Get() const
		{
			if constexpr (std::is_same_v<T, Bool>) return IsNonZero();
			else if constexpr (std::is_same_v<T, Float>) return value.x;
			else
			{
				static_assert(std::is_same_v<T, FVector2>, "InputActionValue::Get: Bool, Float or FVector2");
				return type == InputValueType::Axis2D ? value : FVector2(value.x, 0.f);
			}
		}

		bool operator==(const InputActionValue&) const = default;
	};

	/// <summary>
	/// The moments of an action (like Unreal's ETriggerEvent). Each frame an action is None, Ongoing (its triggers are
	/// being met: a Hold not long enough yet) or Triggered; the change from last frame gives the events:
	///   None -> Ongoing: Started, Ongoing        None -> Triggered: Started, Triggered
	///   Ongoing -> Ongoing: Ongoing              Ongoing -> Triggered: Triggered        Ongoing -> None: Canceled
	///   Triggered -> Triggered: Triggered        Triggered -> Ongoing: Ongoing          Triggered -> None: Completed
	/// </summary>
	enum class InputTriggerEvent : std::uint8_t { None, Started, Ongoing, Triggered, Completed, Canceled };

	/// <summary>The state of the triggers of an action this frame.</summary>
	enum class InputTriggerState : std::uint8_t { None, Ongoing, Triggered };

	/// <summary>
	/// A physical input a binding reads. Text form (files, editor): "Key.Space" (key of the layout: Z on AZERTY),
	/// "Scan.W" (physical place), "Mouse.Left", "Wheel.Vertical", "Pad.A", "Pad.LeftX", "Pad.LeftStick"...
	/// </summary>
	struct InputSource
	{
		enum class Kind : std::uint8_t { None, Key, Scancode, MouseButton, MouseWheel, GamepadButton, GamepadAxis, GamepadStick };

		// Gamepad parts by their place on a standard (Xbox) pad, whatever the brand (InputState.h).
		using PadButton = GamepadButton;
		using PadAxis = GamepadAxis;
		enum class PadStick : std::uint8_t { Left, Right, DPad, Count };

		Kind			kind	= Kind::None;
		std::uint16_t	code	= 0;	// the key, scancode, button, wheel, pad button / axis / stick

		[[nodiscard]] Bool IsValid() const { return kind != Kind::None; }
		/// <summary>Sticks give two values; every other source one.</summary>
		[[nodiscard]] Bool Is2D() const { return kind == Kind::GamepadStick; }
		/// <summary>Sticks, axes and triggers: a dead zone applies to them.</summary>
		[[nodiscard]] Bool IsAnalog() const { return kind == Kind::GamepadAxis || kind == Kind::GamepadStick; }

		[[nodiscard]] std::string ToString() const;
		/// <returns>The source of this text, or an invalid one (kind None).</returns>
		static InputSource Parse(const std::string& _text);
		/// <returns>Every source a binding can use, as text, for the editor.</returns>
		static const std::vector<std::string>& AllNames();

		bool operator==(const InputSource&) const = default;
	};

	/// <summary>The device a player used last (for the glyphs shown, the cursor...).</summary>
	enum class InputDeviceKind : std::uint8_t { None, KeyboardMouse, Gamepad };

	/// <summary>
	/// Which devices of the raw state a player reads. The InputManager sets it from the gamepads given to the player.
	/// </summary>
	struct InputDeviceFilter
	{
		Bool			keyboardMouse	= true;
		std::uint32_t	gamepads		= 0xFFFFFFFFu;	// bit i: gamepad slot i of the InputState

		[[nodiscard]] Bool HasGamepad(const unsigned int _pad) const { return _pad < 32 && (gamepads >> _pad & 1u) != 0; }
	};

	/// <summary>
	/// The value of a source in the raw state, through the filter: 1 or 0 for a button (1 also when it was pressed and
	/// released during the frame: a short tap is never lost), notches for a wheel, [-1, 1] for an axis (triggers [0, 1]).
	/// Several pads: the value of largest magnitude.
	/// </summary>
	FVector2 ReadSource(const InputState& _state, const InputSource& _source, const InputDeviceFilter& _filter);

	/// <summary>What FindPressedSource may return.</summary>
	struct InputCaptureFilter
	{
		Bool	keyboard	= true;
		Bool	mouse		= true;		// buttons and wheels
		Bool	gamepad		= true;		// buttons, and axes pushed past half
		Bool	scancodes	= false;	// a key as its physical place (Scan.W) instead of the layout's key (Key.Z)
		Bool	sticks		= false;	// a stick axis gives the whole stick (Pad.LeftStick) instead of the axis (Pad.LeftX)
	};

	/// <summary>The first source pressed this frame through the filters (keys, then mouse, then pads), or an invalid one.
	/// For a rebind or a "press any key" screen.</summary>
	InputSource FindPressedSource(const InputState& _state, const InputDeviceFilter& _devices, const InputCaptureFilter& _capture);

	/// <summary>Was the button source pressed during this frame (analog sources and wheels: false).</summary>
	Bool WasSourcePressed(const InputState& _state, const InputSource& _source, const InputDeviceFilter& _filter);

	/// <summary>Is the button source held since before this frame without a new press (analog sources: false). Used to wait for a release.</summary>
	Bool IsSourceHeld(const InputState& _state, const InputSource& _source, const InputDeviceFilter& _filter);

}
