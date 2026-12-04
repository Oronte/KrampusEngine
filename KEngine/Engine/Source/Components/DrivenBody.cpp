#include "DrivenBody.h"
#include "MovementBody.h"
#include "Actors/Actor.h"
#include "Components/PhysicsComponent.h"

namespace Krampus
{
	PhysicsComponent* DrivenBody::Body() const
	{
		return owner ? owner->GetComponent<PhysicsComponent>() : nullptr;
	}

	void DrivenBody::Begin(Actor* _owner, const bool _interaction)
	{
		owner = _owner;
		interaction = _interaction;
		PhysicsComponent* _body = Body();
		if (!_body) return;
		if (!_interaction)
		{
			if (MovementBody::MakeKinematic(_owner, "PlayerMovementComponent")) _body->SetFixedRotation(true);
			return;
		}
		const b2BodyId _id = _body->GetBodyId();
		if (!b2Body_IsValid(_id)) return;
		if (b2Body_GetType(_id) != b2_dynamicBody)
		{
			_body->SetDynamic();
			LOG(VerbosityType::Verbose, "PlayerMovementComponent: the body of \"" + _owner->GetName() + "\" is made dynamic (it follows the actor, box2d gives it its hits)");
		}
		b2Body_SetGravityScale(_id, 0.f);		// the movement does the gravity
		b2Body_SetFixedRotation(_id, true);
		b2Body_SetLinearDamping(_id, 0.f);
		b2Body_EnableSleep(_id, false);			// its velocity is set every frame
		b2Body_SetBullet(_id, true);			// fast bodies (a car) do not go through it
		b2Body_SetLinearVelocity(_id, b2Vec2(0.f, 0.f));
	}

	void DrivenBody::Follow(const Float& _radius, const Float& _halfHeight, const FVector2& _centerOffset, const float _mass, const Float& _dt) const
	{
		PhysicsComponent* _body = Body();
		if (!_body) return;
		// What the other bodies touch is what the movement sweeps (else a sprite-sized box pushed crates the capsule never reached).
		if (_radius <= 0.f) _body->ClearShapeOverride();
		else _body->SetCapsuleOverride(_radius, _halfHeight, _centerOffset);

		// A new shape gives the body the mass of the shape again: the player's.
		const b2BodyId _id = _body->GetBodyId();
		const float _wanted = std::max(_mass, 1.f);
		if (interaction && b2Body_IsValid(_id) && b2Body_GetType(_id) == b2_dynamicBody && std::abs(b2Body_GetMass(_id) - _wanted) > 0.01f)
		{
			b2MassData _data = b2Body_GetMassData(_id);
			_data.rotationalInertia = _data.mass > 1e-6f ? _data.rotationalInertia * _wanted / _data.mass : 1.f;
			_data.mass = _wanted;
			b2Body_SetMassData(_id, _data);
		}
		if (_dt > 0.f) _body->DriveTo(owner->GetPosition(), owner->GetRotation(), _dt);
	}

	FVector2 DrivenBody::Knock() const
	{
		const PhysicsComponent* _body = Body();
		return interaction && _body ? _body->GetDriveKnock() : FVector2();
	}

	void DrivenBody::End()
	{
		if (PhysicsComponent* _body = Body())
		{
			_body->StopDriving();
			_body->ClearShapeOverride();
		}
		owner = nullptr;
	}
}
