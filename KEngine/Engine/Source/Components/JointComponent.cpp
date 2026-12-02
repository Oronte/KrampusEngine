#include "JointComponent.h"
#include "PhysicsComponent.h"
#include "GameFramework/Level.h"
#include "Utilities/Debug/Debug.h"

namespace
{
	Krampus::FVector2 Turned(const Krampus::FVector2& _point, const float _radians)
	{
		const float _c = std::cos(_radians), _s = std::sin(_radians);
		return Krampus::FVector2(_point.x * _c - _point.y * _s, _point.x * _s + _point.y * _c);
	}

	// A point given in pixels from an actor's position, in the world (turned and scaled with the actor).
	Krampus::FVector2 OnActor(const Krampus::Actor& _actor, const Krampus::FVector2& _local)
	{
		const Krampus::FVector2 _scale = _actor.GetScale();
		return _actor.GetPosition() + Turned(Krampus::FVector2(_local.x * _scale.x, _local.y * _scale.y), static_cast<float>(_actor.GetRotation().ToRadians()));
	}

	Krampus::FVector2 ToPixels(const b2Vec2& _meters) { return Krampus::FVector2(_meters.x, _meters.y) * PX_TO_M; }
	b2Vec2 ToMeters(const Krampus::FVector2& _pixels) { return b2Vec2(_pixels.x / PX_TO_M, _pixels.y / PX_TO_M); }
}

Krampus::JointComponent::JointComponent(Actor* _owner)
	: Component(_owner)
{
	name = NAME_OF(JointComponent);
}

void Krampus::JointComponent::BeginPlay()
{
	Component::BeginPlay();
	Attach();
}

void Krampus::JointComponent::Tick(const Float& _deltaTime)
{
	Component::Tick(_deltaTime);
	if (!attached) return;
	if (!b2Joint_IsValid(jointId))	// box2d destroyed it with one of the bodies
	{
		attached = false;
		jointId = b2_nullJointId;
		onBreak.Broadcast();
		onBreakCalls.Invoke(this);
		return;
	}

	const bool _tooHard = (common.breakForce > 0.f && GetConstraintForce().Length() > common.breakForce)
		|| (common.breakTorque > 0.f && std::abs(static_cast<float>(GetConstraintTorque())) > common.breakTorque);
	const bool _targetGone = common.target == nullptr && built.target != nullptr;	// its actor was destroyed: never held by the world instead
	if (_tooHard || _targetGone) { Break(); return; }

	if (!(common == built)) { Attach(); return; }
	if (SettingsChanged())
	{
		Apply();
		SettingsApplied();
		b2Joint_WakeBodies(jointId);
	}
	if (rebuild) Attach();
}

void Krampus::JointComponent::Deconstruct()
{
	Component::Deconstruct();
	Detach();
}

bool Krampus::JointComponent::Bodies(b2BodyId& _a, b2BodyId& _b)
{
	const PhysicsComponent* _own = GetOwner()->GetComponent<PhysicsComponent>();
	const PhysicsComponent* _other = common.target ? common.target->GetComponent<PhysicsComponent>() : nullptr;
	std::string _problem;
	if (!_own || !b2Body_IsValid(_own->GetBodyId())) _problem = "\"" + GetOwner()->GetName() + "\" has no PhysicsComponent";
	else if (common.target == GetOwner()) _problem = "its target is its own actor";
	else if (common.target && (!_other || !b2Body_IsValid(_other->GetBodyId()))) _problem = "its target \"" + common.target->GetName() + "\" has no PhysicsComponent";
	if (!_problem.empty())
	{
		if (!warned) LOG_WARNING(name + " of \"" + GetOwner()->GetName() + "\": no joint, " + _problem);
		warned = true;
		return false;
	}
	_b = _own->GetBodyId();
	_a = _other ? _other->GetBodyId() : GetLevel()->GetWorldPhysics().GetGroundBody();
	return true;
}

void Krampus::JointComponent::Attach()
{
	Detach();
	b2BodyId _a, _b;
	if (!Bodies(_a, _b)) return;

	Frame _frame;
	_frame.a = _a;
	_frame.b = _b;
	const FVector2 _scale = GetOwner()->GetScale();
	_frame.localB = ToMeters(UsesAnchors() ? FVector2(common.anchor.x * _scale.x, common.anchor.y * _scale.y) : FVector2());
	const b2Vec2 _worldAnchor = b2Body_GetWorldPoint(_b, _frame.localB);
	if (!UsesAnchors()) _frame.localA = b2Body_GetLocalPoint(_a, _worldAnchor);
	else if (common.autoTargetAnchor)
		_frame.localA = AutoAnchorAtTargetOrigin() && common.target ? b2Vec2(0.f, 0.f) : b2Body_GetLocalPoint(_a, _worldAnchor);
	else if (common.target)
	{
		const FVector2 _targetScale = common.target->GetScale();
		_frame.localA = ToMeters(FVector2(common.targetAnchor.x * _targetScale.x, common.targetAnchor.y * _targetScale.y));
	}
	else _frame.localA = ToMeters(common.targetAnchor);	// the ground body is at the origin: its points are the world's
	_frame.referenceAngle = b2Rot_GetAngle(b2InvMulRot(b2Body_GetRotation(_a), b2Body_GetRotation(_b)));

	jointId = Create(GetLevel()->GetWorldPhysics().GetPhysicsWorldID(), _frame);
	if (!b2Joint_IsValid(jointId))
	{
		LOG_ERROR(name + " of \"" + GetOwner()->GetName() + "\": box2d could not make the joint");
		return;
	}
	built = common;
	builtReference = _frame.referenceAngle;
	SettingsApplied();
	rebuild = false;
	attached = true;
	b2Joint_WakeBodies(jointId);
}

void Krampus::JointComponent::Break()
{
	const bool _was = attached;
	Detach();
	if (!_was) return;
	onBreak.Broadcast();
	onBreakCalls.Invoke(this);
}

void Krampus::JointComponent::Detach()
{
	if (b2Joint_IsValid(jointId))
	{
		b2Joint_WakeBodies(jointId);	// what hung on it falls at once
		b2DestroyJoint(jointId);
	}
	jointId = b2_nullJointId;
	attached = false;
}

Krampus::FVector2 Krampus::JointComponent::GetConstraintForce() const
{
	if (!b2Joint_IsValid(jointId)) return FVector2();
	const b2Vec2 _force = b2Joint_GetConstraintForce(jointId);
	return FVector2(_force.x, _force.y) * (PX_TO_M * PX_TO_M);
}

Float Krampus::JointComponent::GetConstraintTorque() const
{
	return b2Joint_IsValid(jointId) ? b2Joint_GetConstraintTorque(jointId) * PX_TO_M : 0.f;
}

Krampus::FVector2 Krampus::JointComponent::AxisInWorld(const float& _degrees) const
{
	if (b2Joint_IsValid(jointId))
	{
		const b2JointType _type = b2Joint_GetType(jointId);
		if (_type == b2_prismaticJoint || _type == b2_wheelJoint)
		{
			const b2Vec2 _axis = b2RotateVector(b2Body_GetRotation(b2Joint_GetBodyA(jointId)), b2Joint_GetLocalAxisA(jointId));
			return FVector2(_axis.x, _axis.y);
		}
	}
	return Turned(FVector2(1.f, 0.f), static_cast<float>(GetOwner()->GetRotation().ToRadians()) + ToRadians(_degrees));
}

float Krampus::JointComponent::FrameAngle() const
{
	if (!b2Joint_IsValid(jointId)) return static_cast<float>(GetOwner()->GetRotation().ToRadians());
	return b2Rot_GetAngle(b2Body_GetRotation(b2Joint_GetBodyA(jointId))) + builtReference;
}

void Krampus::JointComponent::Anchors(FVector2& _anchor, FVector2& _targetAnchor) const
{
	if (b2Joint_IsValid(jointId))
	{
		_anchor = ToPixels(b2Body_GetWorldPoint(b2Joint_GetBodyB(jointId), b2Joint_GetLocalAnchorB(jointId)));
		_targetAnchor = ToPixels(b2Body_GetWorldPoint(b2Joint_GetBodyA(jointId), b2Joint_GetLocalAnchorA(jointId)));
		return;
	}
	// Before Play: what the joint will be.
	_anchor = UsesAnchors() ? OnActor(*GetOwner(), common.anchor) : GetPosition();
	if (!UsesAnchors()) _targetAnchor = common.target ? common.target->GetPosition() : _anchor;
	else if (common.autoTargetAnchor) _targetAnchor = AutoAnchorAtTargetOrigin() && common.target ? common.target->GetPosition() : _anchor;
	else _targetAnchor = common.target ? OnActor(*common.target, common.targetAnchor) : common.targetAnchor;
}

void Krampus::JointComponent::DrawDebug()
{
#ifdef DEBUG
	// Green: this actor's anchor; yellow: the target's (or the world's); a line between them when they are apart.
	FVector2 _anchor, _targetAnchor;
	Anchors(_anchor, _targetAnchor);
	Debug::DrawDebugCircle(GetLevel(), _anchor, 6.f, 12, Color::Green());
	Debug::DrawDebugCircle(GetLevel(), _targetAnchor, 4.f, 12, Color::Yellow());
	if ((_anchor - _targetAnchor).LengthSquared() > 1.f) Debug::DrawDebugSegment(GetLevel(), _anchor, _targetAnchor, Color::Yellow());
	DrawExtra(_anchor, _targetAnchor);
#endif
}
