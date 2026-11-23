// VehicleMovementComponent: what is seen. The wheel pictures (actors in the wheel slots, or sprites made from wheelTexture) and
// the debug outline.
#include "VehicleMovementComponent.h"
#include "Actors/Actor.h"
#include "Actors/EmptyActor.h"
#include "Components/PhysicsComponent.h"
#include "Components/SpriteComponent.h"
#include "Core/Engine.h"
#include "GameFramework/Level.h"
#include "Reflection/Reflection.h"
#include "Utilities/Debug/Debug.h"
#include <cmath>

using namespace Krampus;

void VehicleMovementComponent::SpawnWheelVisuals()
{
	visualsPending = false;
	ClassInfo* _spriteClass = ClassRegistry::Find("SpriteComponent");
	const PropertyInfo* _textureProperty = nullptr;
	if (_spriteClass)
		for (const PropertyInfo* _property : _spriteClass->GetProperties())
			if (_property->name == "texture") _textureProperty = _property;

	const SpriteComponent* _body = GetOwner()->GetComponent<SpriteComponent>();
	const int _bodyZ = _body ? _body->GetZOrder() : 100;
	const FVector2 _forward = LocalForward();
	const bool _alongX = std::abs(_forward.x) > 0.5f;
	Actor** _slots[4] = { &frontLeftWheel, &frontRightWheel, &rearLeftWheel, &rearRightWheel };
	for (size_t _i = 0; _i < wheels.size(); ++_i)
	{
		const int _slot = IsSideView() ? (_i == 0 ? 0 : 2) : static_cast<int>(_i);
		if (*_slots[_slot]) continue;
		EmptyActor* _actor = GetLevel()->SpawnActor<EmptyActor>();
		_actor->SetName(GetOwner()->GetName() + "_Wheel" + std::to_string(_i));
		SpriteComponent* _sprite = _actor->AddComponent<SpriteComponent>(RectangleShapeData());
		const float _diameter = wheelRadius * 2.f;
		// Side view: a round wheel. Top-down: a tire seen from above, long along the car.
		_sprite->SetSize(IsSideView() ? FVector2(_diameter, _diameter) : (_alongX ? FVector2(_diameter, wheelRadius) : FVector2(wheelRadius, _diameter)));
		if (_textureProperty && _textureProperty->set) _textureProperty->set(_sprite, PropertyValue(wheelTexture));
		_sprite->SetZOrder(static_cast<uint8_t>(std::clamp(_bodyZ + (IsSideView() ? 1 : -1), 0, 255)));
		*_slots[_slot] = _actor;
		spawnedVisual[_slot] = true;
	}
	UpdateVisuals();
}

// ---- Wheel pictures: placed after the physics moved the chassis (same frame, no lag behind the car).
void VehicleMovementComponent::UpdateVisuals()
{
	Actor** _slots[4] = { &frontLeftWheel, &frontRightWheel, &rearLeftWheel, &rearRightWheel };
	const float _bodyAngle = static_cast<float>(GetOwner()->GetRotation().ToRadians());
	const FVector2 _forward = GetForwardVector();
	const FVector2 _down(-std::sin(_bodyAngle), std::cos(_bodyAngle));	// the car's local (0, 1)
	const float _spinSign = (_forward.x * _down.y - _forward.y * _down.x) >= 0.f ? 1.f : -1.f;
	for (size_t _i = 0; _i < wheels.size(); ++_i)
	{
		const int _slot = IsSideView() ? (_i == 0 ? 0 : 2) : static_cast<int>(_i);
		Actor* _actor = *_slots[_slot];
		if (!_actor || _actor == GetOwner() || _actor->IsPendingDestroy()) continue;
		const VehicleWheelState& _wheel = wheels[_i];
		_actor->SetPosition(_wheel.center);
		_actor->SetRotation(Angle(_bodyAngle + (IsSideView() ? _wheel.spinAngle * _spinSign : _wheel.steerAngle)));
	}
}

// ---- Debug: wheels (green on the ground, orange in the air, red sliding), suspension travel (grey), tire forces (cyan),
// the velocity (white), the center of mass (yellow). In edit mode: the wheels where they are placed.
void VehicleMovementComponent::DrawDebug()
{
#ifdef DEBUG
	Level* _level = GetLevel();
	if (!_level) return;
	Actor* _owner = GetOwner();
	const bool _playing = started && !GetWorld()->IsLevelPaused();
	const float _angle = static_cast<float>(_owner->GetRotation().ToRadians());
	const float _c = std::cos(_angle), _s = std::sin(_angle);
	const FVector2 _origin = _owner->GetPosition();
	const auto _toWorld = [&](const FVector2& _p) { return _origin + FVector2(_p.x * _c - _p.y * _s, _p.x * _s + _p.y * _c); };
	const auto _rotate = [&](const FVector2& _v) { return FVector2(_v.x * _c - _v.y * _s, _v.x * _s + _v.y * _c); };
	const FVector2 _forward = _rotate(LocalForward());
	const FVector2 _up = IsSideView() ? _rotate(FVector2(0.f, -1.f)) : FVector2(-_forward.y, _forward.x) * -1.f;
	const Color _grey(150, 150, 150, 255), _green(80, 230, 90, 255), _orange(255, 150, 40, 255), _red(255, 60, 60, 255), _cyan(80, 220, 255, 255);

	std::vector<VehicleWheelState> _shown = wheels;
	if (!_playing || _shown.empty())
	{
		// Edit mode: the wheels from the properties (wheels is only built at Play).
		_shown.clear();
		const FVector2 _local = LocalForward();
		const auto _mirror = [&_local](const FVector2& _p) { return _local * (2.f * _p.Dot(_local)) - _p; };
		const auto _add = [&](const FVector2& _p, const bool _front) { VehicleWheelState _w; _w.localPosition = _p; _w.front = _front; _w.center = _toWorld(_p); _shown.push_back(_w); };
		_add(frontWheelPosition, true);
		if (!IsSideView()) _add(_mirror(frontWheelPosition), true);
		_add(rearWheelPosition, false);
		if (!IsSideView()) _add(_mirror(rearWheelPosition), false);
	}

	for (const VehicleWheelState& _wheel : _shown)
	{
		const Color _color = !_playing ? _green : (_wheel.sliding ? _red : (_wheel.grounded ? _green : _orange));
		if (IsSideView())
		{
			const FVector2 _rest = _toWorld(_wheel.localPosition);
			Debug::DrawDebugSegment(_level, _rest + _up * suspensionMaxRaise, _rest - _up * suspensionMaxDrop, _grey);
			Debug::DrawDebugCircle(_level, _wheel.center, wheelRadius, 20, _color);
			// A spoke shows the wheel turning.
			const float _spin = _wheel.spinAngle;
			const FVector2 _spoke = _rotate(FVector2(std::cos(_spin), std::sin(_spin)));
			Debug::DrawDebugSegment(_level, _wheel.center, _wheel.center + _spoke * wheelRadius, _color);
		}
		else
		{
			// A tire seen from above: a rectangle along the wheel's heading.
			const float _steer = _wheel.steerAngle;
			const FVector2 _heading = _forward * std::cos(_steer) + FVector2(-_forward.y, _forward.x) * std::sin(_steer);
			const FVector2 _side(-_heading.y, _heading.x);
			const FVector2 _a = _heading * wheelRadius, _b = _side * (wheelRadius * 0.45f);
			const FVector2 _p = _wheel.center;
			Debug::DrawDebugSegment(_level, _p + _a + _b, _p + _a - _b, _color);
			Debug::DrawDebugSegment(_level, _p + _a - _b, _p - _a - _b, _color);
			Debug::DrawDebugSegment(_level, _p - _a - _b, _p - _a + _b, _color);
			Debug::DrawDebugSegment(_level, _p - _a + _b, _p + _a + _b, _color);
		}
		if (_playing && _wheel.grounded && _wheel.tireForce.LengthSquared() > 1.f)
		{
			const float _length = std::min(80.f, _wheel.tireForce.Length() * 0.01f);
			Debug::DrawDebugLine(_level, _wheel.contactPoint, _wheel.tireForce.Normalized(), _length, 2.f, _cyan);
		}
	}

	// Front of the car, center of mass, velocity.
	Debug::DrawDebugLine(_level, _origin, _forward, 40.f, 2.f, Color(255, 230, 60, 255));
	if (PhysicsComponent* _chassis = Chassis(); _chassis && _playing)
	{
		Debug::DrawDebugPoint(_level, _chassis->GetWorldCenterOfMass(), 6.f, Color(255, 230, 60, 255));
		const FVector2 _velocity = _chassis->GetLinearVelocity();
		if (_velocity.LengthSquared() > 1.f)
			Debug::DrawDebugLine(_level, _origin, _velocity.Normalized(), std::min(150.f, _velocity.Length() * 0.1f), 2.f, Color(255, 255, 255, 255));
	}
	else Debug::DrawDebugPoint(_level, _toWorld(centerOfMassOffset), 6.f, Color(255, 230, 60, 255));
#endif
}
