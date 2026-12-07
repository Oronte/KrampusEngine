#pragma once
#include "Core/KrampusObject.h"
#include "InputState.h"
#include "Input/InputPlayer.h"
#include "Input/XInputBackend.h"

namespace Krampus
{

	/// <summary>
	/// Centralized input processing system mapping keyboard, mouse, and game controller hardware events to engine events.
	/// </summary>
	class InputManager : public KrampusObject
	{
		using Key			= sf::Keyboard::Key;
		using MouseButton	= sf::Mouse::Button;
		using MouseWheel	= sf::Mouse::Wheel;
		using JoystickAxis	= sf::Joystick::Axis;

	public:
		/// <summary>
		/// Structure encapsulating press, continuous hold, and release events for an individual button or key.
		/// </summary>
		struct Input
		{
			/// <summary>Broadcast when key or button is first pressed down.</summary>
			Event<>			onPress;
			/// <summary>Broadcast every frame while key or button is continuously held.</summary>
			Event<>			onPerform; // Called every framewhile holding
			/// <summary>Broadcast when key or button is released.</summary>
			Event<>			onRelease;

			/// <summary>Held down now.</summary>
			[[nodiscard]] Bool IsPressed() const { return isPressed; }

		private:
			Bool			isPressed	= false;

			// Replays the presses and releases of the frame in order, so a press and its release in one frame both broadcast.
			void Apply(const ButtonState& _state)
			{
				Bool _down = _state.downAtFrameStart;
				for (int _i = 0; _i < _state.presses + _state.releases; ++_i)
				{
					_down = !_down;
					if (_down) onPress.Broadcast();
					else onRelease.Broadcast();
				}
				isPressed = _state.down;
			}
			void Update()
			{
				if (isPressed) onPerform.Broadcast();
			}
			friend class InputManager;
		};

	public:
		// Every key, mouse button and gamepad button is an Input (onPress, onPerform, onRelease): A..Z, Num0..Num9, Space, Enter, F1..F15,
		// MouseLeftClick, ButtonA... The list is in InputKeys.def, shared with the code that polls them and the one that names them for the editor.
#define KRAMPUS_KEY(Name, SfmlKey) Input Name;
#define KRAMPUS_MOUSE_BUTTON(Name, SfmlName) Input Name;
#define KRAMPUS_PAD_BUTTON(Name) Input Name;
#include "InputKeys.def"

		// MOUSE MOVEMENT 
		Event<IVector2> MouseMovedWorld;
		Event<IVector2> MouseMovedScreen;

		// MOUSE WHEEL 
		Event<Float> MouseWheelScroll;      // 1 / -1 for each scroll

		// TEXT
		Event<std::uint32_t> TextEntered;   // unicode of each character typed (8 = Backspace, 13 = Enter)

		// OTHER MOUSE EVENTS
		Event<> FocusGain;
		Event<> FocusLost;
		Event<> MouseEntred;
		Event<> MouseLeft;

		// JOYSTICK / GAMEPAD 
		Event<FVector2> LeftJoystick;       // [-100 ; 100]
		Event<FVector2> RightJoystick;      // [-100 ; 100]
		Event<Float> BackTriggerLeft;       // LT [0 ; 100]
		Event<Float> BackTriggerRight;      // RT [0 ; 100]
		Event<FVector2> DPad;				// [-100 ; 100]

		// Other Events
		Event<IVector2> WindowResize;
		Event<> WindowClose;

		/// <summary>
		/// Names of every event ("A.Press", "A.Hold", "A.Release", "MouseWheelScroll", "FocusGain"...), for the editor.
		/// </summary>
		const std::vector<std::string>& GetEventNames();

		/// <summary>The event with this name, or nullptr if there is none of this kind (the kind depends on the name: see FindFloatEvent...).</summary>
		Event<>* FindEvent(const std::string& _name);
		Event<Float>* FindFloatEvent(const std::string& _name);
		Event<FVector2>* FindVectorEvent(const std::string& _name);
		Event<IVector2>* FindPointEvent(const std::string& _name);

		/// <summary>
		/// Constructs the InputManager associated with the engine world.
		/// </summary>
		/// <param name="_engine">Pointer to Engine world.</param>
		InputManager(Engine* _engine);
		~InputManager();

		/// <summary>The raw state of every device this frame (keys by layout and by scancode, mouse, gamepads).</summary>
		[[nodiscard]] const InputState& GetState() const { return state; }
		/// <summary>
		/// The raw state for the editor's tools (key capture, test, debugger): every device, whatever the game's focus.
		/// Filled only while a tool asks for it: call RequestToolState every frame it is needed (from the next frame on).
		/// </summary>
		void RequestToolState() { toolStateAsked = true; }
		[[nodiscard]] const InputState& GetToolState() const { return toolState; }
		[[nodiscard]] Bool IsToolStateOn() const { return toolStateOn; }

		// The frame cycle, called by the Engine (and the tests). _gameGetsInput: the game window has the focus and no layer
		// (the editor) takes the input. A press goes in only then; a release always goes in, so nothing stays stuck.
		/// <summary>Starts the frame with the real time (no time dilation), from the clock of the InputManager or given.</summary>
		void BeginFrame(const Bool _gameGetsInput);
		void BeginFrame(const Bool _gameGetsInput, const Float _realDeltaTime);
		/// <summary>One SFML event (a backend: translates it into the raw state).</summary>
		void HandleEvent(const sf::Event& _event, const Bool _gameGetsInput);
		/// <summary>Polls the gamepads, broadcasts the events of the frame (A.Press, A.Hold...), then evaluates the actions
		/// of every player and broadcasts their events.</summary>
		void EndFrame(const Bool _gameGetsInput);

		// ---- Local players. MaxPlayers exist from the start (their actions can be kept); GetPlayerCount of them play.

		static constexpr int MaxPlayers = 4;
		/// <summary>A local player (0 always plays). Its contexts give the actions. Index clamped to [0, MaxPlayers - 1].</summary>
		[[nodiscard]] InputPlayer& GetPlayer(const int _index = 0);
		/// <returns>The players that play (Settings > Input > localPlayers).</returns>
		[[nodiscard]] int GetPlayerCount() const { return playerCount; }
		/// <summary>1 to MaxPlayers. One player reads the keyboard and every pad; with more, player i gets pad slot i (unless
		/// AssignGamepad says otherwise) and player 0 the keyboard and mouse too.</summary>
		void SetPlayerCount(const int _count);
		/// <summary>Gives a pad slot to a player (-1: back to the automatic rule). For "press a button to join": onUnassignedGamepadUsed.</summary>
		void AssignGamepad(const unsigned int _slot, const int _player);
		/// <returns>The player that reads this pad slot now (-1: none).</returns>
		[[nodiscard]] int GetGamepadPlayer(const unsigned int _slot) const;

		/// <summary>A pad slot got a device (plugged in), lost it (unplugged), or a pad no player reads was used.</summary>
		Event<unsigned int>	onGamepadConnected;
		Event<unsigned int>	onGamepadDisconnected;
		Event<unsigned int>	onUnassignedGamepadUsed;

		// ---- Gamepads.

		/// <summary>Xbox pads through XInput (separate triggers, vibration). Off: SFML reads every pad. Pads are reconnected.</summary>
		void SetUseXInput(const Bool _use);
		/// <summary>How the slot's device is read: "XInput", "SFML", "Simulated" or "" (empty slot).</summary>
		[[nodiscard]] const char* GetGamepadBackend(const unsigned int _slot) const;

		/// <summary>Motor speeds in [0, 1] (low: heavy, left; high: light, right) for _duration seconds (0: until changed). XInput
		/// pads only. Stopped while the game has no input and on the editor's Stop.</summary>
		void SetGamepadVibration(const unsigned int _slot, const Float _low, const Float _high, const Float _duration = 0.f);
		/// <summary>The same on the player's active pad, else on every pad it reads.</summary>
		void SetPlayerVibration(const int _player, const Float _low, const Float _high, const Float _duration = 0.f);
		void StopAllVibration();
		/// <returns>What the slot is asked now (x low, y high), before the strength setting.</returns>
		[[nodiscard]] FVector2 GetGamepadVibration(const unsigned int _slot) const;
		void SetVibrationSettings(const Bool _enabled, const Float _strength) { vibrationEnabled = _enabled; vibrationStrength = std::clamp(_strength, 0.f, 1.f); }

		// ---- Simulated pads (tests, replays): a slot no backend touches. Call between BeginFrame and EndFrame like events.

		/// <returns>The slot, or -1 when every slot is taken.</returns>
		int ConnectSimulatedGamepad(const std::string& _name = "Simulated", const GamepadType _type = GamepadType::Xbox);
		void DisconnectSimulatedGamepad(const unsigned int _slot);
		void SetSimulatedGamepadButton(const unsigned int _slot, const GamepadButton _button, const Bool _down);
		void SetSimulatedGamepadAxis(const unsigned int _slot, const GamepadAxis _axis, const Float _value);

		/// <summary>The contexts player 0 always has (Settings > Input), comma separated: the previous ones are removed.</summary>
		void SetDefaultContexts(const std::string& _names);
		/// <summary>Every player back to the default contexts only (the editor's Stop: what the game added goes away).</summary>
		void ResetPlayers();
		/// <summary>The players' own keys (InputPlayer::SaveBindings / LoadBindings) for every player. Loaded by the Engine at start;
		/// saving is the game's choice (a key settings menu's "Apply").</summary>
		void LoadAllBindings();
		bool SaveAllBindings() const;

	private:
		static constexpr size_t PadButtonCount = 10;	// KRAMPUS_PAD_BUTTON of InputKeys.def

		InputState										state;
		InputState										toolState;
		Bool											toolStateAsked	= false;
		Bool											toolStateOn		= false;
		std::array<ButtonState, PadButtonCount>			legacyPadButtons;	// ButtonA... = the same button of any gamepad
		Bool											hadGameInput	= false;
		sf::Clock										frameClock;
		Float											frameDelta		= 0.f;
		std::vector<std::unique_ptr<InputPlayer>>		players;
		int												playerCount		= 1;
		Bool											gameInputThisFrame	= false;

		// A device in a pad slot of the state.
		enum class PadBackend : std::uint8_t { None, Sfml, XInput, Simulated };
		struct PadDevice
		{
			PadBackend		backend		= PadBackend::None;
			unsigned int	id			= 0;		// sf::Joystick id or XInput user
			std::uint32_t	physical	= 0;		// buttons held on the device (even while the game has no input)
			int				owner		= -1;		// AssignGamepad (-1: automatic)
			Float			low = 0.f, high = 0.f, vibrationLeft = 0.f;	// asked vibration; vibrationLeft <= 0 with a value: until changed
			Bool			timed		= false;
			FVector2		sent;					// last vibration sent to the device
		};
		std::array<PadDevice, InputState::MaxGamepads>	pads;
		std::unordered_map<std::uint32_t, unsigned int>	lastSlots;		// device key -> slot it had: a pad plugged again gets it back
		std::array<std::int8_t, sf::Joystick::Count>	sfmlSkipped{};	// 1: an XInput pad, left to XInput
		std::unique_ptr<XInputBackend>					xinput;
		Bool											useXInput		= true;
		Bool											vibrationEnabled	= true;
		Float											vibrationStrength	= 1.f;
		Bool											warnedNoVibration	= false;

		std::vector<std::string>						defaultContexts;
		Event<const std::string&>::ListenerHandle		assetChangedHandle;
		FVector2										lastLeftStick, lastRightStick, lastDPad;
		Float											lastLeftTrigger = 0.f, lastRightTrigger = 0.f;

		std::vector<std::string>						eventNames;
		std::unordered_map<std::string, Event<>*>		voidEvents;
		std::unordered_map<std::string, Event<Float>*>	floatEvents;
		std::unordered_map<std::string, Event<FVector2>*>	vectorEvents;
		std::unordered_map<std::string, Event<IVector2>*>	pointEvents;

		void BuildEventTable();
		void UpdateSystemEvent(const std::optional<sf::Event>& _event);
		void PollGamepads(const Bool _gameGetsInput);
		void PollXInput(const Bool _gameGetsInput);
		void PollSfml(const Bool _gameGetsInput);
		int ConnectPad(const PadBackend _backend, const unsigned int _id, const std::string& _name, const GamepadType _type);
		void DisconnectPad(const unsigned int _slot);
		int FindPad(const PadBackend _backend, const unsigned int _id) const;
		int EnsureSfmlPad(const unsigned int _joystick);
		void SetPadAxis(const unsigned int _slot, const GamepadAxis _axis, const Float _value, const Bool _gameGetsInput);
		void SetPadButtons(const unsigned int _slot, const std::uint32_t _held, const std::uint32_t _mask, const Bool _gameGetsInput);
		void UpdateLegacyPadButtons();
		void UpdatePlayerDevices();
		void UpdateVibration(const Bool _gameGetsInput);
		void BroadcastGamepadAxes();
		Bool IsPhysicallyHeld(const size_t _kind, const size_t _index) const;

		friend class Engine;
	};

}
