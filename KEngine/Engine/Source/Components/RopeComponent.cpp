#include "RopeComponent.h"
#include "PhysicsComponent.h"
#include "GameFramework/Level.h"
#include "Utilities/Debug/Debug.h"
#include <SFML/Graphics/VertexArray.hpp>

namespace
{
	using Krampus::FVector2;

	// A point given in pixels from an actor's position, in the world (turned and scaled with the actor).
	FVector2 OnActor(const Krampus::Actor& _actor, const FVector2& _local)
	{
		const FVector2 _scale = _actor.GetScale();
		const float _radians = static_cast<float>(_actor.GetRotation().ToRadians());
		const float _c = std::cos(_radians), _s = std::sin(_radians);
		const FVector2 _p(_local.x * _scale.x, _local.y * _scale.y);
		return _actor.GetPosition() + FVector2(_p.x * _c - _p.y * _s, _p.x * _s + _p.y * _c);
	}

	float Distance(const FVector2& _a, const FVector2& _b)
	{
		const FVector2 _d = _b - _a;
		return std::sqrt(_d.x * _d.x + _d.y * _d.y);
	}

	b2Vec2 ToMeters(const FVector2& _pixels) { return b2Vec2(_pixels.x / PX_TO_M, _pixels.y / PX_TO_M); }
	FVector2 ToPixels(const b2Vec2& _meters) { return FVector2(_meters.x, _meters.y) * PX_TO_M; }

	b2BodyId BodyOf(Krampus::Actor* _actor)
	{
		const Krampus::PhysicsComponent* _physics = _actor ? _actor->GetComponent<Krampus::PhysicsComponent>() : nullptr;
		return _physics && b2Body_IsValid(_physics->GetBodyId()) ? _physics->GetBodyId() : b2_nullBodyId;
	}
}

Krampus::RopeComponent::RopeComponent(Actor* _owner)
	: DrawnComponent<Component>(_owner)
{
	name = NAME_OF(RopeComponent);
}

void Krampus::RopeComponent::BeginPlay()
{
	DrawnComponent<Component>::BeginPlay();
	Attach();
}

void Krampus::RopeComponent::Tick(const Float& _deltaTime)
{
	DrawnComponent<Component>::Tick(_deltaTime);
	if (std::get<0>(built) && !target) std::get<0>(built) = nullptr;	// the target was destroyed: its end falls, the rope is not made again
	if (Snapshot() != built) { Attach(); return; }
	if (bodies.empty()) return;
	// The rope's tension: its most pulled link, or the length limit when it holds the load. Only that link snaps (one per frame).
	size_t _worst = links.size() / 2;
	float _tension = 0.f;
	for (size_t _i = 0; _i < links.size(); ++_i)
	{
		if (!b2Joint_IsValid(links[_i]))	// broken, or the body at that end was destroyed: nothing holds the ends together any more
		{
			if (b2Joint_IsValid(limit)) b2DestroyJoint(limit);
			limit = b2_nullJointId;
			continue;
		}
		const float _force = b2Length(b2Joint_GetConstraintForce(links[_i]));
		if (_force > _tension) { _tension = _force; _worst = _i; }
	}
	if (b2Joint_IsValid(limit)) _tension = std::max(_tension, b2Length(b2Joint_GetConstraintForce(limit)));
	if (breakForce > 0.f && _tension * PX_TO_M * PX_TO_M > breakForce) BreakLink(_worst);
}

void Krampus::RopeComponent::Deconstruct()
{
	DrawnComponent<Component>::Deconstruct();
	Detach();
}

bool Krampus::RopeComponent::Ends(FVector2& _start, FVector2& _end, bool& _free) const
{
	_start = OnActor(*GetOwner(), anchor);
	_free = !target && !attachEnd;
	if (target) _end = OnActor(*target, targetAnchor);
	else _end = attachEnd ? targetAnchor : _start;
	return true;
}

std::vector<Krampus::FVector2> Krampus::RopeComponent::Path(float* _segmentLength) const
{
	FVector2 _start, _end;
	bool _free;
	Ends(_start, _end, _free);
	const int _count = std::clamp(segments, 2, 100);
	const float _distance = Distance(_start, _end);
	float _length = length > 0.f ? length : (_free ? 200.f : _distance);
	if (!_free) _length = std::max(_length, _distance);	// shorter than the gap: it starts stretched to it
	const float _step = _length / static_cast<float>(_count);
	if (_segmentLength) *_segmentLength = _step;

	std::vector<FVector2> _points;
	if (_free)	// straight down
	{
		for (int _i = 0; _i <= _count; ++_i) _points.push_back(_start + FVector2(0.f, _step * static_cast<float>(_i)));
		return _points;
	}
	// A rope longer than the gap sags: a V whose two sides are half the length each, bent away from the line, downward.
	FVector2 _side = _distance > 0.f ? FVector2(-(_end.y - _start.y), _end.x - _start.x) / _distance : FVector2(0.f, 1.f);
	if (_side.y < 0.f) _side = FVector2() - _side;
	const float _half = _length * 0.5f, _gap = _distance * 0.5f;
	const FVector2 _corner = (_start + _end) * 0.5f + _side * std::sqrt(std::max(0.f, _half * _half - _gap * _gap));
	const float _first = Distance(_start, _corner), _second = Distance(_corner, _end);
	for (int _i = 0; _i <= _count; ++_i)
	{
		const float _at = _step * static_cast<float>(_i);
		if (_at <= _first) _points.push_back(_first > 0.f ? _start + (_corner - _start) * (_at / _first) : _start);
		else _points.push_back(_second > 0.f ? _corner + (_end - _corner) * std::min(1.f, (_at - _first) / _second) : _end);
	}
	return _points;
}

void Krampus::RopeComponent::Attach()
{
	Detach();
	built = Snapshot();
	FVector2 _start, _end;
	bool _free;
	Ends(_start, _end, _free);
	float _step = 0.f;
	const std::vector<FVector2> _path = Path(&_step);
	segmentLength = _step / PX_TO_M;

	WorldPhysics& _physics = GetLevel()->GetWorldPhysics();
	const b2WorldId _world = _physics.GetPhysicsWorldID();
	// shortcut: without a PhysicsComponent the rope holds on to the world where this actor is now; it does not follow it.
	b2BodyId _ownBody = BodyOf(GetOwner());
	if (!b2Body_IsValid(_ownBody)) _ownBody = _physics.GetGroundBody();
	b2BodyId _endBody = b2_nullBodyId;
	if (!_free)
	{
		_endBody = BodyOf(target);
		if (!b2Body_IsValid(_endBody))
		{
			if (target && !warned) LOG_WARNING("RopeComponent of \"" + GetOwner()->GetName() + "\": \"" + target->GetName() + "\" has no PhysicsComponent, the rope holds where it is");
			warned = warned || target;
			_endBody = _physics.GetGroundBody();
		}
	}

	static int _groups = 0;
	const int _group = -(1 + (++_groups % 1000000));	// the segments of one rope never collide with each other
	const float _radius = std::max(0.5f, thickness * 0.5f) / PX_TO_M;
	const b2Capsule _capsule{ b2Vec2(-segmentLength * 0.5f, 0.f), b2Vec2(segmentLength * 0.5f, 0.f), _radius };
	for (size_t _i = 0; _i + 1 < _path.size(); ++_i)
	{
		const FVector2 _a = _path[_i], _b = _path[_i + 1];
		b2BodyDef _bodyDef = b2DefaultBodyDef();
		_bodyDef.type = b2_dynamicBody;
		_bodyDef.position = ToMeters((_a + _b) * 0.5f);
		_bodyDef.rotation = b2MakeRot(std::atan2(_b.y - _a.y, _b.x - _a.x));
		_bodyDef.linearDamping = 0.05f;
		_bodyDef.angularDamping = 0.2f;
		const b2BodyId _body = b2CreateBody(_world, &_bodyDef);

		b2ShapeDef _shapeDef = b2DefaultShapeDef();
		_shapeDef.density = std::max(0.01f, density);
		_shapeDef.material.friction = std::max(0.f, friction);
		_shapeDef.filter.groupIndex = _group;
		_shapeDef.enableContactEvents = false;	// not a PhysicsComponent: nobody to tell
		_shapeDef.enableSensorEvents = false;
		b2CreateCapsuleShape(_body, &_shapeDef, &_capsule);
		bodies.push_back(_body);
	}

	const b2Vec2 _startLocal = b2Body_GetLocalPoint(_ownBody, ToMeters(_start));
	for (size_t _i = 0; _i < bodies.size(); ++_i)
	{
		b2RevoluteJointDef _def = b2DefaultRevoluteJointDef();
		_def.bodyIdA = _i == 0 ? _ownBody : bodies[_i - 1];
		_def.bodyIdB = bodies[_i];
		_def.localAnchorA = _i == 0 ? _startLocal : b2Vec2(segmentLength * 0.5f, 0.f);
		_def.localAnchorB = b2Vec2(-segmentLength * 0.5f, 0.f);
		links.push_back(b2CreateRevoluteJoint(_world, &_def));
	}
	if (_free) return;

	const b2Vec2 _endLocal = b2Body_GetLocalPoint(_endBody, ToMeters(_end));
	b2RevoluteJointDef _def = b2DefaultRevoluteJointDef();
	_def.bodyIdA = bodies.back();
	_def.bodyIdB = _endBody;
	_def.localAnchorA = b2Vec2(segmentLength * 0.5f, 0.f);
	_def.localAnchorB = _endLocal;
	links.push_back(b2CreateRevoluteJoint(_world, &_def));

	// The chain alone stretches under a heavy load: a rope limit (a distance joint without spring) holds the ends.
	if (B2_ID_EQUALS(_ownBody, _endBody)) return;
	b2DistanceJointDef _limitDef = b2DefaultDistanceJointDef();
	_limitDef.bodyIdA = _ownBody;
	_limitDef.bodyIdB = _endBody;
	_limitDef.localAnchorA = _startLocal;
	_limitDef.localAnchorB = _endLocal;
	_limitDef.length = std::max(0.01f, segmentLength * static_cast<float>(bodies.size()));
	_limitDef.enableSpring = true;	// with hertz 0: no pull at all inside the length
	_limitDef.hertz = 0.f;
	_limitDef.enableLimit = true;
	_limitDef.minLength = 0.f;
	_limitDef.maxLength = _limitDef.length;
	_limitDef.collideConnected = true;	// the ends still collide
	limit = b2CreateDistanceJoint(_world, &_limitDef);
}

void Krampus::RopeComponent::BreakLink(const size_t& _index)
{
	if (_index >= links.size() || !b2Joint_IsValid(links[_index])) return;
	b2Joint_WakeBodies(links[_index]);
	b2DestroyJoint(links[_index]);
	links[_index] = b2_nullJointId;
	if (b2Joint_IsValid(limit)) b2DestroyJoint(limit);
	limit = b2_nullJointId;
	onBreak.Broadcast();
	onBreakCalls.Invoke(this);
}

void Krampus::RopeComponent::Cut()
{
	BreakLink(links.size() / 2);
}

void Krampus::RopeComponent::Detach()
{
	if (b2Joint_IsValid(limit)) b2DestroyJoint(limit);
	limit = b2_nullJointId;
	for (const b2BodyId& _body : bodies)
		if (b2Body_IsValid(_body)) b2DestroyBody(_body);	// its joints go with it
	bodies.clear();
	links.clear();
}

std::vector<Krampus::FVector2> Krampus::RopeComponent::GetPoints() const
{
	if (bodies.empty()) return Path();
	std::vector<FVector2> _points;
	_points.push_back(ToPixels(b2Body_GetWorldPoint(bodies.front(), b2Vec2(-segmentLength * 0.5f, 0.f))));
	for (const b2BodyId& _body : bodies) _points.push_back(ToPixels(b2Body_GetWorldPoint(_body, b2Vec2(segmentLength * 0.5f, 0.f))));
	return _points;
}

void Krampus::RopeComponent::Draw(Window& _window)
{
	if (!IsActive()) return;
	const std::vector<FVector2> _points = GetPoints();
	if (_points.size() < 2) return;
	// One quad per segment, made longer by half the thickness at both ends so the bends have no gap.
	const float _half = std::max(0.5f, thickness * 0.5f);
	const sf::Color _color = color;
	sf::VertexArray _quads(sf::PrimitiveType::Triangles);
	for (size_t _i = 0; _i + 1 < _points.size(); ++_i)
	{
		const FVector2 _d = _points[_i + 1] - _points[_i];
		const float _length = std::sqrt(_d.x * _d.x + _d.y * _d.y);
		if (_length <= 0.f) continue;
		const FVector2 _along = _d / _length * _half, _across(-_along.y, _along.x);
		const FVector2 _a = _points[_i] - _along, _b = _points[_i + 1] + _along;
		const sf::Vector2f _corners[4] = { { _a.x + _across.x, _a.y + _across.y }, { _b.x + _across.x, _b.y + _across.y },
										   { _b.x - _across.x, _b.y - _across.y }, { _a.x - _across.x, _a.y - _across.y } };
		for (const int _k : { 0, 1, 2, 0, 2, 3 }) _quads.append(sf::Vertex{ _corners[_k], _color });
	}
	_window.GetRenderWindow().draw(_quads);
}

void Krampus::RopeComponent::DrawDebug()
{
#ifdef DEBUG
	const std::vector<FVector2> _points = GetPoints();
	if (_points.empty()) return;
	Debug::DrawDebugCircle(GetLevel(), _points.front(), 6.f, 12, Color::Green());
	Debug::DrawDebugCircle(GetLevel(), _points.back(), 6.f, 12, target || attachEnd ? Color::Yellow() : Color::White());
#endif
}
