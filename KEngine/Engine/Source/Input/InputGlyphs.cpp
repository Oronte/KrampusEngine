#include "Input/InputGlyphs.h"
#include "Input/InputAssets.h"
#include "Input/InputPlayer.h"

using namespace Krampus;

namespace
{
	using Kind = InputSource::Kind;

	// Per GamepadButton (A, B, X, Y, LB, RB, Back, Start, LS, RS, DPadUp, DPadDown, DPadLeft, DPadRight, Guide).
	constexpr const char* XboxButtons[] = { "A", "B", "X", "Y", "LB", "RB", "View", "Menu", "LS", "RS", "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right", "Xbox" };
	constexpr const char* PlayStationButtons[] = { "Cross", "Circle", "Square", "Triangle", "L1", "R1", "Share", "Options", "L3", "R3", "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right", "PS" };
	constexpr const char* SwitchButtons[] = { "B", "A", "Y", "X", "L", "R", "-", "+", "LS", "RS", "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right", "Home" };
	constexpr const char* GenericButtons[] = { "A", "B", "X", "Y", "LB", "RB", "Back", "Start", "LS", "RS", "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right", "Guide" };
	static_assert(std::size(XboxButtons) == GamepadState::ButtonCount && std::size(PlayStationButtons) == GamepadState::ButtonCount
		&& std::size(SwitchButtons) == GamepadState::ButtonCount && std::size(GenericButtons) == GamepadState::ButtonCount);

	// Per GamepadAxis (LeftX, LeftY, RightX, RightY, LT, RT, DPadX, DPadY); the triggers depend on the brand.
	constexpr const char* AxisLabels[] = { "Left stick X", "Left stick Y", "Right stick X", "Right stick Y", "LT", "RT", "D-pad X", "D-pad Y" };
	constexpr const char* StickLabels[] = { "Left stick", "Right stick", "D-pad" };

	const char* const* ButtonTable(const GamepadType _type)
	{
		switch (_type)
		{
		case GamepadType::Xbox:			return XboxButtons;
		case GamepadType::PlayStation:	return PlayStationButtons;
		case GamepadType::Switch:		return SwitchButtons;
		default:						return GenericButtons;
		}
	}

	const char* Brand(const GamepadType _type)
	{
		switch (_type)
		{
		case GamepadType::Xbox:			return "Xbox";
		case GamepadType::PlayStation:	return "PlayStation";
		case GamepadType::Switch:		return "Switch";
		default:						return "Gamepad";
		}
	}

	// The part of "Key.LShift" after the dot.
	std::string ShortName(const InputSource& _source)
	{
		const std::string _text = _source.ToString();
		const size_t _dot = _text.find('.');
		return _dot == std::string::npos ? _text : _text.substr(_dot + 1);
	}

	std::string KeyLabel(const std::string& _name)
	{
		static const std::pair<const char*, const char*> Pretty[] = {
			{ "LShift", "Left Shift" }, { "RShift", "Right Shift" }, { "LControl", "Left Ctrl" }, { "RControl", "Right Ctrl" },
			{ "LAlt", "Left Alt" }, { "RAlt", "Right Alt" }, { "LSystem", "Left Windows" }, { "RSystem", "Right Windows" },
			{ "Escape", "Esc" }, { "Backspace", "Backspace" }, { "Up", "Up arrow" }, { "Down", "Down arrow" }, { "Left", "Left arrow" },
			{ "Right", "Right arrow" }, { "PageUp", "Page Up" }, { "PageDown", "Page Down" },
		};
		for (const auto& [_from, _to] : Pretty)
			if (_name == _from) return _to;
		if (_name.size() == 4 && _name.starts_with("Num") && std::isdigit(static_cast<unsigned char>(_name[3]))) return _name.substr(3);
		return _name;
	}

	std::string NoSpaces(std::string _text)
	{
		std::erase(_text, ' ');
		return _text;
	}
}

std::string InputGlyphs::GetLabel(const InputSource& _source, const GamepadType _padType)
{
	switch (_source.kind)
	{
	case Kind::Key:				return KeyLabel(ShortName(_source));
	case Kind::Scancode:
	{
		const std::string _layout = sf::Keyboard::getDescription(static_cast<sf::Keyboard::Scancode>(_source.code)).toAnsiString();
		return _layout.empty() ? KeyLabel(ShortName(_source)) : _layout;
	}
	case Kind::MouseButton:		return ShortName(_source) + " click";
	case Kind::MouseWheel:		return _source.code == 0 ? "Mouse wheel" : "Horizontal wheel";
	case Kind::GamepadButton:	return _source.code < GamepadState::ButtonCount ? ButtonTable(_padType)[_source.code] : "?";
	case Kind::GamepadAxis:
	{
		const auto _axis = static_cast<GamepadAxis>(_source.code);
		if (_axis == GamepadAxis::LT || _axis == GamepadAxis::RT)
		{
			const Bool _left = _axis == GamepadAxis::LT;
			if (_padType == GamepadType::PlayStation) return _left ? "L2" : "R2";
			if (_padType == GamepadType::Switch) return _left ? "ZL" : "ZR";
		}
		return _source.code < std::size(AxisLabels) ? AxisLabels[_source.code] : "?";
	}
	case Kind::GamepadStick:	return _source.code < std::size(StickLabels) ? StickLabels[_source.code] : "?";
	default:					return "";
	}
}

std::string InputGlyphs::GetIconName(const InputSource& _source, const GamepadType _padType)
{
	switch (_source.kind)
	{
	case Kind::Key:
	case Kind::Scancode:		return "Keyboard/" + ShortName(_source);
	case Kind::MouseButton:		return "Mouse/" + ShortName(_source);
	case Kind::MouseWheel:		return "Mouse/Wheel" + ShortName(_source);
	case Kind::GamepadButton:
	case Kind::GamepadAxis:
	case Kind::GamepadStick:	return std::string(Brand(_padType)) + "/" + NoSpaces(GetLabel(_source, _padType));
	default:					return "";
	}
}

InputSource InputGlyphs::FindSource(const InputPlayer& _player, const std::string& _action)
{
	const Bool _gamepad = _player.GetActiveDevice() == InputDeviceKind::Gamepad;
	InputSource _other;	// a binding of the other device, if the active one has none
	for (const auto& [_name, _priority, _enabled] : _player.GetContexts())
	{
		if (!_enabled) continue;
		const std::shared_ptr<const InputContext> _context = InputAssets::GetContext(_name);
		if (!_context) continue;
		for (const InputBinding& _binding : _context->bindings)
		{
			if (_binding.action != _action || !_binding.source.IsValid()) continue;
			const Kind _kind = _binding.source.kind;
			const Bool _isPad = _kind == Kind::GamepadButton || _kind == Kind::GamepadAxis || _kind == Kind::GamepadStick;
			if (_isPad == _gamepad) return _binding.source;
			if (!_other.IsValid()) _other = _binding.source;
		}
	}
	return _other;
}

std::string InputGlyphs::GetActionLabel(const InputPlayer& _player, const std::string& _action, const InputState& _state)
{
	const InputSource _source = FindSource(_player, _action);
	if (!_source.IsValid()) return "";
	const int _pad = _player.GetActiveGamepad();
	const GamepadType _type = _pad >= 0 && _state.GetGamepad(static_cast<unsigned>(_pad)).connected ? _state.GetGamepad(static_cast<unsigned>(_pad)).type : GamepadType::Xbox;
	return GetLabel(_source, _type);
}
