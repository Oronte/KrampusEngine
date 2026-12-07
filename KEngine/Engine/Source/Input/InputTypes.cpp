#include "InputTypes.h"
#include "Managers/InputState.h"

using namespace Krampus;

namespace
{
	constexpr const char* KeyNames[] = {
#define KRAMPUS_KEY_NAME(Name) #Name,
#include "InputKeyNames.def"
	};
	constexpr const char* ScanNames[] = {
#define KRAMPUS_SCAN_NAME(Name) #Name,
#include "InputKeyNames.def"
	};
	static_assert(std::size(KeyNames) == sf::Keyboard::KeyCount, "InputKeyNames.def does not match sf::Keyboard::Key");
	static_assert(std::size(ScanNames) == sf::Keyboard::ScancodeCount, "InputKeyNames.def does not match sf::Keyboard::Scan");

	constexpr const char* MouseNames[] = { "Left", "Right", "Middle", "Extra1", "Extra2" };
	constexpr const char* WheelNames[] = { "Vertical", "Horizontal" };
	constexpr const char* PadButtonNames[] = { "A", "B", "X", "Y", "LB", "RB", "Back", "Start", "LS", "RS", "DPadUp", "DPadDown", "DPadLeft", "DPadRight", "Guide" };
	constexpr const char* PadAxisNames[] = { "LeftX", "LeftY", "RightX", "RightY", "LT", "RT", "DPadX", "DPadY" };
	constexpr const char* PadStickNames[] = { "LeftStick", "RightStick", "DPad" };
	static_assert(std::size(MouseNames) == sf::Mouse::ButtonCount);
	static_assert(std::size(PadButtonNames) == static_cast<size_t>(InputSource::PadButton::Count));
	static_assert(std::size(PadAxisNames) == static_cast<size_t>(InputSource::PadAxis::Count));
	static_assert(std::size(PadStickNames) == static_cast<size_t>(InputSource::PadStick::Count));

	struct KindInfo
	{
		InputSource::Kind		kind;
		const char*				prefix;
		const char* const*		names;
		size_t					count;
	};
	constexpr KindInfo Kinds[] = {
		{ InputSource::Kind::Key, "Key", KeyNames, std::size(KeyNames) },
		{ InputSource::Kind::Scancode, "Scan", ScanNames, std::size(ScanNames) },
		{ InputSource::Kind::MouseButton, "Mouse", MouseNames, std::size(MouseNames) },
		{ InputSource::Kind::MouseWheel, "Wheel", WheelNames, std::size(WheelNames) },
		{ InputSource::Kind::GamepadButton, "Pad", PadButtonNames, std::size(PadButtonNames) },
		{ InputSource::Kind::GamepadAxis, "Pad", PadAxisNames, std::size(PadAxisNames) },
		{ InputSource::Kind::GamepadStick, "Pad", PadStickNames, std::size(PadStickNames) },
	};

	FVector2 PadSourceValue(const GamepadState& _pad, const InputSource& _source)
	{
		using PadAxis = InputSource::PadAxis;
		switch (_source.kind)
		{
		case InputSource::Kind::GamepadButton:
		{
			if (_source.code >= GamepadState::ButtonCount) return FVector2();
			const ButtonState& _button = _pad.buttons[_source.code];
			return FVector2(_button.down || _button.JustPressed() ? 1.f : 0.f, 0.f);
		}
		case InputSource::Kind::GamepadAxis:
			return FVector2(_pad.GetAxis(static_cast<PadAxis>(_source.code)), 0.f);
		case InputSource::Kind::GamepadStick:
		{
			const auto _stick = static_cast<InputSource::PadStick>(_source.code);
			if (_stick == InputSource::PadStick::Left) return FVector2(_pad.GetAxis(PadAxis::LeftX), _pad.GetAxis(PadAxis::LeftY));
			if (_stick == InputSource::PadStick::Right) return FVector2(_pad.GetAxis(PadAxis::RightX), _pad.GetAxis(PadAxis::RightY));
			return FVector2(_pad.GetAxis(PadAxis::DPadX), _pad.GetAxis(PadAxis::DPadY));
		}
		default:
			return FVector2();
		}
	}

	Float ButtonValue(const ButtonState& _button) { return _button.down || _button.JustPressed() ? 1.f : 0.f; }
}

std::string InputSource::ToString() const
{
	for (const KindInfo& _info : Kinds)
		if (_info.kind == kind && code < _info.count) return std::string(_info.prefix) + "." + _info.names[code];
	return "None";
}

InputSource InputSource::Parse(const std::string& _text)
{
	const size_t _dot = _text.find('.');
	if (_dot == std::string::npos) return {};
	const std::string _prefix = _text.substr(0, _dot), _name = _text.substr(_dot + 1);
	for (const KindInfo& _info : Kinds)
	{
		if (_prefix != _info.prefix) continue;
		for (size_t _i = 0; _i < _info.count; ++_i)
			if (_name == _info.names[_i]) return InputSource{ _info.kind, static_cast<std::uint16_t>(_i) };
	}
	return {};
}

const std::vector<std::string>& InputSource::AllNames()
{
	static const std::vector<std::string> _names = []()
		{
			std::vector<std::string> _all;
			for (const KindInfo& _info : Kinds)
				for (size_t _i = 0; _i < _info.count; ++_i) _all.push_back(std::string(_info.prefix) + "." + _info.names[_i]);
			return _all;
		}();
	return _names;
}

FVector2 Krampus::ReadSource(const InputState& _state, const InputSource& _source, const InputDeviceFilter& _filter)
{
	switch (_source.kind)
	{
	case InputSource::Kind::Key:
		return _filter.keyboardMouse ? FVector2(ButtonValue(_state.GetKey(static_cast<sf::Keyboard::Key>(_source.code))), 0.f) : FVector2();
	case InputSource::Kind::Scancode:
		return _filter.keyboardMouse ? FVector2(ButtonValue(_state.GetScancode(static_cast<sf::Keyboard::Scancode>(_source.code))), 0.f) : FVector2();
	case InputSource::Kind::MouseButton:
		return _filter.keyboardMouse ? FVector2(ButtonValue(_state.GetMouseButton(static_cast<sf::Mouse::Button>(_source.code))), 0.f) : FVector2();
	case InputSource::Kind::MouseWheel:
		if (!_filter.keyboardMouse) return FVector2();
		return FVector2(_source.code == 0 ? _state.GetScroll().y : _state.GetScroll().x, 0.f);
	case InputSource::Kind::GamepadButton:
	case InputSource::Kind::GamepadAxis:
	case InputSource::Kind::GamepadStick:
	{
		FVector2 _best;
		for (unsigned int _pad = 0; _pad < InputState::MaxGamepads; ++_pad)
		{
			const GamepadState& _state_pad = _state.GetGamepad(_pad);
			if (!_state_pad.connected || !_filter.HasGamepad(_pad)) continue;
			const FVector2 _value = PadSourceValue(_state_pad, _source);
			if (_value.Length() > _best.Length()) _best = _value;
		}
		return _best;
	}
	default:
		return FVector2();
	}
}

Bool Krampus::IsSourceHeld(const InputState& _state, const InputSource& _source, const InputDeviceFilter& _filter)
{
	// Held since before this frame, without a new press in it: a press made during the frame is a real one.
	const auto _held = [](const ButtonState& _button) { return _button.downAtFrameStart && _button.down && _button.presses == 0; };
	switch (_source.kind)
	{
	case InputSource::Kind::Key:			return _filter.keyboardMouse && _held(_state.GetKey(static_cast<sf::Keyboard::Key>(_source.code)));
	case InputSource::Kind::Scancode:		return _filter.keyboardMouse && _held(_state.GetScancode(static_cast<sf::Keyboard::Scancode>(_source.code)));
	case InputSource::Kind::MouseButton:	return _filter.keyboardMouse && _held(_state.GetMouseButton(static_cast<sf::Mouse::Button>(_source.code)));
	case InputSource::Kind::GamepadButton:
		for (unsigned int _pad = 0; _pad < InputState::MaxGamepads; ++_pad)
		{
			const GamepadState& _padState = _state.GetGamepad(_pad);
			if (_padState.connected && _filter.HasGamepad(_pad) && _source.code < GamepadState::ButtonCount && _held(_padState.buttons[_source.code])) return true;
		}
		return false;
	default:								return false;	// wheels and axes: nothing to wait for
	}
}

Bool Krampus::WasSourcePressed(const InputState& _state, const InputSource& _source, const InputDeviceFilter& _filter)
{
	switch (_source.kind)
	{
	case InputSource::Kind::Key:			return _filter.keyboardMouse && _state.GetKey(static_cast<sf::Keyboard::Key>(_source.code)).JustPressed();
	case InputSource::Kind::Scancode:		return _filter.keyboardMouse && _state.GetScancode(static_cast<sf::Keyboard::Scancode>(_source.code)).JustPressed();
	case InputSource::Kind::MouseButton:	return _filter.keyboardMouse && _state.GetMouseButton(static_cast<sf::Mouse::Button>(_source.code)).JustPressed();
	case InputSource::Kind::GamepadButton:
		for (unsigned int _pad = 0; _pad < InputState::MaxGamepads; ++_pad)
		{
			const GamepadState& _padState = _state.GetGamepad(_pad);
			if (_padState.connected && _filter.HasGamepad(_pad) && _source.code < GamepadState::ButtonCount && _padState.buttons[_source.code].JustPressed()) return true;
		}
		return false;
	default:								return false;
	}
}

InputSource Krampus::FindPressedSource(const InputState& _state, const InputDeviceFilter& _devices, const InputCaptureFilter& _capture)
{
	using Kind = InputSource::Kind;
	const auto _make = [](const Kind _kind, const size_t _code) { return InputSource{ _kind, static_cast<std::uint16_t>(_code) }; };

	if (_devices.keyboardMouse && _capture.keyboard)
	{
		if (_capture.scancodes)
		{
			for (size_t _i = 0; _i < sf::Keyboard::ScancodeCount; ++_i)
				if (_state.GetScancode(static_cast<sf::Keyboard::Scancode>(_i)).JustPressed()) return _make(Kind::Scancode, _i);
		}
		else
			for (size_t _i = 0; _i < sf::Keyboard::KeyCount; ++_i)
				if (_state.GetKey(static_cast<sf::Keyboard::Key>(_i)).JustPressed()) return _make(Kind::Key, _i);
	}
	if (_devices.keyboardMouse && _capture.mouse)
	{
		for (size_t _i = 0; _i < sf::Mouse::ButtonCount; ++_i)
			if (_state.GetMouseButton(static_cast<sf::Mouse::Button>(_i)).JustPressed()) return _make(Kind::MouseButton, _i);
		if (_state.GetScroll().y != 0.f) return _make(Kind::MouseWheel, 0);
		if (_state.GetScroll().x != 0.f) return _make(Kind::MouseWheel, 1);
	}
	if (_capture.gamepad)
		for (unsigned int _pad = 0; _pad < InputState::MaxGamepads; ++_pad)
		{
			const GamepadState& _padState = _state.GetGamepad(_pad);
			if (!_padState.connected || !_devices.HasGamepad(_pad)) continue;
			for (size_t _b = 0; _b < GamepadState::ButtonCount; ++_b)
				if (_padState.buttons[_b].JustPressed()) return _make(Kind::GamepadButton, _b);
			for (size_t _a = 0; _a < GamepadState::AxisCount; ++_a)
			{
				const auto _axis = static_cast<GamepadAxis>(_a);
				if (_axis == GamepadAxis::DPadX || _axis == GamepadAxis::DPadY) continue;	// the D-pad gives its buttons
				if (std::abs(_padState.axes[_a]) <= 0.5f || std::abs(_padState.previousAxes[_a]) > 0.5f) continue;
				if (_capture.sticks && (_axis == GamepadAxis::LeftX || _axis == GamepadAxis::LeftY))
					return _make(Kind::GamepadStick, static_cast<size_t>(InputSource::PadStick::Left));
				if (_capture.sticks && (_axis == GamepadAxis::RightX || _axis == GamepadAxis::RightY))
					return _make(Kind::GamepadStick, static_cast<size_t>(InputSource::PadStick::Right));
				return _make(Kind::GamepadAxis, _a);
			}
		}
	return InputSource();
}
