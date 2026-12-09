#pragma once
#include "Reflection/Reflection.h"
#include <algorithm>
#include <cmath>

// Editing several objects at once (multi-selection): which values differ, and what an edit of one gives the others.
// No ImGui: tested by EngineTests.
namespace Krampus::InspectorMultiEdit
{
	/// <returns>True when _a and _b hold the same type and the same value (FVector2 and Color have no ==).</returns>
	inline bool SameValue(const PropertyValue& _a, const PropertyValue& _b)
	{
		if (_a.index() != _b.index()) return false;
		return std::visit([&](const auto& _value) -> bool
		{
			using T = std::decay_t<decltype(_value)>;
			const T& _other = std::get<T>(_b);
			if constexpr (std::is_same_v<T, FVector2>) return _value.x == _other.x && _value.y == _other.y;
			else if constexpr (std::is_same_v<T, Color>) return _value.r == _other.r && _value.g == _other.g && _value.b == _other.b && _value.a == _other.a;
			else return _value == _other;
		}, _a);
	}

	/// <returns>True when component _axis (0 x, 1 y) of two FVector2 values differs; for other types, whether the values differ.</returns>
	inline bool AxisDiffers(const PropertyValue& _a, const PropertyValue& _b, const int _axis)
	{
		if (std::holds_alternative<FVector2>(_a) && std::holds_alternative<FVector2>(_b))
			return _axis == 0 ? std::get<FVector2>(_a).x != std::get<FVector2>(_b).x : std::get<FVector2>(_a).y != std::get<FVector2>(_b).y;
		return !SameValue(_a, _b);
	}

	/// <summary>
	/// The value another selected object gets when the shown one goes from _before to _after. Only what changed is given (an
	/// edited x keeps each object's own y). _relative (a drag of a number): the same amount is added to each, else the typed value
	/// is set. Numbers stay in [_min, _max] when _min &lt; _max. Text, booleans, enums: the new value.
	/// </summary>
	inline PropertyValue EditedValue(const PropertyValue& _before, const PropertyValue& _after, const PropertyValue& _peer, const bool _relative,
		const float _min = 0.f, const float _max = 0.f)
	{
		if (_before.index() != _after.index() || _peer.index() != _after.index()) return _after;
		const auto _clamp = [&](const float _value) { return _min < _max ? std::clamp(_value, _min, _max) : _value; };
		const auto _axis = [&](const float _old, const float _new, const float _own) { return _old == _new ? _own : _clamp(_relative ? _own + (_new - _old) : _new); };

		if (std::holds_alternative<float>(_after))
			return _axis(std::get<float>(_before), std::get<float>(_after), std::get<float>(_peer));
		if (std::holds_alternative<int>(_after))
		{
			if (!_relative) return _after;
			return static_cast<int>(std::lround(_axis(static_cast<float>(std::get<int>(_before)), static_cast<float>(std::get<int>(_after)),
				static_cast<float>(std::get<int>(_peer)))));
		}
		if (std::holds_alternative<FVector2>(_after))
		{
			const FVector2& _old = std::get<FVector2>(_before), & _new = std::get<FVector2>(_after), & _own = std::get<FVector2>(_peer);
			return FVector2(_axis(_old.x, _new.x, _own.x), _axis(_old.y, _new.y, _own.y));
		}
		if (std::holds_alternative<Color>(_after))	// a channel changed: set on each (a color is never added to)
		{
			const Color& _old = std::get<Color>(_before), & _new = std::get<Color>(_after), & _own = std::get<Color>(_peer);
			return Color(_old.r == _new.r ? _own.r : _new.r, _old.g == _new.g ? _own.g : _new.g, _old.b == _new.b ? _own.b : _new.b, _old.a == _new.a ? _own.a : _new.a);
		}
		return _after;
	}
}
