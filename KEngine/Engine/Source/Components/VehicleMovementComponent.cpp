#include "VehicleMovementComponent.h"
#include "Actors/Actor.h"
#include "Actors/EmptyActor.h"
#include "Components/AnimationComponentSM.h"
#include "Components/NetworkSyncComponent.h"
#include "Components/PhysicsComponent.h"
#include "Components/SpriteComponent.h"
#include "Core/Engine.h"
#include "GameFramework/Level.h"
#include "Managers/InputManager.h"
#include "Managers/WorldPhysics.h"
#include "Reflection/Reflection.h"
#include "Utilities/Debug/Debug.h"
#include <cmath>

using namespace Krampus;

namespace
{
	constexpr float PI_F = 3.14159265f;

	// "a;b;c" -> numbers (anything that is not a number is skipped).
	std::vector<float> ParseList(const std::string& _text, const char _separator)
	{
		std::vector<float> _values;
		size_t _start = 0;
		while (_start <= _text.size())
		{
			const size_t _end = std::min(_text.find(_separator, _start), _text.size());
			const std::string _part = _text.substr(_start, _end - _start);
			char* _stop = nullptr;
			const float _value = std::strtof(_part.c_str(), &_stop);
			if (_stop != _part.c_str()) _values.push_back(_value);
			_start = _end + 1;
		}
		return _values;
	}
}

VehicleMovementComponent::VehicleMovementComponent(Actor* _owner)
	: Component(_owner)
{
	name = NAME_OF(VehicleMovementComponent);
}

void VehicleMovementComponent::BeginPlay()
{
	Component::BeginPlay();
	StartVehicle();
}

void VehicleMovementComponent::Deconstruct()
{
	stepHandle.Disconnect();
	resolveHandle.Disconnect();
	// The wheel sprites made at Play go with the car.
	Actor** _slots[4] = { &frontLeftWheel, &frontRightWheel, &rearLeftWheel, &rearRightWheel };
	for (int _i = 0; _i < 4; ++_i)
		if (spawnedVisual[_i] && *_slots[_i] && !(*_slots[_i])->IsPendingDestroy())
		{
			(*_slots[_i])->Destroy();
			*_slots[_i] = nullptr;
		}
	Component::Deconstruct();
}

void VehicleMovementComponent::StartVehicle()
{
	if (started) return;
	started = true;
	ParseSettings();
	BuildWheels();
	gear = targetGear = 1;
	shiftTimer = 0.f;
	engineRPM = idleRPM;

	PhysicsComponent* _chassis = Chassis();
	if (!_chassis)
		LOG_WARNING("VehicleMovementComponent: \"" + GetOwner()->GetName() + "\" has no PhysicsComponent: add a dynamic one (the chassis)");
	else
	{
		if (_chassis->GetBodyType() != 2)
		{
			_chassis->SetDynamic();
			LOG(VerbosityType::Log, "VehicleMovementComponent: the body of \"" + GetOwner()->GetName() + "\" is made dynamic (the vehicle pushes it)");
		}
		const b2BodyId _body = _chassis->GetBodyId();
		if (b2Body_IsValid(_body))
		{
			b2Body_SetFixedRotation(_body, false);
			b2Body_SetGravityScale(_body, IsSideView() ? 1.f : 0.f);	// seen from above, nothing falls
			b2Body_SetLinearDamping(_body, 0.f);
			b2Body_SetAngularDamping(_body, IsSideView() ? 0.05f : 0.5f);
			ApplyMass(_body);
		}
	}

	WorldPhysics& _physics = GetLevel()->GetWorldPhysics();
	stepHandle = _physics.onPreStep.AddListener(this, &VehicleMovementComponent::OnPhysicsStep);
	// After the PhysicsComponent moved the actor: the wheels follow the chassis of this frame.
	resolveHandle = _physics.onResolveCollision.AddListener(this, &VehicleMovementComponent::UpdateVisuals, { .priority = EventPriority::Low });
	visualsPending = !wheelTexture.empty();
}

void VehicleMovementComponent::ParseSettings()
{
	if (parsedRatios != gearRatios || ratios.empty())
	{
		parsedRatios = gearRatios;
		ratios.clear();
		for (const float _ratio : ParseList(gearRatios, ';'))
			if (_ratio > 0.f) ratios.push_back(_ratio);
		if (ratios.empty()) ratios.push_back(1.f);
		gear = std::min(gear, static_cast<int>(ratios.size()));
		targetGear = std::min(targetGear, static_cast<int>(ratios.size()));
	}
	if (parsedCurve != torqueCurve || curve.empty())
	{
		parsedCurve = torqueCurve;
		curve.clear();
		size_t _start = 0;
		while (_start <= torqueCurve.size())
		{
			const size_t _end = std::min(torqueCurve.find(';', _start), torqueCurve.size());
			const std::vector<float> _point = ParseList(torqueCurve.substr(_start, _end - _start), ':');
			if (_point.size() == 2) curve.emplace_back(std::clamp(_point[0], 0.f, 1.f), std::max(_point[1], 0.f));
			_start = _end + 1;
		}
		std::sort(curve.begin(), curve.end());
		if (curve.empty()) curve = { { 0.f, 1.f }, { 1.f, 1.f } };
	}
}

void VehicleMovementComponent::BuildWheels()
{
	const std::vector<VehicleWheelState> _old = wheels;
	wheels.clear();
	builtType = vehicleType;
	builtDrive = driveType;
	builtForward = forwardDirection;
	builtFront = frontWheelPosition;
	builtRear = rearWheelPosition;
	if (PhysicsComponent* _chassis = Chassis(); _chassis && b2Body_IsValid(_chassis->GetBodyId()))
		b2Body_SetGravityScale(_chassis->GetBodyId(), IsSideView() ? 1.f : 0.f);	// seen from above, nothing falls
	const VehicleDrive _drive = static_cast<VehicleDrive>(driveType);
	const auto _add = [&](const FVector2& _position, const bool _front, const bool _left)
	{
		VehicleWheelState _wheel;
		_wheel.localPosition = _position;
		_wheel.front = _front;
		_wheel.left = _left;
		_wheel.driven = _drive == VehicleDrive::AllWheelDrive || (_front == (_drive == VehicleDrive::FrontWheelDrive));
		wheels.push_back(_wheel);
	};
	if (IsSideView())
	{
		_add(frontWheelPosition, true, true);
		_add(rearWheelPosition, false, true);
	}
	else
	{
		// The wheel given is the right one; the left one is its mirror across the car's length.
		const FVector2 _forward = LocalForward();
		const auto _mirror = [&_forward](const FVector2& _p) { return _forward * (2.f * _p.Dot(_forward)) - _p; };
		const bool _givenIsRight = FVector2(-_forward.y, _forward.x).Dot(frontWheelPosition) >= 0.f;
		const FVector2 _frontRight = _givenIsRight ? frontWheelPosition : _mirror(frontWheelPosition);
		const FVector2 _rearRight = FVector2(-_forward.y, _forward.x).Dot(rearWheelPosition) >= 0.f ? rearWheelPosition : _mirror(rearWheelPosition);
		_add(_mirror(_frontRight), true, true);
		_add(_frontRight, true, false);
		_add(_mirror(_rearRight), false, true);
		_add(_rearRight, false, false);
	}
	// A rebuild while playing (a property changed) keeps how the wheels were turning.
	for (size_t _i = 0; _i < wheels.size() && _i < _old.size(); ++_i)
	{
		wheels[_i].angularVelocity = _old[_i].angularVelocity;
		wheels[_i].spinAngle = _old[_i].spinAngle;
	}
}

bool VehicleMovementComponent::IsRemote()
{
	NetworkSyncComponent* _sync = GetOwner()->GetComponent<NetworkSyncComponent>();
	return _sync && !_sync->IsLocalOwner();
}

PhysicsComponent* VehicleMovementComponent::Chassis() const
{
	return GetOwner()->GetComponent<PhysicsComponent>();
}

FVector2 VehicleMovementComponent::LocalForward() const
{
	switch (static_cast<VehicleForward>(forwardDirection))
	{
	case VehicleForward::Left:	return FVector2(-1.f, 0.f);
	case VehicleForward::Up:	return IsSideView() ? FVector2(1.f, 0.f) : FVector2(0.f, -1.f);	// side view: only right / left make sense
	case VehicleForward::Down:	return IsSideView() ? FVector2(1.f, 0.f) : FVector2(0.f, 1.f);
	default:					return FVector2(1.f, 0.f);
	}
}

FVector2 VehicleMovementComponent::GetForwardVector() const
{
	const FVector2 _local = LocalForward();
	const float _angle = static_cast<float>(GetOwner()->GetRotation().ToRadians());
	const float _c = std::cos(_angle), _s = std::sin(_angle);
	return FVector2(_local.x * _c - _local.y * _s, _local.x * _s + _local.y * _c);
}

// ---- Input
void VehicleMovementComponent::ReadDefaultInput()
{
	Engine* _world = GetWorld();
	const bool _focus = _world->GetWindowRef().HasFocus();	// the keyboard of the whole computer is polled
	InputManager& _in = *_world->GetInputManager();
	const auto _held = [_focus](const InputManager::Input& _input) { return _focus && _input.IsPressed(); };

	const bool _side = IsSideView();
	float _throttle = (_held(_in.ArrowUp) || _held(_in.Z) || _held(_in.W) || (_side && (_held(_in.ArrowRight) || _held(_in.D)))) ? 1.f : 0.f;
	float _brake = (_held(_in.ArrowDown) || _held(_in.S) || (_side && (_held(_in.ArrowLeft) || _held(_in.Q) || _held(_in.A)))) ? 1.f : 0.f;
	float _steer = 0.f;
	if (!_side)
	{
		if (_held(_in.ArrowLeft) || _held(_in.Q) || _held(_in.A)) _steer -= 1.f;
		if (_held(_in.ArrowRight) || _held(_in.D)) _steer += 1.f;
	}
	bool _handbrake = _held(_in.Space);

	// The first gamepad: triggers on the Z axis (SFML / XInput: RT negative, LT positive), left stick, A = handbrake.
	if (_focus && sf::Joystick::isConnected(0))
	{
		const float _triggers = sf::Joystick::getAxisPosition(0, sf::Joystick::Axis::Z) / 100.f;
		if (_triggers < -0.1f) _throttle = std::max(_throttle, -_triggers);
		if (_triggers > 0.1f) _brake = std::max(_brake, _triggers);
		const float _stick = sf::Joystick::getAxisPosition(0, sf::Joystick::Axis::X) / 100.f;
		if (std::abs(_stick) > 0.2f)
		{
			if (_side) { if (_stick > 0.f) _throttle = std::max(_throttle, _stick); else _brake = std::max(_brake, -_stick); }
			else _steer = std::clamp(_steer + _stick, -1.f, 1.f);
		}
		_handbrake = _handbrake || sf::Joystick::isButtonPressed(0, 0);
	}
	SetThrottleInput(_throttle);
	SetBrakeInput(_brake);
	SetSteeringInput(_steer);
	SetHandbrakeInput(_handbrake);

	// Manual gearbox: Left Shift up, Left Ctrl down (edges).
	const bool _up = _held(_in.LShift), _down = _held(_in.LControl);
	if (!automaticTransmission)
	{
		if (_up && !defaultShiftUp) ShiftUp();
		if (_down && !defaultShiftDown) ShiftDown();
	}
	defaultShiftUp = _up;
	defaultShiftDown = _down;
}

void VehicleMovementComponent::UpdateInput(const Float& _dt)
{
	// The steering wheel turns at a limited rate, faster back to the center.
	const float _target = steeringInput;
	const bool _returning = std::abs(_target) < std::abs(steering) || _target * steering < 0.f;
	const float _rate = (_returning ? steeringReturnRate : steeringRiseRate) * static_cast<float>(_dt);
	steering = _rate > 0.f ? steering + std::clamp(_target - steering, -_rate, _rate) : _target;

	float _throttle = throttleInput, _brake = brakeInput;
	if (parked) { _throttle = 0.f; _brake = 1.f; }

	// Unreal's reverse on the brake: stopped and braking = reverse gear; in reverse the keys swap.
	if (automaticTransmission && brakeToReverse && !parked && !IsShifting())
	{
		if (gear >= 0 && _brake > 0.1f && _throttle < 0.1f && forwardSpeed < 0.5f) SetTargetGear(-1, true);
		else if (gear == -1 && _throttle > 0.1f && forwardSpeed > -0.5f) SetTargetGear(1, true);
		else if (gear == 0) SetTargetGear(1, true);
	}
	if (automaticTransmission && brakeToReverse && gear == -1) std::swap(_throttle, _brake);

	// Stopped without input: the brakes hold the car (no creeping down a slope) until the throttle or the brake is touched.
	if (!autoHoldBrake || _throttle >= 0.05f || _brake >= 0.05f) holding = false;
	else if (std::abs(forwardSpeed) < 1.f) holding = true;
	if (holding) _brake = 1.f;

	appliedThrottle = _throttle;
	appliedBrake = _brake;
	appliedHandbrake = (handbrakeInput || parked) ? 1.f : 0.f;
	leanInput = IsSideView() ? std::clamp(throttleInput - brakeInput, -1.f, 1.f) : 0.f;	// the keys, not the swapped values
}

// ---- Gearbox
void VehicleMovementComponent::ShiftUp()
{
	SetTargetGear(std::min(targetGear + 1, GetGearCount()));
}

void VehicleMovementComponent::ShiftDown()
{
	SetTargetGear(std::max(targetGear - 1, -1));
}

void VehicleMovementComponent::SetTargetGear(const int& _gear, const bool _immediate)
{
	const int _wanted = std::clamp(_gear, -1, std::max(GetGearCount(), 1));
	if (_wanted == gear && !IsShifting()) return;
	if (_immediate || gearChangeTime <= 0.f)
	{
		StartShift(_wanted);
		shiftTimer = 0.f;
		if (gear != _wanted)
		{
			pendingGearFrom = gear;
			pendingGearTo = _wanted;
			gearEvent = true;
		}
		gear = targetGear = _wanted;
		return;
	}
	StartShift(_wanted);
}

void VehicleMovementComponent::StartShift(const int& _gear)
{
	targetGear = _gear;
	shiftTimer = std::max(gearChangeTime, 0.f);
}

float VehicleMovementComponent::CurrentRatio() const
{
	if (gear > 0) return ratios[std::min(gear, GetGearCount()) - 1] * finalDriveRatio;
	if (gear < 0) return -reverseGearRatio * finalDriveRatio;
	return 0.f;
}

float VehicleMovementComponent::TorqueCurve(const float& _rpmFraction) const
{
	if (!engineTorqueCurve.name.empty()) return std::max(0.f, engineTorqueCurve.GetFloatValue(_rpmFraction));
	if (curve.empty()) return 1.f;
	if (_rpmFraction <= curve.front().first) return curve.front().second;
	for (size_t _i = 1; _i < curve.size(); ++_i)
		if (_rpmFraction <= curve[_i].first)
		{
			const float _span = curve[_i].first - curve[_i - 1].first;
			const float _t = _span > 1e-5f ? (_rpmFraction - curve[_i - 1].first) / _span : 1.f;
			return curve[_i - 1].second + (curve[_i].second - curve[_i - 1].second) * _t;
		}
	return curve.back().second;
}

// ---- State
const VehicleWheelState& VehicleMovementComponent::GetWheel(const int _index) const
{
	static const VehicleWheelState NONE;
	if (_index < 0 || _index >= static_cast<int>(wheels.size())) return NONE;
	return wheels[_index];
}

int VehicleMovementComponent::GetWheelsOnGround() const
{
	int _count = 0;
	for (const VehicleWheelState& _wheel : wheels) if (_wheel.grounded) ++_count;
	return _count;
}

bool VehicleMovementComponent::IsDrifting() const
{
	for (const VehicleWheelState& _wheel : wheels)
		if (_wheel.grounded && _wheel.sliding && (IsSideView() || !_wheel.front)) return true;
	return false;
}

// ---- Tick
void VehicleMovementComponent::Tick(const Float& _deltaTime)
{
	Component::Tick(_deltaTime);
	if (GetWorld()->IsLevelPaused()) return;	// edit mode
	StartVehicle();	// a component added while playing gets no BeginPlay
	ParseSettings();
	if (builtType != vehicleType || builtDrive != driveType || builtForward != forwardDirection || builtFront != frontWheelPosition || builtRear != rearWheelPosition)
		BuildWheels();
	if (visualsPending) SpawnWheelVisuals();

	if (!vehicleEnabled || IsRemote() || _deltaTime <= 0.f)
	{
		appliedThrottle = appliedBrake = leanInput = 0.f;
		appliedHandbrake = vehicleEnabled ? 0.f : 1.f;
		return;
	}
	if (useDefaultInput) ReadDefaultInput();
	UpdateInput(_deltaTime);
	FireEvents();
	if (driveAnimation) FeedAnimation();
}

void VehicleMovementComponent::FireEvents()
{
	if (gearEvent)
	{
		gearEvent = false;
		onGearChanged.Broadcast(pendingGearFrom, pendingGearTo);
		onGearChangeCalls.Invoke(GetOwner());
	}
	if (airborneEvent)
	{
		airborneEvent = false;
		onAirborne.Broadcast();
		onAirborneCalls.Invoke(GetOwner());
	}
	if (landEvent)
	{
		landEvent = false;
		onLanded.Broadcast(landingSpeed);
		onLandCalls.Invoke(GetOwner());
	}
}

void VehicleMovementComponent::FeedAnimation()
{
	AnimationComponentSM* _animation = GetOwner()->GetComponent<AnimationComponentSM>();
	if (!_animation) return;
	const auto _set = [_animation](const char* _name, const float _value) { if (_animation->graph.FindParameter(_name)) _animation->SetFloat(_name, _value); };
	_set("Speed", GetSpeedKmh());
	_set("ForwardSpeed", GetForwardSpeed());
	_set("RPM", engineRPM);
	_set("Gear", static_cast<float>(gear));
	_set("Throttle", appliedThrottle);
	_set("Brake", appliedBrake);
	_set("Steering", steering);
	_set("Grounded", IsGrounded() ? 1.f : 0.f);
	_set("Drifting", IsDrifting() ? 1.f : 0.f);
}

