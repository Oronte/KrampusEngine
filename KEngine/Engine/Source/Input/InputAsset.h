#pragma once
#include "Input/InputTypes.h"
#include "Input/InputTriggers.h"
#include "Input/InputModifiers.h"

namespace Krampus
{

	/// <summary>How the values of several bindings of one action become one value.</summary>
	enum class InputAggregation : std::uint8_t
	{
		SumClamped,		// sum, then each axis (Axis1D) or the length (Axis2D) clamped to 1: opposite keys cancel, a diagonal is not faster
		Sum,			// sum, not clamped
		MaxMagnitude,	// the binding of largest magnitude
		FirstActive,	// the first actuated binding, in the order of the contexts (priority) then of the bindings
		LastActive,		// the binding actuated most recently
	};

	/// <summary>
	/// An action of the game (Jump, Move, Fire...), independent of the keys: Content/Input/Name.kinputaction.
	/// The game listens to the action; contexts say which keys drive it. Its name (with folders) is its identity.
	/// </summary>
	struct InputAction
	{
		static constexpr int VERSION = 1;

		std::string			name;			// not in the file: the file name
		std::string			description;
		std::string			category;		// to sort the actions in the editor and the key settings of a game
		InputValueType		valueType	= InputValueType::Bool;
		InputAggregation	aggregation	= InputAggregation::SumClamped;
		Bool				consumeInput = true;	// its keys are hidden from the contexts below the one that binds it
		std::vector<std::shared_ptr<const InputModifier>>	modifiers;	// on the aggregated value, in order
		std::vector<std::shared_ptr<const InputTrigger>>	triggers;	// none: Triggered while the value is not 0
		Float				bufferTime	= 0.f;	// > 0: the InputBuffer keeps this action that many seconds
		InputTriggerEvent	bufferEvent	= InputTriggerEvent::Started;	// the event the buffer records

		[[nodiscard]] std::string Encode() const;
		/// <summary>Reads what Encode wrote. Unknown lines are reported in _warnings and skipped. False when nothing was understood.</summary>
		static bool Decode(const std::string& _text, InputAction& _out, std::vector<std::string>* _warnings = nullptr);
	};

	/// <summary>One key (or button, axis, stick) that drives an action in a context.</summary>
	struct InputBinding
	{
		std::string		action;					// name of the InputAction
		InputSource		source;
		FVector2		scale		= FVector2(1.f, 1.f);	// the source value times this, per axis: (0, -1) makes a key the "up" of a Move
		Float			deadZone	= 0.15f;	// analog sources only: below it the value is 0, above it is rescaled to [0, 1]
		Bool			mappable	= true;		// the player may rebind it ("| fixed" in the file: no, Escape of a pause menu for example)
		std::vector<std::shared_ptr<const InputModifier>>	modifiers;	// after the scale, before the aggregation

		/// <summary>Same settings (modifiers compared by kind and parameters).</summary>
		bool operator==(const InputBinding& _other) const;
	};

	/// <summary>
	/// A set of bindings that is active or not (IMC_Gameplay, IMC_Menu...): Content/Input/Name.kinputcontext.
	/// Several contexts are stacked by priority; a higher one can hide keys (consumeInput of the action) or every
	/// lower context (exclusive).
	/// </summary>
	struct InputContext
	{
		static constexpr int VERSION = 1;

		std::string					name;		// not in the file: the file name
		std::string					description;
		int							priority	= 0;		// default priority when added
		Bool						exclusive	= false;	// while active, the contexts below it are not read at all
		Bool						requireReleaseOnActivate = true;	// keys held when it becomes active do nothing until released
		std::vector<InputBinding>	bindings;

		[[nodiscard]] std::string Encode() const;
		static bool Decode(const std::string& _text, InputContext& _out, std::vector<std::string>* _warnings = nullptr);
	};

	/// <summary>Text of an enum (files, editor) and back. Parse returns false for an unknown text.</summary>
	const char* ToString(InputValueType _type);
	const char* ToString(InputAggregation _aggregation);
	bool Parse(const std::string& _text, InputValueType& _out);
	bool Parse(const std::string& _text, InputAggregation& _out);
	const char* ToString(InputTriggerEvent _event);
	bool Parse(const std::string& _text, InputTriggerEvent& _out);

	/// <summary>A trigger or modifier from "Hold | holdTime=1" (the text after "trigger =" or "modifier ="). nullptr: unknown kind.</summary>
	std::shared_ptr<const InputTrigger> ParseTrigger(const std::string& _text, std::vector<std::string>* _warnings = nullptr);
	std::shared_ptr<const InputModifier> ParseModifier(const std::string& _text, std::vector<std::string>* _warnings = nullptr);

}
