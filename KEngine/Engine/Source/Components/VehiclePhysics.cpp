// VehicleMovementComponent: what happens every box2d step (WorldPhysics::onPreStep). Everything here is in box2d units (meters,
// kilograms, seconds, newtons); the properties in pixels are divided by PX_TO_M.
//
// Tire model: each wheel is a velocity constraint limited by friction. The impulse that would make the tire roll without slipping
// (longitudinal) and without sliding sideways (lateral, top-down) is computed with the effective mass of the chassis at the
// contact point (and the wheel's inertia), then limited by the friction circle mu * load * dt. Over the limit the tire slides and
// keeps only slidingFriction of its grip: burnouts, locked wheels and drifts come from that. It is stable at any speed (no slip
// ratio divided by a speed near zero) and holds a stopped car on a slope.
#include "VehicleMovementComponent.h"
#include "MovementInternal.h"
#include "Actors/Actor.h"
#include "Components/PhysicsComponent.h"
#include "Core/Engine.h"
#include "GameFramework/Level.h"
#include "Managers/WorldPhysics.h"
#include <cmath>

using namespace Krampus;

namespace
{
	constexpr float PI_F		= 3.14159265f;
	constexpr float RPM_TO_RAD	= 2.f * PI_F / 60.f;

	b2Vec2 ToMeters(const FVector2& _pixels)	{ return { _pixels.x / PX_TO_M, _pixels.y / PX_TO_M }; }
	FVector2 ToPixels(const b2Vec2& _meters)	{ return FVector2(_meters.x * PX_TO_M, _meters.y * PX_TO_M); }
	b2Vec2 Vec(const FVector2& _v)				{ return { _v.x, _v.y }; }
	FVector2 Vec(const b2Vec2& _v)				{ return FVector2(_v.x, _v.y); }
	float Dot(const b2Vec2& _a, const b2Vec2& _b)	{ return _a.x * _b.x + _a.y * _b.y; }
	float Cross(const b2Vec2& _a, const b2Vec2& _b)	{ return _a.x * _b.y - _a.y * _b.x; }

	// The velocity of what a wheel stands on, at the contact (a moving platform, a crate).
	b2Vec2 GroundVelocity(const RaycastHitInfo& _hit, const b2Vec2& _point)
	{
		if (!_hit.component) return { 0.f, 0.f };
		const b2BodyId _ground = _hit.component->GetBodyId();
		if (!b2Body_IsValid(_ground) || b2Body_GetType(_ground) == b2_staticBody) return { 0.f, 0.f };
		return b2Body_GetWorldPointVelocity(_ground, _point);
	}

	// Pushes back what the wheel stands on (crates move under the car, a seesaw tips).
	void PushGround(const RaycastHitInfo& _hit, const b2Vec2& _force, const b2Vec2& _point)
	{
		if (!_hit.component) return;
		const b2BodyId _ground = _hit.component->GetBodyId();
		if (b2Body_IsValid(_ground) && b2Body_GetType(_ground) == b2_dynamicBody)
			b2Body_ApplyForce(_ground, { -_force.x, -_force.y }, _point, true);
	}
}

void VehicleMovementComponent::OnPhysicsStep(const float& _dt)
{
	if (!started || wheels.empty() || _dt <= 0.f || GetWorld()->IsLevelPaused() || IsRemote()) return;
	PhysicsComponent* _chassis = Chassis();
	if (!_chassis) return;
	const b2BodyId _body = _chassis->GetBodyId();
	if (!b2Body_IsValid(_body) || b2Body_GetType(_body) != b2_dynamicBody) return;

	ApplyMass(_body);
	centerOfMassLocal = ToPixels(b2Body_GetLocalCenterOfMass(_body));
	const b2Vec2 _forward = b2RotateVector(b2Body_GetRotation(_body), Vec(LocalForward()));
	forwardSpeed = Dot(b2Body_GetLinearVelocity(_body), _forward);

	UpdateSteering();
	UpdateDrivetrain(_dt);
	if (IsSideView()) StepSideView(_body, _dt);
	else StepTopDown(_body, _dt);

	// Air drag against the velocity.
	const b2Vec2 _velocity = b2Body_GetLinearVelocity(_body);
	const float _speed = std::sqrt(Dot(_velocity, _velocity));
	if (_speed > 1e-3f && dragCoefficient > 0.f)
		b2Body_ApplyForceToCenter(_body, { -_velocity.x * _speed * dragCoefficient, -_velocity.y * _speed * dragCoefficient }, true);
}

void VehicleMovementComponent::ApplyMass(b2BodyId _body)
{
	b2MassData _data = b2Body_GetMassData(_body);
	const b2Vec2 _center = ToMeters(centerOfMassOffset);
	const float _mass = mass > 0.f ? mass : _data.mass;
	const bool _sameCenter = std::abs(_data.center.x - _center.x) < 1e-4f && std::abs(_data.center.y - _center.y) < 1e-4f;
	if (_mass <= 0.f || (std::abs(_data.mass - _mass) < 1e-3f && _sameCenter)) return;
	// The inertia keeps the shape's distribution, scaled to the new mass (a body with no shape: a 1 m disc).
	_data.rotationalInertia = _data.mass > 1e-6f ? _data.rotationalInertia * (_mass / _data.mass) : _mass * 0.5f;
	_data.mass = _mass;
	_data.center = _center;
	b2Body_SetMassData(_body, _data);
}

void VehicleMovementComponent::UpdateSteering()
{
	if (IsSideView())
	{
		for (VehicleWheelState& _wheel : wheels) _wheel.steerAngle = 0.f;
		return;
	}
	// Less angle at speed (a twitchy car at 200 km/h is no fun).
	const float _speedFactor = std::clamp(GetSpeedKmh() / std::max(highSpeedSteerSpeed, 1.f), 0.f, 1.f);
	const float _angleFactor = steerAngleBySpeed.name.empty() ? 1.f + (highSpeedSteerFactor - 1.f) * _speedFactor : std::max(0.f, steerAngleBySpeed.GetFloatValue(std::abs(GetSpeedKmh())));
	const float _limit = maxSteerAngle * _angleFactor * PI_F / 180.f;
	const float _angle = steering * _limit;

	// Ackermann: the inner wheel turns more, both point at the same turning center (on the rear axle line).
	const FVector2 _local = LocalForward();
	const FVector2 _localRight(-_local.y, _local.x);
	const float _wheelBase = std::abs((frontWheelPosition - rearWheelPosition).Dot(_local)) / PX_TO_M;
	const float _halfTrack = std::abs(frontWheelPosition.Dot(_localRight)) / PX_TO_M;
	for (VehicleWheelState& _wheel : wheels)
	{
		if (!_wheel.front || std::abs(_angle) < 1e-4f || _wheelBase < 1e-3f) { _wheel.steerAngle = _wheel.front ? _angle : 0.f; continue; }
		const float _radius = _wheelBase / std::tan(std::abs(_angle));
		const bool _inner = (_angle > 0.f) != _wheel.left;	// turning right: the right wheels are inside
		const float _ackermann = std::atan(_wheelBase / std::max(_radius + (_inner ? -_halfTrack : _halfTrack), 1e-3f));
		_wheel.steerAngle = (_angle > 0.f ? 1.f : -1.f) * (std::abs(_angle) + (_ackermann - std::abs(_angle)) * std::clamp(ackermannAccuracy, 0.f, 1.f));
	}
}

void VehicleMovementComponent::UpdateDrivetrain(const float& _dt)
{
	// End of a gear change.
	if (shiftTimer > 0.f)
	{
		shiftTimer -= _dt;
		if (shiftTimer <= 0.f)
		{
			shiftTimer = 0.f;
			if (gear != targetGear)
			{
				pendingGearFrom = gear;
				pendingGearTo = targetGear;
				gearEvent = true;
				gear = targetGear;
			}
		}
	}

	float _wheelSpeed = 0.f;
	int _driven = 0, _drivenFront = 0, _drivenRear = 0;
	for (const VehicleWheelState& _wheel : wheels)
		if (_wheel.driven)
		{
			_wheelSpeed += _wheel.angularVelocity;
			++_driven;
			(_wheel.front ? _drivenFront : _drivenRear)++;
		}
	if (_driven > 0) _wheelSpeed /= static_cast<float>(_driven);

	const float _ratio = IsShifting() ? 0.f : CurrentRatio();
	const float _range = std::max(maxRPM - idleRPM, 1.f);
	float _engineTorque = 0.f;
	float _wheelRPM = 0.f;	// what the wheels make the engine turn at
	if (_ratio != 0.f)
	{
		// Clutch engaged: the engine turns with the wheels (never under idle: the clutch slips at a start).
		_wheelRPM = _wheelSpeed * _ratio / RPM_TO_RAD;
		engineRPM = std::clamp(std::max(_wheelRPM, idleRPM), idleRPM, maxRPM * 1.05f);
		if (_wheelRPM < maxRPM)	// rev limiter
			_engineTorque = appliedThrottle * maxTorque * TorqueCurve(engineRPM / std::max(maxRPM, 1.f));
		if (appliedThrottle < 0.05f && _wheelRPM > idleRPM)
			_engineTorque -= engineBrakeTorque * std::clamp((_wheelRPM - idleRPM) / _range, 0.f, 1.f);
	}
	else
	{
		// Neutral or changing gear: the engine revs freely toward what the throttle asks.
		const float _target = idleRPM + appliedThrottle * _range;
		const float _rate = (_target > engineRPM ? engineRevUpRate : engineRevDownRate) * _dt;
		engineRPM += std::clamp(_target - engineRPM, -_rate, _rate);
	}

	// Through the gearbox and the differential (an open differential: equal torque on the wheels of an axle).
	const float _total = _engineTorque * _ratio * std::clamp(transmissionEfficiency, 0.f, 1.f);
	const VehicleDrive _drive = static_cast<VehicleDrive>(driveType);
	const float _frontShare = _drive == VehicleDrive::AllWheelDrive ? std::clamp(frontTorqueSplit, 0.f, 1.f) : (_drive == VehicleDrive::FrontWheelDrive ? 1.f : 0.f);
	for (VehicleWheelState& _wheel : wheels)
	{
		_wheel.driveTorque = 0.f;
		if (!_wheel.driven) continue;
		const int _onAxle = _wheel.front ? _drivenFront : _drivenRear;
		const float _axleShare = _wheel.front ? _frontShare : 1.f - _frontShare;
		if (_onAxle > 0) _wheel.driveTorque = _total * _axleShare / static_cast<float>(_onAxle);
	}

	// Automatic gearbox: up near the red line (with throttle), down when the engine falls low. It reads the speed of the CAR (as a
	// real gearbox reads the output shaft): spinning wheels in a burnout or in the air never make it shift.
	if (automaticTransmission && !IsShifting() && gear >= 1 && GetWheelsOnGround() > 0)
	{
		const float _radius = std::max(wheelRadius / PX_TO_M, 0.01f);
		const float _roadRPM = forwardSpeed / _radius * CurrentRatio() / RPM_TO_RAD;
		if (_roadRPM >= changeUpRPM && gear < GetGearCount() && appliedThrottle > 0.1f) StartShift(gear + 1);
		else if (_roadRPM < changeDownRPM && gear > 1 && _roadRPM * ratios[gear - 2] / ratios[gear - 1] < changeUpRPM * 0.95f) StartShift(gear - 1);
	}
}

float VehicleMovementComponent::StaticLoad(const VehicleWheelState& _wheel, const float& _weight) const
{
	// The weight on each axle comes from where the center of mass is between them.
	const FVector2 _local = LocalForward();
	const float _front = frontWheelPosition.Dot(_local), _rear = rearWheelPosition.Dot(_local), _center = centerOfMassLocal.Dot(_local);
	const float _frontShare = std::abs(_front - _rear) > 1e-3f ? std::clamp((_center - _rear) / (_front - _rear), 0.05f, 0.95f) : 0.5f;
	const float _axle = _wheel.front ? _frontShare : 1.f - _frontShare;
	return _weight * _axle * (IsSideView() ? 1.f : 0.5f);
}

bool VehicleMovementComponent::CastSuspension(VehicleWheelState& _wheel, const b2Transform& _transform, const b2Vec2& _up, float& _travel, RaycastHitInfo& _hit) const
{
	// From the highest the wheel can go, down to the lowest: the ground stops the wheel somewhere on the way. The sweep starts one
	// radius higher (inside the chassis, which it ignores): box2d misses what a cast starts in, and a wheel pushed past its bump
	// stop is still measured (_travel under 0).
	const float _length = std::max(suspensionMaxRaise + suspensionMaxDrop, 0.f);
	const FVector2 _up2 = Vec(_up);
	const FVector2 _top = ToPixels(b2TransformPoint(_transform, ToMeters(_wheel.localPosition))) + _up2 * suspensionMaxRaise;
	const FVector2 _start = _top + _up2 * wheelRadius;
	const b2WorldId _world = GetLevel()->GetWorldPhysics().GetPhysicsWorldID();
	const CollisionChannel _channels = static_cast<CollisionChannel>(static_cast<std::uint64_t>(static_cast<std::uint32_t>(collisionChannels)));
	MovementInternal::SweepSetup _setup = MovementInternal::MakeSetup(GetOwner(), nullptr, _channels, false, wheelRadius, _start);
	// Only what a wheel can stand on: the face of a wall the car drives into is not ground (the wheel climbed it, the car reared up).
	_setup.query.up = _up2;
	_setup.query.minUpNormal = 0.3f;
	Float _fraction = 1.f;
	if (static_cast<VehicleSweep>(suspensionSweep) == VehicleSweep::Circle && _length > 0.f)
	{
		const float _distance = _length + wheelRadius;
		_hit = MovementInternal::Cast(_world, _setup.filter, _setup.query, _setup.proxies, _start, _up2 * -_distance, _fraction);
		if (_hit.hit)
		{
			_travel = _distance * static_cast<float>(_fraction) - wheelRadius;
			return true;
		}
	}
	// A ray from the same point (Raycast, or the circle started inside something).
	MovementInternal::SweepQuery _query = _setup.query;
	_query.found = false;
	_query.fraction = 1.f;
	_fraction = 1.f;
	_hit = MovementInternal::Cast(_world, _setup.filter, _query, { }, _start, _up2 * -(_length + 2.f * wheelRadius), _fraction);
	if (!_hit.hit) return false;
	_travel = std::min(static_cast<float>(_hit.distance) - 2.f * wheelRadius, _length);
	return true;
}

void VehicleMovementComponent::StepSideView(b2BodyId _body, const float& _dt)
{
	const b2Transform _transform = b2Body_GetTransform(_body);
	const b2Vec2 _up = b2RotateVector(_transform.q, { 0.f, -1.f });
	const b2Vec2 _forward = b2RotateVector(_transform.q, Vec(LocalForward()));
	const b2Vec2 _gravity = b2World_GetGravity(GetLevel()->GetWorldPhysics().GetPhysicsWorldID());
	const float _g = std::max(std::sqrt(Dot(_gravity, _gravity)), 0.1f);
	stepGravity = Vec(_gravity) * b2Body_GetGravityScale(_body);
	const float _weight = b2Body_GetMass(_body) * _g;
	const float _omega = 2.f * PI_F * std::max(suspensionFrequency, 0.1f);

	// 1) Suspensions: where each wheel touches, and the spring + damper pushing the chassis up.
	RaycastHitInfo _hits[2];
	int _grounded = 0;
	for (size_t _i = 0; _i < wheels.size(); ++_i)
	{
		VehicleWheelState& _wheel = wheels[_i];
		float _travel = suspensionMaxRaise + suspensionMaxDrop;
		_wheel.grounded = CastSuspension(_wheel, _transform, _up, _travel, _hits[_i]);
		const FVector2 _top = ToPixels(b2TransformPoint(_transform, ToMeters(_wheel.localPosition))) + Vec(_up) * suspensionMaxRaise;
		const float _overCompression = std::max(-_travel, 0.f);	// pixels past the bump stop
		_wheel.center = _top - Vec(_up) * std::max(_travel, 0.f);
		_wheel.compression = suspensionMaxRaise + suspensionMaxDrop - std::max(_travel, 0.f);
		_wheel.normalLoad = 0.f;
		_wheel.hitActor = _wheel.grounded ? _hits[_i].actor : nullptr;
		if (!_wheel.grounded) continue;
		++_grounded;
		_wheel.contactPoint = _hits[_i].point;
		_wheel.contactNormal = _hits[_i].normal;

		// Placed where the editor shows it, the spring carries exactly the weight of its corner (preload): the car rests there.
		const float _staticLoad = StaticLoad(_wheel, _weight);
		const float _cornerMass = _staticLoad / _g;
		const float _stiffness = _cornerMass * _omega * _omega;
		const float _damping = 2.f * std::clamp(suspensionDampingRatio, 0.f, 4.f) * _cornerMass * _omega;
		const b2Vec2 _center = ToMeters(_wheel.center);
		const b2Vec2 _relative = b2Sub(b2Body_GetWorldPointVelocity(_body, _center), GroundVelocity(_hits[_i], ToMeters(_wheel.contactPoint)));
		// How fast the suspension shortens, from the chassis' speed: toward the ground along its normal (a tilted car moving
		// forward on a flat road does not compress: measured along the suspension alone, it looked like a wheel leaving the ground
		// and the damper cut the force). On an edge (a curb, the normal far from the suspension), along the suspension: the
		// forward speed against the face of a curb would read as a huge compression and throw the car. Measuring the change of
		// compression between steps did that too, and capping the damper left the rebound undamped (bumps flipped the car).
		b2Vec2 _normal = Vec(_wheel.contactNormal);
		if (Dot(_up, _normal) < 0.7f) _normal = _up;
		const float _compressionSpeed = -Dot(_relative, _normal) / std::max(Dot(_up, _normal), 0.7f);
		const float _damperForce = _damping * _compressionSpeed;
		const float _offset = (_wheel.compression - suspensionMaxDrop) / PX_TO_M;
		// Past the bump stop the suspension is 5 times stiffer (the chassis does not sink into the ground; more is unstable at 60 Hz).
		const float _bumpStop = 5.f * _stiffness * _overCompression / PX_TO_M;
		const float _force = std::max(_staticLoad + _stiffness * _offset + _bumpStop + _damperForce, 0.f);
		_wheel.normalLoad = _force;
		const b2Vec2 _push = { _up.x * _force, _up.y * _force };
		b2Body_ApplyForce(_body, _push, _center, true);
		PushGround(_hits[_i], _push, ToMeters(_wheel.contactPoint));
	}

	// 2) Tires along the ground.
	for (size_t _i = 0; _i < wheels.size(); ++_i)
	{
		VehicleWheelState& _wheel = wheels[_i];
		// Along the ground; on an edge (a curb corner, the normal far from the suspension) along the car: pushing along a 45°
		// corner lifted the rear and pitched the car over bumps.
		const bool _floorLike = _wheel.contactNormal.Dot(Vec(_up)) >= 0.7f;
		b2Vec2 _tangent = _floorLike ? b2Vec2{ -_wheel.contactNormal.y, _wheel.contactNormal.x } : _forward;
		if (Dot(_tangent, _forward) < 0.f) _tangent = { -_tangent.x, -_tangent.y };
		const b2Vec2 _point = _wheel.grounded ? ToMeters(_wheel.contactPoint) : ToMeters(_wheel.center);
		const b2Vec2 _groundSpeed = _wheel.grounded ? GroundVelocity(_hits[_i], _point) : b2Vec2{ 0.f, 0.f };
		SolveTire(_body, _wheel, _point, _wheel.grounded ? _tangent : _forward, { 0.f, 0.f }, _groundSpeed, _wheel.normalLoad, _wheel.front ? frontGrip : rearGrip, 0.f,
			std::max(_grounded, 1), _dt, false);
		if (_wheel.grounded && _wheel.tireForce.LengthSquared() > 0.f) PushGround(_hits[_i], Vec(_wheel.tireForce), _point);
	}

	// 3) In the air: leaning with the keys (throttle = nose up). On the ground: downforce.
	const b2Vec2 _velocity = b2Body_GetLinearVelocity(_body);
	if (_grounded == 0)
	{
		const float _noseUp = Cross(_forward, _up);	// the sign of a rotation lifting the front
		float _spin = b2Body_GetAngularVelocity(_body) + _noseUp * leanInput * airControl * PI_F / 180.f * _dt;
		const float _maxSpin = maxAirAngularSpeed * PI_F / 180.f;
		if (leanInput != 0.f) _spin = std::clamp(_spin, -_maxSpin, _maxSpin);
		b2Body_SetAngularVelocity(_body, _spin);
	}
	else if (downforceCoefficient > 0.f)
	{
		const float _down = downforceCoefficient * Dot(_velocity, _velocity);
		b2Body_ApplyForceToCenter(_body, { -_up.x * _down, -_up.y * _down }, true);
	}

	// Airborne / landed (a short hop over a bump is not "airborne").
	if (_grounded == 0)
	{
		const bool _wasShort = airTime < 0.12f;
		airTime += _dt;
		if (_wasShort && airTime >= 0.12f) { airborneEvent = true; wasAirborne = true; }
	}
	else
	{
		if (wasAirborne && _grounded == static_cast<int>(wheels.size()))
		{
			landingSpeed = std::abs(Dot(_velocity, _up)) * PX_TO_M;
			landEvent = true;
			wasAirborne = false;
		}
		if (_grounded == static_cast<int>(wheels.size()) || !wasAirborne) airTime = 0.f;
	}
}

void VehicleMovementComponent::StepTopDown(b2BodyId _body, const float& _dt)
{
	stepGravity = FVector2();	// seen from above, nothing pulls the car along the ground
	const b2Transform _transform = b2Body_GetTransform(_body);
	const b2Vec2 _forward = b2RotateVector(_transform.q, Vec(LocalForward()));
	const b2Vec2 _right = { -_forward.y, _forward.x };
	const float _mass = b2Body_GetMass(_body);
	const float _weight = _mass * std::max(topDownGravity, 1.f) / PX_TO_M;
	const b2Vec2 _velocity = b2Body_GetLinearVelocity(_body);

	// Weight transfer: braking loads the front, turning loads the outside wheels (filtered: no jitter).
	const b2Vec2 _acceleration = { (_velocity.x - lastVelocity.x) / _dt, (_velocity.y - lastVelocity.y) / _dt };
	lastVelocity = Vec(_velocity);
	const float _blend = std::min(1.f, _dt * 8.f);
	longitudinalAccel += (Dot(_acceleration, _forward) - longitudinalAccel) * _blend;
	lateralAccel += (Dot(_acceleration, _right) - lateralAccel) * _blend;
	const FVector2 _local = LocalForward();
	const float _wheelBase = std::max(std::abs((frontWheelPosition - rearWheelPosition).Dot(_local)) / PX_TO_M, 0.1f);
	const float _track = std::max(2.f * std::abs(frontWheelPosition.Dot(FVector2(-_local.y, _local.x))) / PX_TO_M, 0.1f);
	const float _height = std::max(centerOfMassHeight, 0.f) / PX_TO_M;
	const float _longTransfer = _mass * longitudinalAccel * _height / _wheelBase * 0.5f;
	const float _latTransfer = _mass * lateralAccel * _height / _track * 0.5f;
	const float _downforce = downforceCoefficient * Dot(_velocity, _velocity) / static_cast<float>(wheels.size());

	for (VehicleWheelState& _wheel : wheels)
	{
		float _load = StaticLoad(_wheel, _weight) + _downforce;
		_load += _wheel.front ? -_longTransfer : _longTransfer;
		_load += _wheel.left ? _latTransfer : -_latTransfer;	// accelerating toward the right = turning right: the left side is outside
		_wheel.normalLoad = std::max(_load, 0.f);
		_wheel.grounded = true;
		_wheel.hitActor = nullptr;

		const float _c = std::cos(_wheel.steerAngle), _s = std::sin(_wheel.steerAngle);
		const b2Vec2 _heading = { _forward.x * _c + _right.x * _s, _forward.y * _c + _right.y * _s };
		const b2Vec2 _side = { -_heading.y, _heading.x };
		const b2Vec2 _point = b2TransformPoint(_transform, ToMeters(_wheel.localPosition));
		_wheel.center = _wheel.contactPoint = ToPixels(_point);
		const float _lateralGrip = (!_wheel.front && appliedHandbrake > 0.f) ? std::clamp(handbrakeGrip, 0.f, 1.f) : 1.f;
		SolveTire(_body, _wheel, _point, _heading, _side, { 0.f, 0.f }, _wheel.normalLoad, _wheel.front ? frontGrip : rearGrip, _lateralGrip,
			static_cast<int>(wheels.size()), _dt, true);
	}
}

void VehicleMovementComponent::SolveTire(b2BodyId _body, VehicleWheelState& _wheel, const b2Vec2& _point, const b2Vec2& _heading, const b2Vec2& _side,
	const b2Vec2& _groundVelocity, const float& _load, const float& _grip, const float& _lateralGrip, const int& _grounded, const float& _dt, const bool _lateral)
{
	const float _radius = std::max(wheelRadius / PX_TO_M, 0.01f);
	const float _inertia = std::max(0.5f * wheelMass * _radius * _radius, 1e-3f);
	const float _friction = std::max(_grip, 0.f) * _load;		// newtons the tire can give
	const bool _onGround = _wheel.grounded && _load > 0.f;

	// Torques on the wheel: engine, brakes, handbrake (rear), rolling resistance.
	float _drive = _wheel.driveTorque;
	// Traction control and ABS never ask more than the tire holds (90 %: at the limit it would slide). A wheel that slid anyway
	// (it landed locked, the load changed) is released: sliding, the tire holds less than that and the wheel would stay locked.
	const float _slideGrip = std::clamp(slidingFriction, 0.f, 1.f);
	if (tractionControl && _onGround)
	{
		const float _cap = (_wheel.sliding ? 0.5f * _slideGrip : 0.9f) * _friction * _radius;
		_drive = std::clamp(_drive, -_cap, _cap);
	}
	const float _bias = std::clamp(frontBrakeBias, 0.f, 1.f);
	float _brake = appliedBrake * brakeTorque * 2.f * (_wheel.front ? _bias : 1.f - _bias);
	if (absEnabled && _onGround) _brake = std::min(_brake, (_wheel.sliding ? 0.5f * _slideGrip : 0.9f) * _friction * _radius);
	if (!_wheel.front) _brake += appliedHandbrake * handbrakeTorque;
	_brake += rollingResistance * _load * _radius;

	// The engine turns the wheel at once; the brakes are a friction that can HOLD it (solved with the tire below: a braked wheel
	// still grips the ground, it does not just stop spinning).
	_wheel.angularVelocity += _drive / _inertia * _dt;
	const float _brakeImpulse = _brake * _dt;
	const auto _applyBrake = [&](const float _omega)	// slows the wheel down to 0, never past it
	{
		const float _stop = _brakeImpulse / _inertia;
		return std::abs(_omega) <= _stop ? 0.f : _omega - (_omega > 0.f ? _stop : -_stop);
	};

	_wheel.tireForce = FVector2();
	_wheel.sliding = false;
	if (!_onGround)
	{
		_wheel.longitudinalSlip = _wheel.lateralSlip = 0.f;
		_wheel.angularVelocity = std::clamp(_applyBrake(_wheel.angularVelocity), -maxRPM * RPM_TO_RAD, maxRPM * RPM_TO_RAD);
		_wheel.spinAngle = std::remainder(_wheel.spinAngle + _wheel.angularVelocity * _dt, 2.f * PI_F);
		return;
	}

	// The speed against the ground. Top-down: at the contact (the car's yaw turns each wheel differently). Side view: of the
	// chassis itself: the pitch is held by the suspensions, and correcting it through the tires (that push with the mass only)
	// made a parked car creep on a slope.
	const b2Vec2 _velocity = b2Sub(_lateral ? b2Body_GetWorldPointVelocity(_body, _point) : b2Body_GetLinearVelocity(_body), _groundVelocity);
	const float _longSpeed = Dot(_velocity, _heading);
	const float _latSpeed = Dot(_velocity, _side);
	const float _slip = _wheel.angularVelocity * _radius - _longSpeed;
	_wheel.longitudinalSlip = _slip;
	_wheel.lateralSlip = _latSpeed;

	// Inverse effective mass of the chassis at the contact, shared between the wheels on the ground (they all push in the same
	// step). Along the car: the mass only. The pitch the tires would cause is held by the suspensions (side view) and the yaw of
	// the left and right wheels cancels (top-down): counting it made each tire push half as hard (a braked car crept down slopes).
	// Sideways (top-down): the yaw counts, the front and rear axles turn the car.
	const b2Vec2 _arm = b2Sub(_point, b2Body_GetWorldCenterOfMass(_body));
	const float _invMass = 1.f / std::max(b2Body_GetMass(_body), 1e-3f);
	const float _invInertia = 1.f / std::max(b2Body_GetRotationalInertia(_body), 1e-3f);
	const auto _bodyK = [&](const b2Vec2& _direction) { const float _r = Cross(_arm, _direction); return (_invMass + _r * _r * _invInertia) * static_cast<float>(_grounded); };

	// The tire rolls without slipping (up to its grip) and the brake holds the wheel (up to its torque), solved exactly. Iterating
	// the two (Gauss-Seidel) converged far too slowly: a wheel is ~1000 times lighter than the car.
	const float _limit = _friction * _dt;
	const float _kLong = _invMass * static_cast<float>(_grounded);
	const float _kWheel = _radius * _radius / _inertia;
	const float _omega = _wheel.angularVelocity;
	// The speed the contact will have after this step's gravity: a car held on a slope does not creep down.
	const float _speed = _longSpeed + (stepGravity.x * _heading.x + stepGravity.y * _heading.y) * _dt;
	float _longImpulse = 0.f;
	// 1) The brakes can keep the wheel still: the tire grips like a block (stops the contact).
	const float _lockImpulse = -_speed / _kLong;
	if (std::abs(_lockImpulse * _radius - _omega * _inertia) <= _brakeImpulse)
		_longImpulse = _lockImpulse;
	else
	{
		// 2) The wheel turns: the brakes slip at their full torque against its rotation.
		const float _free = (_omega * _radius - _speed) / (_kLong + _kWheel);
		const float _turning = _omega - _free * _radius / _inertia;
		const float _brakeSide = _turning > 0.f ? -_brakeImpulse : _brakeImpulse;
		_longImpulse = (_omega * _radius + _brakeSide * _radius / _inertia - _speed) / (_kLong + _kWheel);
	}
	// Over the static grip the tire slides (burnout, locked wheel) and keeps slidingFriction of it.
	bool _sliding = _limit > 0.f && std::abs(_longImpulse) > _limit;
	if (_sliding) _longImpulse = (_longImpulse > 0.f ? _limit : -_limit) * std::clamp(slidingFriction, 0.f, 1.f);
	float _latImpulse = _lateral ? -_latSpeed / _bodyK(_side) : 0.f;

	// Sideways grip drops once the slip angle passes the peak (and with the handbrake on the rear).
	if (_lateral)
	{
		const float _slipAngle = std::atan2(std::abs(_latSpeed), std::max(std::abs(_longSpeed), 1.f));
		const float _peak = std::max(peakSlipAngle, 0.5f) * PI_F / 180.f;
		const float _past = std::clamp((_slipAngle - _peak) / (2.f * _peak), 0.f, 1.f);
		const float _maxLateral = _limit * _lateralGrip * (1.f + (slidingFriction - 1.f) * _past);
		if (std::abs(_latImpulse) > _maxLateral)
		{
			_latImpulse = std::clamp(_latImpulse, -_maxLateral, _maxLateral);
			_sliding = true;
		}
	}
	// Friction circle: grip is shared between pushing and turning. Over it, the tire slides and keeps less grip.
	const float _total = std::sqrt(_longImpulse * _longImpulse + _latImpulse * _latImpulse);
	if (_total > _limit && _total > 1e-6f)
	{
		const float _scale = _limit * std::clamp(slidingFriction, 0.f, 1.f) / _total;
		_longImpulse *= _scale;
		_latImpulse *= _scale;
		_sliding = true;
	}
	_wheel.sliding = _sliding;

	// The tire pushes the chassis; the ground pushes the wheel back, then the brakes slow it.
	_wheel.angularVelocity = _applyBrake(_wheel.angularVelocity - _longImpulse * _radius / _inertia);
	const b2Vec2 _force = { (_heading.x * _longImpulse + _side.x * _latImpulse) / _dt, (_heading.y * _longImpulse + _side.y * _latImpulse) / _dt };
	b2Body_ApplyForce(_body, _force, _point, true);
	_wheel.tireForce = Vec(_force);
	_wheel.spinAngle = std::remainder(_wheel.spinAngle + _wheel.angularVelocity * _dt, 2.f * PI_F);
}
