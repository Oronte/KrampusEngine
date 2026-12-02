// The moves of PlayerMovementComponent: walking, falling, dashing, top-down, and the collide-and-slide under them.
#include "PlayerMovementComponent.h"
#include "MovementInternal.h"
#include "Actors/Actor.h"
#include "Components/PhysicsComponent.h"
#include "GameFramework/Level.h"
#include "Managers/WorldPhysics.h"
#include <cmath>

using namespace Krampus;
using namespace Krampus::MovementInternal;

namespace
{
	constexpr int MAX_SLIDES = 4;	// hits handled per move (a corner needs two)

	float MoveTowards(const float _current, const float _target, const float _step)
	{
		if (std::abs(_target - _current) <= _step) return _target;
		return _current + (_target > _current ? _step : -_step);
	}

	FVector2 MoveTowards(const FVector2& _current, const FVector2& _target, const float _step)
	{
		const FVector2 _difference = _target - _current;
		const float _length = _difference.Length();
		return _length <= _step || _length < 1e-6f ? _target : _current + _difference * (_step / _length);
	}
}

// ---- Shape and queries
Float PlayerMovementComponent::CurrentHalfHeight() const
{
	if (static_cast<PlayerMovementType>(movementType) == PlayerMovementType::TopDown) return capsuleRadius;
	const Float _full = std::max(capsuleHalfHeight, capsuleRadius);
	return crouched ? std::clamp(crouchedHalfHeight, capsuleRadius, _full) : _full;
}

FVector2 PlayerMovementComponent::CapsuleCenter(const FVector2& _position) const
{
	// Crouched, the capsule is shorter and keeps its feet: its center goes down.
	if (useOwnerShape && GetOwner()->GetComponent<PhysicsComponent>()) return _position;
	return _position - GetUp() * (std::max(capsuleHalfHeight, capsuleRadius) - CurrentHalfHeight());
}

RaycastHitInfo PlayerMovementComponent::Sweep(const FVector2& _start, const FVector2& _delta, Float& _fraction) const
{
	const FVector2 _center = CapsuleCenter(_start);
	SweepSetup _setup = MakeSetup(GetOwner(), nullptr, Channels(), useOwnerShape, capsuleRadius, _center, CurrentHalfHeight());
	_setup.query.oneWayTag = oneWayPlatformTag;
	_setup.query.up = GetUp();
	_setup.query.ignoreOneWay = dropTimer > 0.f;
	return Cast(GetLevel()->GetWorldPhysics().GetPhysicsWorldID(), _setup.filter, _setup.query, _setup.proxies, _center, _delta, _fraction);
}

void PlayerMovementComponent::Depenetrate()
{
	// box2d's casts miss what they start inside of (a platform moved into the player): pushed out first.
	Actor* _owner = GetOwner();
	const b2WorldId _world = GetLevel()->GetWorldPhysics().GetPhysicsWorldID();
	for (int _pass = 0; _pass < 4; ++_pass)
	{
		const FVector2 _position = _owner->GetPosition(), _center = CapsuleCenter(_position);
		SweepSetup _setup = MakeSetup(_owner, nullptr, Channels(), useOwnerShape, capsuleRadius, _center, CurrentHalfHeight());
		_setup.query.oneWayTag = oneWayPlatformTag;
		_setup.query.ignoreDynamicOverlap = enablePhysicsInteraction;	// those are pushed out by box2d, and hit the player through OnPostStep
		const Penetration _penetration = FindPenetration(_world, _setup, _center);
		if (!_penetration.found) return;
		_owner->SetPosition(_position + _penetration.normal * (_penetration.depth + SKIN));
		const Float _into = velocity.Dot(_penetration.normal);
		if (_into < 0.f) velocity = velocity - _penetration.normal * _into;
	}
}

bool PlayerMovementComponent::FitsAt(const FVector2& _position, const Float& _halfHeight) const
{
	const FVector2 _center = _position - GetUp() * (std::max(capsuleHalfHeight, capsuleRadius) - _halfHeight);
	SweepSetup _setup = MakeSetup(GetOwner(), nullptr, Channels(), false, capsuleRadius, _center, _halfHeight);
	_setup.query.oneWayTag = oneWayPlatformTag;
	return !FindPenetration(GetLevel()->GetWorldPhysics().GetPhysicsWorldID(), _setup, _center).found;
}

bool PlayerMovementComponent::IsWalkable(const FVector2& _normal) const
{
	return _normal.Dot(GetUp()) >= std::cos(walkableFloorAngle * 3.14159265f / 180.f) - 1e-4f;
}

PlayerMovementComponent::FloorHit PlayerMovementComponent::FindFloor(const Float& _distance) const
{
	FloorHit _floor;
	Float _fraction = 1.f;
	const RaycastHitInfo _hit = Sweep(GetOwner()->GetPosition(), GetUp() * -_distance, _fraction);
	if (!_hit.hit) return _floor;
	if (IsWalkable(_hit.normal))
	{
		_floor.found = true;
		_floor.normal = _hit.normal;
		_floor.distance = _distance * _fraction;
		_floor.component = _hit.component;
		return _floor;
	}
	if (useOwnerShape && GetOwner()->GetComponent<PhysicsComponent>()) return _floor;
	const Float _sweepDistance = _distance * _fraction;	// how far the capsule itself can go down

	// The side of the capsule touches a wall or a steep slope first (at its foot): a ray from the bottom of the capsule finds the floor
	// under it (Unreal's line trace of FindFloor).
	const FVector2 _up = GetUp();
	const FVector2 _bottom = CapsuleCenter(GetOwner()->GetPosition()) - _up * (CurrentHalfHeight() - 1.f);
	SweepSetup _setup = MakeSetup(GetOwner(), nullptr, Channels(), false, 0.f, _bottom);	// radius 0: no shape, a ray
	_setup.query.oneWayTag = oneWayPlatformTag;
	_setup.query.up = _up;
	_setup.query.ignoreOneWay = dropTimer > 0.f;
	const Float _length = _distance + 1.f;
	const RaycastHitInfo _ray = Cast(GetLevel()->GetWorldPhysics().GetPhysicsWorldID(), _setup.filter, _setup.query, {}, _bottom, _up * -_length, _fraction);
	if (!_ray.hit || !IsWalkable(_ray.normal)) return _floor;
	_floor.found = true;
	_floor.normal = _ray.normal;
	_floor.distance = std::min(_sweepDistance, std::max(0.f, _length * _fraction - 1.f));	// snapped only as far as the capsule can go
	_floor.component = _ray.component;
	return _floor;
}

void PlayerMovementComponent::SnapToFloor(const FloorHit& _floor)
{
	// Straight down, to SKIN from the floor along its normal: no sideways drift (it would slide down a slope while standing).
	const FVector2 _up = GetUp();
	const Float _gap = SKIN / std::max(0.2f, _floor.normal.Dot(_up));
	GetOwner()->SetPosition(GetOwner()->GetPosition() - _up * (_floor.distance - _gap));
}

void PlayerMovementComponent::SetFloor(const PhysicsComponent* _component, const FVector2& _normal)
{
	floorNormal = _normal;
	const b2BodyId _body = _component ? _component->GetBodyId() : b2_nullBodyId;
	if (B2_ID_EQUALS(_body, floorBody)) return;
	floorBody = _body;
	platformVelocity = FVector2();
	if (b2Body_IsValid(floorBody))
	{
		const b2Vec2 _p = b2Body_GetPosition(floorBody);
		floorBodyPosition = FVector2(_p.x, _p.y) * PX_TO_M;
	}
}

bool PlayerMovementComponent::ProbeWall(const Float& _side, FVector2& _normal) const
{
	Float _fraction = 1.f;
	const RaycastHitInfo _hit = Sweep(GetOwner()->GetPosition(), GetRight() * (_side * (SKIN * 2.f + 2.f)), _fraction);
	if (!_hit.hit || IsWalkable(_hit.normal) || std::abs(_hit.normal.Dot(GetUp())) > 0.7f) return false;
	_normal = _hit.normal;
	return true;
}

// ---- Moving platforms: the floor's body moved since last frame, the player goes with it.
void PlayerMovementComponent::ApplyPlatform(const Float& _dt)
{
	if (mode != PlayerMovementMode::Walking || !b2Body_IsValid(floorBody)) { platformVelocity = FVector2(); return; }
	const b2Vec2 _p = b2Body_GetPosition(floorBody);
	const FVector2 _now = FVector2(_p.x, _p.y) * PX_TO_M;
	const FVector2 _delta = _now - floorBodyPosition;
	floorBodyPosition = _now;
	platformVelocity = _dt > 0.f ? _delta / _dt : FVector2();
	if (_delta.LengthSquared() < 1e-6f) return;
	const FVector2 _keep = velocity;
	MoveWithSlide(_delta, false);
	velocity = _keep;	// the ride is not the player's own velocity
}

// ---- Collide and slide (Unreal's SafeMoveUpdatedComponent + SlideAlongSurface)
PlayerMovementComponent::MoveResult PlayerMovementComponent::MoveWithSlide(const FVector2& _delta, const bool _walking)
{
	MoveResult _result;
	Actor* _owner = GetOwner();
	const FVector2 _up = GetUp();
	FVector2 _remaining = _delta;
	for (int _i = 0; _i < MAX_SLIDES && _remaining.LengthSquared() > 1e-6f; ++_i)
	{
		Depenetrate();
		const FVector2 _position = _owner->GetPosition();
		Float _fraction = 1.f;
		const RaycastHitInfo _hit = Sweep(_position, _remaining, _fraction);
		if (!_hit.hit) { _owner->SetPosition(_position + _remaining); break; }

		_owner->SetPosition(_position + _remaining * _fraction + _hit.normal * SKIN);
		FVector2 _rest = _remaining * (1.f - _fraction);
		const FVector2 _normal = _hit.normal;

		// A dynamic body in the way is pushed (not a floor it walks on): the player then goes on at the speed it took.
		Float _keepInto = 0.f;
		const bool _platformer = static_cast<PlayerMovementType>(movementType) == PlayerMovementType::Platformer;
		if (!_platformer || !IsWalkable(_normal)) PushObject(_hit, _normal, _keepInto);

		if (IsWalkable(_normal))
		{
			_result.landed = true;
			_result.floorNormal = _normal;
			_result.floor = _hit.component;
			if (_walking)	// a new slope: the rest of the move and the velocity follow it
			{
				FVector2 _tangent(-_normal.y, _normal.x);
				if (_tangent.Dot(_rest) < 0.f) _tangent = _tangent * -1.f;
				_rest = _tangent * _rest.Length();
				const Float _speed = velocity.Length();
				velocity = _tangent * (velocity.Dot(_tangent) >= 0.f ? _speed : -_speed);
				SetFloor(_hit.component, _normal);
				_remaining = _rest;
				continue;
			}
			_rest = _rest - _normal * _rest.Dot(_normal);
		}
		else if (_normal.Dot(_up) < -0.7f)	// a ceiling
		{
			_result.hitCeiling = true;
			_rest = _rest - _normal * _rest.Dot(_normal);
		}
		else	// a wall, or a slope too steep to walk on
		{
			if (_walking && TryStepUp(_rest, _hit.point)) { _remaining = FVector2(); break; }
			_result.hitWall = true;
			_result.wallNormal = _normal;
			_rest = _rest - _normal * _rest.Dot(_normal);
			// Never climbs a steep slope: walking, or falling and pushed sideways into it (a jump going up still slides along it).
			if (_walking || _remaining.Dot(_up) <= 0.f) _rest = _rest - _up * std::max(0.f, _rest.Dot(_up));
		}
		const Float _into = velocity.Dot(_normal);
		if (_into < 0.f) velocity = velocity - _normal * _into;
		if (_keepInto > 0.f) velocity = velocity - _normal * _keepInto;	// along with the pushed body
		_remaining = _rest;
	}
	return _result;
}

bool PlayerMovementComponent::TryStepUp(const FVector2& _delta, const FVector2& _hitPoint)
{
	// Up, forward, down onto something walkable: a step lower than maxStepHeight.
	if (maxStepHeight <= 0.f) return false;
	Actor* _owner = GetOwner();
	const FVector2 _up = GetUp(), _start = _owner->GetPosition();
	const FVector2 _toHit = _hitPoint - CapsuleCenter(_start);
	FVector2 _forward = _delta - _up * _delta.Dot(_up);
	if (_forward.LengthSquared() < 1e-6f) _forward = _toHit - _up * _toHit.Dot(_up);
	if (_forward.LengthSquared() < 1e-6f) return false;
	// Far enough for the bottom of the capsule to be over the edge it touched (else the round bottom lands on the edge, too steep),
	// a radius at most.
	const FVector2 _direction = _forward.Normalized();
	const Float _needed = std::min(std::abs(_toHit.Dot(_direction)) + 0.5f, static_cast<Float>(capsuleRadius));
	if (_forward.Length() < _needed) _forward = _direction * _needed;

	Float _fraction = 1.f;
	const RaycastHitInfo _upHit = Sweep(_start, _up * maxStepHeight, _fraction);
	const Float _rise = maxStepHeight * _fraction - (_upHit.hit ? SKIN : 0.f);
	if (_rise < 1.f) return false;
	const FVector2 _raised = _start + _up * _rise;

	const RaycastHitInfo _forwardHit = Sweep(_raised, _forward, _fraction);
	if (_forwardHit.hit && !IsWalkable(_forwardHit.normal)) return false;	// a wall higher than a step
	const FVector2 _moved = _raised + _forward * _fraction + (_forwardHit.hit ? _forwardHit.normal * SKIN : FVector2());

	const Float _drop = _rise + SKIN * 3.f;
	const RaycastHitInfo _downHit = Sweep(_moved, _up * -_drop, _fraction);
	if (!_downHit.hit || !IsWalkable(_downHit.normal)) return false;
	_owner->SetPosition(_moved - _up * (_drop * _fraction) + _downHit.normal * SKIN);
	SetFloor(_downHit.component, _downHit.normal);
	return true;
}

// ---- Platformer
void PlayerMovementComponent::SimulatePlatformer(const Float& _dt, const FVector2& _input)
{
	if (IsDashing()) PhysDash(_dt);
	else if (mode == PlayerMovementMode::Walking) PhysWalking(_dt, _input.x);
	else if (mode == PlayerMovementMode::Falling) PhysFalling(_dt, _input.x);
}

void PlayerMovementComponent::PhysWalking(const Float& _dt, const Float& _inputX)
{
	Actor* _owner = GetOwner();
	const FVector2 _up = GetUp(), _right = GetRight();
	wallSliding = false;

	// The speed along the floor (a slope too): toward the wanted one, faster when turning around, slower down when too fast (after a dash).
	FVector2 _tangent(-floorNormal.y, floorNormal.x);
	if (_tangent.Dot(_right) < 0.f) _tangent = _tangent * -1.f;
	Float _speed = velocity.Dot(_tangent);
	const Float _max = GetMaxSpeed();
	if (std::abs(_inputX) > inputDeadZone)
	{
		const Float _target = _inputX * _max;
		Float _rate = acceleration * (_speed * _target < 0.f ? turnAroundMultiplier : 1.f);
		if (std::abs(_speed) > _max && _speed * _target > 0.f) _rate = deceleration;
		_speed = MoveTowards(_speed, _target, _rate * _dt);
	}
	else _speed = MoveTowards(_speed, 0.f, deceleration * _dt);
	velocity = _tangent * _speed;

	const FVector2 _start = _owner->GetPosition();
	const bool _edgeGuard = !canWalkOffLedges || (crouched && !canWalkOffLedgesWhenCrouching);
	MoveWithSlide(velocity * _dt, true);
	if (mode != PlayerMovementMode::Walking) return;

	// Stays on the floor (slopes, steps down) or starts falling.
	const FloorHit _floor = FindFloor(maxStepHeight + SKIN * 3.f);
	if (_floor.found)
	{
		SnapToFloor(_floor);
		SetFloor(_floor.component, _floor.normal);
	}
	else if (_edgeGuard)
	{
		_owner->SetPosition(_start);	// stops at the edge
		velocity = FVector2();
	}
	else SetMovementMode(PlayerMovementMode::Falling);
}

void PlayerMovementComponent::PhysFalling(const Float& _dt, const Float& _inputX)
{
	const FVector2 _up = GetUp(), _right = GetRight();
	Float _speed = velocity.Dot(_right), _rise = velocity.Dot(_up);

	// Air control.
	const Float _max = GetMaxSpeed();
	if (std::abs(_inputX) > inputDeadZone)
	{
		const Float _target = _inputX * _max;
		Float _rate = acceleration * airControl * (_speed * _target < 0.f ? turnAroundMultiplier : 1.f);
		if (std::abs(_speed) > _max && _speed * _target > 0.f) _rate = airDeceleration;	// keeps the momentum of a launch / dash a while
		_speed = MoveTowards(_speed, _target, _rate * _dt);
	}
	else _speed = MoveTowards(_speed, 0.f, airDeceleration * _dt);

	// Jump released early: the rise is cut once.
	if (variableJumpHeight && !jumpHeld && !jumpCutDone && _rise > 0.f) _rise *= jumpCutMultiplier;
	if (!jumpHeld || _rise <= 0.f) jumpCutDone = true;

	// Gravity, heavier when falling; a wall it pushes against slows the fall.
	Float _newRise = _rise - Gravity() * (_rise < 0.f ? fallGravityMultiplier : 1.f) * _dt;
	wallSliding = false;
	FVector2 _wall;
	if (wallSlide && _newRise < 0.f && std::abs(_inputX) > inputDeadZone && ProbeWall(_inputX > 0.f ? 1.f : -1.f, _wall) && _wall.Dot(_right) * _inputX < 0.f)
	{
		wallSliding = true;
		wallNormal = _wall;
		_newRise = std::max(_newRise, -wallSlideSpeed);
	}
	_newRise = std::max(_newRise, -maxFallSpeed);

	velocity = _right * _speed + _up * _newRise;
	const FVector2 _delta = _right * (_speed * _dt) + _up * ((_rise + _newRise) * 0.5f * _dt);
	const MoveResult _moved = MoveWithSlide(_delta, false);

	// Landing: going down onto something walkable.
	if (velocity.Dot(_up) > 1e-3f) return;
	const FloorHit _floor = FindFloor(SKIN * 3.f);
	if (!_moved.landed && !_floor.found) return;
	if (_floor.found)
	{
		SnapToFloor(_floor);
		SetFloor(_floor.component, _floor.normal);
	}
	else SetFloor(_moved.floor, _moved.floorNormal);
	velocity = velocity - _up * velocity.Dot(_up);
	Land(std::max(0.f, -_newRise));
}

void PlayerMovementComponent::PhysDash(const Float& _dt)
{
	dashTimer -= _dt;
	velocity = dashDirection * dashSpeed;
	const bool _walking = mode == PlayerMovementMode::Walking;
	const MoveResult _moved = MoveWithSlide(velocity * _dt, _walking);
	if (_moved.hitWall) dashTimer = 0.f;	// a wall ends it
	if (dashTimer <= 0.f)
	{
		dashTimer = 0.f;
		velocity = dashDirection * std::min(dashSpeed, GetMaxSpeed());
	}
	if (static_cast<PlayerMovementType>(movementType) != PlayerMovementType::Platformer) return;

	const FVector2 _up = GetUp();
	if (_walking)
	{
		const FloorHit _floor = FindFloor(maxStepHeight + SKIN * 3.f);
		if (_floor.found) SetFloor(_floor.component, _floor.normal);
		else SetMovementMode(PlayerMovementMode::Falling);
	}
	else if (velocity.Dot(_up) <= 0.f)
	{
		const FloorHit _floor = FindFloor(SKIN * 3.f);
		if (_floor.found) { SetFloor(_floor.component, _floor.normal); velocity = velocity - _up * velocity.Dot(_up); Land(0.f); }
	}
}

// ---- Top-down
void PlayerMovementComponent::SimulateTopDown(const Float& _dt, const FVector2& _input)
{
	if (IsDashing()) { PhysDash(_dt); return; }
	const bool _moving = _input.Length() > inputDeadZone;
	const FVector2 _target = _moving ? _input * GetMaxSpeed() : FVector2();
	Float _rate = _moving ? acceleration * (velocity.Dot(_target) < 0.f ? turnAroundMultiplier : 1.f) : deceleration;
	if (_moving && velocity.Length() > GetMaxSpeed()) _rate = deceleration;
	velocity = MoveTowards(velocity, _target, _rate * _dt);
	MoveWithSlide(velocity * _dt, false);
}
