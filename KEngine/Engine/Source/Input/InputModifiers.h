#pragma once
#include "Input/InputExtension.h"
#include "Input/InputTypes.h"

namespace Krampus
{

	/// <summary>What a modifier remembers for one player (Smoothing). Two players never share it.</summary>
	struct InputModifierMemory
	{
		FVector2	value;
		Bool		initialized	= false;
	};

	/// <summary>
	/// Changes a value before the triggers see it (dead zone, invert Y, response curve...). On a binding it changes that
	/// binding only; on an action, the aggregated value. Modifiers are applied in their order. A script or a plugin adds
	/// its own like a trigger: subclass, VisitParams, Modify, then KRAMPUS_INPUT_MODIFIER(Class, "Name", "Tooltip").
	/// Values: axes in [-1, 1], triggers [0, 1]; a Bool action reads x.
	/// </summary>
	class InputModifier : public InputExtension
	{
	public:
		using Registry = InputRegistry<InputModifier>;

		/// <param name="_deltaTime">Real seconds of the frame.</param>
		[[nodiscard]] virtual FVector2 Modify(const FVector2& _value, const InputValueType _type, InputModifierMemory& _memory, const Float _deltaTime) const = 0;

		[[nodiscard]] std::unique_ptr<InputExtension> CreateDefault() const override;
		static void RegisterBuiltIns();
	};

	/// <summary>Applies the modifiers in order; a value that is not finite becomes 0 (a broken custom modifier never spreads NaN).</summary>
	FVector2 ApplyModifiers(const std::vector<std::shared_ptr<const InputModifier>>& _modifiers, FVector2 _value, const InputValueType _type,
		InputModifierMemory* _memories, const Float _deltaTime);

}

/// Registers a modifier class (default constructible) under a name, with the tooltip the editor shows.
#define KRAMPUS_INPUT_MODIFIER(Class, Name, Tooltip) \
	static const bool KInputModifierRegistered_##Class = (::Krampus::InputModifier::Registry::Register(Name, Tooltip, []() -> std::unique_ptr<::Krampus::InputModifier> { return std::make_unique<Class>(); }), true)
