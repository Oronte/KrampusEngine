#pragma once
#include "Component.h"
#include "GameplayTags/GameplayTag.h"
#include "Reflection/EventList.h"
#include "Utilities/Math/Physics.h"
#include "Utilities/System/CollisionChannel.h"
#include "Utilities/System/Debuggable.h"

namespace Krampus
{
	class Level;
	class PhysicsComponent;

	/// <summary>
	/// What a projectile path prediction found (ProjectileMovementComponent::PredictPath).
	/// </summary>
	struct ProjectilePath
	{
		std::vector<FVector2>	points;			// the positions, every step, from the start
		RaycastHitInfo			hit;			// what stopped it (hit.hit false: nothing during the time)
		Float					time	= 0.f;	// seconds until the hit (or the whole time)
	};

	/// <summary>
	/// Moves its actor like a projectile, as Unreal's ProjectileMovementComponent: velocity, gravity, max speed, sweep against the
	/// box2d world (the actor stops at walls instead of going through them), bounces (bounciness, friction), sliding on the floor,
	/// homing, plane constraint, buoyancy in water, sub-stepping. It moves the ACTOR itself: a dynamic PhysicsComponent of the
	/// actor is made kinematic while the projectile flies (box2d would move it too). Its body still gives the shape of the sweep
	/// (useOwnerShape) and triggers still see it.
	///
	///     ProjectileMovementComponent* _move = bullet->AddComponent<ProjectileMovementComponent>();
	///     _move->initialSpeed = 900.f;			// along the rotation of the actor (velocity (1, 0) in local space)
	///     _move->gravityScale = 0.f;				// a top-down bullet
	///     _move->ignoredActor = shooter;			// goes through the one who shoots
	///     _move->onProjectileStop.AddListener(...);
	///
	/// Velocities, accelerations and distances are in pixels (per second); rotations in degrees (0 = toward +x).
	/// </summary>
	class ProjectileMovementComponent : public Component, public IDebuggable
	{
	public:
		// ---- Simulation
		bool		autoActivate					= true;		// starts at BeginPlay (false: waits for Activate)
		bool		simulationEnabled				= true;		// false: the component does nothing (velocity kept)
		float		initialSpeed					= 500.f;	// > 0: velocity is set to this speed, in its direction, at the start
		float		maxSpeed						= 0.f;		// 0: no limit (a homing projectile needs one)
		FVector2	velocity						= FVector2(1.f, 0.f);	// starting velocity (its direction when initialSpeed > 0), then the current one (world)
		bool		initialVelocityInLocalSpace		= true;		// velocity is turned by the rotation of the actor at the start
		bool		rotationFollowsVelocity			= false;	// the actor faces where it goes
		float		rotationOffset					= 0.f;		// degrees added to that rotation (a picture drawn pointing up: 90)
		float		gravityScale					= 1.f;		// times the gravity of the Physics settings (0: straight lines)

		// ---- Collision
		bool		sweepCollision					= true;		// stops at what is on the way (false: goes through everything)
		int			collisionChannels				= -1;		// what it can hit (CollisionChannel bits, see the Inspector flags)
		bool		useOwnerShape					= true;		// sweeps the shape of the actor's PhysicsComponent (else a circle of collisionRadius)
		float		collisionRadius					= 0.f;		// without a body (or useOwnerShape off): 0 = a point (a ray)
		Actor*		ignoredActor					= nullptr;	// goes through it (the shooter; Unreal's MoveIgnoreActors)
		bool		destroyOnStop					= false;	// the actor is destroyed when the projectile stops (after onStop)

		// ---- Bounce
		bool		shouldBounce					= false;	// bounces on what it hits (false: stops at the first hit)
		float		bounciness						= 0.6f;		// part of the speed kept along the normal (0 no bounce, 1 elastic)
		float		friction						= 0.2f;		// part of the speed lost along the surface at each bounce (and slide drag)
		float		minFrictionFraction				= 0.f;		// with bounceAngleAffectsFriction: the least part of friction
		bool		bounceAngleAffectsFriction		= false;	// a grazing hit loses less than a head-on one
		float		bounceVelocityStopSimulatingThreshold = 5.f;	// slower than this after a bounce (or sliding): stops
		int			maxBounces						= 0;		// stops after this many bounces (0: no limit)

		// ---- Homing
		bool		isHomingProjectile				= false;	// accelerates toward homingTarget
		float		homingAccelerationMagnitude		= 2000.f;	// pixels / s / s
		Actor*		homingTarget					= nullptr;	// nullptr when it is destroyed
		GameplayTag	homingTargetTag;							// without a target: the nearest actor with this tag
		float		homingSearchRadius				= 0.f;		// for the tag (0: anywhere)

		// ---- Constraints and fluids
		bool		constrainToPlane				= false;	// no movement along planeConstraintNormal (moves on a line)
		FVector2	planeConstraintNormal			= FVector2(0.f, 1.f);	// (0, 1): only horizontal movement
		float		buoyancy						= 0.f;		// in a Water trigger: 0 falls as in the air, 1 floats (no gravity)
		float		fluidFriction					= 0.f;		// in a Water trigger: part of the speed lost per second

		// ---- Sub-stepping (precise arcs and bounces at a low frame rate)
		bool		forceSubStepping				= false;	// cuts each frame in steps of maxSimulationTimeStep
		float		maxSimulationTimeStep			= 0.05f;	// seconds
		int			maxSimulationIterations			= 8;		// steps per frame at most (each hit uses one)

		// ---- Debug (useDebug)
		float		debugPredictionTime				= 1.5f;		// seconds of predicted path drawn (orange), also in the editor

		// ---- Events (after the move: the actor can be destroyed in them)
		/// <summary>It bounced: the hit, and the velocity just before the bounce.</summary>
		Event<const RaycastHitInfo&, const FVector2&>	onProjectileBounce;
		/// <summary>It stopped: the hit that stopped it (hit.hit false: StopSimulating was called).</summary>
		Event<const RaycastHitInfo&>					onProjectileStop;
		/// <summary>The homing target was destroyed or lost.</summary>
		Event<>											onHomingTargetLost;
		EventList	onBounceCalls;		// set in the Inspector (GetLastHit gives the hit)
		EventList	onStopCalls;

		ProjectileMovementComponent(Actor* _owner);

		void BeginPlay() override;
		void Tick(const Float& _deltaTime) override;

		// ---- Control
		/// <summary>Starts (again): the velocity is made from initialSpeed / velocity as at BeginPlay.</summary>
		void Activate();
		/// <summary>Stops at once: velocity 0, onProjectileStop (with an empty hit). Activate starts it again.</summary>
		void StopSimulating();
		/// <summary>Stops because of this hit (onProjectileStop gets it).</summary>
		void StopSimulating(const RaycastHitInfo& _hit);
		bool IsSimulating() const { return simulating; }
		bool IsSliding() const { return sliding; }
		int GetBounceCount() const { return bounceCount; }
		bool IsInFluid() const { return inFluid; }

		// ---- Velocity
		void SetVelocity(const FVector2& _velocity);
		/// <summary>A velocity given in the space of the actor ((1, 0) = forward).</summary>
		void SetVelocityInLocalSpace(const FVector2& _velocity);
		FVector2 GetVelocity() const { return velocity; }
		Float GetSpeed() const { return velocity.Length(); }
		/// <summary>An acceleration (pixels / s / s) for the next frame only (Unreal's AddForce: call it every frame for a thrust).</summary>
		void AddForce(const FVector2& _acceleration) { pendingForce += _acceleration; }
		/// <summary>The velocity clamped to maxSpeed.</summary>
		FVector2 LimitVelocity(const FVector2& _velocity) const;

		// ---- Homing
		void SetHomingTarget(Actor* _target);
		/// <summary>The first actor with this name.</summary>
		void SetHomingTargetByName(const std::string& _name);

		/// <summary>The last hit (bounce or stop), for the functions of the event lists.</summary>
		const RaycastHitInfo& GetLastHit() const { return lastHit; }

		/// <summary>The acceleration it would have now (gravity, homing, pending force; buoyancy in water).</summary>
		FVector2 ComputeAcceleration() const;

		// ---- Helpers (Unreal's PredictProjectilePath / SuggestProjectileVelocity)

		/// <summary>
		/// The path of a projectile from _start at _velocity under _gravity during _time, every _step seconds, until it hits something
		/// (a circle of _radius, 0 a ray; _ignore goes through). _level null: no collision.
		/// </summary>
		static ProjectilePath PredictPath(Level* _level, const FVector2& _start, const FVector2& _velocity, const FVector2& _gravity,
			const Float& _time, const Float& _step = 1.f / 30.f, const Float& _radius = 0.f,
			const CollisionChannel& _channels = CollisionChannel::All, const Actor* _ignore = nullptr);

		/// <summary>
		/// The velocity of speed _speed that goes from _start to _end under _gravity. Two arcs exist: the low one, or the high one
		/// with _highArc. False when the target is too far for that speed.
		/// </summary>
		static bool SuggestVelocity(const FVector2& _start, const FVector2& _end, const Float& _speed, const FVector2& _gravity,
			FVector2& _velocity, const bool _highArc = false);

		/// <summary>Where a target moving at _targetVelocity should be aimed at by a straight shot of _speed (false: it cannot be caught).</summary>
		static bool SuggestLeadPoint(const FVector2& _start, const FVector2& _target, const FVector2& _targetVelocity, const Float& _speed, FVector2& _aimPoint);

	private:
		bool			simulating		= false;
		bool			sliding			= false;
		FVector2		slideNormal;				// the surface it slides on
		bool			inFluid			= false;
		int				bounceCount		= 0;
		FVector2		pendingForce;
		RaycastHitInfo	lastHit;
		bool			targetWasSet	= false;	// to tell onHomingTargetLost once

		FVector2 InitialVelocity() const;			// from velocity / initialSpeed / the rotation of the actor
		FVector2 Constrain(const FVector2& _vector) const;
		FVector2 Gravity() const;
		CollisionChannel Channels() const;
		Float SimulationTimeStep(const Float& _remaining, const int& _iterations) const;
		void PrepareBody();							// dynamic -> kinematic
		void UpdateFluid();
		void UpdateHomingTarget();
		void FaceVelocity();
		bool			stopped			= false;	// stopped once (no predicted path drawn anymore)
		bool			started			= false;	// BeginPlay, the first Tick (a component added while playing gets no BeginPlay) or SetVelocity
		void StartSimulation();						// with the velocity it has
		void AutoStart();							// once: Activate when autoActivate
		RaycastHitInfo Sweep(const FVector2& _start, const FVector2& _delta, Float& _fraction) const;	// what the move _delta from _start hits first
		bool Depenetrate(const FVector2& _delta, RaycastHitInfo& _hit);	// pushes it out of what it is inside of; true: it moves into it (a hit)
		bool HandleHit(const RaycastHitInfo& _hit, const FVector2& _acceleration, const Float& _timeStep);	// false: stopped
		FVector2 BounceVelocity(const FVector2& _velocity, const FVector2& _normal) const;
		void DrawDebug() override;
	};
}
