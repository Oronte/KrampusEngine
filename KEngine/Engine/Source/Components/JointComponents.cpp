#include "JointComponents.h"
#include "GameFramework/Level.h"
#include "Utilities/Debug/Debug.h"

namespace
{
	constexpr float NoLimit = 100000.f;	// meters: box2d's "huge" (B2_HUGE is not in its public headers)

	// box2d wants lower <= upper.
	void Ordered(float& _lower, float& _upper) { if (_lower > _upper) std::swap(_lower, _upper); }

	b2Vec2 AxisOnA(const b2BodyId& _a, const b2BodyId& _b, const float _radians)
	{
		// The axis is given from this actor (B) at the start; box2d keeps it on the target (A).
		const b2Vec2 _world = b2RotateVector(b2Body_GetRotation(_b), b2Vec2(std::cos(_radians), std::sin(_radians)));
		return b2InvRotateVector(b2Body_GetRotation(_a), _world);
	}

	// The range an axis allows (limits), or a short line along it: from the target's anchor, where this actor's anchor can be.
	void DrawAxis(Krampus::Level* _level, const Krampus::FVector2& _origin, const Krampus::FVector2& _axis, const bool _limits, float _lower, float _upper)
	{
		if (!_limits) { _lower = -60.f; _upper = 60.f; }
		Ordered(_lower, _upper);
		const Krampus::Color _color = _limits ? Krampus::Color::Green() : Krampus::Color::Yellow();
		Krampus::Debug::DrawDebugSegment(_level, _origin + _axis * _lower, _origin + _axis * _upper, _color);
		if (!_limits) return;
		const Krampus::FVector2 _side(-_axis.y * 6.f, _axis.x * 6.f);
		for (const float _end : { _lower, _upper })
			Krampus::Debug::DrawDebugSegment(_level, _origin + _axis * _end - _side, _origin + _axis * _end + _side, _color);
	}
}

// ================= Hinge

b2JointId Krampus::HingeJointComponent::Create(b2WorldId _world, const Frame& _frame)
{
	b2RevoluteJointDef _def = b2DefaultRevoluteJointDef();
	_def.bodyIdA = _frame.a;
	_def.bodyIdB = _frame.b;
	_def.localAnchorA = _frame.localA;
	_def.localAnchorB = _frame.localB;
	_def.referenceAngle = _frame.referenceAngle;
	_def.collideConnected = common.collideConnected;
	b2JointId _joint = b2CreateRevoluteJoint(_world, &_def);
	jointId = _joint;
	Apply();
	return _joint;
}

void Krampus::HingeJointComponent::Apply()
{
	float _lower = std::clamp(settings.lowerAngle, -179.f, 179.f), _upper = std::clamp(settings.upperAngle, -179.f, 179.f);
	Ordered(_lower, _upper);
	b2RevoluteJoint_SetLimits(jointId, ToRadians(_lower), ToRadians(_upper));
	b2RevoluteJoint_EnableLimit(jointId, settings.useLimits);
	b2RevoluteJoint_SetMotorSpeed(jointId, ToRadians(settings.motorSpeed));
	b2RevoluteJoint_SetMaxMotorTorque(jointId, Torque(std::max(0.f, settings.maxMotorTorque)));
	b2RevoluteJoint_EnableMotor(jointId, settings.useMotor);
	b2RevoluteJoint_SetTargetAngle(jointId, ToRadians(std::clamp(settings.targetAngle, -179.f, 179.f)));
	b2RevoluteJoint_SetSpringHertz(jointId, std::max(0.f, settings.springHertz));
	b2RevoluteJoint_SetSpringDampingRatio(jointId, std::max(0.f, settings.springDamping));
	b2RevoluteJoint_EnableSpring(jointId, settings.useSpring);
}

Float Krampus::HingeJointComponent::GetAngle() const
{
	return IsAttached() ? ToDegrees(b2RevoluteJoint_GetAngle(jointId)) : 0.f;
}

void Krampus::HingeJointComponent::DrawExtra(const FVector2& _anchor, const FVector2&)
{
	if (!settings.useLimits) return;
	const float _frame = FrameAngle();
	for (const float _degrees : { settings.lowerAngle, settings.upperAngle })
	{
		const float _radians = _frame + ToRadians(_degrees);
		Debug::DrawDebugSegment(GetLevel(), _anchor, _anchor + FVector2(std::cos(_radians), std::sin(_radians)) * 30.f, Color::Green());
	}
}

// ================= Slider

b2JointId Krampus::SliderJointComponent::Create(b2WorldId _world, const Frame& _frame)
{
	b2PrismaticJointDef _def = b2DefaultPrismaticJointDef();
	_def.bodyIdA = _frame.a;
	_def.bodyIdB = _frame.b;
	_def.localAnchorA = _frame.localA;
	_def.localAnchorB = _frame.localB;
	_def.localAxisA = AxisOnA(_frame.a, _frame.b, ToRadians(settings.axisAngle));
	_def.referenceAngle = _frame.referenceAngle;
	_def.collideConnected = common.collideConnected;
	b2JointId _joint = b2CreatePrismaticJoint(_world, &_def);
	jointId = _joint;
	Apply();
	return _joint;
}

void Krampus::SliderJointComponent::Apply()
{
	if (settings.axisAngle != applied.axisAngle) rebuild = true;	// the axis is taken from the start position
	float _lower = settings.lowerTranslation, _upper = settings.upperTranslation;
	Ordered(_lower, _upper);
	b2PrismaticJoint_SetLimits(jointId, _lower / PX_TO_M, _upper / PX_TO_M);
	b2PrismaticJoint_EnableLimit(jointId, settings.useLimits);
	b2PrismaticJoint_SetMotorSpeed(jointId, settings.motorSpeed / PX_TO_M);
	b2PrismaticJoint_SetMaxMotorForce(jointId, Force(std::max(0.f, settings.maxMotorForce)));
	b2PrismaticJoint_EnableMotor(jointId, settings.useMotor);
	b2PrismaticJoint_SetTargetTranslation(jointId, settings.targetTranslation / PX_TO_M);
	b2PrismaticJoint_SetSpringHertz(jointId, std::max(0.f, settings.springHertz));
	b2PrismaticJoint_SetSpringDampingRatio(jointId, std::max(0.f, settings.springDamping));
	b2PrismaticJoint_EnableSpring(jointId, settings.useSpring);
}

Float Krampus::SliderJointComponent::GetTranslation() const
{
	return IsAttached() ? b2PrismaticJoint_GetTranslation(jointId) * PX_TO_M : 0.f;
}

void Krampus::SliderJointComponent::DrawExtra(const FVector2&, const FVector2& _targetAnchor)
{
	DrawAxis(GetLevel(), _targetAnchor, AxisInWorld(settings.axisAngle), settings.useLimits, settings.lowerTranslation, settings.upperTranslation);
}

// ================= Spring

b2JointId Krampus::SpringJointComponent::Create(b2WorldId _world, const Frame& _frame)
{
	b2DistanceJointDef _def = b2DefaultDistanceJointDef();
	_def.bodyIdA = _frame.a;
	_def.bodyIdB = _frame.b;
	_def.localAnchorA = _frame.localA;
	_def.localAnchorB = _frame.localB;
	// box2d needs a length above 0: anchors on the same point (a spring holding a body in place) get 1 cm.
	_def.length = std::max(0.01f, b2Distance(b2Body_GetWorldPoint(_frame.a, _frame.localA), b2Body_GetWorldPoint(_frame.b, _frame.localB)));
	_def.maxLength = NoLimit;	// the limits are set by Apply
	_def.collideConnected = common.collideConnected;
	b2JointId _joint = b2CreateDistanceJoint(_world, &_def);
	jointId = _joint;
	Apply();
	return _joint;
}

void Krampus::SpringJointComponent::Apply()
{
	if (settings.length != applied.length && settings.length <= 0.f) rebuild = true;	// back to the distance of the start
	if (settings.length > 0.f) b2DistanceJoint_SetLength(jointId, std::max(0.01f, settings.length / PX_TO_M));
	float _min = std::max(0.f, settings.minLength), _max = std::max(0.f, settings.maxLength);
	Ordered(_min, _max);
	b2DistanceJoint_SetLengthRange(jointId, settings.useLimits ? _min / PX_TO_M : 0.f, settings.useLimits ? _max / PX_TO_M : NoLimit);
	b2DistanceJoint_EnableLimit(jointId, settings.useLimits);
	b2DistanceJoint_SetSpringHertz(jointId, std::max(0.f, settings.springHertz));
	b2DistanceJoint_SetSpringDampingRatio(jointId, std::max(0.f, settings.springDamping));
	b2DistanceJoint_EnableSpring(jointId, settings.useSpring);
	b2DistanceJoint_SetMotorSpeed(jointId, settings.motorSpeed / PX_TO_M);
	b2DistanceJoint_SetMaxMotorForce(jointId, Force(std::max(0.f, settings.maxMotorForce)));
	b2DistanceJoint_EnableMotor(jointId, settings.useMotor);
}

Float Krampus::SpringJointComponent::GetCurrentLength() const
{
	return IsAttached() ? b2DistanceJoint_GetCurrentLength(jointId) * PX_TO_M : 0.f;
}

// ================= Weld

b2JointId Krampus::WeldJointComponent::Create(b2WorldId _world, const Frame& _frame)
{
	b2WeldJointDef _def = b2DefaultWeldJointDef();
	_def.bodyIdA = _frame.a;
	_def.bodyIdB = _frame.b;
	_def.localAnchorA = _frame.localA;
	_def.localAnchorB = _frame.localB;
	_def.referenceAngle = _frame.referenceAngle;
	_def.collideConnected = common.collideConnected;
	b2JointId _joint = b2CreateWeldJoint(_world, &_def);
	jointId = _joint;
	Apply();
	return _joint;
}

void Krampus::WeldJointComponent::Apply()
{
	b2WeldJoint_SetLinearHertz(jointId, std::max(0.f, settings.linearHertz));
	b2WeldJoint_SetLinearDampingRatio(jointId, std::max(0.f, settings.linearDamping));
	b2WeldJoint_SetAngularHertz(jointId, std::max(0.f, settings.angularHertz));
	b2WeldJoint_SetAngularDampingRatio(jointId, std::max(0.f, settings.angularDamping));
}

// ================= Wheel

b2JointId Krampus::WheelJointComponent::Create(b2WorldId _world, const Frame& _frame)
{
	b2WheelJointDef _def = b2DefaultWheelJointDef();
	_def.bodyIdA = _frame.a;
	_def.bodyIdB = _frame.b;
	_def.localAnchorA = _frame.localA;
	_def.localAnchorB = _frame.localB;
	_def.localAxisA = AxisOnA(_frame.a, _frame.b, ToRadians(settings.axisAngle));
	_def.collideConnected = common.collideConnected;
	b2JointId _joint = b2CreateWheelJoint(_world, &_def);
	jointId = _joint;
	Apply();
	return _joint;
}

void Krampus::WheelJointComponent::Apply()
{
	if (settings.axisAngle != applied.axisAngle) rebuild = true;
	b2WheelJoint_SetSpringHertz(jointId, std::max(0.f, settings.springHertz));
	b2WheelJoint_SetSpringDampingRatio(jointId, std::max(0.f, settings.springDamping));
	b2WheelJoint_EnableSpring(jointId, settings.useSpring);
	float _lower = settings.lowerTranslation, _upper = settings.upperTranslation;
	Ordered(_lower, _upper);
	b2WheelJoint_SetLimits(jointId, _lower / PX_TO_M, _upper / PX_TO_M);
	b2WheelJoint_EnableLimit(jointId, settings.useLimits);
	b2WheelJoint_SetMotorSpeed(jointId, ToRadians(settings.motorSpeed));
	b2WheelJoint_SetMaxMotorTorque(jointId, Torque(std::max(0.f, settings.maxMotorTorque)));
	b2WheelJoint_EnableMotor(jointId, settings.useMotor);
}

void Krampus::WheelJointComponent::DrawExtra(const FVector2&, const FVector2& _targetAnchor)
{
	DrawAxis(GetLevel(), _targetAnchor, AxisInWorld(settings.axisAngle), settings.useLimits, settings.lowerTranslation, settings.upperTranslation);
}

// ================= Motor

b2JointId Krampus::MotorJointComponent::Create(b2WorldId _world, const Frame& _frame)
{
	b2MotorJointDef _def = b2DefaultMotorJointDef();
	_def.bodyIdA = _frame.a;
	_def.bodyIdB = _frame.b;
	_def.linearOffset = _frame.localA;	// without anchors: this actor's position on the target
	_def.angularOffset = _frame.referenceAngle;
	_def.collideConnected = common.collideConnected;
	b2JointId _joint = b2CreateMotorJoint(_world, &_def);
	jointId = _joint;
	Apply();
	return _joint;
}

void Krampus::MotorJointComponent::Apply()
{
	if (settings.autoOffset != applied.autoOffset) rebuild = true;	// back to the start position
	if (!settings.autoOffset)
	{
		b2MotorJoint_SetLinearOffset(jointId, b2Vec2(settings.linearOffset.x / PX_TO_M, settings.linearOffset.y / PX_TO_M));
		b2MotorJoint_SetAngularOffset(jointId, ToRadians(settings.angularOffset));
	}
	b2MotorJoint_SetMaxForce(jointId, Force(std::max(0.f, settings.maxForce)));
	b2MotorJoint_SetMaxTorque(jointId, Torque(std::max(0.f, settings.maxTorque)));
	b2MotorJoint_SetCorrectionFactor(jointId, std::clamp(settings.correctionFactor, 0.f, 1.f));
}
