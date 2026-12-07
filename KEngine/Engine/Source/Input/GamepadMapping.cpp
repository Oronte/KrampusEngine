#include "Input/GamepadMapping.h"

using namespace Krampus;
using Button = GamepadButton;
using Axis = GamepadAxis;
using SfAxis = sf::Joystick::Axis;

namespace
{
	std::string Lower(std::string _text)
	{
		for (char& _c : _text) _c = static_cast<char>(std::tolower(static_cast<unsigned char>(_c)));
		return _text;
	}

	Bool Contains(const std::string& _text, const char* _part) { return _text.find(_part) != std::string::npos; }

	Float Raw(const std::array<Float, sf::Joystick::AxisCount>& _raw, const SfAxis _axis) { return _raw[static_cast<size_t>(_axis)]; }

	void Set(std::array<Float, GamepadState::AxisCount>& _out, const Axis _axis, const Float _value) { _out[static_cast<size_t>(_axis)] = _value; }

	// Xbox order of SFML on Windows (and of most generic pads): A, B, X, Y, LB, RB, Back, Start, LS, RS.
	constexpr Button XboxButtons[] = { Button::A, Button::B, Button::X, Button::Y, Button::LB, Button::RB, Button::Back, Button::Start, Button::LS, Button::RS };
	// DualShock 4 / DualSense: Square, Cross, Circle, Triangle, L1, R1, L2, R2, Share, Options, L3, R3, PS, touchpad.
	constexpr Button PlayStationButtons[] = { Button::X, Button::A, Button::B, Button::Y, Button::LB, Button::RB, Button::Count, Button::Count,
		Button::Back, Button::Start, Button::LS, Button::RS, Button::Guide, Button::Count };
	// Switch Pro: B, A, Y, X, L, R, ZL, ZR, Minus, Plus, LS, RS, Home, Capture. By place: B is the bottom one (A of the standard pad).
	constexpr Button SwitchButtons[] = { Button::A, Button::B, Button::X, Button::Y, Button::LB, Button::RB, Button::Count, Button::Count,
		Button::Back, Button::Start, Button::LS, Button::RS, Button::Guide, Button::Count };
}

GamepadType GamepadMapping::GuessType(const unsigned int _vendorId, const std::string& _name)
{
	if (_vendorId == VendorMicrosoft) return GamepadType::Xbox;
	if (_vendorId == VendorSony) return GamepadType::PlayStation;
	if (_vendorId == VendorNintendo) return GamepadType::Switch;
	const std::string _lower = Lower(_name);
	if (Contains(_lower, "xbox") || Contains(_lower, "x-box") || Contains(_lower, "xinput")) return GamepadType::Xbox;
	if (Contains(_lower, "playstation") || Contains(_lower, "dualshock") || Contains(_lower, "dualsense") || Contains(_lower, "wireless controller"))
		return GamepadType::PlayStation;
	if (Contains(_lower, "pro controller") || Contains(_lower, "switch") || Contains(_lower, "joy-con")) return GamepadType::Switch;
	return GamepadType::Generic;
}

Bool GamepadMapping::LooksLikeXInput(const unsigned int _vendorId, const std::string& _name)
{
	// shortcut: by vendor and name; a third-party XInput pad with another name is read twice (SFML and XInput) until it gets
	// an entry here or the Input setting useXInput is turned off.
	const std::string _lower = Lower(_name);
	return _vendorId == VendorMicrosoft || Contains(_lower, "xbox") || Contains(_lower, "x-box") || Contains(_lower, "xinput");
}

GamepadButton GamepadMapping::FromSfmlButton(const GamepadType _type, const unsigned int _rawButton)
{
	const auto _pick = [_rawButton](const auto& _table) { return _rawButton < std::size(_table) ? _table[_rawButton] : Button::Count; };
	switch (_type)
	{
	case GamepadType::PlayStation:	return _pick(PlayStationButtons);
	case GamepadType::Switch:		return _pick(SwitchButtons);
	default:						return _pick(XboxButtons);
	}
}

Bool GamepadMapping::SfmlButtonIsTrigger(const GamepadType _type, const unsigned int _rawButton, GamepadAxis& _axis)
{
	if (_type != GamepadType::Switch || (_rawButton != 6 && _rawButton != 7)) return false;
	_axis = _rawButton == 6 ? Axis::LT : Axis::RT;
	return true;
}

void GamepadMapping::FromSfmlAxes(const GamepadType _type, const std::array<Float, sf::Joystick::AxisCount>& _raw, std::array<Float, GamepadState::AxisCount>& _out)
{
	_out.fill(0.f);
	Set(_out, Axis::LeftX, Raw(_raw, SfAxis::X));
	Set(_out, Axis::LeftY, Raw(_raw, SfAxis::Y));
	Set(_out, Axis::DPadX, Raw(_raw, SfAxis::PovX));
	Set(_out, Axis::DPadY, -Raw(_raw, SfAxis::PovY));	// SFML's PovY is up positive; the standard layout is down positive like the sticks

	switch (_type)
	{
	case GamepadType::PlayStation:
		Set(_out, Axis::RightX, Raw(_raw, SfAxis::Z));
		Set(_out, Axis::RightY, Raw(_raw, SfAxis::R));
		Set(_out, Axis::LT, (Raw(_raw, SfAxis::U) + 1.f) * 0.5f);	// -1 at rest
		Set(_out, Axis::RT, (Raw(_raw, SfAxis::V) + 1.f) * 0.5f);
		break;
	case GamepadType::Switch:
		Set(_out, Axis::RightX, Raw(_raw, SfAxis::U));
		Set(_out, Axis::RightY, Raw(_raw, SfAxis::V));
		break;	// ZL / ZR are buttons
	default:
		Set(_out, Axis::RightX, Raw(_raw, SfAxis::U));
		Set(_out, Axis::RightY, Raw(_raw, SfAxis::V));
		Set(_out, Axis::LT, std::max(Raw(_raw, SfAxis::Z), 0.f));	// the Xbox triggers share Z through DirectInput: LT positive
		Set(_out, Axis::RT, std::max(-Raw(_raw, SfAxis::Z), 0.f));
		break;
	}
}

std::uint32_t GamepadMapping::XInputButtons(const XInputPad& _pad)
{
	// XINPUT_GAMEPAD_* bits.
	constexpr std::pair<std::uint16_t, Button> Bits[] = {
		{ 0x0001, Button::DPadUp }, { 0x0002, Button::DPadDown }, { 0x0004, Button::DPadLeft }, { 0x0008, Button::DPadRight },
		{ 0x0010, Button::Start }, { 0x0020, Button::Back }, { 0x0040, Button::LS }, { 0x0080, Button::RS },
		{ 0x0100, Button::LB }, { 0x0200, Button::RB }, { 0x1000, Button::A }, { 0x2000, Button::B }, { 0x4000, Button::X }, { 0x8000, Button::Y },
	};
	std::uint32_t _mask = 0;
	for (const auto& [_bit, _button] : Bits)
		if (_pad.buttons & _bit) _mask |= Bit(_button);
	return _mask;
}

void GamepadMapping::XInputAxes(const XInputPad& _pad, std::array<Float, GamepadState::AxisCount>& _out)
{
	const auto _thumb = [](const std::int16_t _value) { return std::clamp(static_cast<Float>(_value) / 32767.f, -1.f, 1.f); };
	Set(_out, Axis::LeftX, _thumb(_pad.thumbLX));
	Set(_out, Axis::LeftY, -_thumb(_pad.thumbLY));	// XInput is up positive
	Set(_out, Axis::RightX, _thumb(_pad.thumbRX));
	Set(_out, Axis::RightY, -_thumb(_pad.thumbRY));
	Set(_out, Axis::LT, static_cast<Float>(_pad.leftTrigger) / 255.f);
	Set(_out, Axis::RT, static_cast<Float>(_pad.rightTrigger) / 255.f);
	const std::uint32_t _buttons = XInputButtons(_pad);
	Set(_out, Axis::DPadX, ((_buttons & Bit(Button::DPadRight)) ? 1.f : 0.f) - ((_buttons & Bit(Button::DPadLeft)) ? 1.f : 0.f));
	Set(_out, Axis::DPadY, ((_buttons & Bit(Button::DPadDown)) ? 1.f : 0.f) - ((_buttons & Bit(Button::DPadUp)) ? 1.f : 0.f));
}

std::uint32_t GamepadMapping::DPadButtons(const Float _x, const Float _y)
{
	std::uint32_t _mask = 0;
	if (_x > 0.5f) _mask |= Bit(Button::DPadRight);
	if (_x < -0.5f) _mask |= Bit(Button::DPadLeft);
	if (_y > 0.5f) _mask |= Bit(Button::DPadDown);
	if (_y < -0.5f) _mask |= Bit(Button::DPadUp);
	return _mask;
}
