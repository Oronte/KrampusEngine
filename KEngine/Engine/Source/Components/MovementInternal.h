#pragma once
#include "ProjectileMovementComponent.h"
#include "box2d/box2d.h"

// The box2d side of the movement components (ProjectileMovementComponent, PlayerMovementComponent): sweeps (shape / ray casts),
// getting out of overlaps, path prediction.
namespace Krampus::MovementInternal
{
	// Pixels kept between the projectile and what it hit. More than box2d's linear slop (0.5 px): closer, box2d takes the shapes
	// as overlapping and a cast toward the surface MISSES (initial overlap), so the projectile would go through.
	constexpr float SKIN			= 1.f;
	constexpr float GROUND_PROBE	= 3.f;		// how far under it the floor is looked for while sliding
	constexpr float MIN_TICK_TIME	= 1e-6f;

	// One sweep: who it goes through, and the nearest hit of every cast made with it.
	struct SweepQuery
	{
		const Actor*	owner		= nullptr;
		const Actor*	ignore		= nullptr;
		int				group		= 0;		// bodies of the same negative group never collide
		// One-way platforms: actors with this tag only block a move going down onto their top (none: no one-way platform).
		GameplayTag		oneWayTag;
		FVector2		up			= FVector2(0.f, -1.f);
		bool			ignoreOneWay	= false;	// dropping through them
		float			minUpNormal		= -2.f;		// surfaces facing up less than this (normal . up) are not hit (a wheel: not a wall)
		bool			ignoreDynamicOverlap = false;	// FindPenetration skips dynamic bodies (box2d pushes them out; a light crate never pushes a character)
		b2Vec2			translation	= { 0.f, 0.f };
		bool			found		= false;
		float			fraction	= 1.f;
		b2ShapeId		shape		= b2_nullShapeId;
		b2Vec2			point		= { 0.f, 0.f };
		b2Vec2			normal		= { 0.f, 0.f };
	};

	struct SweepSetup
	{
		b2QueryFilter				filter;
		SweepQuery					query;
		std::vector<b2ShapeProxy>	proxies;
	};

	struct Penetration
	{
		bool		found	= false;
		b2ShapeId	shape	= b2_nullShapeId;
		FVector2	normal;				// the way out
		Float		depth	= 0.f;		// pixels
		FVector2	point;				// the closest point of the shape (pixels)
	};

	b2QueryFilter MakeQueryFilter(const CollisionChannel& _category, const CollisionChannel& _mask);
	b2ShapeProxy CircleProxy(const FVector2& _center, const Float& _radius);

	// Casts the proxies (none: a ray from _start) along _delta (pixels). _fraction: the part of _delta done before the hit.
	RaycastHitInfo Cast(b2WorldId _world, const b2QueryFilter& _filter, SweepQuery& _query, const std::vector<b2ShapeProxy>& _proxies,
		const FVector2& _start, const FVector2& _delta, Float& _fraction);

	// The filter, the rules and the shapes of the sweep of _owner placed at _start. Without the owner's shape: a circle of _radius,
	// or a vertical capsule when _halfHeight > _radius (its center at _start).
	SweepSetup MakeSetup(Actor* _owner, const Actor* _ignore, const CollisionChannel& _channels, const bool _useOwnerShape, const Float& _radius,
		const FVector2& _start, const Float& _halfHeight = 0.f);

	// The deepest shape the proxies (around _center, pixels) are inside of. A ray (no proxy) and a center inside a shape cannot be pushed out.
	Penetration FindPenetration(b2WorldId _world, const SweepSetup& _setup, const FVector2& _center);

	// The path of a body under a constant acceleration, cut in steps, until _cast finds a hit.
	template <typename CastFunction>
	ProjectilePath Predict(const FVector2& _start, FVector2 _velocity, const FVector2& _acceleration, const Float& _time, const Float& _step, CastFunction _cast)
	{
		ProjectilePath _path;
		_path.points.push_back(_start);
		FVector2 _position = _start;
		const Float _dt = std::max(_step, 1e-3f);
		Float _t = 0.f;
		while (_t < _time - MIN_TICK_TIME && _path.points.size() < 2000)
		{
			const Float _stepTime = std::min(_dt, _time - _t);
			const FVector2 _delta = _velocity * _stepTime + _acceleration * (0.5f * _stepTime * _stepTime);
			Float _fraction = 1.f;
			const RaycastHitInfo _hit = _cast(_position, _delta, _fraction);
			if (_hit.hit)
			{
				_position += _delta * _fraction;
				_path.points.push_back(_position);
				_path.hit = _hit;
				_path.time = _t + _stepTime * _fraction;
				return _path;
			}
			_position += _delta;
			_velocity += _acceleration * _stepTime;
			_t += _stepTime;
			_path.points.push_back(_position);
		}
		_path.time = _t;
		return _path;
	}
}
