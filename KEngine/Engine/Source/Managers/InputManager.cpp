#include "InputManager.h"
#include "Graphics/Mouse.h"
#include "Graphics/Window.h"
#include "Input/InputAssets.h"
#include "Utilities/Debug/Profiler.h"

namespace
{
	// Standard button (GamepadButton A, B, X, Y, LB, RB, Back, Start, LS, RS) -> index in the KRAMPUS_PAD_BUTTON list of
	// InputKeys.def (A, B, X, Y, Start, Back, LB, RB, LS, RS).
	constexpr std::array<size_t, 10> LegacyPadButton = { 0, 1, 2, 3, 6, 7, 5, 4, 8, 9 };

	constexpr std::uint32_t DPadMask = Krampus::GamepadMapping::Bit(Krampus::GamepadButton::DPadUp) | Krampus::GamepadMapping::Bit(Krampus::GamepadButton::DPadDown)
		| Krampus::GamepadMapping::Bit(Krampus::GamepadButton::DPadLeft) | Krampus::GamepadMapping::Bit(Krampus::GamepadButton::DPadRight);
	constexpr std::uint32_t AllButtons = (1u << Krampus::GamepadState::ButtonCount) - 1u;

	std::uint32_t DeviceKey(const std::uint8_t _backend, const unsigned int _id) { return static_cast<std::uint32_t>(_backend) << 16 | _id; }
}

Krampus::InputManager::InputManager(Engine* _engine)
	: KrampusObject(_engine)
{
	for (int _i = 0; _i < MaxPlayers; ++_i) players.push_back(std::make_unique<InputPlayer>(_i));
	xinput = std::make_unique<XInputBackend>();
	UpdatePlayerDevices();
	// An action or context saved in the editor: the players use the new version at once.
	assetChangedHandle = InputAssets::OnChanged().AddListener([this](const std::string& _name)
		{
			for (const std::unique_ptr<InputPlayer>& _player : players) _player->OnAssetChanged(_name);
		});
}

Krampus::InputManager::~InputManager()
{
	StopAllVibration();
	UpdateVibration(false);	// the motors stop before the backend goes
}

auto Krampus::InputManager::GetPlayer(const int _index) -> InputPlayer&
{
	assert(_index >= 0 && _index < MaxPlayers);
	return *players[static_cast<size_t>(std::clamp(_index, 0, MaxPlayers - 1))];
}

void Krampus::InputManager::SetPlayerCount(const int _count)
{
	playerCount = std::clamp(_count, 1, MaxPlayers);
	UpdatePlayerDevices();
}

void Krampus::InputManager::AssignGamepad(const unsigned int _slot, const int _player)
{
	if (_slot >= pads.size()) return;
	pads[_slot].owner = _player >= 0 && _player < MaxPlayers ? _player : -1;
	UpdatePlayerDevices();
}

int Krampus::InputManager::GetGamepadPlayer(const unsigned int _slot) const
{
	if (_slot >= pads.size()) return -1;
	for (int _i = 0; _i < playerCount; ++_i)
		if (players[static_cast<size_t>(_i)]->devices.HasGamepad(_slot)) return _i;
	return -1;
}

void Krampus::InputManager::SetDefaultContexts(const std::string& _names)
{
	InputPlayer& _player = GetPlayer(0);
	for (const std::string& _name : defaultContexts) _player.RemoveContext(_name);
	defaultContexts.clear();
	std::stringstream _stream(_names);
	std::string _name;
	while (std::getline(_stream, _name, ','))
	{
		const size_t _first = _name.find_first_not_of(' '), _last = _name.find_last_not_of(' ');
		if (_first == std::string::npos) continue;
		_name = _name.substr(_first, _last - _first + 1);
		if (_player.AddContext(_name)) defaultContexts.push_back(_name);
	}
}

void Krampus::InputManager::ResetPlayers()
{
	for (const std::unique_ptr<InputPlayer>& _player : players)
	{
		_player->CancelRebind();
		_player->ClearContexts();
	}
	for (const std::string& _name : defaultContexts) GetPlayer(0).AddContext(_name);
	StopAllVibration();
}

void Krampus::InputManager::LoadAllBindings()
{
	for (const std::unique_ptr<InputPlayer>& _player : players) _player->LoadBindings();
}

bool Krampus::InputManager::SaveAllBindings() const
{
	bool _ok = true;
	for (const std::unique_ptr<InputPlayer>& _player : players) _ok = _player->SaveBindings() && _ok;
	return _ok;
}

void Krampus::InputManager::BeginFrame(const Bool _gameGetsInput)
{
	BeginFrame(_gameGetsInput, frameClock.restart().asSeconds());
}

void Krampus::InputManager::BeginFrame(const Bool _gameGetsInput, const Float _realDeltaTime)
{
	frameDelta = std::isfinite(_realDeltaTime) && _realDeltaTime > 0.f ? _realDeltaTime : 0.f;
	gameInputThisFrame = _gameGetsInput;
	state.BeginFrame(frameDelta);
	// The tools' state: on while a tool asked for it last frame. Turned off, nothing stays held.
	if (toolStateOn && !toolStateAsked) toolState.ReleaseAll();
	toolStateOn = toolStateAsked;
	toolStateAsked = false;
	if (toolStateOn) toolState.BeginFrame(frameDelta);
	for (ButtonState& _button : legacyPadButtons) _button.BeginFrame(frameDelta);

	// The game gets the input back (focus, Play, editor done): what is still held gives no press until released.
	if (_gameGetsInput && !hadGameInput)
	{
		state.ReleaseAllAndIgnoreHeld([this](const size_t _kind, const size_t _index) { return IsPhysicallyHeld(_kind, _index); });
		for (size_t _i = 0; _i < LegacyPadButton.size(); ++_i)
		{
			ButtonState& _legacy = legacyPadButtons[LegacyPadButton[_i]];
			_legacy.Release();
			for (unsigned int _pad = 0; _pad < InputState::MaxGamepads; ++_pad)
				if (state.GetGamepad(_pad).buttons[_i].ignored) _legacy.ignored = true;
		}
	}
	hadGameInput = _gameGetsInput;
}

Bool Krampus::InputManager::IsPhysicallyHeld(const size_t _kind, const size_t _index) const
{
	switch (_kind)
	{
	case InputState::KindKey:		return sf::Keyboard::isKeyPressed(static_cast<sf::Keyboard::Key>(_index));
	case InputState::KindScancode:	return sf::Keyboard::isKeyPressed(static_cast<sf::Keyboard::Scancode>(_index));
	case InputState::KindMouse:		return sf::Mouse::isButtonPressed(static_cast<sf::Mouse::Button>(_index));
	default:
	{
		const size_t _slot = _index / GamepadState::ButtonCount;
		return _slot < pads.size() && (pads[_slot].physical >> (_index % GamepadState::ButtonCount) & 1u) != 0;
	}
	}
}

void Krampus::InputManager::HandleEvent(const sf::Event& _event, const Bool _gameGetsInput)
{
	if (toolStateOn)
	{
		if (const auto* _key = _event.getIf<sf::Event::KeyPressed>()) toolState.PressKey(_key->code, _key->scancode);
		else if (const auto* _key = _event.getIf<sf::Event::KeyReleased>()) toolState.ReleaseKey(_key->code, _key->scancode);
		else if (const auto* _button = _event.getIf<sf::Event::MouseButtonPressed>()) toolState.PressMouseButton(_button->button);
		else if (const auto* _button = _event.getIf<sf::Event::MouseButtonReleased>()) toolState.ReleaseMouseButton(_button->button);
		else if (const auto* _wheel = _event.getIf<sf::Event::MouseWheelScrolled>()) toolState.AddScroll(_wheel->wheel, _wheel->delta);
		else if (_event.is<sf::Event::MouseMoved>()) toolState.NoteMouseMoved();
	}
	if (const auto* _key = _event.getIf<sf::Event::KeyPressed>())
	{
		if (_gameGetsInput) state.PressKey(_key->code, _key->scancode);
	}
	else if (const auto* _key = _event.getIf<sf::Event::KeyReleased>())
		state.ReleaseKey(_key->code, _key->scancode);
	else if (const auto* _button = _event.getIf<sf::Event::MouseButtonPressed>())
	{
		if (_gameGetsInput) state.PressMouseButton(_button->button);
	}
	else if (const auto* _button = _event.getIf<sf::Event::MouseButtonReleased>())
		state.ReleaseMouseButton(_button->button);
	else if (const auto* _button = _event.getIf<sf::Event::JoystickButtonPressed>())
	{
		if (const int _slot = EnsureSfmlPad(_button->joystickId); _slot >= 0)
		{
			const GamepadType _type = state.GetGamepad(static_cast<unsigned>(_slot)).type;
			GamepadAxis _trigger;
			if (GamepadMapping::SfmlButtonIsTrigger(_type, _button->button, _trigger))
			{
				SetPadAxis(static_cast<unsigned>(_slot), _trigger, 1.f, _gameGetsInput);
			}
			else if (const GamepadButton _logical = GamepadMapping::FromSfmlButton(_type, _button->button); _logical != GamepadButton::Count)
			{
				const std::uint32_t _bit = GamepadMapping::Bit(_logical);
				SetPadButtons(static_cast<unsigned>(_slot), pads[static_cast<size_t>(_slot)].physical | _bit, _bit, _gameGetsInput);
			}
		}
	}
	else if (const auto* _button = _event.getIf<sf::Event::JoystickButtonReleased>())
	{
		if (const int _slot = FindPad(PadBackend::Sfml, _button->joystickId); _slot >= 0)
		{
			const GamepadType _type = state.GetGamepad(static_cast<unsigned>(_slot)).type;
			GamepadAxis _trigger;
			if (GamepadMapping::SfmlButtonIsTrigger(_type, _button->button, _trigger))
				SetPadAxis(static_cast<unsigned>(_slot), _trigger, 0.f, true);
			else if (const GamepadButton _logical = GamepadMapping::FromSfmlButton(_type, _button->button); _logical != GamepadButton::Count)
			{
				const std::uint32_t _bit = GamepadMapping::Bit(_logical);
				SetPadButtons(static_cast<unsigned>(_slot), pads[static_cast<size_t>(_slot)].physical & ~_bit, _bit, _gameGetsInput);
			}
		}
	}

	if (!_gameGetsInput) return;

	// Characters typed, as the keyboard layout gives them (an AZERTY "1" is the Shift + the key, not Num1). Never game actions.
	if (const auto* _text = _event.getIf<sf::Event::TextEntered>())
		TextEntered.Broadcast(static_cast<std::uint32_t>(_text->unicode));

	if (const auto* _wheel = _event.getIf<sf::Event::MouseWheelScrolled>())
	{
		state.AddScroll(_wheel->wheel, _wheel->delta);
		MouseWheelScroll.Broadcast(_wheel->delta);	// both wheels, as before
	}
	if (_event.is<sf::Event::MouseMoved>()) state.NoteMouseMoved();

	if (Engine* _world = GetWorld())
	{
		const Mouse* _mouse = _world->GetMouse();
		if (_mouse->HasMoved() && _world->GetWindowRef().HasFocus())
		{
			MouseMovedWorld.Broadcast(_mouse->GetPosition());
			MouseMovedScreen.Broadcast(_mouse->GetScreenPosition());
		}
	}
}

void Krampus::InputManager::EndFrame(const Bool _gameGetsInput)
{
	PollGamepads(_gameGetsInput);
	if (!_gameGetsInput) state.ReleaseAll();
	UpdateLegacyPadButtons();
	UpdatePlayerDevices();
	UpdateVibration(_gameGetsInput);

#define KRAMPUS_KEY(Name, SfmlKey) Name.Apply(state.GetKey(Key::SfmlKey));
#define KRAMPUS_MOUSE_BUTTON(Name, SfmlName) Name.Apply(state.GetMouseButton(MouseButton::SfmlName));
#include "InputKeys.def"

	Input* const _padInputs[] = {
#define KRAMPUS_PAD_BUTTON(Name) &Name,
#include "InputKeys.def"
	};
	static_assert(std::size(_padInputs) == PadButtonCount);
	for (size_t _i = 0; _i < PadButtonCount; ++_i) _padInputs[_i]->Apply(legacyPadButtons[_i]);

	BroadcastGamepadAxes();

	if (_gameGetsInput)
	{
		// A held input broadcasts onPerform every frame.
#define KRAMPUS_KEY(Name, SfmlKey) Name.Update();
#define KRAMPUS_MOUSE_BUTTON(Name, SfmlName) Name.Update();
#define KRAMPUS_PAD_BUTTON(Name) Name.Update();
#include "InputKeys.def"

		// "Press a button to join": a pad no player reads.
		for (unsigned int _slot = 0; _slot < InputState::MaxGamepads; ++_slot)
			if (state.WasGamepadUsed(_slot) && GetGamepadPlayer(_slot) < 0) onUnassignedGamepadUsed.Broadcast(_slot);
	}

	// The actions: when the game has no input everything was released above, so they end (Completed / Canceled).
	{
		PROFILE_SCOPE("Input actions");
		for (int _i = 0; _i < playerCount; ++_i) players[static_cast<size_t>(_i)]->Evaluate(state, frameDelta);
		for (int _i = 0; _i < playerCount; ++_i) players[static_cast<size_t>(_i)]->DispatchEvents();
	}
}

// ---- Gamepad slots

int Krampus::InputManager::FindPad(const PadBackend _backend, const unsigned int _id) const
{
	for (size_t _slot = 0; _slot < pads.size(); ++_slot)
		if (pads[_slot].backend == _backend && pads[_slot].id == _id) return static_cast<int>(_slot);
	return -1;
}

int Krampus::InputManager::ConnectPad(const PadBackend _backend, const unsigned int _id, const std::string& _name, const GamepadType _type)
{
	if (const int _existing = FindPad(_backend, _id); _existing >= 0) return _existing;

	// The slot this device had before (a pad unplugged and plugged again stays with its player), else the first free one.
	const std::uint32_t _key = DeviceKey(static_cast<std::uint8_t>(_backend), _id);
	int _slot = -1;
	if (const auto _last = lastSlots.find(_key); _last != lastSlots.end() && pads[_last->second].backend == PadBackend::None)
		_slot = static_cast<int>(_last->second);
	for (size_t _i = 0; _i < pads.size() && _slot < 0; ++_i)
		if (pads[_i].backend == PadBackend::None) _slot = static_cast<int>(_i);
	if (_slot < 0)
	{
		LOG_WARNING("Input: no free gamepad slot for \"" + _name + "\"");
		return -1;
	}

	PadDevice& _pad = pads[static_cast<size_t>(_slot)];
	const int _owner = _pad.owner;
	_pad = PadDevice{ };
	_pad.backend = _backend;
	_pad.id = _id;
	_pad.owner = _owner;
	lastSlots[_key] = static_cast<unsigned int>(_slot);
	state.SetGamepadConnected(static_cast<unsigned>(_slot), true, _name, _type);
	toolState.SetGamepadConnected(static_cast<unsigned>(_slot), true, _name, _type);
	LOG_MSG("Input: gamepad " + std::to_string(_slot) + " connected (" + _name + ", " + GetGamepadBackend(static_cast<unsigned>(_slot)) + ")");
	UpdatePlayerDevices();
	onGamepadConnected.Broadcast(static_cast<unsigned int>(_slot));
	return _slot;
}

void Krampus::InputManager::DisconnectPad(const unsigned int _slot)
{
	if (_slot >= pads.size() || pads[_slot].backend == PadBackend::None) return;
	if (pads[_slot].backend == PadBackend::XInput && xinput) xinput->SetVibration(pads[_slot].id, 0.f, 0.f);
	const int _owner = pads[_slot].owner;
	pads[_slot] = PadDevice{ };
	pads[_slot].owner = _owner;
	state.SetGamepadConnected(_slot, false);
	toolState.SetGamepadConnected(_slot, false);
	LOG_MSG("Input: gamepad " + std::to_string(_slot) + " disconnected");
	UpdatePlayerDevices();
	onGamepadDisconnected.Broadcast(_slot);
}

const char* Krampus::InputManager::GetGamepadBackend(const unsigned int _slot) const
{
	if (_slot >= pads.size()) return "";
	switch (pads[_slot].backend)
	{
	case PadBackend::Sfml:		return "SFML";
	case PadBackend::XInput:	return "XInput";
	case PadBackend::Simulated:	return "Simulated";
	default:					return "";
	}
}

void Krampus::InputManager::SetPadButtons(const unsigned int _slot, const std::uint32_t _held, const std::uint32_t _mask, const Bool _gameGetsInput)
{
	// Only the buttons of _mask change; a press goes in only when the game has the input, a release always.
	PadDevice& _pad = pads[_slot];
	for (size_t _b = 0; _b < GamepadState::ButtonCount; ++_b)
	{
		const std::uint32_t _bit = 1u << _b;
		if (!(_mask & _bit)) continue;
		const Bool _down = (_held & _bit) != 0, _was = (_pad.physical & _bit) != 0;
		if (_down && !_was && _gameGetsInput) state.PressGamepadButton(_slot, static_cast<GamepadButton>(_b));
		if (!_down && _was) state.ReleaseGamepadButton(_slot, static_cast<GamepadButton>(_b));
		if (toolStateOn && _down != _was)
		{
			if (_down) toolState.PressGamepadButton(_slot, static_cast<GamepadButton>(_b));
			else toolState.ReleaseGamepadButton(_slot, static_cast<GamepadButton>(_b));
		}
	}
	_pad.physical = (_pad.physical & ~_mask) | (_held & _mask);
}

void Krampus::InputManager::SetPadAxis(const unsigned int _slot, const GamepadAxis _axis, const Float _value, const Bool _gameGetsInput)
{
	state.SetGamepadAxis(_slot, _axis, _gameGetsInput ? _value : 0.f);
	if (toolStateOn) toolState.SetGamepadAxis(_slot, _axis, _value);
}

void Krampus::InputManager::SetUseXInput(const Bool _use)
{
	if (_use == useXInput) return;
	useXInput = _use;
	// Every real pad is read again by the new backends from the next poll.
	for (unsigned int _slot = 0; _slot < pads.size(); ++_slot)
		if (pads[_slot].backend == PadBackend::Sfml || pads[_slot].backend == PadBackend::XInput) DisconnectPad(_slot);
	sfmlSkipped.fill(0);
}

void Krampus::InputManager::PollGamepads(const Bool _gameGetsInput)
{
	PollXInput(_gameGetsInput);
	PollSfml(_gameGetsInput);
}

void Krampus::InputManager::PollXInput(const Bool _gameGetsInput)
{
	if (!useXInput || !xinput || !xinput->IsAvailable()) return;
	for (unsigned int _user = 0; _user < XInputBackend::UserCount; ++_user)
	{
		GamepadMapping::XInputPad _raw;
		const Bool _connected = xinput->Read(_user, _raw, frameDelta);
		int _slot = FindPad(PadBackend::XInput, _user);
		if (!_connected)
		{
			if (_slot >= 0) DisconnectPad(static_cast<unsigned>(_slot));
			continue;
		}
		if (_slot < 0) _slot = ConnectPad(PadBackend::XInput, _user, "Xbox pad " + std::to_string(_user + 1), GamepadType::Xbox);
		if (_slot < 0) continue;

		SetPadButtons(static_cast<unsigned>(_slot), GamepadMapping::XInputButtons(_raw), AllButtons, _gameGetsInput);
		std::array<Float, GamepadState::AxisCount> _axes{};
		GamepadMapping::XInputAxes(_raw, _axes);
		for (size_t _a = 0; _a < _axes.size(); ++_a)
			SetPadAxis(static_cast<unsigned>(_slot), static_cast<GamepadAxis>(_a), _axes[_a], _gameGetsInput);
	}
}

int Krampus::InputManager::EnsureSfmlPad(const unsigned int _joystick)
{
	if (const int _slot = FindPad(PadBackend::Sfml, _joystick); _slot >= 0) return _slot;
	if (_joystick >= sf::Joystick::Count || sfmlSkipped[_joystick] || !sf::Joystick::isConnected(_joystick)) return -1;

	const sf::Joystick::Identification _id = sf::Joystick::getIdentification(_joystick);
	const std::string _name = _id.name.toAnsiString();
	if (useXInput && xinput && xinput->IsAvailable() && GamepadMapping::LooksLikeXInput(_id.vendorId, _name))
	{
		sfmlSkipped[_joystick] = 1;	// XInput reads it
		return -1;
	}
	return ConnectPad(PadBackend::Sfml, _joystick, _name, GamepadMapping::GuessType(_id.vendorId, _name));
}

void Krampus::InputManager::PollSfml(const Bool _gameGetsInput)
{
	// Hot plug by polling: no event to miss. sf::Joystick is updated by the window's event processing.
	for (unsigned int _joystick = 0; _joystick < sf::Joystick::Count; ++_joystick)
	{
		if (!sf::Joystick::isConnected(_joystick))
		{
			sfmlSkipped[_joystick] = 0;
			if (const int _slot = FindPad(PadBackend::Sfml, _joystick); _slot >= 0) DisconnectPad(static_cast<unsigned>(_slot));
			continue;
		}
		const int _slot = EnsureSfmlPad(_joystick);
		if (_slot < 0) continue;

		std::array<Float, sf::Joystick::AxisCount> _raw{};
		for (unsigned int _axis = 0; _axis < sf::Joystick::AxisCount; ++_axis)
		{
			const auto _sfAxis = static_cast<sf::Joystick::Axis>(_axis);
			_raw[_axis] = sf::Joystick::hasAxis(_joystick, _sfAxis) ? sf::Joystick::getAxisPosition(_joystick, _sfAxis) / 100.f : 0.f;
		}
		const GamepadType _type = state.GetGamepad(static_cast<unsigned>(_slot)).type;
		std::array<Float, GamepadState::AxisCount> _axes{};
		GamepadMapping::FromSfmlAxes(_type, _raw, _axes);
		for (size_t _a = 0; _a < _axes.size(); ++_a)
		{
			const auto _axis = static_cast<GamepadAxis>(_a);
			if (_type == GamepadType::Switch && (_axis == GamepadAxis::LT || _axis == GamepadAxis::RT))
			{
				if (!_gameGetsInput) state.SetGamepadAxis(static_cast<unsigned>(_slot), _axis, 0.f);	// set by the ZL / ZR buttons (and in the tools' state)
				continue;
			}
			SetPadAxis(static_cast<unsigned>(_slot), _axis, _axes[_a], _gameGetsInput);
		}
		// The D-pad of SFML is an axis: its buttons come from it.
		const std::uint32_t _dPad = GamepadMapping::DPadButtons(_axes[static_cast<size_t>(GamepadAxis::DPadX)], _axes[static_cast<size_t>(GamepadAxis::DPadY)]);
		SetPadButtons(static_cast<unsigned>(_slot), _dPad, DPadMask, _gameGetsInput);
	}
}

// ---- Simulated pads

int Krampus::InputManager::ConnectSimulatedGamepad(const std::string& _name, const GamepadType _type)
{
	unsigned int _id = 0;
	while (FindPad(PadBackend::Simulated, _id) >= 0) ++_id;
	return ConnectPad(PadBackend::Simulated, _id, _name, _type);
}

void Krampus::InputManager::DisconnectSimulatedGamepad(const unsigned int _slot)
{
	if (_slot < pads.size() && pads[_slot].backend == PadBackend::Simulated) DisconnectPad(_slot);
}

void Krampus::InputManager::SetSimulatedGamepadButton(const unsigned int _slot, const GamepadButton _button, const Bool _down)
{
	if (_slot >= pads.size() || pads[_slot].backend != PadBackend::Simulated || _button >= GamepadButton::Count) return;
	const std::uint32_t _bit = GamepadMapping::Bit(_button);
	SetPadButtons(_slot, _down ? _bit : 0u, _bit, gameInputThisFrame);
}

void Krampus::InputManager::SetSimulatedGamepadAxis(const unsigned int _slot, const GamepadAxis _axis, const Float _value)
{
	if (_slot >= pads.size() || pads[_slot].backend != PadBackend::Simulated) return;
	SetPadAxis(_slot, _axis, _value, gameInputThisFrame);
}

// ---- Players and legacy events

void Krampus::InputManager::UpdatePlayerDevices()
{
	// One player: everything. More: player i reads pad slot i (or the pads given by AssignGamepad), player 0 the keyboard too.
	std::array<std::uint32_t, MaxPlayers> _masks{};
	for (unsigned int _slot = 0; _slot < pads.size(); ++_slot)
	{
		int _player = pads[_slot].owner;
		if (_player < 0) _player = playerCount == 1 ? 0 : static_cast<int>(_slot);
		if (_player < playerCount) _masks[static_cast<size_t>(_player)] |= 1u << _slot;
	}
	for (int _i = 0; _i < MaxPlayers; ++_i)
	{
		InputPlayer& _player = *players[static_cast<size_t>(_i)];
		if (!_player.autoDevices) continue;
		_player.devices.keyboardMouse = _i == 0;
		_player.devices.gamepads = _i < playerCount ? _masks[static_cast<size_t>(_i)] : 0u;
	}
}

void Krampus::InputManager::UpdateLegacyPadButtons()
{
	// ButtonA... follow the same button of any pad (as before): replayed from the standard state of each pad.
	for (size_t _b = 0; _b < LegacyPadButton.size(); ++_b)
	{
		ButtonState& _legacy = legacyPadButtons[LegacyPadButton[_b]];
		Bool _anyDown = false, _anyPress = false;
		for (unsigned int _slot = 0; _slot < InputState::MaxGamepads; ++_slot)
		{
			const ButtonState& _button = state.GetGamepad(_slot).buttons[_b];
			_anyDown = _anyDown || _button.down;
			_anyPress = _anyPress || _button.JustPressed();
		}
		if (_anyPress && _legacy.down) _legacy.Release();	// pressed again in the frame: release, then press
		if (_anyPress) _legacy.Press();
		if (!_anyDown) _legacy.Release();
	}
}

// ---- Vibration

void Krampus::InputManager::SetGamepadVibration(const unsigned int _slot, const Float _low, const Float _high, const Float _duration)
{
	if (_slot >= pads.size() || pads[_slot].backend == PadBackend::None) return;
	PadDevice& _pad = pads[_slot];
	_pad.low = std::isfinite(_low) ? std::clamp(_low, 0.f, 1.f) : 0.f;
	_pad.high = std::isfinite(_high) ? std::clamp(_high, 0.f, 1.f) : 0.f;
	_pad.timed = std::isfinite(_duration) && _duration > 0.f;
	_pad.vibrationLeft = _pad.timed ? _duration : 0.f;
	if (_pad.backend == PadBackend::Sfml && (_pad.low > 0.f || _pad.high > 0.f) && !warnedNoVibration)
	{
		warnedNoVibration = true;
		LOG(VerbosityType::Verbose, "Input: no vibration on SFML pads (only XInput ones)");
	}
}

void Krampus::InputManager::SetPlayerVibration(const int _player, const Float _low, const Float _high, const Float _duration)
{
	const InputPlayer& _target = GetPlayer(_player);
	if (_target.GetActiveDevice() == InputDeviceKind::Gamepad && _target.GetActiveGamepad() >= 0)
	{
		SetGamepadVibration(static_cast<unsigned>(_target.GetActiveGamepad()), _low, _high, _duration);
		return;
	}
	for (unsigned int _slot = 0; _slot < pads.size(); ++_slot)
		if (_target.devices.HasGamepad(_slot)) SetGamepadVibration(_slot, _low, _high, _duration);
}

void Krampus::InputManager::StopAllVibration()
{
	for (unsigned int _slot = 0; _slot < pads.size(); ++_slot) SetGamepadVibration(_slot, 0.f, 0.f);
}

Krampus::FVector2 Krampus::InputManager::GetGamepadVibration(const unsigned int _slot) const
{
	return _slot < pads.size() ? FVector2(pads[_slot].low, pads[_slot].high) : FVector2();
}

void Krampus::InputManager::UpdateVibration(const Bool _gameGetsInput)
{
	for (PadDevice& _pad : pads)
	{
		if (_pad.backend == PadBackend::None) continue;
		if (_pad.timed)
		{
			_pad.vibrationLeft -= frameDelta;
			if (_pad.vibrationLeft <= 0.f) _pad.low = _pad.high = 0.f, _pad.timed = false;
		}
		const Float _scale = _gameGetsInput && vibrationEnabled ? vibrationStrength : 0.f;
		const FVector2 _wanted(_pad.low * _scale, _pad.high * _scale);
		if (_wanted == _pad.sent) continue;
		_pad.sent = _wanted;
		if (_pad.backend == PadBackend::XInput && xinput) xinput->SetVibration(_pad.id, _wanted.x, _wanted.y);
	}
}

void Krampus::InputManager::BroadcastGamepadAxes()
{
	// The first connected pad, in the old range [-100, 100] (triggers [0, 100]); broadcast when the value changes.
	const GamepadState* _pad = nullptr;
	for (unsigned int _i = 0; _i < InputState::MaxGamepads && !_pad; ++_i)
		if (state.GetGamepad(_i).connected) _pad = &state.GetGamepad(_i);

	using Axis = GamepadAxis;
	const auto _get = [_pad](const Axis _axis) { return _pad ? _pad->GetAxis(_axis) * 100.f : 0.f; };
	const FVector2 _left(_get(Axis::LeftX), _get(Axis::LeftY));
	const FVector2 _right(_get(Axis::RightX), _get(Axis::RightY));
	const FVector2 _dPad(_get(Axis::DPadX), -_get(Axis::DPadY));	// the old event had SFML's PovY: up positive
	const Float _leftTrigger = _get(Axis::LT), _rightTrigger = _get(Axis::RT);

	if (_left != lastLeftStick) LeftJoystick.Broadcast(lastLeftStick = _left);
	if (_right != lastRightStick) RightJoystick.Broadcast(lastRightStick = _right);
	if (_dPad != lastDPad) DPad.Broadcast(lastDPad = _dPad);
	if (_leftTrigger != lastLeftTrigger) BackTriggerLeft.Broadcast(lastLeftTrigger = _leftTrigger);
	if (_rightTrigger != lastRightTrigger) BackTriggerRight.Broadcast(lastRightTrigger = _rightTrigger);
}

void Krampus::InputManager::UpdateSystemEvent(const std::optional<sf::Event>& _event)
{
    if (!_event.has_value()) return;

    if (_event->is<sf::Event::FocusGained>()) FocusGain.Broadcast();
    if (_event->is<sf::Event::FocusLost>()) FocusLost.Broadcast();
    if (_event->is<sf::Event::MouseEntered>()) MouseEntred.Broadcast();
    if (_event->is<sf::Event::MouseLeft>()) MouseLeft.Broadcast();

    if (const sf::Event::Resized* _resized = _event->getIf<sf::Event::Resized>())
        WindowResize.Broadcast(_resized->size);
    if (_event->is<sf::Event::Closed>()) WindowClose.Broadcast();
}
