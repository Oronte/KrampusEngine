#include "TestFramework.h"
#include "Input/GamepadMapping.h"
#include "Input/InputGlyphs.h"
#include "Managers/InputManager.h"
#include "InputTestHelpers.h"

using namespace Krampus;
using Key = sf::Keyboard::Key;
using Scan = sf::Keyboard::Scan;
using namespace InputTestHelpers;

namespace
{
	// One frame of the InputManager, the game having the input; _events run between BeginFrame and EndFrame.
	template<typename F>
	void ManagerFrame(InputManager& _input, F _events, const Float _dt = 0.1f, const Bool _gameGetsInput = true)
	{
		_input.BeginFrame(_gameGetsInput, _dt);
		_events();
		_input.EndFrame(_gameGetsInput);
	}
	void ManagerFrame(InputManager& _input, const Float _dt = 0.1f) { ManagerFrame(_input, [] { }, _dt); }
}

// Each brand's buttons and axes land on the standard layout (by place: the bottom button is A).
TEST(GamepadMapping_Brands)
{
	using namespace GamepadMapping;
	CHECK(GuessType(VendorSony, "") == GamepadType::PlayStation);
	CHECK(GuessType(VendorNintendo, "") == GamepadType::Switch);
	CHECK(GuessType(0x1234, "Controller (Xbox One For Windows)") == GamepadType::Xbox);
	CHECK(GuessType(0x1234, "Wireless Controller") == GamepadType::PlayStation);
	CHECK(GuessType(0x1234, "USB Joystick") == GamepadType::Generic);
	CHECK(LooksLikeXInput(VendorMicrosoft, "") && !LooksLikeXInput(VendorSony, "Wireless Controller"));

	CHECK(FromSfmlButton(GamepadType::Xbox, 0) == GamepadButton::A);
	CHECK(FromSfmlButton(GamepadType::PlayStation, 1) == GamepadButton::A);	// Cross
	CHECK(FromSfmlButton(GamepadType::PlayStation, 0) == GamepadButton::X);	// Square
	CHECK(FromSfmlButton(GamepadType::PlayStation, 13) == GamepadButton::Count);	// touchpad: nothing
	CHECK(FromSfmlButton(GamepadType::Switch, 0) == GamepadButton::A);		// Switch B, at the bottom
	CHECK(FromSfmlButton(GamepadType::Xbox, 31) == GamepadButton::Count);
	GamepadAxis _trigger;
	CHECK(SfmlButtonIsTrigger(GamepadType::Switch, 7, _trigger) && _trigger == GamepadAxis::RT);
	CHECK(!SfmlButtonIsTrigger(GamepadType::Xbox, 7, _trigger));

	std::array<Float, sf::Joystick::AxisCount> _raw{};
	std::array<Float, GamepadState::AxisCount> _out{};
	const auto _at = [&](const GamepadAxis _axis) { return _out[static_cast<size_t>(_axis)]; };
	_raw[static_cast<size_t>(sf::Joystick::Axis::Z)] = 0.6f;
	_raw[static_cast<size_t>(sf::Joystick::Axis::PovY)] = 1.f;	// SFML: up
	FromSfmlAxes(GamepadType::Xbox, _raw, _out);
	CHECK(_at(GamepadAxis::LT) == 0.6f && _at(GamepadAxis::RT) == 0.f);
	CHECK(_at(GamepadAxis::DPadY) == -1.f);	// standard: up is negative
	CHECK(DPadButtons(_at(GamepadAxis::DPadX), _at(GamepadAxis::DPadY)) == Bit(GamepadButton::DPadUp));

	_raw.fill(0.f);
	_raw[static_cast<size_t>(sf::Joystick::Axis::U)] = -1.f;	// L2 at rest
	_raw[static_cast<size_t>(sf::Joystick::Axis::V)] = 1.f;		// R2 fully pressed
	_raw[static_cast<size_t>(sf::Joystick::Axis::R)] = 0.5f;
	FromSfmlAxes(GamepadType::PlayStation, _raw, _out);
	CHECK(_at(GamepadAxis::LT) == 0.f && _at(GamepadAxis::RT) == 1.f && _at(GamepadAxis::RightY) == 0.5f);

	XInputPad _pad;
	_pad.buttons = 0x1000 | 0x0001;	// A, D-pad up
	_pad.thumbLY = 32767;
	_pad.rightTrigger = 255;
	CHECK(XInputButtons(_pad) == (Bit(GamepadButton::A) | Bit(GamepadButton::DPadUp)));
	XInputAxes(_pad, _out);
	CHECK(_at(GamepadAxis::LeftY) == -1.f && _at(GamepadAxis::RT) == 1.f && _at(GamepadAxis::DPadY) == -1.f);
}

// Local players: one reads everything; with two, each its pad, the keyboard to player 0; AssignGamepad overrides.
TEST(InputManager_LocalPlayersAndPads)
{
	InputManager _input(nullptr);
	const int _a = _input.ConnectSimulatedGamepad("A");
	const int _b = _input.ConnectSimulatedGamepad("B", GamepadType::PlayStation);
	CHECK(_a >= 0 && _b >= 0 && _a != _b);
	CHECK(std::string(_input.GetGamepadBackend(static_cast<unsigned>(_a))) == "Simulated");
	CHECK(_input.GetPlayerCount() == 1 && _input.GetGamepadPlayer(static_cast<unsigned>(_b)) == 0);

	_input.SetPlayerCount(2);
	CHECK(_input.GetGamepadPlayer(static_cast<unsigned>(_a)) == _a && _input.GetGamepadPlayer(static_cast<unsigned>(_b)) == _b);
	CHECK(_input.GetPlayer(0).devices.keyboardMouse && !_input.GetPlayer(1).devices.keyboardMouse);
	_input.AssignGamepad(static_cast<unsigned>(_b), 0);
	CHECK(_input.GetGamepadPlayer(static_cast<unsigned>(_b)) == 0 && _input.GetPlayer(1).devices.gamepads == 0u);
	_input.AssignGamepad(static_cast<unsigned>(_b), -1);
	CHECK(_input.GetGamepadPlayer(static_cast<unsigned>(_b)) == 1);

	// A third pad nobody reads: "press to join".
	const int _c = _input.ConnectSimulatedGamepad("C");
	std::vector<unsigned int> _joins;
	auto _handle = _input.onUnassignedGamepadUsed.AddListener([&](const unsigned int _slot) { _joins.push_back(_slot); });
	ManagerFrame(_input, [&] { _input.SetSimulatedGamepadButton(static_cast<unsigned>(_c), GamepadButton::Start, true); });
	CHECK(_joins.size() == 1 && _joins[0] == static_cast<unsigned>(_c));

	// Unplugged and plugged again: the same slot, so the same player.
	std::vector<unsigned int> _gone;
	auto _handle2 = _input.onGamepadDisconnected.AddListener([&](const unsigned int _slot) { _gone.push_back(_slot); });
	_input.DisconnectSimulatedGamepad(static_cast<unsigned>(_a));
	CHECK(_gone.size() == 1 && !_input.GetState().GetGamepad(static_cast<unsigned>(_a)).connected);
	CHECK(_input.ConnectSimulatedGamepad("A again") == _a);
	CHECK(_input.GetState().GetGamepad(static_cast<unsigned>(_b)).type == GamepadType::PlayStation);
}

// Each player reads only its own pad; the active device follows what was used last.
TEST(InputManager_PlayersReadTheirPads)
{
	SetAction("T_PadJump", InputValueType::Bool);
	SetContext("T_PadJump", { Bind("T_PadJump", "Pad.A"), Bind("T_PadJump", "Key.Space") });
	InputManager _input(nullptr);
	const int _a = _input.ConnectSimulatedGamepad("A");
	const int _b = _input.ConnectSimulatedGamepad("B", GamepadType::Switch);
	_input.SetPlayerCount(2);
	InputPlayer& _one = _input.GetPlayer(0);
	InputPlayer& _two = _input.GetPlayer(1);
	_one.AddContext("T_PadJump");
	_two.AddContext("T_PadJump");
	std::vector<InputDeviceKind> _changes;
	auto _handle = _two.onActiveDeviceChanged.AddListener([&](const InputDeviceKind _kind) { _changes.push_back(_kind); });

	ManagerFrame(_input, [&] { _input.SetSimulatedGamepadButton(static_cast<unsigned>(_b), GamepadButton::A, true); });
	CHECK(!_one.GetActionValue<Bool>("T_PadJump") && _two.GetActionValue<Bool>("T_PadJump"));
	CHECK(_two.GetActiveDevice() == InputDeviceKind::Gamepad && _two.GetActiveGamepad() == _b);
	CHECK(_changes.size() == 1);
	CHECK(InputGlyphs::GetActionLabel(_two, "T_PadJump", _input.GetState()) == "B");	// the bottom button of a Switch pad

	ManagerFrame(_input, [&] { _input.HandleEvent(sf::Event(sf::Event::KeyPressed{ Key::Space, Scan::Space }), true); });
	CHECK(_one.GetActionValue<Bool>("T_PadJump") && _one.GetActiveDevice() == InputDeviceKind::KeyboardMouse);
	CHECK(_two.GetActiveDevice() == InputDeviceKind::Gamepad);	// player 1 has no keyboard
	CHECK(InputGlyphs::GetActionLabel(_one, "T_PadJump", _input.GetState()) == "Space");
	(void)_a;
	InputAssets::ClearCache();
}

// A pad button held while the editor has the input does nothing once the game gets it back, until released.
TEST(InputManager_PadHeldWhenGameGetsInput)
{
	InputManager _input(nullptr);
	const unsigned int _pad = static_cast<unsigned>(_input.ConnectSimulatedGamepad());
	ManagerFrame(_input, [&] { _input.SetSimulatedGamepadButton(_pad, GamepadButton::A, true); }, 0.1f, false);
	CHECK(!_input.GetState().GetGamepad(_pad).GetButton(GamepadButton::A).down);
	ManagerFrame(_input);
	CHECK(!_input.GetState().GetGamepad(_pad).GetButton(GamepadButton::A).down && !_input.ButtonA.IsPressed());
	ManagerFrame(_input, [&] { _input.SetSimulatedGamepadButton(_pad, GamepadButton::A, false); });
	ManagerFrame(_input, [&] { _input.SetSimulatedGamepadButton(_pad, GamepadButton::A, true); });
	CHECK(_input.GetState().GetGamepad(_pad).GetButton(GamepadButton::A).JustPressed() && _input.ButtonA.IsPressed());
}

// Vibration: timed, on the player's active pad, stopped on demand. Simulated pads keep what is asked.
TEST(InputManager_Vibration)
{
	InputManager _input(nullptr);
	const unsigned int _a = static_cast<unsigned>(_input.ConnectSimulatedGamepad("A"));
	const unsigned int _b = static_cast<unsigned>(_input.ConnectSimulatedGamepad("B"));
	_input.SetGamepadVibration(_a, 0.5f, 2.f, 0.25f);
	CHECK(_input.GetGamepadVibration(_a) == FVector2(0.5f, 1.f));	// clamped
	ManagerFrame(_input);
	ManagerFrame(_input);
	CHECK(_input.GetGamepadVibration(_a) == FVector2(0.5f, 1.f));
	ManagerFrame(_input);
	CHECK(_input.GetGamepadVibration(_a) == FVector2());	// 0.3 s > 0.25 s

	ManagerFrame(_input, [&] { _input.SetSimulatedGamepadButton(_b, GamepadButton::X, true); });
	_input.SetPlayerVibration(0, 1.f, 0.f);
	CHECK(_input.GetGamepadVibration(_b) == FVector2(1.f, 0.f) && _input.GetGamepadVibration(_a) == FVector2());
	_input.StopAllVibration();
	CHECK(_input.GetGamepadVibration(_b) == FVector2());
	_input.SetGamepadVibration(_b, std::numeric_limits<Float>::quiet_NaN(), 0.5f);
	CHECK(_input.GetGamepadVibration(_b) == FVector2(0.f, 0.5f));
}

// What a menu shows for a source, by brand.
TEST(InputGlyphs_Labels)
{
	const auto _label = [](const char* _source, const GamepadType _type) { return InputGlyphs::GetLabel(InputSource::Parse(_source), _type); };
	CHECK(_label("Pad.A", GamepadType::PlayStation) == "Cross");
	CHECK(_label("Pad.A", GamepadType::Switch) == "B");
	CHECK(_label("Pad.Start", GamepadType::Xbox) == "Menu");
	CHECK(_label("Pad.LT", GamepadType::Switch) == "ZL");
	CHECK(_label("Pad.RT", GamepadType::PlayStation) == "R2");
	CHECK(_label("Pad.LeftStick", GamepadType::Xbox) == "Left stick");
	CHECK(_label("Key.LShift", GamepadType::Xbox) == "Left Shift");
	CHECK(_label("Key.Num1", GamepadType::Xbox) == "1");
	CHECK(_label("Mouse.Left", GamepadType::Xbox) == "Left click");
	CHECK(!_label("Scan.W", GamepadType::Xbox).empty());	// the key of the layout of this machine
	CHECK(InputGlyphs::GetIconName(InputSource::Parse("Pad.A"), GamepadType::PlayStation) == "PlayStation/Cross");
	CHECK(InputGlyphs::GetIconName(InputSource::Parse("Pad.DPadUp"), GamepadType::Generic) == "Gamepad/D-padUp");
	CHECK(InputGlyphs::GetIconName(InputSource::Parse("Key.Space"), GamepadType::Xbox) == "Keyboard/Space");
	CHECK(InputSource::Parse("Pad.Guide").IsValid() && InputSource::Parse("Pad.DPadLeft").ToString() == "Pad.DPadLeft");
}

// The editor's tools read every device even while the game has no input, and only while they ask for it.
TEST(InputManager_ToolState)
{
	InputManager _input(nullptr);
	const int _pad = _input.ConnectSimulatedGamepad("Tool pad");
	const auto _press = [&] { _input.HandleEvent(sf::Event(sf::Event::KeyPressed{ Key::K, Scan::K }), false); };

	ManagerFrame(_input, _press, 0.1f, false);	// not asked: off
	CHECK(!_input.IsToolStateOn() && !_input.GetToolState().GetKey(Key::K).down);

	_input.RequestToolState();
	ManagerFrame(_input, [&]
	{
		_press();
		_input.SetSimulatedGamepadButton(static_cast<unsigned>(_pad), GamepadButton::Y, true);
		_input.SetSimulatedGamepadAxis(static_cast<unsigned>(_pad), GamepadAxis::LeftX, 0.7f);
	}, 0.1f, false);
	CHECK(_input.IsToolStateOn());
	const InputState& _tools = _input.GetToolState();
	CHECK(_tools.GetKey(Key::K).JustPressed() && _tools.GetGamepad(static_cast<unsigned>(_pad)).GetButton(GamepadButton::Y).JustPressed());
	CHECK(_tools.GetGamepad(static_cast<unsigned>(_pad)).GetAxis(GamepadAxis::LeftX) == 0.7f);
	CHECK(!_input.GetState().GetKey(Key::K).down && _input.GetState().GetGamepad(static_cast<unsigned>(_pad)).GetAxis(GamepadAxis::LeftX) == 0.f);	// the game got nothing

	ManagerFrame(_input, 0.1f);	// not asked again: off, nothing stays held
	CHECK(!_input.IsToolStateOn() && !_input.GetToolState().GetKey(Key::K).down);
}
