// PlayerMovementComponent and the physics objects (Unreal's bEnablePhysicsInteraction). The movement moves the ACTOR (sweeps);
// its body is a capsule (the swept one), DYNAMIC, of the player's mass, without gravity or rotation, given each frame the velocity
// that reaches the actor (UpdateBody / PhysicsComponent::DriveTo):
//  - what hits the body (a car, a thrown crate) is solved by box2d with the real masses; the change of the body's velocity is the
//    knock the player takes (PhysicsComponent::GetDriveKnock, read by Tick). A kinematic body (infinite mass for box2d) stopped a
//    car like a wall, and pushed a parked car with no limit each time it went a pixel past the actor;
//  - walking into a dynamic body pushes it (an impulse from the two masses, maxPushForce per step) and the player goes on at the
//    speed the body takes (PushObject, called by the collide-and-slide): the sweep stops the actor at the body, so box2d does not;
//  - standing on a dynamic body presses it with the player's weight (PressOnFloor).
#include "PlayerMovementComponent.h"
#include "MovementInternal.h"
#include "Actors/Actor.h"
#include "Components/PhysicsComponent.h"
#include "GameFramework/Level.h"
#include "Managers/WorldPhysics.h"

using namespace Krampus;

namespace
{
	bool IsDynamic(b2BodyId _body) { return b2Body_IsValid(_body) && b2Body_GetType(_body) == b2_dynamicBody; }
}

void PlayerMovementComponent::UpdateBody(const Float& _dt)
{
	PhysicsComponent* _body = GetOwner()->GetComponent<PhysicsComponent>();
	if (!_body) return;
	if (useOwnerShape) _body->ClearShapeOverride();
	else if (static_cast<PlayerMovementType>(movementType) == PlayerMovementType::TopDown)
		_body->SetCapsuleOverride(capsuleRadius, capsuleRadius);	// a circle
	else
	{
		const FVector2 _position = GetOwner()->GetPosition();
		_body->SetCapsuleOverride(capsuleRadius, CurrentHalfHeight(), CapsuleCenter(_position) - _position);
	}
	// A new shape gives the body the mass of the shape again: the player's.
	const b2BodyId _id = _body->GetBodyId();
	if (enablePhysicsInteraction && b2Body_IsValid(_id) && b2Body_GetType(_id) == b2_dynamicBody && std::abs(b2Body_GetMass(_id) - std::max(mass, 1.f)) > 0.01f)
	{
		b2MassData _data = b2Body_GetMassData(_id);
		_data.rotationalInertia = _data.mass > 1e-6f ? _data.rotationalInertia * std::max(mass, 1.f) / _data.mass : 1.f;
		_data.mass = std::max(mass, 1.f);
		b2Body_SetMassData(_id, _data);
	}
	if (_dt > 0.f) _body->DriveTo(GetOwner()->GetPosition(), GetOwner()->GetRotation(), _dt);
}

void PlayerMovementComponent::PrepareInteractionBody(PhysicsComponent* _body)
{
	const b2BodyId _id = _body->GetBodyId();
	if (!b2Body_IsValid(_id)) return;
	if (b2Body_GetType(_id) != b2_dynamicBody)
	{
		_body->SetDynamic();
		LOG(VerbosityType::Verbose, "PlayerMovementComponent: the body of \"" + GetOwner()->GetName() + "\" is made dynamic (it follows the actor, box2d gives it its hits)");
	}
	b2Body_SetGravityScale(_id, 0.f);		// the movement does the gravity
	b2Body_SetFixedRotation(_id, true);
	b2Body_SetLinearDamping(_id, 0.f);
	b2Body_EnableSleep(_id, false);			// its velocity is set every frame
	b2Body_SetBullet(_id, true);			// fast bodies (a car) do not go through it
	b2Body_SetLinearVelocity(_id, b2Vec2(0.f, 0.f));
}

bool PlayerMovementComponent::PushObject(const RaycastHitInfo& _hit, const FVector2& _normal, Float& _keepInto)
{
	if (!enablePhysicsInteraction || !_hit.component || stepTime <= 0.f) return false;
	const b2BodyId _other = _hit.component->GetBodyId();
	if (!IsDynamic(_other)) return false;
	const float _otherMass = b2Body_GetMass(_other);
	if (_otherMass <= 0.f) return false;

	// Speeds toward the body (m/s): the player's, and the body's at the touched point.
	const FVector2 _into = _normal * -1.f;
	const float _playerSpeed = static_cast<float>(velocity.Dot(_into)) / PX_TO_M;
	if (_playerSpeed <= 0.f) return false;
	const b2Vec2 _point = { static_cast<float>(_hit.point.x) / PX_TO_M, static_cast<float>(_hit.point.y) / PX_TO_M };
	const b2Vec2 _otherVelocity = b2Body_GetWorldPointVelocity(_other, _point);
	const float _otherSpeed = _otherVelocity.x * _into.x + _otherVelocity.y * _into.y;

	// An inelastic push between the two masses (a light crate takes the player's speed, a heavy one barely moves).
	const float _mass = std::max(mass, 1.f);
	float _impulse = std::max(0.f, (_playerSpeed - _otherSpeed) * _mass * _otherMass / (_mass + _otherMass));
	_impulse = std::min(_impulse, pushBudget);	// maxPushForce for the whole step, whatever it touches
	pushBudget -= _impulse;
	if (_impulse > 0.f) b2Body_ApplyLinearImpulse(_other, { _into.x * _impulse, _into.y * _impulse }, _point, true);

	// The player goes on at the speed the body now has (never faster than itself after the push).
	const float _playerAfter = _playerSpeed - _impulse / _mass;
	const float _otherAfter = _otherSpeed + _impulse / _otherMass;
	_keepInto = std::max(0.f, std::min(_playerAfter, _otherAfter)) * PX_TO_M;
	return true;
}

void PlayerMovementComponent::PressOnFloor(const Float& _dt)
{
	// Its weight on a dynamic floor (a crate, a seesaw, a car roof).
	if (!enablePhysicsInteraction || mode != PlayerMovementMode::Walking || !IsDynamic(floorBody) || _dt <= 0.f) return;
	const FVector2 _gravity = GetLevel()->GetWorldPhysics().GetGravity() / PX_TO_M * std::abs(gravityScale);
	const FVector2 _feet = (CapsuleCenter(GetOwner()->GetPosition()) - GetUp() * CurrentHalfHeight()) / PX_TO_M;
	// At most 4 times the floor's own weight: box2d does not stack very different masses well (a 1 kg crate under 80 kg slid out).
	const float _scale = std::min(std::max(mass, 0.f), 4.f * b2Body_GetMass(floorBody)) * static_cast<float>(_dt);
	b2Body_ApplyLinearImpulse(floorBody, { _gravity.x * _scale, _gravity.y * _scale }, { _feet.x, _feet.y }, true);
}
