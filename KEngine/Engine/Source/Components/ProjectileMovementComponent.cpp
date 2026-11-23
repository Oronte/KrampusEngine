#include "MovementInternal.h"
#include "Actors/Actor.h"
#include "Components/GameplayTagComponent.h"
#include "Components/PhysicsComponent.h"
#include "Core/Engine.h"
#include "GameFramework/Level.h"
#include "Managers/WorldPhysics.h"
#include "Utilities/Debug/Debug.h"
#include <cmath>

using namespace Krampus;
using namespace Krampus::MovementInternal;

ProjectileMovementComponent::ProjectileMovementComponent(Actor* _owner)
	: Component(_owner)
{
	name = NAME_OF(ProjectileMovementComponent);
}

void ProjectileMovementComponent::BeginPlay()
{
	Component::BeginPlay();
	AutoStart();
}

// ---- Control
void ProjectileMovementComponent::AutoStart()
{
	if (started) return;
	started = true;
	if (autoActivate) Activate();
}

void ProjectileMovementComponent::Activate()
{
	velocity = InitialVelocity();
	StartSimulation();
}

void ProjectileMovementComponent::StartSimulation()
{
	started = true;
	simulating = true;
	stopped = false;
	sliding = false;
	bounceCount = 0;
	pendingForce = FVector2();
	lastHit = RaycastHitInfo();
	PrepareBody();
	UpdateHomingTarget();
	FaceVelocity();
}

void ProjectileMovementComponent::StopSimulating()
{
	StopSimulating(RaycastHitInfo());
}

void ProjectileMovementComponent::StopSimulating(const RaycastHitInfo& _hit)
{
	if (!simulating) return;
	simulating = false;
	stopped = true;
	sliding = false;
	velocity = FVector2();
	lastHit = _hit;
	onProjectileStop.Broadcast(_hit);
	onStopCalls.Invoke(this);
	if (destroyOnStop && !GetOwner()->IsPendingDestroy()) GetOwner()->Destroy();
}

void ProjectileMovementComponent::PrepareBody()
{
	// The projectile moves the actor: a dynamic body would also be moved by box2d (gravity, contacts) and fight it.
	if (PhysicsComponent* _body = GetOwner()->GetComponent<PhysicsComponent>(); _body && _body->GetBodyType() == 2)
	{
		_body->SetKinematic();
		_body->SetLinearVelocity(FVector2());
		LOG(VerbosityType::Verbose, "ProjectileMovementComponent: the body of \"" + GetOwner()->GetName() + "\" is made kinematic (the projectile moves it)");
	}
}

// ---- Velocity
FVector2 ProjectileMovementComponent::InitialVelocity() const
{
	FVector2 _velocity = velocity;
	if (initialSpeed > 0.f)
		_velocity = (_velocity.LengthSquared() > 1e-8f ? _velocity.Normalized() : FVector2(1.f, 0.f)) * initialSpeed;
	if (initialVelocityInLocalSpace)
		_velocity = _velocity.Rotated(GetOwner()->GetRotation().ToRadians());
	return LimitVelocity(Constrain(_velocity));
}

void ProjectileMovementComponent::SetVelocity(const FVector2& _velocity)
{
	velocity = LimitVelocity(Constrain(_velocity));
	sliding = false;	// a new velocity can leave the floor
	// Given before the start (a script that spawns a bullet): it starts with this exact velocity, initialSpeed is not applied.
	if (!started && GetWorld() && !GetWorld()->IsLevelPaused())
	{
		started = true;
		if (autoActivate) StartSimulation();
	}
}

void ProjectileMovementComponent::SetVelocityInLocalSpace(const FVector2& _velocity)
{
	SetVelocity(_velocity.Rotated(GetOwner()->GetRotation().ToRadians()));
}

FVector2 ProjectileMovementComponent::LimitVelocity(const FVector2& _velocity) const
{
	return maxSpeed > 0.f ? _velocity.ClampMagnitude(maxSpeed) : _velocity;
}

FVector2 ProjectileMovementComponent::Constrain(const FVector2& _vector) const
{
	if (!constrainToPlane) return _vector;
	const FVector2 _normal = planeConstraintNormal.Normalized();
	if (_normal.LengthSquared() < 0.5f) return _vector;
	return _vector - _normal * _vector.Dot(_normal);
}

FVector2 ProjectileMovementComponent::Gravity() const
{
	FVector2 _gravity = GetLevel()->GetWorldPhysics().GetGravity() * gravityScale;
	if (inFluid) _gravity = _gravity * (1.f - buoyancy);	// above 1: it rises
	return _gravity;
}

FVector2 ProjectileMovementComponent::ComputeAcceleration() const
{
	FVector2 _acceleration = Gravity() + pendingForce;
	if (isHomingProjectile && homingTarget && !homingTarget->IsPendingDestroy())
	{
		const FVector2 _toTarget = homingTarget->GetPosition() - GetOwner()->GetPosition();
		if (_toTarget.LengthSquared() > 1e-4f) _acceleration += _toTarget.Normalized() * homingAccelerationMagnitude;
	}
	return Constrain(_acceleration);
}

CollisionChannel ProjectileMovementComponent::Channels() const
{
	return static_cast<CollisionChannel>(static_cast<std::uint64_t>(static_cast<std::uint32_t>(collisionChannels)));
}

Float ProjectileMovementComponent::SimulationTimeStep(const Float& _remaining, const int& _iterations) const
{
	// Unreal's GetSimulationTimeStep: steps of at most maxSimulationTimeStep, the last iteration takes what is left.
	if (!forceSubStepping || _remaining <= maxSimulationTimeStep || maxSimulationTimeStep <= 0.f) return std::max(MIN_TICK_TIME, _remaining);
	if (_iterations < maxSimulationIterations) return std::max(MIN_TICK_TIME, std::min(maxSimulationTimeStep, _remaining * 0.5f));
	return std::max(MIN_TICK_TIME, _remaining);
}

// ---- Homing
void ProjectileMovementComponent::SetHomingTarget(Actor* _target)
{
	homingTarget = _target;
	targetWasSet = _target != nullptr;
}

void ProjectileMovementComponent::SetHomingTargetByName(const std::string& _name)
{
	for (const std::unique_ptr<Actor>& _actor : GetLevel()->GetActorManager().GetActors())
		if (_actor->GetName() == _name && !_actor->IsPendingDestroy()) { SetHomingTarget(_actor.get()); return; }
	LOG_WARNING("ProjectileMovementComponent: SetHomingTargetByName: no actor named \"" + _name + "\"");
}

void ProjectileMovementComponent::UpdateHomingTarget()
{
	if (!isHomingProjectile) return;
	if (homingTarget && homingTarget->IsPendingDestroy()) homingTarget = nullptr;
	if (homingTarget) { targetWasSet = true; return; }
	if (targetWasSet)
	{
		targetWasSet = false;
		onHomingTargetLost.Broadcast();
	}
	if (homingTargetTag.IsNone()) return;

	// The nearest actor with the tag.
	const FVector2 _position = GetOwner()->GetPosition();
	Float _best = homingSearchRadius > 0.f ? homingSearchRadius * homingSearchRadius : std::numeric_limits<Float>::max();
	Actor* _found = nullptr;
	for (Actor* _actor : GameplayTagComponent::FindActors(GetLevel(), homingTargetTag))
	{
		if (_actor == GetOwner() || _actor == ignoredActor) continue;
		const Float _distance = (_actor->GetPosition() - _position).LengthSquared();
		if (_distance <= _best) { _best = _distance; _found = _actor; }
	}
	if (_found) SetHomingTarget(_found);
}

// ---- Simulation
void ProjectileMovementComponent::UpdateFluid()
{
	inFluid = false;
	const PhysicsComponent* _body = GetOwner()->GetComponent<PhysicsComponent>();
	if (!_body) return;
	for (const PhysicsComponent* _trigger : _body->GetOverlapping())
	{
		CollisionChannel _category, _mask;
		int32_t _group = 0;
		_trigger->GetFilter(_category, _mask, _group);
		if (HasAny(_category, CollisionChannel::Water)) { inFluid = true; return; }
	}
}

void ProjectileMovementComponent::FaceVelocity()
{
	if (!rotationFollowsVelocity || velocity.LengthSquared() < 1e-4f) return;
	const Float _degrees = std::atan2(velocity.y, velocity.x) * 180.f / 3.14159265f + rotationOffset;
	GetOwner()->SetRotation(Angle::FromDegrees(_degrees));
}


RaycastHitInfo ProjectileMovementComponent::Sweep(const FVector2& _start, const FVector2& _delta, Float& _fraction) const
{
	const SweepSetup _setup = MakeSetup(GetOwner(), ignoredActor, Channels(), useOwnerShape, collisionRadius, _start);
	SweepQuery _query = _setup.query;
	return Cast(GetLevel()->GetWorldPhysics().GetPhysicsWorldID(), _setup.filter, _query, _setup.proxies, _start, _delta, _fraction);
}

bool ProjectileMovementComponent::Depenetrate(const FVector2& _delta, RaycastHitInfo& _hit)
{
	// Unreal's ResolvePenetration: box2d's casts miss what they start inside of (a wall moved into the projectile, a spawn in a
	// wall), so the projectile is first pushed out. Moving into what it was inside of is a hit.
	Actor* _owner = GetOwner();
	const b2WorldId _world = GetLevel()->GetWorldPhysics().GetPhysicsWorldID();
	bool _blocked = false;
	for (int _pass = 0; _pass < 4; ++_pass)
	{
		const FVector2 _position = _owner->GetPosition();
		const Penetration _penetration = FindPenetration(_world, MakeSetup(_owner, ignoredActor, Channels(), useOwnerShape, collisionRadius, _position), _position);
		if (!_penetration.found) break;
		_owner->SetPosition(_position + _penetration.normal * (_penetration.depth + SKIN));
		if (!_blocked && _delta.Dot(_penetration.normal) < 0.f)
		{
			_blocked = true;
			_hit = RaycastHitInfo();
			_hit.hit = true;
			_hit.point = _penetration.point;
			_hit.normal = _penetration.normal;
			_hit.component = static_cast<PhysicsComponent*>(b2Body_GetUserData(b2Shape_GetBody(_penetration.shape)));
			_hit.actor = _hit.component ? _hit.component->GetOwner() : nullptr;
		}
	}
	return _blocked;
}

FVector2 ProjectileMovementComponent::BounceVelocity(const FVector2& _velocity, const FVector2& _normal) const
{
	// Unreal's ComputeBounceDelta: friction on the part along the surface, bounciness on the part along the normal.
	const Float _alongNormal = _velocity.Dot(_normal);
	const FVector2 _projectedNormal = _normal * -_alongNormal;
	FVector2 _tangent = _velocity + _projectedNormal;
	Float _friction = friction;
	if (bounceAngleAffectsFriction || sliding)
	{
		const Float _speed = _velocity.Length();
		const Float _ratio = _speed > 1e-4f ? std::clamp(-_alongNormal / _speed, minFrictionFraction, 1.f) : 1.f;
		_friction = _ratio * friction;
	}
	_tangent = _tangent * std::clamp(1.f - _friction, 0.f, 1.f);
	return LimitVelocity(Constrain(_tangent + _projectedNormal * std::max(bounciness, 0.f)));
}

bool ProjectileMovementComponent::HandleHit(const RaycastHitInfo& _hit, const FVector2& _acceleration, const Float& _timeStep)
{
	lastHit = _hit;
	if (!shouldBounce) { StopSimulating(_hit); return false; }

	const FVector2 _normal = _hit.normal;
	const Float _push = _acceleration.Dot(_normal);	// < 0: the acceleration presses it on the surface (a floor)

	// Already sliding and meeting another floor (a slope): it follows it, no bounce.
	if (sliding && _push < 0.f)
	{
		slideNormal = _normal;
		velocity = Constrain(velocity - _normal * velocity.Dot(_normal));
		return true;
	}

	const FVector2 _before = velocity;
	velocity = BounceVelocity(velocity, _normal);
	++bounceCount;

	// Too slow to leave the floor again (gravity brings it back within a step): it slides.
	const Float _leaving = velocity.Dot(_normal);
	if (_push < 0.f && _leaving < std::max(bounceVelocityStopSimulatingThreshold, -_push * std::max(_timeStep, maxSimulationTimeStep)))
	{
		sliding = true;
		slideNormal = _normal;
		velocity = Constrain(velocity - _normal * _leaving);
	}

	onProjectileBounce.Broadcast(_hit, _before);
	onBounceCalls.Invoke(this);
	if (GetOwner()->IsPendingDestroy() || !simulating) return false;	// a listener destroyed or stopped it

	if ((maxBounces > 0 && bounceCount >= maxBounces) || velocity.Length() < bounceVelocityStopSimulatingThreshold)
	{
		StopSimulating(_hit);
		return false;
	}
	return true;
}

void ProjectileMovementComponent::Tick(const Float& _deltaTime)
{
	Component::Tick(_deltaTime);
	if (GetWorld()->IsLevelPaused()) return;	// edit mode
	AutoStart();
	if (!simulating || !simulationEnabled || _deltaTime <= 0.f) { pendingForce = FVector2(); return; }

	Actor* _owner = GetOwner();
	UpdateFluid();
	UpdateHomingTarget();

	Float _remaining = _deltaTime;
	int _iterations = 0;
	while (simulating && _remaining >= MIN_TICK_TIME && _iterations < std::max(1, maxSimulationIterations))
	{
		++_iterations;
		const Float _step = SimulationTimeStep(_remaining, _iterations);
		_remaining -= _step;

		FVector2 _acceleration = ComputeAcceleration();
		if (sliding)
		{
			const Float _push = _acceleration.Dot(slideNormal);
			if (_push >= 0.f) sliding = false;	// pulled away from the surface: it flies again
			else
			{
				_acceleration = _acceleration - slideNormal * _push;	// along the surface
				// Drag of the surface (Coulomb): friction x how hard it is pressed on it, against the motion.
				const FVector2 _tangent = velocity - slideNormal * velocity.Dot(slideNormal);
				const Float _speed = _tangent.Length(), _drag = friction * -_push * _step;
				velocity = _speed <= _drag ? FVector2() : _tangent * ((_speed - _drag) / _speed);
			}
		}
		if (inFluid && fluidFriction > 0.f) velocity = velocity * std::max(0.f, 1.f - fluidFriction * _step);

		const FVector2 _oldVelocity = velocity;
		const FVector2 _delta = Constrain(_oldVelocity * _step + _acceleration * (0.5f * _step * _step));
		velocity = LimitVelocity(Constrain(_oldVelocity + _acceleration * _step));
		FaceVelocity();	// the sweep uses the new rotation

		if (sweepCollision)
		{
			RaycastHitInfo _inside;
			if (Depenetrate(_delta, _inside))	// pushed out of something it moves into: a hit at the start of the step
			{
				_remaining += _step;
				velocity = LimitVelocity(Constrain(_oldVelocity));
				if (!HandleHit(_inside, _acceleration, _step)) break;
				if (_owner->IsPendingDestroy()) return;
				continue;
			}
		}

		const FVector2 _start = _owner->GetPosition();
		Float _fraction = 1.f;
		const RaycastHitInfo _hit = sweepCollision ? Sweep(_start, _delta, _fraction) : RaycastHitInfo();
		if (!_hit.hit) _owner->SetPosition(_start + _delta);
		else
		{
			_owner->SetPosition(_start + _delta * _fraction + _hit.normal * SKIN);
			_remaining += _step * (1.f - _fraction);	// the time after the hit is used by the next iteration
			velocity = LimitVelocity(Constrain(_oldVelocity + _acceleration * (_step * _fraction)));
			if (!HandleHit(_hit, _acceleration, _step)) break;
			if (_owner->IsPendingDestroy()) return;
		}

		if (sliding)
		{
			Float _groundFraction = 1.f;
			if (!Sweep(_owner->GetPosition(), slideNormal * -GROUND_PROBE, _groundFraction).hit) sliding = false;	// off the edge: it falls
			else if (velocity.Length() < bounceVelocityStopSimulatingThreshold) { StopSimulating(lastHit); break; }
		}
	}
	pendingForce = FVector2();
}

// ---- Helpers
ProjectilePath ProjectileMovementComponent::PredictPath(Level* _level, const FVector2& _start, const FVector2& _velocity, const FVector2& _gravity,
	const Float& _time, const Float& _step, const Float& _radius, const CollisionChannel& _channels, const Actor* _ignore)
{
	return Predict(_start, _velocity, _gravity, _time, _step, [&](const FVector2& _from, const FVector2& _delta, Float& _fraction)
	{
		if (!_level) { _fraction = 1.f; return RaycastHitInfo(); }
		SweepQuery _query;
		_query.ignore = _ignore;
		std::vector<b2ShapeProxy> _proxies;
		if (_radius > 0.f) _proxies.push_back(CircleProxy(_from, _radius));
		return Cast(_level->GetWorldPhysics().GetPhysicsWorldID(), MakeQueryFilter(CollisionChannel::All, _channels), _query, _proxies, _from, _delta, _fraction);
	});
}

bool ProjectileMovementComponent::SuggestVelocity(const FVector2& _start, const FVector2& _end, const Float& _speed, const FVector2& _gravity,
	FVector2& _velocity, const bool _highArc)
{
	if (_speed <= 0.f) return false;
	const FVector2 _delta = _end - _start;
	const Float _g = _gravity.Length();
	if (_g < 1e-4f)	// no gravity: straight at it
	{
		const Float _length = _delta.Length();
		if (_length < 1e-4f) return false;
		_velocity = _delta * (_speed / _length);
		return true;
	}

	// In the frame of the gravity: x across it, y up (against it).
	const FVector2 _down = _gravity / _g, _up = _down * -1.f, _across(-_down.y, _down.x);
	const Float _x = _delta.Dot(_across), _y = _delta.Dot(_up), _v2 = _speed * _speed;
	const Float _discriminant = _v2 * _v2 - _g * (_g * _x * _x + 2.f * _y * _v2);
	if (_discriminant < 0.f) return false;	// too far for this speed

	const Float _distance = std::abs(_x);
	if (_distance < 1e-4f) { _velocity = (_y >= 0.f ? _up : _down) * _speed; return true; }
	const Float _root = std::sqrt(_discriminant);
	const Float _angle = std::atan((_v2 + (_highArc ? _root : -_root)) / (_g * _distance));
	const Float _side = _x >= 0.f ? 1.f : -1.f;
	_velocity = _across * (_side * _speed * std::cos(_angle)) + _up * (_speed * std::sin(_angle));
	return true;
}

bool ProjectileMovementComponent::SuggestLeadPoint(const FVector2& _start, const FVector2& _target, const FVector2& _targetVelocity, const Float& _speed, FVector2& _aimPoint)
{
	// |target + targetVelocity t - start| = speed t: a t^2 + b t + c = 0.
	const FVector2 _delta = _target - _start;
	const Float _a = _targetVelocity.Dot(_targetVelocity) - _speed * _speed;
	const Float _b = 2.f * _delta.Dot(_targetVelocity);
	const Float _c = _delta.Dot(_delta);
	Float _time = -1.f;
	if (std::abs(_a) < 1e-4f) { if (std::abs(_b) > 1e-6f) _time = -_c / _b; }
	else
	{
		const Float _discriminant = _b * _b - 4.f * _a * _c;
		if (_discriminant < 0.f) return false;
		const Float _root = std::sqrt(_discriminant);
		const Float _t1 = (-_b - _root) / (2.f * _a), _t2 = (-_b + _root) / (2.f * _a);
		_time = (_t1 > 0.f && (_t1 < _t2 || _t2 <= 0.f)) ? _t1 : _t2;
	}
	if (_time <= 0.f) return false;
	_aimPoint = _target + _targetVelocity * _time;
	return true;
}

// ---- Debug: the velocity (white) and the predicted path (orange) up to the first hit (red normal), in the editor too.
void ProjectileMovementComponent::DrawDebug()
{
#ifdef DEBUG
	Level* _level = GetLevel();
	if (!_level || stopped || !simulationEnabled) return;
	const FVector2 _position = GetOwner()->GetPosition();
	const FVector2 _velocity = simulating ? velocity : InitialVelocity();
	const FVector2 _acceleration = simulating ? ComputeAcceleration() : Constrain(Gravity());
	if (_velocity.LengthSquared() > 1e-4f)
		Debug::DrawDebugLine(_level, _position, _velocity.Normalized(), std::min(200.f, _velocity.Length() * 0.15f), 2.f, Color(255, 255, 255, 255));
	if (debugPredictionTime <= 0.f) return;

	const ProjectilePath _path = Predict(_position, _velocity, _acceleration, debugPredictionTime, 1.f / 30.f,
		[&](const FVector2& _from, const FVector2& _delta, Float& _fraction)
		{
			return sweepCollision ? Sweep(_from, _delta, _fraction) : (_fraction = 1.f, RaycastHitInfo());
		});
	for (size_t _i = 1; _i < _path.points.size(); ++_i)
		Debug::DrawDebugSegment(_level, _path.points[_i - 1], _path.points[_i], Color(255, 150, 40, 255));
	if (_path.hit.hit)
	{
		Debug::DrawDebugPoint(_level, _path.points.back(), 6.f, Color(255, 60, 60, 255));
		Debug::DrawDebugLine(_level, _path.points.back(), _path.hit.normal, 30.f, 2.f, Color(255, 60, 60, 255));
	}
#endif
}
