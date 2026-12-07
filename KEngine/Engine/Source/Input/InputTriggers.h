#pragma once
#include "Input/InputExtension.h"
#include "Input/InputTypes.h"

namespace Krampus
{
	class InputActionInstance;
	class InputPlayer;

	/// <summary>
	/// How a trigger takes part in the state of its action (like Unreal):
	///   Explicit: one of them Triggered is enough.  Implicit: all of them must be Triggered (Chord).
	///   Blocker: Triggered blocks the action.
	/// </summary>
	enum class InputTriggerCategory : std::uint8_t { Explicit, Implicit, Blocker };

	/// <summary>
	/// What one trigger of one action remembers for one player: timers, counts, the actions it watches. Two players never
	/// share it, even with the same asset. Plain data, reset by assignment.
	/// </summary>
	struct InputTriggerMemory
	{
		static constexpr size_t MAX_REFERENCES = 8;

		Float			time		= 0.f;
		Float			time2		= 0.f;
		int				count		= 0;
		Bool			flag		= false;
		Bool			wasActuated	= false;
		std::array<const InputActionInstance*, MAX_REFERENCES>	actions{};	// resolved once (Resolve), never by name per frame
		std::array<InputSource, MAX_REFERENCES>					sources{};
		int				actionCount	= 0;
		int				sourceCount	= 0;
	};

	/// <summary>What a trigger sees this frame.</summary>
	struct InputTriggerContext
	{
		const InputActionValue&		value;		// the value of the action after its modifiers
		Float						deltaTime;	// real seconds (not slowed by the time dilation; it runs during a game pause)
		const InputState&			state;		// raw input (Sequence)
		const InputDeviceFilter&	devices;
	};

	/// <summary>
	/// A condition on an action (Hold, Tap, DoubleTap...). The object is the configuration, shared by every player; the
	/// state is in the InputTriggerMemory given to Update. A script or a plugin adds its own:
	///
	///   class RhythmTrigger : public InputTrigger
	///   {
	///   public:
	///       Float bpm = 120.f;
	///       void VisitParams(InputParamVisitor& _v) override { InputTrigger::VisitParams(_v); _v.FloatParam("bpm", "Beats per minute.", bpm, 1.f, 600.f); }
	///       InputTriggerState Update(InputTriggerMemory& _m, const InputTriggerContext& _c) const override { ... }
	///   };
	///   KRAMPUS_INPUT_TRIGGER(RhythmTrigger, "Rhythm", "Triggers when pressed on the beat.");
	/// </summary>
	class InputTrigger : public InputExtension
	{
	public:
		using Registry = InputRegistry<InputTrigger>;

		Float	actuationThreshold	= 0.5f;	// magnitude from which the input counts as pressed

		[[nodiscard]] virtual InputTriggerCategory GetCategory() const { return InputTriggerCategory::Explicit; }
		/// <summary>Once, when the action is set up for a player: finds the actions / inputs named in the parameters.</summary>
		virtual void Resolve(InputTriggerMemory&, InputPlayer&) const { }
		[[nodiscard]] virtual InputTriggerState Update(InputTriggerMemory& _memory, const InputTriggerContext& _context) const = 0;

		void VisitParams(InputParamVisitor& _visitor) override;
		[[nodiscard]] std::unique_ptr<InputExtension> CreateDefault() const override;
		static void RegisterBuiltIns();

	protected:
		[[nodiscard]] Bool IsActuated(const InputTriggerContext& _context) const { return _context.value.Magnitude() >= std::max(actuationThreshold, 1e-6f); }
	};

	/// <summary>
	/// Combines the states of the triggers of an action: blocked -> None; all implicit and one explicit Triggered -> Triggered;
	/// else Ongoing if one is Ongoing or an explicit one is Triggered; else None. An action without explicit trigger gets an
	/// implicit Down (Triggered while the value is not 0), so a Chord alone needs its own key too.
	/// </summary>
	struct InputTriggerResult
	{
		Bool	anyExplicit			= false;
		Bool	explicitTriggered	= false;
		Bool	anyImplicit			= false;
		Bool	implicitAllTriggered = true;
		Bool	blocked				= false;
		Bool	anyOngoing			= false;

		void Add(const InputTriggerCategory _category, const InputTriggerState _state);
		[[nodiscard]] InputTriggerState Get() const;
	};

}

/// Registers a trigger class (default constructible) under a name, with the tooltip the editor shows.
#define KRAMPUS_INPUT_TRIGGER(Class, Name, Tooltip) \
	static const bool KInputTriggerRegistered_##Class = (::Krampus::InputTrigger::Registry::Register(Name, Tooltip, []() -> std::unique_ptr<::Krampus::InputTrigger> { return std::make_unique<Class>(); }), true)
