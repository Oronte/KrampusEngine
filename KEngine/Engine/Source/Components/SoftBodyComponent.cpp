#include "SoftBodyComponent.h"
#include "PhysicsComponent.h"
#include "SpriteComponent.h"
#include "GameFramework/Level.h"

namespace
{
	constexpr float PressureAcceleration = 50.f;	// m/s² the whole mass gets from pressure 1 when squashed to half its area
	constexpr int	MaxContacts			 = 8;
}

Krampus::SoftBodyComponent::SoftBodyComponent(Actor* _owner)
	: DrawnComponent<Component>(_owner)
{
	name = NAME_OF(SoftBodyComponent);
}

void Krampus::SoftBodyComponent::BeginPlay()
{
	DrawnComponent<Component>::BeginPlay();
	if (GetOwner()->GetComponent<PhysicsComponent>())
		LOG_WARNING("SoftBodyComponent: \"" + GetOwner()->GetName() + "\" also has a PhysicsComponent: both move the actor, remove one");
	if (useSpriteTexture)
		if (SpriteComponent* _sprite = GetOwner()->GetComponent<SpriteComponent>())
		{
			_sprite->SetActive(false);	// the soft body draws its texture, bent
			spriteHidden = true;
		}
	SyncWithSprite();
	WorldPhysics& _physics = GetLevel()->GetWorldPhysics();
	preStepHandle = _physics.onPreStep.AddListener(this, &SoftBodyComponent::OnPreStep);
	postStepHandle = _physics.onPostStep.AddListener(this, &SoftBodyComponent::OnPostStep);
	Build();
}

void Krampus::SoftBodyComponent::Tick(const Float& _deltaTime)
{
	DrawnComponent<Component>::Tick(_deltaTime);
	SyncWithSprite();	// a sprite resized during the game: the body is made again
	if (Snapshot() != built) Build();
	if (!IsBuilt()) return;
	if (applied != std::tuple(stiffness, damping, friction, restitution, gravityScale)) ApplySettings();
	FollowBody();
	// Found during the physics steps, told here: a listener may destroy actors, which a step must never see.
	if (landed) { landed = false; onLand.Broadcast(); onLandCalls.Invoke(this); }
	if (hit) { hit = false; onHit.Broadcast(); onHitCalls.Invoke(this); }
}

void Krampus::SoftBodyComponent::Deconstruct()
{
	DrawnComponent<Component>::Deconstruct();
	preStepHandle.Disconnect();
	postStepHandle.Disconnect();
	Clear();
}

// ---- Physics steps

float Krampus::SoftBodyComponent::RingArea() const
{
	float _area = 0.f;
	for (size_t _i = 0; _i < ring.size(); ++_i)
		_area += b2Cross(b2Body_GetPosition(particles[ring[_i]]), b2Body_GetPosition(particles[ring[(_i + 1) % ring.size()]]));
	return _area * 0.5f;
}

void Krampus::SoftBodyComponent::OnPreStep(const float& _stepTime)
{
	if (!IsBuilt() || !b2Body_IsValid(particles.front())) return;

	// Pressure (Blob): the outline is pushed out along its normals as much as the area is short of its rest, pulled in past it.
	if (mode == Mode::Blob && pressure != 0.f && restArea != 0.f)
	{
		const float _ratio = std::max(0.05f, RingArea() / restArea);
		float _perimeter = 0.f;
		for (size_t _i = 0; _i < ring.size(); ++_i)
			_perimeter += b2Distance(b2Body_GetPosition(particles[ring[_i]]), b2Body_GetPosition(particles[ring[(_i + 1) % ring.size()]]));
		const float _total = pressure * (1.f / _ratio - 1.f) * totalMass * PressureAcceleration;
		const float _side = restArea > 0.f ? 1.f : -1.f;
		if (_perimeter > 0.f && std::abs(_total) > 1e-4f)
			for (size_t _i = 0; _i < ring.size(); ++_i)
			{
				const b2BodyId _a = particles[ring[_i]], _b = particles[ring[(_i + 1) % ring.size()]];
				const b2Vec2 _d = b2Sub(b2Body_GetPosition(_b), b2Body_GetPosition(_a));
				const float _length = b2Length(_d);
				if (_length <= 0.f) continue;
				// Outward normal of the edge, times its share of the force, half on each end.
				const float _push = 0.5f * _total / _perimeter * _side;
				const b2Vec2 _force(_d.y * _push, -_d.x * _push);
				b2Body_ApplyForceToCenter(_a, _force, false);
				b2Body_ApplyForceToCenter(_b, _force, false);
			}
	}

	// Move: the center's speed goes toward moveSpeed x the input, as fast as moveAcceleration lets it.
	if (moveInput != 0.f)
	{
		const float _target = moveInput * moveSpeed / PX_TO_M;
		const float _current = GetVelocity().x / PX_TO_M;
		const float _accel = moveAcceleration / PX_TO_M * (grounded ? 1.f : std::clamp(airControl, 0.f, 1.f)) * _stepTime;
		const float _change = std::clamp(_target - _current, -_accel, _accel);
		for (const b2BodyId& _body : particles)
		{
			b2Vec2 _velocity = b2Body_GetLinearVelocity(_body);
			_velocity.x += _change;
			b2Body_SetLinearVelocity(_body, _velocity);
		}
	}
}

bool Krampus::SoftBodyComponent::Owns(const b2ShapeId& _shape) const
{
	const b2BodyId _body = b2Shape_GetBody(_shape);
	return std::any_of(particles.begin(), particles.end(), [&](const b2BodyId& _ball) { return B2_ID_EQUALS(_ball, _body); });
}

void Krampus::SoftBodyComponent::OnPostStep(const float&)
{
	if (!IsBuilt() || !b2Body_IsValid(particles.front())) return;

	// On the ground: a ball touches something below it.
	bool _ground = false;
	b2ContactData _contacts[MaxContacts];
	for (size_t _i = 0; _i < particles.size() && !_ground; ++_i)
	{
		const int _count = b2Body_GetContactData(particles[_i], _contacts, MaxContacts);
		for (int _c = 0; _c < _count && !_ground; ++_c)
		{
			if (_contacts[_c].manifold.pointCount == 0) continue;
			const bool _isA = B2_ID_EQUALS(b2Shape_GetBody(_contacts[_c].shapeIdA), particles[_i]);
			const float _down = _contacts[_c].manifold.normal.y * (_isA ? 1.f : -1.f);	// the normal goes from A to B
			_ground = _down > 0.5f;
		}
	}
	if (_ground && !grounded) landed = true;
	grounded = _ground;

	const b2ContactEvents _events = b2World_GetContactEvents(GetLevel()->GetWorldPhysics().GetPhysicsWorldID());
	for (int _i = 0; _i < _events.hitCount; ++_i)
	{
		const b2ContactHitEvent& _event = _events.hitEvents[_i];
		if (!Owns(_event.shapeIdA) && !Owns(_event.shapeIdB)) continue;
		lastHitSpeed = _event.approachSpeed * PX_TO_M;
		hit = true;
	}
}

void Krampus::SoftBodyComponent::FollowBody()
{
	// The actor goes with the center; its angle is the best turn of the rest shape onto the balls (shape matching).
	const b2Vec2 _center = b2MulSV(1.f / PX_TO_M, b2Vec2(GetCenter().x, GetCenter().y));
	float _cross = 0.f, _dot = 0.f;
	for (size_t _i = 0; _i < particles.size(); ++_i)
	{
		const b2Vec2 _now = b2Sub(b2Body_GetPosition(particles[_i]), _center);
		const b2Vec2 _rest(nodes[_i].rest.x / PX_TO_M, nodes[_i].rest.y / PX_TO_M);
		_cross += b2Cross(_rest, _now);
		_dot += b2Dot(_rest, _now);
	}
	angle = std::atan2(_cross, _dot);
	const float _c = std::cos(angle), _s = std::sin(angle);
	const FVector2 _offset(restOffset.x * _c - restOffset.y * _s, restOffset.x * _s + restOffset.y * _c);
	GetOwner()->SetPosition(GetCenter() + _offset);
	GetOwner()->SetRotation(Angle::FromDegrees(restAngle + angle * 180.f / 3.14159265f));
}

// ---- Gameplay

void Krampus::SoftBodyComponent::AddForce(const FVector2& _force)
{
	if (!IsBuilt()) return;
	const b2Vec2 _share(_force.x / (PX_TO_M * PX_TO_M) / static_cast<float>(particles.size()), _force.y / (PX_TO_M * PX_TO_M) / static_cast<float>(particles.size()));
	for (const b2BodyId& _body : particles) b2Body_ApplyForceToCenter(_body, _share, true);
}

void Krampus::SoftBodyComponent::AddImpulse(const FVector2& _impulse)
{
	if (!IsBuilt()) return;
	const b2Vec2 _share(_impulse.x / (PX_TO_M * PX_TO_M) / static_cast<float>(particles.size()), _impulse.y / (PX_TO_M * PX_TO_M) / static_cast<float>(particles.size()));
	for (const b2BodyId& _body : particles) b2Body_ApplyLinearImpulseToCenter(_body, _share, true);
}

void Krampus::SoftBodyComponent::AddTorque(const float& _torque)
{
	if (!IsBuilt()) return;
	// Each ball is pushed across its arm: sum of arm x force = the torque.
	const FVector2 _centerPx = GetCenter();
	const b2Vec2 _center(_centerPx.x / PX_TO_M, _centerPx.y / PX_TO_M);
	float _arms = 0.f;
	for (const b2BodyId& _body : particles) _arms += b2LengthSquared(b2Sub(b2Body_GetPosition(_body), _center));
	if (_arms <= 0.f) return;
	const float _scale = _torque / PX_TO_M / _arms;
	for (const b2BodyId& _body : particles)
	{
		const b2Vec2 _arm = b2Sub(b2Body_GetPosition(_body), _center);
		b2Body_ApplyForceToCenter(_body, b2Vec2(-_arm.y * _scale, _arm.x * _scale), true);
	}
}

void Krampus::SoftBodyComponent::SetVelocity(const FVector2& _velocity)
{
	for (const b2BodyId& _body : particles) b2Body_SetLinearVelocity(_body, b2Vec2(_velocity.x / PX_TO_M, _velocity.y / PX_TO_M));
}

bool Krampus::SoftBodyComponent::Jump()
{
	if (!IsBuilt() || !grounded) return false;
	for (const b2BodyId& _body : particles)
	{
		b2Vec2 _velocity = b2Body_GetLinearVelocity(_body);
		_velocity.y = std::min(_velocity.y, 0.f) - jumpSpeed / PX_TO_M;	// up the screen
		b2Body_SetLinearVelocity(_body, _velocity);
	}
	grounded = false;
	return true;
}

Krampus::FVector2 Krampus::SoftBodyComponent::GetCenter() const
{
	if (!IsBuilt()) return GetOwner()->GetPosition();
	b2Vec2 _sum(0.f, 0.f);
	for (const b2BodyId& _body : particles) _sum = b2Add(_sum, b2Body_GetPosition(_body));	// the balls weigh the same
	return FVector2(_sum.x, _sum.y) * (PX_TO_M / static_cast<float>(particles.size()));
}

Krampus::FVector2 Krampus::SoftBodyComponent::GetVelocity() const
{
	if (!IsBuilt()) return FVector2();
	b2Vec2 _sum(0.f, 0.f);
	for (const b2BodyId& _body : particles) _sum = b2Add(_sum, b2Body_GetLinearVelocity(_body));
	return FVector2(_sum.x, _sum.y) * (PX_TO_M / static_cast<float>(particles.size()));
}

float Krampus::SoftBodyComponent::GetAngle() const
{
	return angle * 180.f / 3.14159265f;
}

float Krampus::SoftBodyComponent::GetVolumeRatio() const
{
	return IsBuilt() && mode == Mode::Blob && restArea != 0.f ? RingArea() / restArea : 1.f;
}
