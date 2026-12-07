#include "InputState.h"

void Krampus::ButtonState::Press()
{
	if (ignored || down) return;	// a key repeat or a key held since the game got the input back
	down = true;
	if (presses < 255) ++presses;
	heldDuration = 0.f;
	timeSinceLastPress = 0.f;
}

void Krampus::ButtonState::Release()
{
	ignored = false;
	if (!down) return;
	down = false;
	if (releases < 255) ++releases;
}

void Krampus::ButtonState::BeginFrame(const Float _deltaTime)
{
	presses = 0;
	releases = 0;
	downAtFrameStart = down;
	if (down) heldDuration += _deltaTime;
	timeSinceLastPress = std::min(timeSinceLastPress + _deltaTime, 1e9f);
}

void Krampus::InputState::BeginFrame(const Float _deltaTime)
{
	const Float _delta = std::isfinite(_deltaTime) && _deltaTime > 0.f ? _deltaTime : 0.f;
	for (ButtonState& _button : keys) _button.BeginFrame(_delta);
	for (ButtonState& _button : scancodes) _button.BeginFrame(_delta);
	for (ButtonState& _button : mouseButtons) _button.BeginFrame(_delta);
	for (GamepadState& _pad : gamepads)
	{
		if (!_pad.connected) continue;
		for (ButtonState& _button : _pad.buttons) _button.BeginFrame(_delta);
		_pad.previousAxes = _pad.axes;
	}
	scroll = FVector2();
	keyboardMouseUsed = false;
}

void Krampus::InputState::PressKey(const sf::Keyboard::Key _key, const sf::Keyboard::Scancode _scancode)
{
	if (const size_t _index = static_cast<size_t>(_key); _index < keys.size()) keys[_index].Press();
	if (const size_t _index = static_cast<size_t>(_scancode); _index < scancodes.size()) scancodes[_index].Press();
	keyboardMouseUsed = true;
}

void Krampus::InputState::ReleaseKey(const sf::Keyboard::Key _key, const sf::Keyboard::Scancode _scancode)
{
	if (const size_t _index = static_cast<size_t>(_key); _index < keys.size()) keys[_index].Release();
	if (const size_t _index = static_cast<size_t>(_scancode); _index < scancodes.size()) scancodes[_index].Release();
}

void Krampus::InputState::PressMouseButton(const sf::Mouse::Button _button)
{
	if (const size_t _index = static_cast<size_t>(_button); _index < mouseButtons.size()) mouseButtons[_index].Press();
	keyboardMouseUsed = true;
}

void Krampus::InputState::ReleaseMouseButton(const sf::Mouse::Button _button)
{
	if (const size_t _index = static_cast<size_t>(_button); _index < mouseButtons.size()) mouseButtons[_index].Release();
}

void Krampus::InputState::AddScroll(const sf::Mouse::Wheel _wheel, const Float _delta)
{
	if (!std::isfinite(_delta)) return;
	keyboardMouseUsed = true;
	if (_wheel == sf::Mouse::Wheel::Horizontal) scroll.x += _delta;
	else scroll.y += _delta;
}

void Krampus::InputState::SetGamepadConnected(const unsigned int _pad, const Bool _connected, const std::string& _name, const GamepadType _type)
{
	if (_pad >= gamepads.size()) return;
	GamepadState& _state = gamepads[_pad];
	if (!_connected)
		for (ButtonState& _button : _state.buttons) _button.Release();	// counted this frame: the game sees the releases
	_state.connected = _connected;
	_state.name = _connected ? _name : "";
	_state.type = _connected ? _type : GamepadType::Generic;
	_state.axes.fill(0.f);
	_state.previousAxes.fill(0.f);
}

Krampus::ButtonState* Krampus::InputState::FindGamepadButton(const unsigned int _pad, const GamepadButton _button)
{
	const size_t _index = static_cast<size_t>(_button);
	if (_pad >= gamepads.size() || _index >= GamepadState::ButtonCount || !gamepads[_pad].connected) return nullptr;
	return &gamepads[_pad].buttons[_index];
}

void Krampus::InputState::PressGamepadButton(const unsigned int _pad, const GamepadButton _button)
{
	if (ButtonState* _state = FindGamepadButton(_pad, _button)) _state->Press();
}

void Krampus::InputState::ReleaseGamepadButton(const unsigned int _pad, const GamepadButton _button)
{
	if (ButtonState* _state = FindGamepadButton(_pad, _button)) _state->Release();
}

void Krampus::InputState::SetGamepadAxis(const unsigned int _pad, const GamepadAxis _axis, const Float _value)
{
	const size_t _index = static_cast<size_t>(_axis);
	if (_pad >= gamepads.size() || _index >= GamepadState::AxisCount || !gamepads[_pad].connected) return;
	const Float _min = _axis == GamepadAxis::LT || _axis == GamepadAxis::RT ? 0.f : -1.f;
	gamepads[_pad].axes[_index] = std::isfinite(_value) ? std::clamp(_value, _min, 1.f) : 0.f;
}

Bool Krampus::InputState::WasGamepadUsed(const unsigned int _pad) const
{
	if (_pad >= gamepads.size() || !gamepads[_pad].connected) return false;
	const GamepadState& _state = gamepads[_pad];
	for (const ButtonState& _button : _state.buttons)
		if (_button.JustPressed()) return true;
	for (size_t _i = 0; _i < GamepadState::AxisCount; ++_i)
		if (std::abs(_state.axes[_i]) > 0.5f && std::abs(_state.previousAxes[_i]) <= 0.5f) return true;
	return false;
}

void Krampus::InputState::ReleaseAll()
{
	for (ButtonState& _button : keys) _button.Release();
	for (ButtonState& _button : scancodes) _button.Release();
	for (ButtonState& _button : mouseButtons) _button.Release();
	for (GamepadState& _pad : gamepads)
		for (ButtonState& _button : _pad.buttons) _button.Release();
}

void Krampus::InputState::ReleaseAllAndIgnoreHeld(const std::function<Bool(size_t _kind, size_t _index)>& _isHeld)
{
	ReleaseAll();
	for (size_t _i = 0; _i < keys.size(); ++_i) keys[_i].ignored = _isHeld(KindKey, _i);
	for (size_t _i = 0; _i < scancodes.size(); ++_i) scancodes[_i].ignored = _isHeld(KindScancode, _i);
	for (size_t _i = 0; _i < mouseButtons.size(); ++_i) mouseButtons[_i].ignored = _isHeld(KindMouse, _i);
	for (size_t _pad = 0; _pad < gamepads.size(); ++_pad)
	{
		if (!gamepads[_pad].connected) continue;
		for (size_t _b = 0; _b < GamepadState::ButtonCount; ++_b)
			gamepads[_pad].buttons[_b].ignored = _isHeld(KindGamepad, _pad * GamepadState::ButtonCount + _b);
	}
}

auto Krampus::InputState::GetKey(const sf::Keyboard::Key _key) const -> const ButtonState&
{
	const size_t _index = static_cast<size_t>(_key);
	return _index < keys.size() ? keys[_index] : none;
}

auto Krampus::InputState::GetScancode(const sf::Keyboard::Scancode _scancode) const -> const ButtonState&
{
	const size_t _index = static_cast<size_t>(_scancode);
	return _index < scancodes.size() ? scancodes[_index] : none;
}

auto Krampus::InputState::GetMouseButton(const sf::Mouse::Button _button) const -> const ButtonState&
{
	const size_t _index = static_cast<size_t>(_button);
	return _index < mouseButtons.size() ? mouseButtons[_index] : none;
}

auto Krampus::InputState::GetGamepad(const unsigned int _pad) const -> const GamepadState&
{
	static const GamepadState _none;	// plain data, no GPU or audio resource
	return _pad < gamepads.size() ? gamepads[_pad] : _none;
}
