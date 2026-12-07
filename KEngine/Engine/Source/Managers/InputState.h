#pragma once
#include "Utilities/Math/Vector2D.h"

namespace Krampus
{

	/// <summary>
	/// One button (key, mouse button, gamepad button) as the raw input state knows it during a frame.
	/// The counts keep a press and its release that happen in the same frame: neither is lost.
	/// </summary>
	struct ButtonState
	{
		Bool			down				= false;
		Bool			downAtFrameStart	= false;
		Bool			ignored				= false;	// held when the game got the input back: no press until released
		std::uint8_t	presses				= 0;		// this frame (key repeats not counted)
		std::uint8_t	releases			= 0;		// this frame
		Float			heldDuration		= 0.f;		// seconds since the press, while down
		Float			timeSinceLastPress	= 1e9f;		// seconds

		[[nodiscard]] Bool JustPressed() const { return presses > 0; }
		[[nodiscard]] Bool JustReleased() const { return releases > 0; }

		void Press();
		void Release();
		void BeginFrame(const Float _deltaTime);
	};

	/// <summary>Buttons of a gamepad by their place on a standard (Xbox) pad, whatever the brand: A is the bottom face button
	/// (Cross on a PlayStation pad, B on a Switch pad).</summary>
	enum class GamepadButton : std::uint8_t { A, B, X, Y, LB, RB, Back, Start, LS, RS, DPadUp, DPadDown, DPadLeft, DPadRight, Guide, Count };
	/// <summary>Axes of a standard pad. Sticks and D-pad in [-1, 1], down and right positive; triggers in [0, 1].</summary>
	enum class GamepadAxis : std::uint8_t { LeftX, LeftY, RightX, RightY, LT, RT, DPadX, DPadY, Count };
	/// <summary>The family of a pad: its button names and glyphs.</summary>
	enum class GamepadType : std::uint8_t { Generic, Xbox, PlayStation, Switch };

	/// <summary>
	/// A gamepad slot, in the standard layout (the backend maps the device's buttons and axes to it). Axes without dead zone.
	/// </summary>
	struct GamepadState
	{
		static constexpr size_t ButtonCount = static_cast<size_t>(GamepadButton::Count);
		static constexpr size_t AxisCount = static_cast<size_t>(GamepadAxis::Count);

		Bool			connected	= false;
		std::string		name;
		GamepadType		type		= GamepadType::Generic;
		std::array<ButtonState, ButtonCount>	buttons;
		std::array<Float, AxisCount>			axes{};
		std::array<Float, AxisCount>			previousAxes{};

		[[nodiscard]] const ButtonState& GetButton(const GamepadButton _button) const { return buttons[static_cast<size_t>(_button)]; }
		[[nodiscard]] Float GetAxis(const GamepadAxis _axis) const { return axes[static_cast<size_t>(_axis)]; }
		[[nodiscard]] Float GetAxisDelta(const GamepadAxis _axis) const
		{
			const size_t _index = static_cast<size_t>(_axis);
			return axes[_index] - previousAxes[_index];
		}
	};

	/// <summary>
	/// The raw state of every input device for the current frame, filled by the SFML backend (InputManager) or by hand
	/// (tests, replays). It knows nothing of SFML windows nor of game actions.
	///
	/// Frame cycle: BeginFrame(realDeltaTime), then Press / Release / SetAxis... as the events come, then the frame reads it.
	/// The keys exist twice: by sf::Keyboard::Key (logical, follows the layout: Z on AZERTY) and by scancode (physical place).
	/// </summary>
	class InputState
	{
	public:
		/// <summary>Starts a frame: clears the counts of the last frame and adds the real time (not dilated) to the durations.</summary>
		void BeginFrame(const Float _deltaTime);

		void PressKey(const sf::Keyboard::Key _key, const sf::Keyboard::Scancode _scancode);
		void ReleaseKey(const sf::Keyboard::Key _key, const sf::Keyboard::Scancode _scancode);
		void PressMouseButton(const sf::Mouse::Button _button);
		void ReleaseMouseButton(const sf::Mouse::Button _button);
		void AddScroll(const sf::Mouse::Wheel _wheel, const Float _delta);

		/// <summary>Slots: MaxGamepads. A disconnected pad releases its buttons (counted this frame) and its axes go to 0.</summary>
		void SetGamepadConnected(const unsigned int _pad, const Bool _connected, const std::string& _name = "", const GamepadType _type = GamepadType::Xbox);
		void PressGamepadButton(const unsigned int _pad, const GamepadButton _button);
		void ReleaseGamepadButton(const unsigned int _pad, const GamepadButton _button);
		/// <summary>Clamped to [-1, 1] (triggers [0, 1]); a value that is not finite becomes 0.</summary>
		void SetGamepadAxis(const unsigned int _pad, const GamepadAxis _axis, const Float _value);
		/// <summary>The mouse moved this frame (the active device of player 0 becomes the keyboard and mouse).</summary>
		void NoteMouseMoved() { keyboardMouseUsed = true; }

		/// <summary>Releases every button (counted as releases this frame). Focus lost, game input taken by the editor...</summary>
		void ReleaseAll();
		/// <summary>Releases every button, and the ones still held (as _isHeld says) give no press until they are released.</summary>
		/// Rare (focus gained, Play...), so a std::function is fine. _index: see the Kind constants.
		void ReleaseAllAndIgnoreHeld(const std::function<Bool(size_t _kind, size_t _index)>& _isHeld);

		[[nodiscard]] const ButtonState& GetKey(const sf::Keyboard::Key _key) const;
		[[nodiscard]] const ButtonState& GetScancode(const sf::Keyboard::Scancode _scancode) const;
		[[nodiscard]] const ButtonState& GetMouseButton(const sf::Mouse::Button _button) const;
		[[nodiscard]] const GamepadState& GetGamepad(const unsigned int _pad) const;
		/// <summary>Wheel notches this frame: x horizontal, y vertical.</summary>
		[[nodiscard]] FVector2 GetScroll() const { return scroll; }
		/// <summary>A key, a mouse button, the wheel or the mouse was used this frame.</summary>
		[[nodiscard]] Bool WasKeyboardMouseUsed() const { return keyboardMouseUsed; }
		/// <summary>A button of the pad was pressed, or a stick or trigger pushed past half, this frame.</summary>
		[[nodiscard]] Bool WasGamepadUsed(const unsigned int _pad) const;

		static constexpr unsigned int MaxGamepads = 8;

		// The kinds given to ReleaseAllAndIgnoreHeld.
		static constexpr size_t KindKey = 0, KindScancode = 1, KindMouse = 2, KindGamepad = 3;	// gamepad index = pad * GamepadState::ButtonCount + button

	private:
		std::array<ButtonState, sf::Keyboard::KeyCount>			keys;
		std::array<ButtonState, sf::Keyboard::ScancodeCount>	scancodes;
		std::array<ButtonState, sf::Mouse::ButtonCount>			mouseButtons;
		std::array<GamepadState, MaxGamepads>					gamepads;
		FVector2												scroll;
		Bool													keyboardMouseUsed	= false;
		ButtonState												none;	// what an unknown key or a bad index reads

		ButtonState* FindGamepadButton(const unsigned int _pad, const GamepadButton _button);
	};

}
