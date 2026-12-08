#include "TestFramework.h"
#include "Managers/InputManager.h"

using namespace Krampus;
using Key = sf::Keyboard::Key;
using Scan = sf::Keyboard::Scan;

TEST(InputState_PressHoldRelease)
{
	InputState _state;
	_state.BeginFrame(0.f);
	_state.PressKey(Key::Space, Scan::Space);
	CHECK(_state.GetKey(Key::Space).JustPressed());
	CHECK(_state.GetKey(Key::Space).down);

	_state.BeginFrame(0.5f);
	CHECK(!_state.GetKey(Key::Space).JustPressed());	// one frame only
	CHECK(_state.GetKey(Key::Space).down);
	CHECK_NEAR(_state.GetKey(Key::Space).heldDuration, 0.5f, 1e-5f);

	_state.ReleaseKey(Key::Space, Scan::Space);
	CHECK(_state.GetKey(Key::Space).JustReleased());
	CHECK(!_state.GetKey(Key::Space).down);
	_state.BeginFrame(0.25f);
	CHECK_NEAR(_state.GetKey(Key::Space).timeSinceLastPress, 0.75f, 1e-5f);
	CHECK(!_state.GetKey(Key::Space).JustReleased());
}

TEST(InputState_PressAndReleaseInOneFrame)
{
	InputState _state;
	_state.BeginFrame(0.f);
	_state.PressKey(Key::A, Scan::Q);
	_state.ReleaseKey(Key::A, Scan::Q);
	_state.PressKey(Key::A, Scan::Q);	// key repeat: ignored while down
	_state.PressKey(Key::A, Scan::Q);
	const ButtonState& _a = _state.GetKey(Key::A);
	CHECK(_a.presses == 2);
	CHECK(_a.releases == 1);
	CHECK(_a.down);
	CHECK(_state.GetScancode(Scan::Q).presses == 2);	// AZERTY A = the physical QWERTY Q place
	CHECK(!_state.GetKey(Key::Unknown).down);			// out of range reads a released button
}

TEST(InputState_IgnoreHeldUntilReleased)
{
	InputState _state;
	_state.BeginFrame(0.f);
	_state.PressKey(Key::Space, Scan::Space);
	_state.BeginFrame(0.f);
	// The game gets the input back while Space is still held: release, and no press from its key repeats.
	_state.ReleaseAllAndIgnoreHeld([](size_t _kind, size_t _index)
		{
			return (_kind == InputState::KindKey && _index == static_cast<size_t>(Key::Space))
				|| (_kind == InputState::KindScancode && _index == static_cast<size_t>(Scan::Space));
		});
	CHECK(_state.GetKey(Key::Space).JustReleased());
	_state.BeginFrame(0.f);
	_state.PressKey(Key::Space, Scan::Space);
	CHECK(!_state.GetKey(Key::Space).down);
	_state.ReleaseKey(Key::Space, Scan::Space);
	CHECK(!_state.GetKey(Key::Space).JustReleased());	// was not down
	_state.PressKey(Key::Space, Scan::Space);
	CHECK(_state.GetKey(Key::Space).JustPressed());		// a real new press
}

TEST(InputState_GamepadAxesAndDisconnect)
{
	using Axis = GamepadAxis;
	InputState _state;
	_state.BeginFrame(0.f);
	_state.PressGamepadButton(1, GamepadButton::A);
	CHECK(!_state.GetGamepad(1).buttons[0].down);		// not connected
	_state.SetGamepadConnected(1, true, "Pad");
	_state.PressGamepadButton(1, GamepadButton::A);
	_state.SetGamepadAxis(1, Axis::LeftX, 0.5f);
	CHECK(_state.GetGamepad(1).buttons[0].JustPressed());

	_state.BeginFrame(0.f);
	_state.SetGamepadAxis(1, Axis::LeftX, 3.f);
	CHECK_NEAR(_state.GetGamepad(1).GetAxis(Axis::LeftX), 1.f, 1e-6f);		// clamped
	CHECK_NEAR(_state.GetGamepad(1).GetAxisDelta(Axis::LeftX), 0.5f, 1e-6f);
	_state.SetGamepadAxis(1, Axis::LeftY, std::numeric_limits<Float>::quiet_NaN());
	CHECK(_state.GetGamepad(1).GetAxis(Axis::LeftY) == 0.f);

	_state.SetGamepadConnected(1, false);
	CHECK(_state.GetGamepad(1).buttons[0].JustReleased());
	CHECK(_state.GetGamepad(1).GetAxis(Axis::LeftX) == 0.f);
	CHECK(_state.GetGamepad(99).connected == false);
}

TEST(InputState_Scroll)
{
	InputState _state;
	_state.BeginFrame(0.f);
	_state.AddScroll(sf::Mouse::Wheel::Vertical, 1.f);
	_state.AddScroll(sf::Mouse::Wheel::Vertical, 1.f);
	_state.AddScroll(sf::Mouse::Wheel::Horizontal, -1.f);
	CHECK(_state.GetScroll() == FVector2(-1.f, 2.f));
	_state.BeginFrame(0.f);
	CHECK(_state.GetScroll() == FVector2());
}

TEST(InputManager_LegacyEvents)
{
	InputManager _input(nullptr);
	int _press = 0, _hold = 0, _release = 0, _padPress = 0;
	auto _h1 = _input.Space.onPress.AddListener([&]() { ++_press; });
	auto _h2 = _input.Space.onPerform.AddListener([&]() { ++_hold; });
	auto _h3 = _input.Space.onRelease.AddListener([&]() { ++_release; });
	auto _h4 = _input.ButtonA.onPress.AddListener([&]() { ++_padPress; });
	const int _pad = _input.ConnectSimulatedGamepad();
	CHECK(_pad >= 0);

	// A press and its release in the same frame both broadcast, nothing held.
	_input.BeginFrame(true, 0.016f);
	_input.HandleEvent(sf::Event(sf::Event::KeyPressed{ Key::Space, Scan::Space }), true);
	_input.HandleEvent(sf::Event(sf::Event::KeyReleased{ Key::Space, Scan::Space }), true);
	_input.EndFrame(true);
	CHECK(_press == 1 && _release == 1 && _hold == 0);

	// Held over two frames: one press, Hold every frame.
	_input.BeginFrame(true, 0.016f);
	_input.HandleEvent(sf::Event(sf::Event::KeyPressed{ Key::Space, Scan::Space }), true);
	_input.HandleEvent(sf::Event(sf::Event::KeyPressed{ Key::Space, Scan::Space }), true);	// repeat
	_input.SetSimulatedGamepadButton(static_cast<unsigned>(_pad), GamepadButton::A, true);
	_input.EndFrame(true);
	_input.BeginFrame(true, 0.016f);
	_input.EndFrame(true);
	CHECK(_press == 2 && _hold == 2 && _input.Space.IsPressed());
	CHECK(_padPress == 1 && _input.ButtonA.IsPressed());

	// The editor takes the input: Space is released, and a press it consumed never reaches the game.
	_input.BeginFrame(false, 0.016f);
	_input.HandleEvent(sf::Event(sf::Event::KeyPressed{ Key::E, Scan::E }), false);
	_input.EndFrame(false);
	CHECK(_release == 2 && !_input.Space.IsPressed() && !_input.E.IsPressed() && !_input.ButtonA.IsPressed());
}
