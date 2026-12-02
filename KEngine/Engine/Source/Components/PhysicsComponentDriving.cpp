// PhysicsComponent driven by a movement component (PlayerMovementComponent): the capsule override and the move by velocity.
#include "PhysicsComponent.h"
#include "GameFramework/Level.h"

void Krampus::PhysicsComponent::SetCapsuleOverride(const Float& _radius, const Float& _halfHeight, const FVector2& _centerOffset)
{
	if (capsuleOverride && overrideRadius == _radius && overrideHalfHeight == _halfHeight && overrideCenter == _centerOffset && GetScale() == builtScale) return;
	overrideCenter = _centerOffset;
	overrideRadius = _radius;
	overrideHalfHeight = _halfHeight;
	MakeCapsule();
}

void Krampus::PhysicsComponent::ClearShapeOverride()
{
	if (!capsuleOverride) return;
	capsuleOverride = false;
	Rebuild();			// the saved shape again
	SyncWithSprite();
}

void Krampus::PhysicsComponent::MakeCapsule()
{
	if (!b2Body_IsValid(bodyId)) return;
	DestroyShapes();
	capsuleOverride = true;
	builtScale = GetScale();
	const float _radius = std::max(0.5f, static_cast<float>(overrideRadius)) / PX_TO_M;
	const float _segment = std::max(0.f, static_cast<float>(overrideHalfHeight - overrideRadius)) / PX_TO_M;
	const b2Vec2 _offset = { static_cast<float>(overrideCenter.x) / PX_TO_M, static_cast<float>(overrideCenter.y) / PX_TO_M };
	b2ShapeDef _shape = ShapeDef();
	if (_segment < 1e-4f)
	{
		b2Circle _circle = { _offset, _radius };
		AddShape(b2CreateCircleShape(bodyId, &_shape, &_circle));
	}
	else
	{
		b2Capsule _capsule = { { _offset.x, _offset.y - _segment }, { _offset.x, _offset.y + _segment }, _radius };
		AddShape(b2CreateCapsuleShape(bodyId, &_shape, &_capsule));
	}
	b2Body_ApplyMassFromShapes(bodyId);
}

void Krampus::PhysicsComponent::DriveTo(const FVector2& _position, const Angle& _rotation, const Float& _deltaTime)
{
	if (!b2Body_IsValid(bodyId)) return;
	drivenByMovement = true;
	const FVector2 _meters = _position / PX_TO_M;
	const b2Transform _target = { b2Vec2(_meters.x, _meters.y), b2MakeRot(_rotation) };
	// Not kinematic, no time, or a long jump (a respawn: crossing the level at that speed would throw everything aside): placed.
	const b2BodyType _type = b2Body_GetType(bodyId);
	const b2Vec2 _current = b2Body_GetPosition(bodyId);
	if (_type == b2_staticBody || _deltaTime <= 0.f || b2Distance(_current, _target.p) > 3.f)
	{
		b2Body_SetTransform(bodyId, _target.p, _target.q);
		if (_type != b2_staticBody)
		{
			b2Body_SetLinearVelocity(bodyId, b2Vec2(0.f, 0.f));
			b2Body_SetAngularVelocity(bodyId, 0.f);
		}
		driveVelocity = { 0.f, 0.f };
		return;
	}
	if (_type == b2_kinematicBody)
	{
		b2Body_SetTargetTransform(bodyId, _target, static_cast<float>(_deltaTime));
		driveVelocity = b2Body_GetLinearVelocity(bodyId);
		return;
	}

	// Dynamic: the velocity that reaches the actor in this frame. Box2d then meets the other bodies with this body's real mass
	// (a car slows it, it pushes a crate); what changed is read back by GetDriveKnock. The rotation is set at once (it is fixed).
	const float _invTime = 1.f / static_cast<float>(_deltaTime);
	driveVelocity = { (_target.p.x - _current.x) * _invTime, (_target.p.y - _current.y) * _invTime };
	if (std::abs(b2Rot_GetAngle(b2Body_GetRotation(bodyId)) - b2Rot_GetAngle(_target.q)) > 1e-4f) b2Body_SetTransform(bodyId, _current, _target.q);
	b2Body_SetLinearVelocity(bodyId, driveVelocity);
	b2Body_SetAngularVelocity(bodyId, 0.f);
}

Krampus::FVector2 Krampus::PhysicsComponent::GetDriveKnock() const
{
	if (!drivenByMovement || !b2Body_IsValid(bodyId) || b2Body_GetType(bodyId) != b2_dynamicBody) return FVector2();
	const b2Vec2 _velocity = b2Body_GetLinearVelocity(bodyId);
	return FVector2(_velocity.x - driveVelocity.x, _velocity.y - driveVelocity.y) * PX_TO_M;
}

void Krampus::PhysicsComponent::StopDriving()
{
	if (!drivenByMovement) return;
	drivenByMovement = false;
	if (!b2Body_IsValid(bodyId)) return;
	if (b2Body_GetType(bodyId) == b2_kinematicBody)
	{
		b2Body_SetLinearVelocity(bodyId, b2Vec2(0.f, 0.f));
		b2Body_SetAngularVelocity(bodyId, 0.f);
	}
	const FVector2 _meters = GetPosition() / PX_TO_M;
	b2Body_SetTransform(bodyId, b2Vec2(_meters.x, _meters.y), b2MakeRot(GetRotation()));
}
