#pragma once
#include "Input/InputTypes.h"

namespace Krampus
{
	class InputPlayer;

	/// <summary>
	/// What to show for an input ("Press [Cross] to jump"): a label, and an icon name a game maps to its own pictures
	/// (Content/Textures/Glyphs/<icon>.png for example). Not for the hot path: builds strings.
	/// shortcut: labels only, the engine has no glyph pictures; add an atlas when a game needs one.
	/// </summary>
	namespace InputGlyphs
	{
		/// <summary>"Space", "Left click", "Cross", "ZL", "Left stick"... A scancode gives the key of the current layout ("Z" for Scan.W on AZERTY).</summary>
		std::string GetLabel(const InputSource& _source, GamepadType _padType = GamepadType::Xbox);
		/// <summary>"Keyboard/Space", "Mouse/Left", "Xbox/A", "PlayStation/Cross", "Switch/ZL", "Gamepad/LeftStick" (Generic pads).</summary>
		std::string GetIconName(const InputSource& _source, GamepadType _padType = GamepadType::Xbox);
		/// <summary>
		/// The source to show for an action: the first binding of the action, in the player's enabled contexts (highest priority
		/// first), for the player's active device (keyboard and mouse when none yet), else one of the other device. Invalid: no binding.
		/// </summary>
		InputSource FindSource(const InputPlayer& _player, const std::string& _action);
		/// <summary>GetLabel of FindSource with the type of the player's active pad ("" when there is no binding).</summary>
		std::string GetActionLabel(const InputPlayer& _player, const std::string& _action, const InputState& _state);
	}

}
