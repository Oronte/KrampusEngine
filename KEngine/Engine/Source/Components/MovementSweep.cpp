#include "MovementInternal.h"
#include "Actors/Actor.h"
#include "Components/PhysicsComponent.h"
#include "Components/GameplayTagComponent.h"

namespace Krampus::MovementInternal
{
	namespace
	{
		bool IsOneWay(b2ShapeId _shape, const SweepQuery& _query)
		{
			const PhysicsComponent* _component = static_cast<PhysicsComponent*>(b2Body_GetUserData(b2Shape_GetBody(_shape)));
			if (!_component) return false;
			if (_component->IsOneWay()) return true;
			return !_query.oneWayTag.IsNone() && GameplayTagComponent::ActorHasTag(_component->GetOwner(), _query.oneWayTag);
		}

		// Whether the sweep can hit this shape (not a trigger, not its own body, not the ignored actor, not its negative group).
		bool CanHit(b2ShapeId _shape, const SweepQuery& _query)
		{
			if (b2Shape_IsSensor(_shape)) return false;	// triggers see the projectile through their own events
			if (_query.group < 0 && b2Shape_GetFilter(_shape).groupIndex == _query.group) return false;
			const PhysicsComponent* _component = static_cast<PhysicsComponent*>(b2Body_GetUserData(b2Shape_GetBody(_shape)));
			const Actor* _actor = _component ? _component->GetOwner() : nullptr;
			return !(_actor && (_actor == _query.owner || _actor == _query.ignore));
		}
	
		float OnSweepHit(b2ShapeId _shape, b2Vec2 _point, b2Vec2 _normal, float _fraction, void* _context)
		{
			SweepQuery& _query = *static_cast<SweepQuery*>(_context);
			if (!CanHit(_shape, _query)) return -1.f;
			if (_normal.x * _query.up.x + _normal.y * _query.up.y < _query.minUpNormal) return -1.f;	// a wall under a wheel
			// Moving away from (or along) the surface: an overlap at the start, not a hit (it lets a projectile leave a wall it touches).
			if (_normal.x * _query.translation.x + _normal.y * _query.translation.y >= 0.f) return -1.f;
			// A one-way platform: only its top, from above, going down.
			if (IsOneWay(_shape, _query))
			{
				const float _facingUp = _normal.x * _query.up.x + _normal.y * _query.up.y;
				const float _goingUp = _query.translation.x * _query.up.x + _query.translation.y * _query.up.y;
				if (_query.ignoreOneWay || _facingUp < 0.7f || _goingUp >= 0.f) return -1.f;
			}
			if (!_query.found || _fraction < _query.fraction)
			{
				_query.found = true;
				_query.fraction = _fraction;
				_query.shape = _shape;
				_query.point = _point;
				_query.normal = _normal;
			}
			return _fraction;	// only nearer hits from now on
		}

		// The shapes of the body placed at _position (pixels); no body: a circle of _radius, or nothing (a ray).
		std::vector<b2ShapeProxy> ShapeProxies(const PhysicsComponent* _body, const FVector2& _position, const Float& _radius, const Float& _halfHeight)
		{
			std::vector<b2ShapeProxy> _proxies;
			if (_body && b2Body_IsValid(_body->GetBodyId()))
			{
				const b2BodyId _id = _body->GetBodyId();
				b2Transform _transform = b2Body_GetTransform(_id);
				const FVector2 _p = _position / PX_TO_M;
				_transform.p = b2Vec2(_p.x, _p.y);
				const int _count = b2Body_GetShapeCount(_id);
				std::vector<b2ShapeId> _shapes(static_cast<size_t>(std::max(0, _count)));
				if (_count > 0) b2Body_GetShapes(_id, _shapes.data(), _count);
				for (const b2ShapeId& _shape : _shapes)
				{
					switch (b2Shape_GetType(_shape))
					{
					case b2_circleShape:
					{
						const b2Circle _circle = b2Shape_GetCircle(_shape);
						const b2Vec2 _center = b2TransformPoint(_transform, _circle.center);
						_proxies.push_back(b2MakeProxy(&_center, 1, _circle.radius));
						break;
					}
					case b2_capsuleShape:
					{
						const b2Capsule _capsule = b2Shape_GetCapsule(_shape);
						const b2Vec2 _points[2] = { b2TransformPoint(_transform, _capsule.center1), b2TransformPoint(_transform, _capsule.center2) };
						_proxies.push_back(b2MakeProxy(_points, 2, _capsule.radius));
						break;
					}
					case b2_polygonShape:
					{
						const b2Polygon _polygon = b2Shape_GetPolygon(_shape);
						_proxies.push_back(b2MakeOffsetProxy(_polygon.vertices, _polygon.count, _polygon.radius, _transform.p, _transform.q));
						break;
					}
					default: break;
					}
				}
				if (!_proxies.empty()) return _proxies;
			}
			if (_radius > 0.f && _halfHeight > _radius)	// a vertical capsule
			{
				const FVector2 _c = _position / PX_TO_M;
				const float _segment = (_halfHeight - _radius) / PX_TO_M;
				const b2Vec2 _points[2] = { { _c.x, _c.y - _segment }, { _c.x, _c.y + _segment } };
				_proxies.push_back(b2MakeProxy(_points, 2, _radius / PX_TO_M));
			}
			else if (_radius > 0.f) _proxies.push_back(CircleProxy(_position, _radius));
			return _proxies;
		}

		bool OnOverlapShape(b2ShapeId _shape, void* _context)
		{
			auto& _found = *static_cast<std::pair<const SweepQuery*, std::vector<b2ShapeId>>*>(_context);
			// Never pushed out of a one-way platform: it is crossed from below.
			if (_found.first->ignoreDynamicOverlap && b2Body_GetType(b2Shape_GetBody(_shape)) == b2_dynamicBody) return true;
			if (CanHit(_shape, *_found.first) && !IsOneWay(_shape, *_found.first)) _found.second.push_back(_shape);
			return true;
		}
	}

	b2QueryFilter MakeQueryFilter(const CollisionChannel& _category, const CollisionChannel& _mask)
	{
		b2QueryFilter _filter = b2DefaultQueryFilter();
		_filter.categoryBits = ToBits(_category);
		_filter.maskBits = ToBits(_mask);
		return _filter;
	}

	b2ShapeProxy CircleProxy(const FVector2& _center, const Float& _radius)
	{
		const FVector2 _c = _center / PX_TO_M;
		const b2Vec2 _point(_c.x, _c.y);
		return b2MakeProxy(&_point, 1, _radius / PX_TO_M);
	}

	RaycastHitInfo Cast(b2WorldId _world, const b2QueryFilter& _filter, SweepQuery& _query, const std::vector<b2ShapeProxy>& _proxies,
		const FVector2& _start, const FVector2& _delta, Float& _fraction)
	{
		_fraction = 1.f;
		RaycastHitInfo _hit;
		if (_delta.LengthSquared() <= 1e-10f) return _hit;
		const FVector2 _translation = _delta / PX_TO_M;
		_query.translation = b2Vec2(_translation.x, _translation.y);
		if (_proxies.empty())
		{
			const FVector2 _origin = _start / PX_TO_M;
			b2World_CastRay(_world, b2Vec2(_origin.x, _origin.y), _query.translation, _filter, &OnSweepHit, &_query);
		}
		else for (const b2ShapeProxy& _proxy : _proxies)
			b2World_CastShape(_world, &_proxy, _query.translation, _filter, &OnSweepHit, &_query);

		if (!_query.found) return _hit;
		_fraction = std::clamp(_query.fraction, 0.f, 1.f);
		_hit.hit = true;
		_hit.point = FVector2(_query.point.x, _query.point.y) * PX_TO_M;
		_hit.normal = FVector2(_query.normal.x, _query.normal.y);
		_hit.distance = _delta.Length() * _fraction;
		_hit.component = static_cast<PhysicsComponent*>(b2Body_GetUserData(b2Shape_GetBody(_query.shape)));
		_hit.actor = _hit.component ? _hit.component->GetOwner() : nullptr;
		return _hit;
	}

	SweepSetup MakeSetup(Actor* _owner, const Actor* _ignore, const CollisionChannel& _channels, const bool _useOwnerShape, const Float& _radius,
		const FVector2& _start, const Float& _halfHeight)
	{
		const PhysicsComponent* _body = _owner->GetComponent<PhysicsComponent>();
		// The body's own filter too: what would not collide with it in box2d is not hit by the sweep either.
		CollisionChannel _category = CollisionChannel::All, _mask = _channels;
		SweepSetup _setup;
		_setup.query.owner = _owner;
		_setup.query.ignore = _ignore;
		if (_body)
		{
			CollisionChannel _bodyMask;
			int32_t _group = 0;
			_body->GetFilter(_category, _bodyMask, _group);
			_mask = _mask & _bodyMask;
			_setup.query.group = _group;
		}
		_setup.filter = MakeQueryFilter(_category, _mask);
		_setup.proxies = ShapeProxies(_useOwnerShape ? _body : nullptr, _start, _radius, _halfHeight);
		return _setup;
	}

	Penetration FindPenetration(b2WorldId _world, const SweepSetup& _setup, const FVector2& _center)
	{
		Penetration _result;
		if (_setup.proxies.empty()) return _result;
		std::pair<const SweepQuery*, std::vector<b2ShapeId>> _found{ &_setup.query, {} };
		for (const b2ShapeProxy& _proxy : _setup.proxies) b2World_OverlapShape(_world, &_proxy, _setup.filter, &OnOverlapShape, &_found);

		const FVector2 _c = _center / PX_TO_M;
		const b2Vec2 _target(_c.x, _c.y);
		for (const b2ShapeId& _shape : _found.second)
		{
			const b2Vec2 _closest = b2Shape_GetClosestPoint(_shape, _target);
			const b2Vec2 _away = b2Sub(_target, _closest);
			const float _distance = b2Length(_away);
			if (_distance < 1e-6f) continue;
			const b2Vec2 _normal = b2MulSV(1.f / _distance, _away);
			float _extent = 0.f;	// how far the proxies reach toward the shape
			for (const b2ShapeProxy& _proxy : _setup.proxies)
				for (int _i = 0; _i < _proxy.count; ++_i)
					_extent = std::max(_extent, -b2Dot(b2Sub(_proxy.points[_i], _target), _normal) + _proxy.radius);
			const Float _depth = (_extent - _distance) * PX_TO_M;
			if (_depth <= 0.f || _depth <= _result.depth) continue;	// only touching (box2d's tolerance), or less deep
			_result = { true, _shape, FVector2(_normal.x, _normal.y), _depth, FVector2(_closest.x, _closest.y) * PX_TO_M };
		}
		return _result;
	}
}
