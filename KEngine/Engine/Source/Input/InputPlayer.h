#pragma once
#include "Input/InputAsset.h"
#include "Input/InputBuffer.h"
#include "Utilities/System/Event.h"

namespace Krampus
{
	class InputState;

	/// <summary>What a listener of an action receives.</summary>
	struct InputActionEventData
	{
		const InputAction*	action			= nullptr;
		InputTriggerEvent	event			= InputTriggerEvent::None;
		InputActionValue	value;
		InputActionValue	previousValue;
		Float				elapsedTime		= 0.f;	// seconds since Started
		Float				triggeredTime	= 0.f;	// seconds spent Triggered since Started
		double				timestamp		= 0.0;	// seconds of real time of the player
		int					player			= 0;	// local player index (never a network id)
		InputSource			source;					// the binding of largest magnitude this frame
	};

	/// <summary>A binding the player can rebind: the slot-th binding of the action in the context (0 = the first).</summary>
	struct MappableBinding
	{
		std::string		context;
		std::string		action;
		int				slot		= 0;
		InputSource		defaultSource;		// what the context file says
		InputSource		source;				// what the player uses (invalid: unbound)
		Bool			overridden	= false;
		Bool			mappable	= true;		// false: "| fixed" in the file, listed but not changeable
	};

	/// <summary>How a rebind handles a key another binding of the context already uses.</summary>
	enum class RebindConflictPolicy : std::uint8_t
	{
		Swap,		// the other binding gets the old key (default, like most games)
		Unbind,		// the other binding loses its key
		Allow,		// both keep the key
		Refuse,		// the rebind fails (Refused), the player tries another key
	};

	struct RebindOptions
	{
		InputCaptureFilter		capture;			// set by StartRebind from the binding's device when keepDevice is true
		Bool					keepDevice	= true;		// a keyboard binding takes a key or a mouse button, a pad binding a pad input
		InputSource				cancel		= InputSource{ InputSource::Kind::Key, static_cast<std::uint16_t>(sf::Keyboard::Key::Escape) };
		Float					timeout		= 0.f;		// seconds; 0: wait for ever
		RebindConflictPolicy	conflicts	= RebindConflictPolicy::Swap;
	};

	/// <summary>What onRebind receives.</summary>
	struct RebindResult
	{
		enum class Status : std::uint8_t { Bound, Canceled, TimedOut, Refused };
		Status						status		= Status::Canceled;
		MappableBinding				binding;		// after the rebind
		InputSource					previous;		// the source before
		std::vector<MappableBinding>	changed;	// other bindings changed by the conflict policy (Swap, Unbind)
		std::vector<MappableBinding>	conflicts;	// bindings of the context that use the new source
	};

	/// <summary>
	/// An action as one player sees it this frame. Created when a context binds the action, or by FindAction; never destroyed
	/// before the player, so a pointer to it can be kept (no name lookup every frame).
	/// </summary>
	class InputActionInstance
	{
	public:
		/// <summary>Every event of this action (check data.event). Broadcast after the evaluation of the frame.</summary>
		Event<const InputActionEventData&>	onEvent;

		[[nodiscard]] const std::string& GetName() const { return name; }
		/// <returns>The asset, or nullptr when its file is missing (the value is then always 0).</returns>
		[[nodiscard]] const InputAction* GetAction() const { return action.get(); }
		[[nodiscard]] const InputActionValue& GetValue() const { return value; }
		template<typename T> [[nodiscard]] T GetValue() const { return value.Get<T>(); }
		[[nodiscard]] InputTriggerState GetTriggerState() const { return state; }
		[[nodiscard]] Bool IsTriggered() const { return state == InputTriggerState::Triggered; }
		/// <returns>True the frame it becomes Triggered (not the following ones while it stays Triggered).</returns>
		[[nodiscard]] Bool JustTriggered() const { return state == InputTriggerState::Triggered && previousState != InputTriggerState::Triggered; }
		/// <returns>True if this event happened this frame (polling instead of listening).</returns>
		[[nodiscard]] Bool Happened(const InputTriggerEvent _event) const { return (events & (1u << static_cast<unsigned>(_event))) != 0; }
		[[nodiscard]] Float GetElapsedTime() const { return elapsedTime; }
		[[nodiscard]] Float GetTriggeredTime() const { return triggeredTime; }
		[[nodiscard]] InputSource GetSource() const { return source; }

	private:
		std::string							name;
		std::shared_ptr<const InputAction>	action;
		InputActionValue					value, previousValue;
		InputTriggerState					state		= InputTriggerState::None;
		InputTriggerState					previousState	= InputTriggerState::None;
		std::vector<InputTriggerMemory>		triggerMemories;	// one per trigger of the action, this player's
		std::vector<InputModifierMemory>	modifierMemories;	// one per modifier of the action
		std::uint8_t						events		= 0;	// bit per InputTriggerEvent, this frame
		Float								elapsedTime	= 0.f, triggeredTime = 0.f;
		InputSource							source;

		// This frame's aggregation of the bindings.
		FVector2		sum, chosen;
		Float			bestMagnitude	= 0.f;
		std::uint64_t	chosenSince		= 0;
		Bool			hasChosen		= false;

		friend class InputPlayer;
	};

	/// <summary>
	/// One local player: the contexts it has, the state of its actions, the devices it reads. The InputManager has player 0,
	/// which reads every device (a solo game needs nothing more).
	///
	/// Each frame (InputManager::EndFrame): Evaluate reads the raw state through the active contexts, highest priority first.
	/// A context hides from the ones below it the keys of its actions that consume input, or everything if exclusive.
	/// The values of an action's bindings are aggregated (InputAction::aggregation), then the action gets its events.
	/// </summary>
	class InputPlayer
	{
	public:
		explicit InputPlayer(const int _index) : index(_index) { }
		InputPlayer(const InputPlayer&) = delete;
		InputPlayer& operator=(const InputPlayer&) = delete;

		/// <summary>The devices this player reads (all by default). Set by the InputManager while autoDevices is true.</summary>
		InputDeviceFilter	devices;
		/// <summary>False: the game sets devices itself and the InputManager leaves them.</summary>
		Bool				autoDevices	= true;

		// ---- Active device: the one of devices used last (a key, a click, the mouse moved; a pad button, a stick pushed).

		[[nodiscard]] InputDeviceKind GetActiveDevice() const { return activeDevice; }
		/// <returns>The gamepad slot used last (-1 none yet).</returns>
		[[nodiscard]] int GetActiveGamepad() const { return activeGamepad; }
		/// <summary>Broadcast after the frame's action events when the active device (or the active pad) changes.</summary>
		Event<InputDeviceKind>	onActiveDeviceChanged;

		[[nodiscard]] int GetIndex() const { return index; }

		// ---- Contexts. Changes made during a callback apply from the next frame.

		/// <summary>Adds the context (Content/Input/Name.kinputcontext), or changes its priority if it is already there.
		/// No priority: the one of the asset. False when the file is missing.</summary>
		bool AddContext(const std::string& _name, std::optional<int> _priority = std::nullopt);
		bool AddContext(std::shared_ptr<const InputContext> _context, std::optional<int> _priority = std::nullopt);
		bool RemoveContext(const std::string& _name);
		void ClearContexts();
		/// <summary>Counted add / remove for owners that come and go (InputComponent): the context stays while one owner still
		/// holds it. RemoveContext and ClearContexts ignore the count.</summary>
		bool AcquireContext(const std::string& _name);
		void ReleaseContext(const std::string& _name);
		[[nodiscard]] bool HasContext(const std::string& _name) const;
		/// <summary>A disabled context stays in the list (with its priority) but is not read.</summary>
		bool SetContextEnabled(const std::string& _name, const Bool _enabled);
		bool SetContextPriority(const std::string& _name, const int _priority);
		/// <returns>The names of the contexts, highest priority first, with their priority and enabled state.</returns>
		[[nodiscard]] std::vector<std::tuple<std::string, int, Bool>> GetContexts() const;

		// ---- Actions.

		/// <summary>The action (Content/Input/Name.kinputaction), created if needed. Keep the pointer: it lives as long as the player.</summary>
		InputActionInstance* FindAction(const std::string& _name);
		[[nodiscard]] InputActionValue GetActionValue(const std::string& _name) const;
		/// <summary>Every action the player has, in creation order (the debugger).</summary>
		[[nodiscard]] const std::vector<std::unique_ptr<InputActionInstance>>& GetActions() const { return instances; }
		/// <summary>The sources hidden from lower contexts during the last evaluation (the debugger).</summary>
		[[nodiscard]] const std::vector<InputSource>& GetConsumedSources() const { return consumed; }
		template<typename T> [[nodiscard]] T GetActionValue(const std::string& _name) const { return GetActionValue(_name).Get<T>(); }

		// ---- Rebinding: the player's own keys over the context files (player mappable keys). Saved by SaveBindings.

		/// <summary>Every binding of the context file as this player uses it (the context need not be active).</summary>
		[[nodiscard]] std::vector<MappableBinding> GetMappableBindings(const std::string& _context) const;
		/// <summary>The player's source for one binding (invalid source: unbound). False: no such binding, or it is fixed.</summary>
		bool SetBindingOverride(const std::string& _context, const std::string& _action, const int _slot, const InputSource& _source);
		bool ClearBindingOverride(const std::string& _context, const std::string& _action, const int _slot);
		/// <summary>Back to the files: every override of the context (empty: of every context).</summary>
		void ClearBindingOverrides(const std::string& _context = "");
		/// <summary>The bindings of the context (other than _except) that use _source.</summary>
		[[nodiscard]] std::vector<MappableBinding> FindConflicts(const std::string& _context, const InputSource& _source,
			const std::string& _exceptAction = "", const int _exceptSlot = -1) const;

		/// <summary>Waits for the next input on the player's devices and gives it to the binding (onRebind tells the result).
		/// While it waits, the player's actions read nothing. False: no such binding, or it is fixed.</summary>
		bool StartRebind(const std::string& _context, const std::string& _action, const int _slot, RebindOptions _options = { });
		void CancelRebind();
		[[nodiscard]] Bool IsRebinding() const { return rebind.has_value(); }
		/// <summary>Broadcast after the frame's action events when a rebind ends.</summary>
		Event<const RebindResult&>	onRebind;
		/// <summary>Broadcast when an override changes (rebind, Set / Clear, LoadBindings).</summary>
		Event<>						onBindingsChanged;

		/// <summary>The overrides as text ("override = Context | Action | slot | Source", Source "None" = unbound) and back.
		/// Decode replaces every override; unreadable lines go to _warnings.</summary>
		[[nodiscard]] std::string EncodeBindingOverrides() const;
		bool DecodeBindingOverrides(const std::string& _text, std::vector<std::string>* _warnings = nullptr);
		/// <summary>The file of this player's keys: InputBindings_P<index>.kinputsave in the save folder (SaveManager).</summary>
		[[nodiscard]] std::filesystem::path GetBindingsPath() const;
		bool SaveBindings() const;
		/// <summary>No file: nothing changes, true.</summary>
		bool LoadBindings();

		// ---- Input buffer.

		/// <summary>The actions recently done (actions with bufferTime > 0), for the game to use a bit later.</summary>
		[[nodiscard]] InputBuffer& GetBuffer() { return buffer; }
		/// <returns>True, and uses it, if the action was done within its bufferTime and not used yet.</returns>
		bool ConsumeBuffered(const InputActionInstance* _action) { return buffer.Consume(_action, time); }
		/// <returns>Real seconds since the player exists (the clock of the timestamps).</returns>
		[[nodiscard]] double GetTime() const { return time; }

		// ---- Frame.

		/// <summary>Reads the raw state and computes every action. _deltaTime: real seconds since the last frame.</summary>
		void Evaluate(const InputState& _state, const Float _deltaTime);
		/// <summary>Broadcasts the events Evaluate found (separate, so listeners can change contexts safely).</summary>
		void DispatchEvents();
		/// <summary>An action or context file changed (InputAssets::OnChanged): reload what uses it.</summary>
		void OnAssetChanged(const std::string& _name);

	private:
		struct BindingRuntime
		{
			InputActionInstance*	instance	= nullptr;	// nullptr: the action file is missing
			Bool					waitRelease	= false;	// held when the context became active
			std::vector<InputModifierMemory>	modifierMemories;	// one per modifier of the binding
			Bool					wasActive	= false;
			std::uint64_t			activeSince	= 0;		// frame the binding became actuated (LastActive)
		};
		struct ContextEntry
		{
			std::string							name;
			std::shared_ptr<const InputContext>	original;	// the file
			std::shared_ptr<const InputContext>	asset;		// the file with this player's overrides (the same pointer without any)
			int									priority	= 0;
			Bool								enabled		= true;
			std::uint64_t						order		= 0;	// ties of priority: the first added first
			std::vector<BindingRuntime>			bindings;
		};
		struct PendingEvent
		{
			InputActionInstance*	instance;
			InputTriggerEvent		event;
		};

		int												index;
		std::vector<ContextEntry>						contexts;	// sorted: highest priority first
		std::unordered_map<std::string, int>			contextOwners;	// AcquireContext counts
		std::vector<std::unique_ptr<InputActionInstance>>	instances;	// creation order: events are broadcast in this order
		std::unordered_map<std::string, InputActionInstance*>	instancesByName;
		std::vector<InputSource>						consumed;	// reused every frame
		std::vector<PendingEvent>						pending;	// reused every frame
		std::vector<InputActionInstance*>				order;		// evaluation order: an action after the ones its triggers watch
		Bool											orderDirty	= true;
		InputBuffer										buffer;
		std::uint64_t									frame		= 0;
		std::uint64_t									nextOrder	= 0;
		double											time		= 0.0;
		std::map<std::string, InputSource>				overrides;	// "context|action|slot" -> source
		struct RebindState
		{
			std::string		context, action;
			int				slot		= 0;
			RebindOptions	options;
			std::uint64_t	startFrame	= 0;
			Float			elapsed		= 0.f;
		};
		std::optional<RebindState>						rebind;
		std::vector<RebindResult>						rebindResults;	// dispatched with the events
		Bool											bindingsChanged	= false;
		InputDeviceKind									activeDevice	= InputDeviceKind::None;
		int												activeGamepad	= -1;
		Bool											deviceChanged	= false;

		ContextEntry* FindContext(const std::string& _name);
		void ResolveBindings(ContextEntry& _entry, const Bool _waitRelease);
		void SortContexts();
		void Accumulate(InputActionInstance& _instance, BindingRuntime& _runtime, const FVector2& _value, const InputSource& _source);
		void Finish(InputActionInstance& _instance, const InputState& _state, const Float _deltaTime);
		void SetupInstance(InputActionInstance& _instance);
		void ComputeOrder();
		void UpdateActiveDevice(const InputState& _state);
		void ApplyOverrides(ContextEntry& _entry);
		void RefreshContext(const std::string& _context);
		void UpdateRebind(const InputState& _state, const Float _deltaTime);
		[[nodiscard]] std::shared_ptr<const InputContext> OriginalContext(const std::string& _context) const;
		[[nodiscard]] static std::string OverrideKey(const std::string& _context, const std::string& _action, const int _slot);
	};

	/// <summary>A context a component holds while it reads its default keys (PlayerMovement, VehicleMovement): acquired once,
	/// released when the component is destroyed or stops using it.</summary>
	struct HeldInputContext
	{
		InputPlayer*	player		= nullptr;	// set by Acquire even when the file is missing (no retry every frame)
		std::string		context;
		Bool			acquired	= false;

		HeldInputContext() = default;
		HeldInputContext(const HeldInputContext&) = delete;
		HeldInputContext& operator=(const HeldInputContext&) = delete;
		~HeldInputContext() { Release(); }

		void Acquire(InputPlayer& _player, const std::string& _context)
		{
			Release();
			player = &_player;
			context = _context;
			acquired = _player.AcquireContext(_context);
		}
		void Release()
		{
			if (acquired && player) player->ReleaseContext(context);
			acquired = false;
			player = nullptr;
		}
	};

}
