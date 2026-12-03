#include "ForceFieldComponent.h"
#include "PhysicsComponent.h"
#include "GameFramework/Level.h"
#include "Utilities/Debug/Debug.h"
#include "box2d/box2d.h"

namespace
{
	bool CollectBody(b2ShapeId _shape, void* _context)
	{
		auto& _bodies = *static_cast<std::vector<uint64_t>*>(_context);
		const b2BodyId _body = b2Shape_GetBody(_shape);
		const uint64_t _id = b2StoreBodyId(_body);
		if (b2Body_GetType(_body) == b2_dynamicBody && !b2Shape_IsSensor(_shape) && std::find(_bodies.begin(), _bodies.end(), _id) == _bodies.end())
			_bodies.push_back(_id);
		return true;
	}

	b2Vec2 ToB2(const Krampus::FVector2& _v) { return b2Vec2(_v.x, _v.y); }
}

Krampus::ForceFieldComponent::ForceFieldComponent(Actor* _owner)
	: Component(_owner)
{
	name = NAME_OF(ForceFieldComponent);
}

void Krampus::ForceFieldComponent::BeginPlay()
{
	Component::BeginPlay();
	stepHandle = GetLevel()->GetWorldPhysics().onPreStep.AddListener(this, &ForceFieldComponent::OnPhysicsStep);
}

void Krampus::ForceFieldComponent::Deconstruct()
{
	Component::Deconstruct();
	stepHandle.Disconnect();
}

bool Krampus::ForceFieldComponent::Contains(const FVector2& _point) const
{
	const FVector2 _d = _point - GetPosition();
	if (zone == Zone::Circle) return _d.x * _d.x + _d.y * _d.y <= radius * radius;
	return std::abs(_d.x) <= size.x * 0.5f && std::abs(_d.y) <= size.y * 0.5f;
}

void Krampus::ForceFieldComponent::OnPhysicsStep(const float&)
{
	if (!IsActive()) return;
	const FVector2 _half = zone == Zone::Circle ? FVector2(radius, radius) : size * 0.5f;
	const FVector2 _lower = (GetPosition() - _half) / PX_TO_M, _upper = (GetPosition() + _half) / PX_TO_M;
	std::vector<uint64_t> _bodies;
	WorldPhysics& _physics = GetLevel()->GetWorldPhysics();
	b2World_OverlapAABB(_physics.GetPhysicsWorldID(), b2AABB{ ToB2(_lower), ToB2(_upper) }, b2DefaultQueryFilter(), &CollectBody, &_bodies);

	const PhysicsComponent* _own = GetOwner()->GetComponent<PhysicsComponent>();
	const uint64_t _ownBody = _own ? b2StoreBodyId(_own->GetBodyId()) : 0;
	const b2Vec2 _gravity = b2World_GetGravity(_physics.GetPhysicsWorldID());
	for (const uint64_t _body : _bodies)
	{
		if (_own && _body == _ownBody) continue;
		if (mode == Mode::Buoyancy) Buoy(_body, FVector2(_gravity.x, _gravity.y));
		else Push(_body);
	}
}

void Krampus::ForceFieldComponent::Push(uint64_t _id) const
{
	const b2BodyId _body = b2LoadBodyId(_id);
	const b2Vec2 _center = b2Body_GetWorldCenterOfMass(_body);
	const FVector2 _centerPx = FVector2(_center.x, _center.y) * PX_TO_M;
	if (!Contains(_centerPx)) return;	// the zone holds the body's center, not only a corner of it

	FVector2 _dir;
	float _scale = 1.f;
	if (mode == Mode::Directional)
	{
		const float _radians = static_cast<float>(GetRotation().ToRadians()) + direction * 3.14159265f / 180.f;
		_dir = FVector2(std::cos(_radians), std::sin(_radians));
	}
	else
	{
		const FVector2 _d = _centerPx - GetPosition();
		const float _length = std::sqrt(_d.x * _d.x + _d.y * _d.y);
		if (_length < 0.5f) return;	// on the center: no way out
		_dir = _d / _length;
		const float _edge = zone == Zone::Circle ? radius : std::sqrt(size.x * size.x + size.y * size.y) * 0.5f;
		if (falloff && _edge > 0.f) _scale = std::max(0.f, 1.f - _length / _edge);
	}

	const float _mass = b2Body_GetMass(_body);
	const float _amount = (ignoreMass ? _mass * strength / PX_TO_M : strength / (PX_TO_M * PX_TO_M)) * _scale;	// newtons
	const b2Vec2 _velocity = b2Body_GetLinearVelocity(_body);
	const b2Vec2 _force(_dir.x * _amount - linearDrag * _mass * _velocity.x, _dir.y * _amount - linearDrag * _mass * _velocity.y);
	b2Body_ApplyForceToCenter(_body, _force, true);
	if (angularDrag > 0.f) b2Body_ApplyTorque(_body, -angularDrag * b2Body_GetRotationalInertia(_body) * b2Body_GetAngularVelocity(_body), true);
}

void Krampus::ForceFieldComponent::Buoy(uint64_t _id, const FVector2& _gravity) const
{
	// shortcut: the surface is the zone's top and the depth is measured on each shape's bounding box, as if gravity pointed down
	// the screen and the shapes were upright; a tilted crate floats a little off. Upgrade: clip the polygons by the surface.
	const b2BodyId _body = b2LoadBodyId(_id);
	const float _surface = (GetPosition().y - (zone == Zone::Circle ? radius : size.y * 0.5f)) / PX_TO_M;
	const float _bottom = (GetPosition().y + (zone == Zone::Circle ? radius : size.y * 0.5f)) / PX_TO_M;
	const float _g = std::sqrt(_gravity.x * _gravity.x + _gravity.y * _gravity.y);
	const FVector2 _up = _g > 0.f ? FVector2() - _gravity / _g : FVector2(0.f, -1.f);

	b2ShapeId _shapes[16];
	const int _count = b2Body_GetShapes(_body, _shapes, 16);
	float _totalArea = 0.f, _underArea = 0.f;
	for (int _i = 0; _i < _count; ++_i)
	{
		const float _density = b2Shape_GetDensity(_shapes[_i]);
		if (b2Shape_IsSensor(_shapes[_i]) || _density <= 0.f) continue;
		const float _area = b2Shape_GetMassData(_shapes[_i]).mass / _density;
		const b2AABB _box = b2Shape_GetAABB(_shapes[_i]);
		_totalArea += _area;
		const float _top = std::max(_box.lowerBound.y, _surface), _low = std::min(_box.upperBound.y, _bottom);
		const float _height = _box.upperBound.y - _box.lowerBound.y;
		if (_low <= _top || _height <= 0.f) continue;
		const float _submerged = _area * (_low - _top) / _height;
		_underArea += _submerged;
		const float _lift = fluidDensity * _submerged * _g;	// Archimedes: the weight of the fluid pushed away
		const b2Vec2 _point(0.5f * (_box.lowerBound.x + _box.upperBound.x), 0.5f * (_top + _low));	// center of the part under
		b2Body_ApplyForce(_body, b2Vec2(_up.x * _lift, _up.y * _lift), _point, true);
	}
	if (_totalArea <= 0.f || _underArea <= 0.f) return;

	const float _depth = _underArea / _totalArea;
	const float _mass = b2Body_GetMass(_body);
	const b2Vec2 _velocity = b2Body_GetLinearVelocity(_body);
	const FVector2 _flow = flow / PX_TO_M;
	b2Body_ApplyForceToCenter(_body, b2Vec2(-fluidDrag * _mass * _depth * (_velocity.x - _flow.x), -fluidDrag * _mass * _depth * (_velocity.y - _flow.y)), true);
	b2Body_ApplyTorque(_body, -fluidAngularDrag * _depth * b2Body_GetRotationalInertia(_body) * b2Body_GetAngularVelocity(_body), true);
}

void Krampus::ForceFieldComponent::DrawDebug()
{
#ifdef DEBUG
	const Color _color = mode == Mode::Buoyancy ? Color::Blue() : (mode == Mode::Radial ? Color::Magenta() : Color::Cyan());
	if (zone == Zone::Circle) Debug::DrawDebugCircle(GetLevel(), GetPosition(), radius, 32, _color);
	else Debug::DrawDebugRect(GetLevel(), GetPosition(), size, Angle(), _color);
	if (mode == Mode::Directional)
	{
		const float _radians = static_cast<float>(GetRotation().ToRadians()) + direction * 3.14159265f / 180.f;
		Debug::DrawDebugLine(GetLevel(), GetPosition(), FVector2(std::cos(_radians), std::sin(_radians)), 60.f, 2.5f, _color);
	}
#endif
}
