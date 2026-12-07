#pragma once
#include "Managers/InputState.h"

namespace Krampus
{

	/// <summary>
	/// From what a backend reads (an SFML joystick, an XInput pad) to the standard layout of GamepadState. Pure functions,
	/// without device: the InputManager calls them, the tests too.
	/// shortcut: the SFML layouts of PlayStation and Switch pads come from the DirectInput descriptions of these pads, never
	/// tried on hardware; a pad that maps badly needs its own entry here.
	/// </summary>
	namespace GamepadMapping
	{
		constexpr unsigned int VendorMicrosoft = 0x045E, VendorSony = 0x054C, VendorNintendo = 0x057E;

		/// <summary>The family of a pad from its USB vendor id, else from its name.</summary>
		GamepadType GuessType(unsigned int _vendorId, const std::string& _name);
		/// <summary>A pad that XInput also reads (Xbox and compatible): SFML must leave it to XInput, or it would be seen twice.</summary>
		Bool LooksLikeXInput(unsigned int _vendorId, const std::string& _name);

		/// <returns>The standard button of an SFML button, or Count when it has none (PlayStation touchpad, L2 / R2 buttons...).</returns>
		GamepadButton FromSfmlButton(GamepadType _type, unsigned int _rawButton);
		/// <returns>True when this SFML button is a digital trigger (Switch ZL / ZR): its axis (LT / RT) is 1 while it is held.</returns>
		Bool SfmlButtonIsTrigger(GamepadType _type, unsigned int _rawButton, GamepadAxis& _axis);
		/// <summary>The standard axes from the SFML ones (in [-1, 1], index sf::Joystick::Axis; a missing axis is 0).</summary>
		void FromSfmlAxes(GamepadType _type, const std::array<Float, sf::Joystick::AxisCount>& _raw, std::array<Float, GamepadState::AxisCount>& _out);

		/// <summary>What XInputGetState gives (XINPUT_GAMEPAD), without windows.h.</summary>
		struct XInputPad
		{
			std::uint16_t	buttons			= 0;
			std::uint8_t	leftTrigger		= 0, rightTrigger = 0;
			std::int16_t	thumbLX			= 0, thumbLY = 0, thumbRX = 0, thumbRY = 0;
		};
		/// <returns>Bit i: GamepadButton i held.</returns>
		std::uint32_t XInputButtons(const XInputPad& _pad);
		void XInputAxes(const XInputPad& _pad, std::array<Float, GamepadState::AxisCount>& _out);

		/// <returns>Bits of DPadUp / Down / Left / Right held from the D-pad axes (past half).</returns>
		std::uint32_t DPadButtons(Float _x, Float _y);

		constexpr std::uint32_t Bit(const GamepadButton _button) { return 1u << static_cast<unsigned>(_button); }
	}

}
