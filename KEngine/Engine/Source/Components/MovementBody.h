#pragma once
#include "ProjectileMovementComponent.h"
#include "box2d/box2d.h"

namespace Krampus
{
	/// <summary>
	/// The box2d side of the movement components (Player, Projectile, Vehicle): the shape a moving actor sweeps, what it collides with
	/// (channels, its body's filter, one-way platforms, the actor it goes through), and the moves made with it (sweep, ray, getting out
	/// of overlaps, moving up to a hit). The box2d rules (SKIN, casts that miss what they start in) live here, nowhere else.
	///
	/// Built for one query and thrown away: its settings are public, set them after the constructor.
	/// Positions are the ACTOR's (pixels); the swept shape is at position + centerOffset.
	/// </summary>
	class MovementBody
	{
	public:
		// Pixels kept between the shape and what it hit. More than box2d's linear slop (0.5 px): closer, box2d takes the shapes as
		// overlapping and a cast toward the surface MISSES (initial overlap), so the actor would go through.
		static constexpr float SKIN = 1.f;

		struct Penetration
		{
			bool				found		= false;
			PhysicsComponent*	component	= nullptr;	// what it is inside of
			FVector2			normal;					// the way out
			Float				depth		= 0.f;		// pixels
			FVector2			point;					// the closest point of that shape (pixels)
		};

		/// <summary>The sweep of _owner: its level's world, its body's filter (what would not collide with it in box2d is not hit either), _channelBits (CollisionChannel bits).</summary>
		MovementBody(Actor* _owner, const int _channelBits);
		/// <summary>No actor (a predicted path, a test): only a world and what it hits. Depenetrate and Move need an owner.</summary>
		MovementBody(b2WorldId _world, const CollisionChannel& _channels);

		// ---- Settings
		const Actor*	ignore					= nullptr;		// an actor it goes through (the shooter)
		bool			useOwnerShape			= false;		// sweeps the shapes of the owner's PhysicsComponent (else the circle / capsule below)
		Float			radius					= 0.f;			// 0: no shape, a ray
		Float			halfHeight				= 0.f;			// > radius: a vertical capsule
		FVector2		centerOffset;							// from the actor's position to the center of the swept shape
		GameplayTag		oneWayTag;								// actors with it only block a move going down onto their top
		FVector2		up						= FVector2(0.f, -1.f);
		bool			ignoreOneWay			= false;		// dropping through one-way platforms
		float			minUpNormal				= -2.f;			// surfaces facing up less than this (normal . up) are not hit (a wheel: not a wall)
		bool			ignoreDynamicOverlap	= false;		// FindPenetration skips dynamic bodies (box2d pushes them out)

		// ---- Queries
		/// <returns>What the shape at _position hits first moving by _delta. _fraction: the part of _delta done before the hit.</returns>
		RaycastHitInfo Sweep(const FVector2& _position, const FVector2& _delta, Float& _fraction) const;
		/// <returns>The same with a ray from the point _start (the shape settings are not used).</returns>
		RaycastHitInfo Ray(const FVector2& _start, const FVector2& _delta, Float& _fraction) const;
		/// <returns>The deepest shape the shape at _position is inside of. A ray, and a center inside a shape, cannot be pushed out.</returns>
		Penetration FindPenetration(const FVector2& _position) const;

		// ---- Moves of the owner
		/// <summary>box2d's casts miss what they start inside of: pushes the owner out (4 passes at most), _onPush(penetration) after each push.</summary>
		template <typename OnPush>
		void Depenetrate(OnPush _onPush) const
		{
			for (int _pass = 0; _pass < 4; ++_pass)
			{
				const FVector2 _position = OwnerPosition();
				const Penetration _penetration = FindPenetration(_position);
				if (!_penetration.found) return;
				SetOwnerPosition(_position + _penetration.normal * (_penetration.depth + SKIN));
				_onPush(_penetration);
			}
		}
		void Depenetrate() const { Depenetrate([](const Penetration&) {}); }

		/// <summary>Moves the owner by _delta, or up to SKIN off the first hit (returned; _fraction: the part of _delta done).</summary>
		RaycastHitInfo Move(const FVector2& _delta, Float& _fraction) const;

		/// <summary>Makes the owner's dynamic body kinematic (a movement component moves the actor; box2d would fight it). False: no change.</summary>
		static bool MakeKinematic(Actor* _owner, const char* _who);
		/// <returns>The actor is moved by another machine (a NetworkSyncComponent it does not own): its movement does nothing.</returns>
		static bool IsRemote(Actor* _owner);
		static CollisionChannel ToChannels(const int _bits);

	private:
		Actor*			owner	= nullptr;
		b2WorldId		world	= b2_nullWorldId;
		b2QueryFilter	filter	= b2DefaultQueryFilter();
		int				group	= 0;		// bodies of the same negative group never collide

		FVector2 OwnerPosition() const;
		void SetOwnerPosition(const FVector2& _position) const;
		RaycastHitInfo Cast(const std::vector<b2ShapeProxy>& _proxies, const FVector2& _start, const FVector2& _delta, Float& _fraction) const;
		std::vector<b2ShapeProxy> Proxies(const FVector2& _center) const;
	};

	namespace MovementInternal
	{
		constexpr float GROUND_PROBE	= 3.f;		// how far under it a sliding projectile looks for the floor
		constexpr float MIN_TICK_TIME	= 1e-6f;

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
}
