#include "MovementBody.h"
#include "Actors/Actor.h"
#include "Components/PhysicsComponent.h"
#include "Components/GameplayTagComponent.h"
#include "Components/NetworkSyncComponent.h"
#include "GameFramework/Level.h"
#include "Managers/WorldPhysics.h"

namespace Krampus
{
	namespace
	{
		// One cast: the rules of the MovementBody, and the nearest hit found so far.
		struct CastContext
		{
			const MovementBody&	body;
			const Actor*		owner;
			int					group;
			b2Vec2				translation	= { 0.f, 0.f };
			bool				found		= false;
			float				fraction	= 1.f;
			b2ShapeId			shape		= b2_nullShapeId;
			b2Vec2				point		= { 0.f, 0.f };
			b2Vec2				normal		= { 0.f, 0.f };
		};

		PhysicsComponent* ComponentOf(b2ShapeId _shape)
		{
			return static_cast<PhysicsComponent*>(b2Body_GetUserData(b2Shape_GetBody(_shape)));
		}

		bool IsOneWay(b2ShapeId _shape, const MovementBody& _body)
		{
			const PhysicsComponent* _component = ComponentOf(_shape);
			if (!_component) return false;
			if (_component->IsOneWay()) return true;
			return !_body.oneWayTag.IsNone() && GameplayTagComponent::ActorHasTag(_component->GetOwner(), _body.oneWayTag);
		}

		// Whether the sweep can hit this shape (not a trigger, not its own body, not the ignored actor, not its negative group).
		bool CanHit(b2ShapeId _shape, const CastContext& _context)
		{
			if (b2Shape_IsSensor(_shape)) return false;	// triggers see the actor through their own events
			if (_context.group < 0 && b2Shape_GetFilter(_shape).groupIndex == _context.group) return false;
			const PhysicsComponent* _component = ComponentOf(_shape);
			const Actor* _actor = _component ? _component->GetOwner() : nullptr;
			return !(_actor && (_actor == _context.owner || _actor == _context.body.ignore));
		}

		float Dot(const b2Vec2& _a, const FVector2& _b) { return _a.x * _b.x + _a.y * _b.y; }

		float OnCastHit(b2ShapeId _shape, b2Vec2 _point, b2Vec2 _normal, float _fraction, void* _data)
		{
			CastContext& _context = *static_cast<CastContext*>(_data);
			const MovementBody& _body = _context.body;
			if (!CanHit(_shape, _context)) return -1.f;
			if (Dot(_normal, _body.up) < _body.minUpNormal) return -1.f;	// a wall under a wheel
			// Moving away from (or along) the surface: an overlap at the start, not a hit (it lets a projectile leave a wall it touches).
			if (_normal.x * _context.translation.x + _normal.y * _context.translation.y >= 0.f) return -1.f;
			// A one-way platform: only its top, from above, going down.
			if (IsOneWay(_shape, _body))
			{
				const float _goingUp = Dot(_context.translation, _body.up);
				if (_body.ignoreOneWay || Dot(_normal, _body.up) < 0.7f || _goingUp >= 0.f) return -1.f;
			}
			if (!_context.found || _fraction < _context.fraction)
			{
				_context.found = true;
				_context.fraction = _fraction;
				_context.shape = _shape;
				_context.point = _point;
				_context.normal = _normal;
			}
			return _fraction;	// only nearer hits from now on
		}

		struct OverlapContext
		{
			const CastContext&		cast;
			std::vector<b2ShapeId>	shapes;
		};

		bool OnOverlapShape(b2ShapeId _shape, void* _data)
		{
			OverlapContext& _context = *static_cast<OverlapContext*>(_data);
			if (_context.cast.body.ignoreDynamicOverlap && b2Body_GetType(b2Shape_GetBody(_shape)) == b2_dynamicBody) return true;
			// Never pushed out of a one-way platform: it is crossed from below.
			if (CanHit(_shape, _context.cast) && !IsOneWay(_shape, _context.cast.body)) _context.shapes.push_back(_shape);
			return true;
		}

		b2Vec2 ToMeters(const FVector2& _pixels)
		{
			const FVector2 _m = _pixels / PX_TO_M;
			return b2Vec2(_m.x, _m.y);
		}
	}

	MovementBody::MovementBody(Actor* _owner, const int _channelBits)
		: owner(_owner)
	{
		world = _owner->GetLevel()->GetWorldPhysics().GetPhysicsWorldID();
		CollisionChannel _category = CollisionChannel::All, _mask = ToChannels(_channelBits);
		if (const PhysicsComponent* _body = _owner->GetComponent<PhysicsComponent>())
		{
			CollisionChannel _bodyMask;
			int32_t _group = 0;
			_body->GetFilter(_category, _bodyMask, _group);
			_mask = _mask & _bodyMask;
			group = _group;
		}
		filter.categoryBits = ToBits(_category);
		filter.maskBits = ToBits(_mask);
	}

	MovementBody::MovementBody(b2WorldId _world, const CollisionChannel& _channels)
		: world(_world)
	{
		filter.categoryBits = ToBits(CollisionChannel::All);
		filter.maskBits = ToBits(_channels);
	}

	CollisionChannel MovementBody::ToChannels(const int _bits)
	{
		return static_cast<CollisionChannel>(static_cast<std::uint64_t>(static_cast<std::uint32_t>(_bits)));
	}

	bool MovementBody::IsRemote(Actor* _owner)
	{
		NetworkSyncComponent* _sync = _owner->GetComponent<NetworkSyncComponent>();
		return _sync && !_sync->IsLocalOwner();
	}

	bool MovementBody::MakeKinematic(Actor* _owner, const char* _who)
	{
		PhysicsComponent* _body = _owner->GetComponent<PhysicsComponent>();
		if (!_body || _body->GetBodyType() != 2) return false;
		_body->SetKinematic();
		_body->SetLinearVelocity(FVector2());
		LOG(VerbosityType::Verbose, std::string(_who) + ": the body of \"" + _owner->GetName() + "\" is made kinematic (the movement moves it)");
		return true;
	}

	FVector2 MovementBody::OwnerPosition() const
	{
		assert(owner && "MovementBody: Depenetrate and Move need an owner");
		return owner->GetPosition();
	}

	void MovementBody::SetOwnerPosition(const FVector2& _position) const
	{
		owner->SetPosition(_position);
	}

	// The shapes of the owner's body placed at _center (pixels); else a circle / vertical capsule of radius, or nothing (a ray).
	std::vector<b2ShapeProxy> MovementBody::Proxies(const FVector2& _center) const
	{
		std::vector<b2ShapeProxy> _proxies;
		const PhysicsComponent* _body = useOwnerShape && owner ? owner->GetComponent<PhysicsComponent>() : nullptr;
		if (_body && b2Body_IsValid(_body->GetBodyId()))
		{
			const b2BodyId _id = _body->GetBodyId();
			b2Transform _transform = b2Body_GetTransform(_id);
			_transform.p = ToMeters(_center);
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
					const b2Vec2 _point = b2TransformPoint(_transform, _circle.center);
					_proxies.push_back(b2MakeProxy(&_point, 1, _circle.radius));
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
		const b2Vec2 _c = ToMeters(_center);
		if (radius > 0.f && halfHeight > radius)	// a vertical capsule
		{
			const float _segment = (halfHeight - radius) / PX_TO_M;
			const b2Vec2 _points[2] = { { _c.x, _c.y - _segment }, { _c.x, _c.y + _segment } };
			_proxies.push_back(b2MakeProxy(_points, 2, radius / PX_TO_M));
		}
		else if (radius > 0.f) _proxies.push_back(b2MakeProxy(&_c, 1, radius / PX_TO_M));
		return _proxies;
	}

	RaycastHitInfo MovementBody::Cast(const std::vector<b2ShapeProxy>& _proxies, const FVector2& _start, const FVector2& _delta, Float& _fraction) const
	{
		_fraction = 1.f;
		RaycastHitInfo _hit;
		if (_delta.LengthSquared() <= 1e-10f) return _hit;
		CastContext _context{ *this, owner, group };
		_context.translation = ToMeters(_delta);
		if (_proxies.empty()) b2World_CastRay(world, ToMeters(_start), _context.translation, filter, &OnCastHit, &_context);
		else for (const b2ShapeProxy& _proxy : _proxies) b2World_CastShape(world, &_proxy, _context.translation, filter, &OnCastHit, &_context);

		if (!_context.found) return _hit;
		_fraction = std::clamp(_context.fraction, 0.f, 1.f);
		_hit.hit = true;
		_hit.point = FVector2(_context.point.x, _context.point.y) * PX_TO_M;
		_hit.normal = FVector2(_context.normal.x, _context.normal.y);
		_hit.distance = _delta.Length() * _fraction;
		_hit.component = ComponentOf(_context.shape);
		_hit.actor = _hit.component ? _hit.component->GetOwner() : nullptr;
		return _hit;
	}

	RaycastHitInfo MovementBody::Sweep(const FVector2& _position, const FVector2& _delta, Float& _fraction) const
	{
		const FVector2 _center = _position + centerOffset;
		return Cast(Proxies(_center), _center, _delta, _fraction);
	}

	RaycastHitInfo MovementBody::Ray(const FVector2& _start, const FVector2& _delta, Float& _fraction) const
	{
		return Cast({}, _start, _delta, _fraction);
	}

	MovementBody::Penetration MovementBody::FindPenetration(const FVector2& _position) const
	{
		Penetration _result;
		const FVector2 _center = _position + centerOffset;
		const std::vector<b2ShapeProxy> _proxies = Proxies(_center);
		if (_proxies.empty()) return _result;
		const CastContext _cast{ *this, owner, group };
		OverlapContext _found{ _cast, {} };
		for (const b2ShapeProxy& _proxy : _proxies) b2World_OverlapShape(world, &_proxy, filter, &OnOverlapShape, &_found);

		const b2Vec2 _target = ToMeters(_center);
		for (const b2ShapeId& _shape : _found.shapes)
		{
			const b2Vec2 _closest = b2Shape_GetClosestPoint(_shape, _target);
			const b2Vec2 _away = b2Sub(_target, _closest);
			const float _distance = b2Length(_away);
			if (_distance < 1e-6f) continue;
			const b2Vec2 _normal = b2MulSV(1.f / _distance, _away);
			float _extent = 0.f;	// how far the proxies reach toward the shape
			for (const b2ShapeProxy& _proxy : _proxies)
				for (int _i = 0; _i < _proxy.count; ++_i)
					_extent = std::max(_extent, -b2Dot(b2Sub(_proxy.points[_i], _target), _normal) + _proxy.radius);
			const Float _depth = (_extent - _distance) * PX_TO_M;
			if (_depth <= 0.f || _depth <= _result.depth) continue;	// only touching (box2d's tolerance), or less deep
			_result = { true, ComponentOf(_shape), FVector2(_normal.x, _normal.y), _depth, FVector2(_closest.x, _closest.y) * PX_TO_M };
		}
		return _result;
	}

	RaycastHitInfo MovementBody::Move(const FVector2& _delta, Float& _fraction) const
	{
		const FVector2 _position = OwnerPosition();
		const RaycastHitInfo _hit = Sweep(_position, _delta, _fraction);
		SetOwnerPosition(_hit.hit ? _position + _delta * _fraction + _hit.normal * SKIN : _position + _delta);
		return _hit;
	}
}
