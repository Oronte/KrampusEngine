#include "InputModifiers.h"
#include "Curves/CurveAssets.h"

using namespace Krampus;

namespace
{
	FVector2 Finite(const FVector2& _value)
	{
		return FVector2(std::isfinite(_value.x) ? _value.x : 0.f, std::isfinite(_value.y) ? _value.y : 0.f);
	}

	class ScalarModifier final : public InputModifier
	{
	public:
		FVector2	scale	= FVector2(1.f, 1.f);
		Bool		single	= false;	// Sensitivity: one factor for both axes

		explicit ScalarModifier(const Bool _single = false) : single(_single) { }

		void VisitParams(InputParamVisitor& _visitor) override
		{
			if (single)
			{
				_visitor.FloatParam("sensitivity", "Multiplies the value (mouse or stick sensitivity).", scale.x, -100.f, 100.f);
				scale.y = scale.x;
				return;
			}
			_visitor.FloatParam("x", "Multiplies X.", scale.x, -1000.f, 1000.f);
			_visitor.FloatParam("y", "Multiplies Y.", scale.y, -1000.f, 1000.f);
		}

		FVector2 Modify(const FVector2& _value, const InputValueType, InputModifierMemory&, const Float) const override
		{
			return FVector2(_value.x * scale.x, _value.y * (single ? scale.x : scale.y));
		}
	};

	class NegateModifier final : public InputModifier
	{
	public:
		Bool	x	= true;
		Bool	y	= true;

		NegateModifier(const Bool _x = true, const Bool _y = true) : x(_x), y(_y) { }

		void VisitParams(InputParamVisitor& _visitor) override
		{
			_visitor.BoolParam("x", "Inverts X.", x);
			_visitor.BoolParam("y", "Inverts Y.", y);
		}

		FVector2 Modify(const FVector2& _value, const InputValueType, InputModifierMemory&, const Float) const override
		{
			return FVector2(x ? -_value.x : _value.x, y ? -_value.y : _value.y);
		}
	};

	class SwizzleModifier final : public InputModifier
	{
	public:
		FVector2 Modify(const FVector2& _value, const InputValueType, InputModifierMemory&, const Float) const override
		{
			return FVector2(_value.y, _value.x);
		}
	};

	class ClampModifier final : public InputModifier
	{
	public:
		Float	minimum	= -1.f;
		Float	maximum	= 1.f;

		void VisitParams(InputParamVisitor& _visitor) override
		{
			_visitor.FloatParam("minimum", "Lowest value of each axis.", minimum, -1000.f, 1000.f);
			_visitor.FloatParam("maximum", "Highest value of each axis.", maximum, -1000.f, 1000.f);
		}

		FVector2 Modify(const FVector2& _value, const InputValueType, InputModifierMemory&, const Float) const override
		{
			const Float _low = std::min(minimum, maximum), _high = std::max(minimum, maximum);
			return FVector2(std::clamp(_value.x, _low, _high), std::clamp(_value.y, _low, _high));
		}
	};

	class NormalizeModifier final : public InputModifier
	{
	public:
		FVector2 Modify(const FVector2& _value, const InputValueType _type, InputModifierMemory&, const Float) const override
		{
			if (_type != InputValueType::Axis2D) return FVector2(_value.x > 0.f ? 1.f : _value.x < 0.f ? -1.f : 0.f, 0.f);
			const Float _length = _value.Length();
			return _length > 0.f ? FVector2(_value.x / _length, _value.y / _length) : FVector2();
		}
	};

	class DeadZoneModifier final : public InputModifier
	{
	public:
		Float	lower	= 0.2f;
		Float	upper	= 1.f;
		Bool	radial	= true;

		explicit DeadZoneModifier(const Bool _radial = true) : radial(_radial) { }

		void VisitParams(InputParamVisitor& _visitor) override
		{
			_visitor.FloatParam("lower", "Below this magnitude the value is 0.", lower, 0.f, 1.f);
			_visitor.FloatParam("upper", "From this magnitude the value is 1.", upper, 0.f, 1.f);
			_visitor.BoolParam("radial", "On the length of the stick (true) or on each axis (false).", radial);
		}

		Float Remap(const Float _amount) const
		{
			if (_amount <= lower) return 0.f;
			if (upper <= lower) return 1.f;	// inconsistent bounds: a step, never a division by zero
			return std::clamp((_amount - lower) / (upper - lower), 0.f, 1.f);
		}

		FVector2 Modify(const FVector2& _value, const InputValueType _type, InputModifierMemory&, const Float) const override
		{
			if (radial && _type == InputValueType::Axis2D)
			{
				const Float _length = _value.Length();
				if (_length <= 0.f) return FVector2();
				const Float _scaled = Remap(_length);
				return FVector2(_value.x / _length * _scaled, _value.y / _length * _scaled);
			}
			return FVector2(std::copysign(Remap(std::abs(_value.x)), _value.x), std::copysign(Remap(std::abs(_value.y)), _value.y));
		}
	};

	// ResponseCurve (a Float curve of Content/Curves) and ExponentialResponse: the magnitude goes through a curve, the sign stays.
	class ResponseModifier final : public InputModifier
	{
	public:
		std::string		curve;
		Float			exponent	= 2.f;
		Bool			useCurve	= true;

		explicit ResponseModifier(const Bool _useCurve = true) : useCurve(_useCurve) { }

		void VisitParams(InputParamVisitor& _visitor) override
		{
			if (useCurve) _visitor.TextParam("curve", "A Float curve of Content/Curves: input magnitude 0..1 on X, output on Y.", curve);
			else _visitor.FloatParam("exponent", "Output = input ^ exponent (2: fine control near the center).", exponent, 0.1f, 10.f);
		}

		Float Shape(const Float _amount) const
		{
			// shortcut: the curve is found by name every frame (CurveAssets keeps it cached); resolve once if it shows in a profile.
			if (useCurve) return curve.empty() ? _amount : CurveFloat{ curve }.GetFloatValue(_amount);
			return std::pow(_amount, exponent);
		}

		FVector2 Modify(const FVector2& _value, const InputValueType, InputModifierMemory&, const Float) const override
		{
			return FVector2(std::copysign(Shape(std::abs(_value.x)), _value.x), std::copysign(Shape(std::abs(_value.y)), _value.y));
		}
	};

	class SmoothingModifier final : public InputModifier
	{
	public:
		Float	speed	= 15.f;

		void VisitParams(InputParamVisitor& _visitor) override
		{
			_visitor.FloatParam("speed", "How fast the value follows the input (higher: less smoothing).", speed, 0.1f, 1000.f);
		}

		FVector2 Modify(const FVector2& _value, const InputValueType, InputModifierMemory& _memory, const Float _deltaTime) const override
		{
			if (!_memory.initialized) { _memory.value = _value; _memory.initialized = true; return _value; }
			const Float _blend = 1.f - std::exp(-speed * std::max(_deltaTime, 0.f));	// same result at any frame rate
			_memory.value = FVector2(_memory.value.x + (_value.x - _memory.value.x) * _blend, _memory.value.y + (_value.y - _memory.value.y) * _blend);
			return _memory.value;
		}
	};

	class DeltaTimeScaleModifier final : public InputModifier
	{
	public:
		FVector2 Modify(const FVector2& _value, const InputValueType, InputModifierMemory&, const Float _deltaTime) const override
		{
			return FVector2(_value.x * _deltaTime, _value.y * _deltaTime);
		}
	};

	class AxisToVectorModifier final : public InputModifier
	{
	public:
		Bool	toY	= false;

		void VisitParams(InputParamVisitor& _visitor) override
		{
			_visitor.BoolParam("toY", "The value goes on Y (true) or on X (false).", toY);
		}

		FVector2 Modify(const FVector2& _value, const InputValueType, InputModifierMemory&, const Float) const override
		{
			return toY ? FVector2(0.f, _value.x) : FVector2(_value.x, 0.f);
		}
	};

	class VectorToAxisModifier final : public InputModifier
	{
	public:
		std::string		component	= "Length";

		void VisitParams(InputParamVisitor& _visitor) override
		{
			_visitor.TextParam("component", "What becomes the axis: X, Y or Length.", component);
		}

		FVector2 Modify(const FVector2& _value, const InputValueType, InputModifierMemory&, const Float) const override
		{
			if (component == "X") return FVector2(_value.x, 0.f);
			if (component == "Y") return FVector2(_value.y, 0.f);
			return FVector2(_value.Length(), 0.f);
		}
	};
}

std::unique_ptr<InputExtension> InputModifier::CreateDefault() const
{
	return Registry::Create(GetKindName());
}

void InputModifier::RegisterBuiltIns()
{
	const auto _add = [](const char* _name, const char* _tooltip, std::function<std::unique_ptr<InputModifier>()> _create)
		{
			Registry::Register(_name, _tooltip, std::move(_create), true);
		};
	_add("Scalar", "Multiplies each axis.", []() { return std::make_unique<ScalarModifier>(false); });
	_add("Sensitivity", "Multiplies the value (both axes).", []() { return std::make_unique<ScalarModifier>(true); });
	_add("Negate", "Inverts the axes.", []() { return std::make_unique<NegateModifier>(true, true); });
	_add("InvertAxis", "Inverts one axis (Y by default).", []() { return std::make_unique<NegateModifier>(false, true); });
	_add("Swizzle", "Swaps X and Y (a key on the vertical axis of a Move).", []() { return std::make_unique<SwizzleModifier>(); });
	_add("Clamp", "Keeps each axis between two values.", []() { return std::make_unique<ClampModifier>(); });
	_add("Normalize", "Length 1 (direction only).", []() { return std::make_unique<NormalizeModifier>(); });
	_add("DeadZone", "Ignores small values and rescales the rest.", []() { return std::make_unique<DeadZoneModifier>(true); });
	_add("RadialDeadZone", "Dead zone on the length of a stick.", []() { return std::make_unique<DeadZoneModifier>(true); });
	_add("AxialDeadZone", "Dead zone on each axis.", []() { return std::make_unique<DeadZoneModifier>(false); });
	_add("ResponseCurve", "The magnitude goes through a curve of Content/Curves.", []() { return std::make_unique<ResponseModifier>(true); });
	_add("ExponentialResponse", "Magnitude ^ exponent: fine control near the center.", []() { return std::make_unique<ResponseModifier>(false); });
	_add("Smoothing", "Follows the input smoothly.", []() { return std::make_unique<SmoothingModifier>(); });
	_add("DeltaTimeScale", "Multiplies by the seconds of the frame.", []() { return std::make_unique<DeltaTimeScaleModifier>(); });
	_add("AxisToVector", "One axis becomes X or Y of a vector.", []() { return std::make_unique<AxisToVectorModifier>(); });
	_add("VectorToAxis", "A vector becomes one axis (X, Y or its length).", []() { return std::make_unique<VectorToAxisModifier>(); });
}

FVector2 Krampus::ApplyModifiers(const std::vector<std::shared_ptr<const InputModifier>>& _modifiers, FVector2 _value, const InputValueType _type,
	InputModifierMemory* _memories, const Float _deltaTime)
{
	for (size_t _i = 0; _i < _modifiers.size(); ++_i)
		_value = Finite(_modifiers[_i]->Modify(_value, _type, _memories[_i], _deltaTime));
	return _value;
}
