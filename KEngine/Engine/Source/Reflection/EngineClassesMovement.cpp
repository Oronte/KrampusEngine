#include "EngineClassHelpers.h"

using namespace Krampus;
using namespace Krampus::EngineClassHelpers;

// The movement components: ProjectileMovementComponent, PlayerMovementComponent and VehicleMovementComponent.
namespace Krampus::EngineClassHelpers
{
	void RegisterMovementClasses()
	{
	{
		using P = ProjectileMovementComponent;
		ClassInfo& _info = Describe("ProjectileMovementComponent", "Component");	// moves the actor like a projectile (Unreal's)
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<P>(); };
		const auto _bounce = [](P& _c) { return _c.shouldBounce; };
		const auto _homing = [](P& _c) { return _c.isHomingProjectile; };

		// Simulation
		_info.AddProperty<P, bool>("autoActivate", &P::autoActivate).Tooltip("Starts moving when the game starts (off: waits for Activate).");
		_info.AddProperty<P, bool>("simulationEnabled", &P::simulationEnabled).Tooltip("Off: the component does nothing (the velocity is kept).");
		_info.AddProperty<P, float>("initialSpeed", &P::initialSpeed, 0.f, 10000.f).Tooltip("> 0: at the start, the velocity gets this speed in its direction. 0: velocity as it is.");
		_info.AddProperty<P, float>("maxSpeed", &P::maxSpeed, 0.f, 20000.f).Tooltip("Speed limit in pixels per second (0: none; a homing projectile needs one).");
		_info.AddProperty<P, FVector2>("velocity", &P::velocity).Tooltip("The velocity at the start (its direction when initialSpeed > 0), then the current one, pixels per second.");
		_info.AddProperty<P, bool>("initialVelocityInLocalSpace", &P::initialVelocityInLocalSpace).Tooltip("The start velocity is turned by the actor's rotation: (1, 0) = straight ahead.");
		_info.AddProperty<P, bool>("rotationFollowsVelocity", &P::rotationFollowsVelocity).Tooltip("The actor faces where it goes.");
		_info.AddProperty<P, float>("rotationOffset", &P::rotationOffset, -180.f, 180.f).Tooltip("Degrees added to that rotation (a picture drawn pointing up: 90).").VisibleIf<P>([](P& _c) { return _c.rotationFollowsVelocity; });
		_info.AddProperty<P, float>("gravityScale", &P::gravityScale, -5.f, 5.f).Tooltip("Times the gravity of Settings > Physics (0: straight lines, for a top-down game).");

		// Collision
		_info.AddProperty<P, bool>("sweepCollision", &P::sweepCollision).Tooltip("Stops at what is on the way, even very fast (off: goes through everything).");
		_info.AddProperty<P, int>("collisionChannels", &P::collisionChannels).Tooltip("What it can hit (the filter of the actor's body counts too).").Type(PropertyType::Flags, ChannelNames());
		_info.AddProperty<P, bool>("useOwnerShape", &P::useOwnerShape).Tooltip("Sweeps the shape of the actor's PhysicsComponent (else a circle of collisionRadius).");
		_info.AddProperty<P, float>("collisionRadius", &P::collisionRadius, 0.f, 512.f).Tooltip("Radius of the swept circle without a body, in pixels (0: a point, a ray).").VisibleIf<P>([](P& _c) { return !_c.useOwnerShape || !_c.GetOwner()->GetComponent<PhysicsComponent>(); });
		_info.AddProperty<P, Actor*>("ignoredActor", &P::ignoredActor).Tooltip("An actor it goes through (the shooter).");
		_info.AddProperty<P, bool>("destroyOnStop", &P::destroyOnStop).Tooltip("Destroys the actor when the projectile stops (after onStop).");

		// Bounce
		_info.AddProperty<P, bool>("shouldBounce", &P::shouldBounce).Tooltip("Bounces on what it hits (off: stops at the first hit).");
		_info.AddProperty<P, float>("bounciness", &P::bounciness, 0.f, 1.f).Tooltip("Part of the speed kept along the normal at a bounce (0: no bounce, 1: elastic).").VisibleIf<P>(_bounce);
		_info.AddProperty<P, float>("friction", &P::friction, 0.f, 1.f).Tooltip("Part of the speed lost along the surface at each bounce, and the drag while sliding.").VisibleIf<P>(_bounce);
		_info.AddProperty<P, bool>("bounceAngleAffectsFriction", &P::bounceAngleAffectsFriction).Tooltip("A grazing hit loses less speed than a head-on one.").VisibleIf<P>(_bounce);
		_info.AddProperty<P, float>("minFrictionFraction", &P::minFrictionFraction, 0.f, 1.f).Tooltip("The least part of the friction applied, whatever the angle.").VisibleIf<P>([](P& _c) { return _c.shouldBounce && _c.bounceAngleAffectsFriction; });
		_info.AddProperty<P, float>("bounceVelocityStopSimulatingThreshold", &P::bounceVelocityStopSimulatingThreshold, 0.f, 500.f).Tooltip("Slower than this (px/s) after a bounce or while sliding: it stops.").VisibleIf<P>(_bounce);
		_info.AddProperty<P, int>("maxBounces", &P::maxBounces, 0.f, 100.f).Tooltip("Stops after this many bounces (0: no limit).").VisibleIf<P>(_bounce);

		// Homing
		_info.AddProperty<P, bool>("isHomingProjectile", &P::isHomingProjectile).Tooltip("Accelerates toward the homing target.");
		_info.AddProperty<P, float>("homingAccelerationMagnitude", &P::homingAccelerationMagnitude, 0.f, 50000.f).Tooltip("Acceleration toward the target, pixels per second per second.").VisibleIf<P>(_homing);
		_info.AddProperty<P, Actor*>("homingTarget", &P::homingTarget).Tooltip("The actor it flies to (empty again when that actor is destroyed).").VisibleIf<P>(_homing);
		_info.AddProperty<P, GameplayTag>("homingTargetTag", &P::homingTargetTag).Tooltip("Without a target: the nearest actor that has this gameplay tag.").VisibleIf<P>(_homing);
		_info.AddProperty<P, float>("homingSearchRadius", &P::homingSearchRadius, 0.f, 10000.f).Tooltip("Distance the tagged target is looked for in, in pixels (0: anywhere).").VisibleIf<P>([](P& _c) { return _c.isHomingProjectile && !_c.homingTargetTag.IsNone(); });

		// Constraint, fluids, sub-stepping
		_info.AddProperty<P, bool>("constrainToPlane", &P::constrainToPlane).Tooltip("No movement along the plane normal: it moves on a line.");
		_info.AddProperty<P, FVector2>("planeConstraintNormal", &P::planeConstraintNormal).Tooltip("The blocked direction: (0, 1) = only horizontal movement.").VisibleIf<P>([](P& _c) { return _c.constrainToPlane; });
		_info.AddProperty<P, float>("buoyancy", &P::buoyancy, 0.f, 2.f).Tooltip("In a trigger of the Water channel: 0 falls as in the air, 1 floats, more rises (needs a PhysicsComponent).");
		_info.AddProperty<P, float>("fluidFriction", &P::fluidFriction, 0.f, 10.f).Tooltip("In a Water trigger: part of the speed lost per second.");
		_info.AddProperty<P, bool>("forceSubStepping", &P::forceSubStepping).Tooltip("Cuts each frame in steps of maxSimulationTimeStep (precise arcs and bounces at a low frame rate).");
		_info.AddProperty<P, float>("maxSimulationTimeStep", &P::maxSimulationTimeStep, 0.0166f, 0.5f).Tooltip("Longest step of the simulation, in seconds.").VisibleIf<P>([](P& _c) { return _c.forceSubStepping; });
		_info.AddProperty<P, int>("maxSimulationIterations", &P::maxSimulationIterations, 1.f, 25.f).Tooltip("Steps per frame at most (each hit uses one).");
		_info.AddProperty<P, float>("debugPredictionTime", &P::debugPredictionTime, 0.f, 10.f).Tooltip("Seconds of predicted path drawn with useDebug (orange), in the editor too.");

		// State (read only, while playing)
		_info.AddAccessor<P, float>("speed", [](P& _c) { return static_cast<float>(_c.GetSpeed()); }, [](P&, const float&) {}, 0.f, 0.f, true).Tooltip("Current speed, pixels per second (read only).");
		_info.AddAccessor<P, bool>("simulating", [](P& _c) { return _c.IsSimulating(); }, [](P&, const bool&) {}, 0.f, 0.f, true).Tooltip("Whether it moves now (read only).");
		_info.AddAccessor<P, bool>("sliding", [](P& _c) { return _c.IsSliding(); }, [](P&, const bool&) {}, 0.f, 0.f, true).Tooltip("Whether it slides on a surface now (read only).");
		_info.AddAccessor<P, int>("bounceCount", [](P& _c) { return _c.GetBounceCount(); }, [](P&, const int&) {}, 0.f, 0.f, true).Tooltip("Bounces since it started (read only).");

		_info.AddProperty<P, EventList>("onBounce", &P::onBounceCalls).Tooltip("Functions called at each bounce.");
		_info.AddProperty<P, EventList>("onStop", &P::onStopCalls).Tooltip("Functions called when it stops.");
		_info.AddFunction<P>("Activate", [](P& _c) { _c.Activate(); });
		_info.AddFunction<P>("StopSimulating", [](P& _c) { _c.StopSimulating(); });
		_info.AddFunction<P, FVector2>("SetVelocity", [](P& _c, const FVector2& _v) { _c.SetVelocity(_v); });
		_info.AddFunction<P, FVector2>("SetVelocityInLocalSpace", [](P& _c, const FVector2& _v) { _c.SetVelocityInLocalSpace(_v); });
		_info.AddFunction<P, float>("SetSpeed", [](P& _c, const float& _speed)
		{
			const FVector2 _direction = _c.GetSpeed() > 1e-4f ? _c.velocity.Normalized() : FVector2(1.f, 0.f).Rotated(_c.GetOwner()->GetRotation().ToRadians());
			_c.SetVelocity(_direction * _speed);
		});
		_info.AddFunction<P, FVector2>("AddImpulse", [](P& _c, const FVector2& _v) { _c.SetVelocity(_c.velocity + _v); });
		_info.AddFunction<P, std::string>("SetHomingTarget", [](P& _c, const std::string& _name) { _c.SetHomingTargetByName(_name); });
		_info.AddFunction<P>("ClearHomingTarget", [](P& _c) { _c.SetHomingTarget(nullptr); });
		AddDebugProperty<P>(_info).Tooltip("Draws a debug outline of this component in the Viewport (Debug builds only, in the editor too).");	// velocity + predicted path (orange), in the editor too
	}

	{
		using M = PlayerMovementComponent;
		ClassInfo& _info = Describe("PlayerMovementComponent", "Component");	// moves a player: platformer or top-down (Unreal's CharacterMovement)
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<M>(); };
		const auto _platformer = [](M& _c) { return _c.movementType == static_cast<int>(PlayerMovementType::Platformer); };
		const auto _topDown = [](M& _c) { return _c.movementType == static_cast<int>(PlayerMovementType::TopDown); };
		const auto _capsule = [](M& _c) { return !_c.useOwnerShape || !_c.GetOwner()->GetComponent<PhysicsComponent>(); };

		// General
		_info.AddProperty<M, int>("movementType", &M::movementType, 0.f, 1.f).Tooltip("Platformer: side view, gravity, jumps. TopDown: seen from above, 8 directions, no gravity.").Type(PropertyType::Enum, { "Platformer", "TopDown" });
		_info.AddProperty<M, bool>("movementEnabled", &M::movementEnabled).Tooltip("Off: it does not move (input ignored).");
		_info.AddProperty<M, bool>("useDefaultInput", &M::useDefaultInput).Tooltip("Reads the keyboard and gamepad itself (arrows/ZQSD/WASD, Space, Shift, C/Ctrl, F). Off: drive it from code or events.");
		_info.AddProperty<M, float>("inputDeadZone", &M::inputDeadZone, 0.f, 0.9f).Tooltip("Stick values under this are ignored (0 to 1).");
		_info.AddProperty<M, bool>("useOwnerShape", &M::useOwnerShape).Tooltip("Uses the shape of the actor's PhysicsComponent instead of the capsule (crouching does not shrink it).");
		_info.AddProperty<M, float>("capsuleRadius", &M::capsuleRadius, 1.f, 512.f).Tooltip("Radius of the collision capsule, in pixels (top-down: the circle).").VisibleIf<M>(_capsule);
		_info.AddProperty<M, float>("capsuleHalfHeight", &M::capsuleHalfHeight, 1.f, 1024.f).Tooltip("Half of the height of the capsule, in pixels (platformer).").VisibleIf<M>([_capsule, _platformer](M& _c) { return _capsule(_c) && _platformer(_c); });
		_info.AddProperty<M, int>("collisionChannels", &M::collisionChannels).Tooltip("What blocks the player (collision channels).").Type(PropertyType::Flags, ChannelNames());

		// Ground / plane
		_info.AddProperty<M, float>("maxWalkSpeed", &M::maxWalkSpeed, 0.f, 5000.f).Tooltip("Walking speed, pixels per second.");
		_info.AddProperty<M, float>("maxSprintSpeed", &M::maxSprintSpeed, 0.f, 5000.f).Tooltip("Speed while sprinting, pixels per second.");
		_info.AddProperty<M, float>("maxCrouchSpeed", &M::maxCrouchSpeed, 0.f, 5000.f).Tooltip("Speed while crouched, pixels per second.");
		_info.AddProperty<M, float>("acceleration", &M::acceleration, 0.f, 50000.f).Tooltip("How fast it reaches the wanted speed, pixels per second per second.");
		_info.AddProperty<M, float>("deceleration", &M::deceleration, 0.f, 50000.f).Tooltip("How fast it stops without input, pixels per second per second.");
		_info.AddProperty<M, float>("turnAroundMultiplier", &M::turnAroundMultiplier, 1.f, 10.f).Tooltip("The acceleration is multiplied by this when going the other way (snappier turns).");
		_info.AddProperty<M, float>("walkableFloorAngle", &M::walkableFloorAngle, 0.f, 89.f).Tooltip("Steepest slope it walks on, in degrees. Steeper is a wall: it cannot climb it.").VisibleIf<M>(_platformer);
		_info.AddProperty<M, float>("maxStepHeight", &M::maxStepHeight, 0.f, 128.f).Tooltip("Small ledges it walks up without jumping, in pixels.").VisibleIf<M>(_platformer);
		_info.AddProperty<M, bool>("canWalkOffLedges", &M::canWalkOffLedges).Tooltip("Off: it stops at the edge of a ledge instead of falling.").VisibleIf<M>(_platformer);
		_info.AddProperty<M, bool>("canWalkOffLedgesWhenCrouching", &M::canWalkOffLedgesWhenCrouching).Tooltip("On: crouched, it can still walk off ledges.").VisibleIf<M>(_platformer);
		_info.AddProperty<M, bool>("impartPlatformVelocity", &M::impartPlatformVelocity).Tooltip("Jumping off a moving platform keeps the platform's velocity.").VisibleIf<M>(_platformer);

		// Jump and air
		_info.AddProperty<M, int>("maxJumpCount", &M::maxJumpCount, 0.f, 10.f).Tooltip("Jumps before landing again (2 = double jump).").VisibleIf<M>(_platformer);
		_info.AddProperty<M, bool>("variableJumpHeight", &M::variableJumpHeight).Tooltip("Releasing jump early makes a shorter jump.").VisibleIf<M>(_platformer);
		_info.AddProperty<M, float>("jumpHeight", &M::jumpHeight).Tooltip("Height of a full jump, in pixels (the jump speed comes from the gravity).").VisibleIf<M>(_platformer);
		_info.AddProperty<M, float>("jumpCutMultiplier", &M::jumpCutMultiplier).Tooltip("Part of the upward speed kept when jump is released early.").VisibleIf<M>(_platformer);
		_info.AddProperty<M, float>("coyoteTime", &M::coyoteTime).Tooltip("Seconds it can still jump after walking off a ledge.").VisibleIf<M>(_platformer);
		_info.AddProperty<M, float>("jumpBufferTime", &M::jumpBufferTime).Tooltip("A jump pressed this long (seconds) before landing still happens when it lands.").VisibleIf<M>(_platformer);
		_info.AddProperty<M, float>("airControl", &M::airControl).Tooltip("Part of the acceleration it has in the air (0: no control, 1: as on the floor).").VisibleIf<M>(_platformer);
		_info.AddProperty<M, float>("airDeceleration", &M::airDeceleration).Tooltip("Slowing down in the air without input, pixels per second per second.").VisibleIf<M>(_platformer);
		_info.AddProperty<M, float>("gravityScale", &M::gravityScale).Tooltip("Times the gravity of Settings > Physics.").VisibleIf<M>(_platformer);
		_info.AddProperty<M, float>("fallGravityMultiplier", &M::fallGravityMultiplier).Tooltip("Gravity is multiplied by this when falling: it falls faster than it rises (snappier jumps).").VisibleIf<M>(_platformer);
		_info.AddProperty<M, float>("maxFallSpeed", &M::maxFallSpeed).Tooltip("Fastest falling speed, pixels per second.").VisibleIf<M>(_platformer);

		// Walls
		_info.AddProperty<M, bool>("wallSlide", &M::wallSlide).Tooltip("Pushing against a wall while falling slows the fall.").VisibleIf<M>(_platformer);
		_info.AddProperty<M, float>("wallSlideSpeed", &M::wallSlideSpeed, 0.f, 2000.f).Tooltip("Falling speed while sliding down a wall, pixels per second.").VisibleIf<M>([_platformer](M& _c) { return _platformer(_c) && _c.wallSlide; });
		_info.AddProperty<M, bool>("wallJump", &M::wallJump).Tooltip("Jumping while touching a wall in the air jumps away from it.").VisibleIf<M>(_platformer);
		_info.AddProperty<M, FVector2>("wallJumpVelocity", &M::wallJumpVelocity).Tooltip("Velocity of a wall jump: x away from the wall, y up (pixels per second).").VisibleIf<M>([_platformer](M& _c) { return _platformer(_c) && _c.wallJump; });
		_info.AddProperty<M, float>("wallJumpInputLockTime", &M::wallJumpInputLockTime, 0.f, 2.f).Tooltip("Seconds the input toward the wall is ignored after a wall jump.").VisibleIf<M>([_platformer](M& _c) { return _platformer(_c) && _c.wallJump; });

		// Crouch, sprint, dash
		_info.AddProperty<M, bool>("canCrouch", &M::canCrouch).Tooltip("The player can crouch (slower, shorter capsule).");
		_info.AddProperty<M, float>("crouchedHalfHeight", &M::crouchedHalfHeight, 1.f, 1024.f).Tooltip("Half of the height of the crouched capsule, in pixels (the feet stay on the floor).").VisibleIf<M>([_platformer, _capsule](M& _c) { return _platformer(_c) && _capsule(_c) && _c.canCrouch; });
		_info.AddProperty<M, bool>("canSprint", &M::canSprint).Tooltip("The player can sprint.");
		_info.AddProperty<M, bool>("canDash", &M::canDash).Tooltip("The player can dash.");
		const auto _dash = [](M& _c) { return _c.canDash; };
		_info.AddProperty<M, float>("dashSpeed", &M::dashSpeed, 0.f, 10000.f).Tooltip("Speed of a dash, pixels per second.").VisibleIf<M>(_dash);
		_info.AddProperty<M, float>("dashDuration", &M::dashDuration, 0.01f, 2.f).Tooltip("Length of a dash, in seconds.").VisibleIf<M>(_dash);
		_info.AddProperty<M, float>("dashCooldown", &M::dashCooldown, 0.f, 10.f).Tooltip("Seconds before the next dash.").VisibleIf<M>(_dash);
		_info.AddProperty<M, int>("maxAirDashes", &M::maxAirDashes, 0.f, 10.f).Tooltip("Dashes in the air before landing again.").VisibleIf<M>([_platformer](M& _c) { return _platformer(_c) && _c.canDash; });
		_info.AddProperty<M, bool>("dashAllDirections", &M::dashAllDirections).Tooltip("Platformer: dashes up and down too (off: only left / right).").VisibleIf<M>([_platformer](M& _c) { return _platformer(_c) && _c.canDash; });

		// One-way platforms, top-down, animation, simulation
		_info.AddProperty<M, GameplayTag>("oneWayPlatformTag", &M::oneWayPlatformTag).Tooltip("Actors with this gameplay tag are crossed from below and stood on. Down + jump drops through them.").VisibleIf<M>(_platformer);
		_info.AddProperty<M, float>("dropThroughTime", &M::dropThroughTime, 0.f, 2.f).Tooltip("Seconds the one-way platforms are ignored after dropping through one.").VisibleIf<M>([_platformer](M& _c) { return _platformer(_c) && !_c.oneWayPlatformTag.IsNone(); });
		_info.AddProperty<M, bool>("rotateToMovement", &M::rotateToMovement).Tooltip("Top-down: the actor turns toward where it goes.").VisibleIf<M>(_topDown);
		_info.AddProperty<M, float>("rotationRate", &M::rotationRate, 0.f, 5000.f).Tooltip("Turning speed, degrees per second (0: at once).").VisibleIf<M>([_topDown](M& _c) { return _topDown(_c) && _c.rotateToMovement; });
		_info.AddProperty<M, float>("rotationOffset", &M::rotationOffset, -180.f, 180.f).Tooltip("Degrees added to the rotation (a picture drawn pointing up: 90).").VisibleIf<M>([_topDown](M& _c) { return _topDown(_c) && _c.rotateToMovement; });
		_info.AddProperty<M, bool>("driveAnimation", &M::driveAnimation).Tooltip("Sets the parameters of the actor's AnimationComponentSM that exist in its graph: Speed, VerticalSpeed, Grounded, Falling, Crouching, Sprinting, Dashing, WallSliding, Jump, Land.");
		_info.AddProperty<M, float>("maxSimulationTimeStep", &M::maxSimulationTimeStep, 0.004f, 0.1f).Tooltip("Longest step of the simulation in seconds: longer frames are cut in steps.");
		_info.AddProperty<M, bool>("enablePhysicsInteraction", &M::enablePhysicsInteraction).Tooltip("Pushes the dynamic bodies it walks into (by mass), is pushed by what hits it (a car), weighs on what it stands on. Its body becomes a dynamic capsule of its mass that follows it.");
		_info.AddProperty<M, float>("mass", &M::mass, 1.f, 10000.f).Tooltip("Mass of the player in kg: how hard it pushes crates and how far a hit throws it.").VisibleIf<M>([](M& _c) { return _c.enablePhysicsInteraction; });
		_info.AddProperty<M, float>("maxPushForce", &M::maxPushForce, 0.f, 100000.f).Tooltip("Strongest push in newtons (a person: 500 to 1000): a heavy crate goes slower, a parked car does not move.").VisibleIf<M>([](M& _c) { return _c.enablePhysicsInteraction; });

		// State (read only, while playing)
		_info.AddAccessor<M, int>("movementMode", [](M& _c) { return static_cast<int>(_c.GetMovementMode()); }, [](M&, const int&) {}, 0.f, 0.f, true).Tooltip("What it does now: walking, falling or top-down (read only).").Type(PropertyType::Enum, { "None", "Walking", "Falling", "TopDown" });
		_info.AddAccessor<M, FVector2>("velocity", [](M& _c) { return _c.GetVelocity(); }, [](M&, const FVector2&) {}, 0.f, 0.f, true).Tooltip("Current velocity, pixels per second (read only).");
		_info.AddAccessor<M, bool>("crouching", [](M& _c) { return _c.IsCrouching(); }, [](M&, const bool&) {}, 0.f, 0.f, true).Tooltip("Whether it is crouched now (read only).");
		_info.AddAccessor<M, bool>("sprinting", [](M& _c) { return _c.IsSprinting(); }, [](M&, const bool&) {}, 0.f, 0.f, true).Tooltip("Whether it sprints now (read only).");
		_info.AddAccessor<M, bool>("wallSliding", [](M& _c) { return _c.IsWallSliding(); }, [](M&, const bool&) {}, 0.f, 0.f, true).Tooltip("Whether it slides down a wall now (read only).");

		_info.AddProperty<M, EventList>("onJump", &M::onJumpCalls).Tooltip("Functions called at each jump (wall jumps too).");
		_info.AddProperty<M, EventList>("onLand", &M::onLandCalls).Tooltip("Functions called when it lands.");
		_info.AddProperty<M, EventList>("onDash", &M::onDashCalls).Tooltip("Functions called at each dash.");
		_info.AddProperty<M, EventList>("onWallJump", &M::onWallJumpCalls).Tooltip("Functions called at each wall jump.");
		_info.AddFunction<M>("Jump", [](M& _c) { _c.Jump(); });
		_info.AddFunction<M>("StopJumping", [](M& _c) { _c.StopJumping(); });
		_info.AddFunction<M>("Crouch", [](M& _c) { _c.Crouch(); });
		_info.AddFunction<M>("UnCrouch", [](M& _c) { _c.UnCrouch(); });
		_info.AddFunction<M>("StartSprint", [](M& _c) { _c.StartSprint(); });
		_info.AddFunction<M>("StopSprint", [](M& _c) { _c.StopSprint(); });
		_info.AddFunction<M>("Dash", [](M& _c) { _c.Dash(); });
		_info.AddFunction<M, FVector2>("AddMovementInput", [](M& _c, const FVector2& _v) { _c.AddMovementInput(_v); });
		_info.AddFunction<M, FVector2>("Launch", [](M& _c, const FVector2& _v) { _c.Launch(_v); });
		_info.AddFunction<M, bool>("SetMovementEnabled", [](M& _c, const bool& _v) { _c.movementEnabled = _v; });
		AddDebugProperty<M>(_info).Tooltip("Draws a debug outline of this component in the Viewport (Debug builds only, in the editor too).");	// the capsule (green on a floor, orange in the air), velocity, floor normal
	}

	{
		using V = VehicleMovementComponent;
		ClassInfo& _info = Describe("VehicleMovementComponent", "Component");	// a car like Unreal's Chaos Vehicle
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<V>(); };
		const auto _side = [](V& _c) { return static_cast<VehicleType>(_c.vehicleType) == VehicleType::SideView; };
		const auto _topDown = [](V& _c) { return static_cast<VehicleType>(_c.vehicleType) == VehicleType::TopDown; };
		const auto _addFloat = [&_info](const char* _name, float V::* _member, const float _min, const float _max)
		{
			return _info.AddProperty<V, float>(_name, _member, _min, _max);
		};

		// General
		_info.AddProperty<V, int>("vehicleType", &V::vehicleType, 0.f, 1.f).Tooltip("SideView: from the side, 2 wheels on suspensions, gravity and jumps. TopDown: from above, 4 steering wheels, drifts.").Type(PropertyType::Enum, { "SideView", "TopDown" });
		_info.AddProperty<V, bool>("vehicleEnabled", &V::vehicleEnabled).Tooltip("Off: no engine and the handbrake is on (the car stays where it is).");
		_info.AddProperty<V, bool>("useDefaultInput", &V::useDefaultInput).Tooltip("Reads the keyboard and the first gamepad itself. Off: a script calls SetThrottleInput, SetSteeringInput...");
		_info.AddProperty<V, int>("forwardDirection", &V::forwardDirection, 0.f, 3.f).Tooltip("Where the front of the car points in its picture (side view: Right or Left).").Type(PropertyType::Enum, { "Right", "Up", "Left", "Down" });
		_addFloat("mass", &V::mass, 0.f, 100000.f).Tooltip("Kilograms given to the chassis body (a car: 800 to 2000). 0: the mass of the body's shape.");
		_info.AddProperty<V, FVector2>("centerOfMassOffset", &V::centerOfMassOffset).Tooltip("Center of mass, in pixels from the actor's origin. Lower = steadier; toward the rear = wheelies (side view).");
		_info.AddProperty<V, int>("collisionChannels", &V::collisionChannels).Tooltip("What the wheels stand on (the chassis collides as its PhysicsComponent says).").Type(PropertyType::Flags, ChannelNames());

		// Wheels
		_info.AddProperty<V, FVector2>("frontWheelPosition", &V::frontWheelPosition).Tooltip("Center of the front wheel on the car, in pixels, as placed in the editor: the car rests there. Top-down: the right wheel, the left one is mirrored.");
		_info.AddProperty<V, FVector2>("rearWheelPosition", &V::rearWheelPosition).Tooltip("Center of the rear wheel on the car, in pixels (top-down: the right one, mirrored for the left).");
		_addFloat("wheelRadius", &V::wheelRadius, 1.f, 512.f).Tooltip("Radius of the wheels, in pixels (100 px = 1 m).");
		_addFloat("wheelMass", &V::wheelMass, 0.5f, 500.f).Tooltip("Mass of a wheel in kg: lighter wheels spin up and lock faster.");
		_addFloat("frontGrip", &V::frontGrip, 0.f, 4.f).Tooltip("Friction of the front tires (1 = road tire, 0.3 = ice, 1.5 = racing slick).");
		_addFloat("rearGrip", &V::rearGrip, 0.f, 4.f).Tooltip("Friction of the rear tires. Less than the front = the rear slides first (oversteer).");
		_addFloat("slidingFriction", &V::slidingFriction, 0.f, 1.f).Tooltip("Part of the grip left once a tire slides (burnout, locked wheel, drift). 1 = no loss.");
		_addFloat("peakSlipAngle", &V::peakSlipAngle, 0.5f, 45.f).Tooltip("Sideways slip angle (degrees) where the grip starts to drop: small = sharp, large = forgiving.").VisibleIf<V>(_topDown);
		_addFloat("rollingResistance", &V::rollingResistance, 0.f, 0.5f).Tooltip("Slows the rolling wheels (0.015 = tarmac, 0.1 = sand).");
		_info.AddProperty<V, std::string>("wheelTexture", &V::wheelTexture).Tooltip("Picture of a wheel: at Play, a sprite is made for each empty wheel slot below and follows its wheel.").Type(PropertyType::Texture);
		_info.AddProperty<V, Actor*>("frontLeftWheel", &V::frontLeftWheel).Tooltip("Actor drawn as this wheel (placed and turned every frame). Side view: the front wheel.");
		_info.AddProperty<V, Actor*>("frontRightWheel", &V::frontRightWheel).Tooltip("Actor drawn as the front right wheel (top-down).").VisibleIf<V>(_topDown);
		_info.AddProperty<V, Actor*>("rearLeftWheel", &V::rearLeftWheel).Tooltip("Actor drawn as this wheel. Side view: the rear wheel.");
		_info.AddProperty<V, Actor*>("rearRightWheel", &V::rearRightWheel).Tooltip("Actor drawn as the rear right wheel (top-down).").VisibleIf<V>(_topDown);

		// Suspension and air (side view)
		_info.AddProperty<V, int>("suspensionSweep", &V::suspensionSweep, 0.f, 1.f).Tooltip("How a wheel finds the ground: Raycast (a line, cheaper) or Circle (the whole wheel: better on bumps and edges).").Type(PropertyType::Enum, { "Raycast", "Circle" }).VisibleIf<V>(_side);
		_addFloat("suspensionMaxRaise", &V::suspensionMaxRaise, 0.f, 256.f).VisibleIf<V>(_side).Tooltip("Pixels a wheel can go up from where it is placed (bumps, landings).");
		_addFloat("suspensionMaxDrop", &V::suspensionMaxDrop, 0.f, 256.f).VisibleIf<V>(_side).Tooltip("Pixels a wheel can go down from where it is placed (holes, jumps).");
		_addFloat("suspensionFrequency", &V::suspensionFrequency, 0.2f, 10.f).VisibleIf<V>(_side).Tooltip("Stiffness as a bounce frequency in Hz: 1.5 = soft car, 3 = sport, 5 = kart.");
		_addFloat("suspensionDampingRatio", &V::suspensionDampingRatio, 0.f, 2.f).VisibleIf<V>(_side).Tooltip("Damping: 0.3 bounces, 0.6 = a car, 1 = no bounce at all.");
		_addFloat("airControl", &V::airControl, 0.f, 2000.f).VisibleIf<V>(_side).Tooltip("Lean in the air, degrees / s / s: throttle lifts the nose, brake lowers it.");
		_addFloat("maxAirAngularSpeed", &V::maxAirAngularSpeed, 0.f, 2000.f).VisibleIf<V>(_side).Tooltip("Fastest rotation the lean can give in the air, degrees / s.");

		// Engine
		_addFloat("maxTorque", &V::maxTorque, 0.f, 10000.f).Tooltip("Engine torque at the top of the curve, N.m (a city car 150, a sports car 450).");
		_addFloat("maxRPM", &V::maxRPM, 500.f, 25000.f).Tooltip("Highest engine speed: the rev limiter cuts the torque there.");
		_addFloat("idleRPM", &V::idleRPM, 0.f, 5000.f).Tooltip("Engine speed with no throttle (the clutch slips under it at a start).");
		_info.AddProperty<V, std::string>("torqueCurve", &V::torqueCurve).Tooltip("Torque along the RPM: rpm:torque pairs as fractions of maxRPM and maxTorque, separated by ';'. Hidden when engineTorqueCurve is set.").VisibleIf<V>([](V& _c) { return _c.engineTorqueCurve.name.empty(); });
		_info.AddProperty<V, CurveFloat>("engineTorqueCurve", &V::engineTorqueCurve).Tooltip("Optional Float curve that replaces torqueCurve: time = rpm / maxRPM (0 to 1), value = torque / maxTorque (1 = maxTorque).");
		_addFloat("engineBrakeTorque", &V::engineBrakeTorque, 0.f, 2000.f).Tooltip("Torque the engine holds back with when the throttle is released (engine braking).");
		_addFloat("engineRevUpRate", &V::engineRevUpRate, 0.f, 100000.f).Tooltip("RPM per second the engine gains when nothing holds it (neutral, gear change).");
		_addFloat("engineRevDownRate", &V::engineRevDownRate, 0.f, 100000.f).Tooltip("RPM per second the engine loses when nothing holds it.");

		// Transmission and differential
		_info.AddProperty<V, bool>("automaticTransmission", &V::automaticTransmission).Tooltip("Changes gear by itself. Off: manual (ShiftUp / ShiftDown, keys Left Shift / Left Ctrl).");
		_info.AddProperty<V, std::string>("gearRatios", &V::gearRatios).Tooltip("Ratio of each forward gear, first to last, separated by ';' (a bigger ratio = more push, less speed).");
		_addFloat("reverseGearRatio", &V::reverseGearRatio, 0.1f, 20.f).Tooltip("Ratio of the reverse gear.");
		_addFloat("finalDriveRatio", &V::finalDriveRatio, 0.1f, 20.f).Tooltip("Ratio of the differential: multiplies every gear.");
		_addFloat("changeUpRPM", &V::changeUpRPM, 500.f, 25000.f).Tooltip("Automatic: shifts up above this engine speed (with throttle).").VisibleIf<V>([](V& _c) { return _c.automaticTransmission; });
		_addFloat("changeDownRPM", &V::changeDownRPM, 0.f, 25000.f).Tooltip("Automatic: shifts down when the engine falls under this speed.").VisibleIf<V>([](V& _c) { return _c.automaticTransmission; });
		_addFloat("gearChangeTime", &V::gearChangeTime, 0.f, 2.f).Tooltip("Seconds a gear change takes (no drive meanwhile). 0 = instant.");
		_addFloat("transmissionEfficiency", &V::transmissionEfficiency, 0.1f, 1.f).Tooltip("Part of the engine torque that reaches the wheels.");
		_info.AddProperty<V, bool>("brakeToReverse", &V::brakeToReverse).Tooltip("Automatic: holding brake once stopped engages reverse (then throttle brakes), like Unreal.").VisibleIf<V>([](V& _c) { return _c.automaticTransmission; });
		_info.AddProperty<V, int>("driveType", &V::driveType, 0.f, 2.f).Tooltip("Which wheels the engine turns: rear (drifts), front (stable) or all (grip).").Type(PropertyType::Enum, { "RearWheelDrive", "FrontWheelDrive", "AllWheelDrive" });
		_addFloat("frontTorqueSplit", &V::frontTorqueSplit, 0.f, 1.f).Tooltip("All-wheel drive: part of the torque sent to the front wheels.").VisibleIf<V>([](V& _c) { return static_cast<VehicleDrive>(_c.driveType) == VehicleDrive::AllWheelDrive; });

		// Steering (top-down)
		_addFloat("maxSteerAngle", &V::maxSteerAngle, 0.f, 80.f).VisibleIf<V>(_topDown).Tooltip("Steering angle of the front wheels at full lock, degrees.");
		_addFloat("steeringRiseRate", &V::steeringRiseRate, 0.f, 50.f).VisibleIf<V>(_topDown).Tooltip("How fast the steering reaches full lock (input per second; 0 = at once).");
		_addFloat("steeringReturnRate", &V::steeringReturnRate, 0.f, 50.f).VisibleIf<V>(_topDown).Tooltip("How fast the steering comes back to the center (0 = at once).");
		_addFloat("highSpeedSteerFactor", &V::highSpeedSteerFactor, 0.f, 1.f).VisibleIf<V>([_topDown](V& _c) { return _topDown(_c) && _c.steerAngleBySpeed.name.empty(); }).Tooltip("Part of the steering angle left at highSpeedSteerSpeed (calmer at speed).");	// replaced by steerAngleBySpeed
		_addFloat("highSpeedSteerSpeed", &V::highSpeedSteerSpeed, 1.f, 500.f).VisibleIf<V>([_topDown](V& _c) { return _topDown(_c) && _c.steerAngleBySpeed.name.empty(); }).Tooltip("Speed (km/h) where the steering is reduced to highSpeedSteerFactor.");	// replaced by steerAngleBySpeed
		_addFloat("ackermannAccuracy", &V::ackermannAccuracy, 0.f, 1.f).VisibleIf<V>(_topDown).Tooltip("1: the inner front wheel turns more than the outer one (no tire scrub). 0: both the same.");
		_info.AddProperty<V, CurveFloat>("steerAngleBySpeed", &V::steerAngleBySpeed).Tooltip("Optional Float curve that replaces highSpeedSteerFactor and highSpeedSteerSpeed: time = speed in km/h, value = part of maxSteerAngle left (1 = all).").VisibleIf<V>(_topDown);

		// Brakes
		_addFloat("brakeTorque", &V::brakeTorque, 0.f, 20000.f).Tooltip("Braking torque per wheel, N.m.");
		_addFloat("frontBrakeBias", &V::frontBrakeBias, 0.f, 1.f).Tooltip("Part of the braking done by the front wheels (0.6 = 60 %).");
		_addFloat("handbrakeTorque", &V::handbrakeTorque, 0.f, 20000.f).Tooltip("Torque of the handbrake on the rear wheels (it locks them: not limited by the ABS).");
		_addFloat("handbrakeGrip", &V::handbrakeGrip, 0.f, 1.f).Tooltip("Top-down: sideways grip left on the rear with the handbrake (low = the rear slides out: drift).").VisibleIf<V>(_topDown);
		_info.AddProperty<V, bool>("absEnabled", &V::absEnabled).Tooltip("Anti-lock brakes: the brakes never ask more than the tire holds (no skid, it still steers).");
		_info.AddProperty<V, bool>("tractionControl", &V::tractionControl).Tooltip("The engine never asks more than the tire holds (no burnout, no wheelspin).");
		_info.AddProperty<V, bool>("autoHoldBrake", &V::autoHoldBrake).Tooltip("Stopped without throttle or brake: the brakes hold the car (it does not roll down a slope).");

		// Aerodynamics and weight
		_addFloat("dragCoefficient", &V::dragCoefficient, 0.f, 20.f).Tooltip("Air drag, newtons per (m/s)^2: sets the top speed with the engine power.");
		_addFloat("downforceCoefficient", &V::downforceCoefficient, 0.f, 20.f).Tooltip("Downforce, newtons per (m/s)^2: more grip at speed (side view: presses the car on the ground).");
		_addFloat("topDownGravity", &V::topDownGravity, 1.f, 10000.f).Tooltip("Top-down: the weight pressing the tires on the ground, px / s / s (box2d gravity is off for the car).").VisibleIf<V>(_topDown);
		_addFloat("centerOfMassHeight", &V::centerOfMassHeight, 0.f, 512.f).Tooltip("Top-down: height of the center of mass in pixels: weight goes to the front when braking, outside in turns.").VisibleIf<V>(_topDown);
		_info.AddProperty<V, bool>("driveAnimation", &V::driveAnimation).Tooltip("Sets the AnimationComponentSM parameters its graph has: Speed, ForwardSpeed, RPM, Gear, Throttle, Brake, Steering, Grounded, Drifting.");

		// State (read only, while playing)
		_info.AddAccessor<V, float>("speedKmh", [](V& _c) { return static_cast<float>(_c.GetForwardSpeed()); }, [](V&, const float&) {}, 0.f, 0.f, true).Tooltip("Speed along the front of the car, km/h (negative backwards). Read only.");
		_info.AddAccessor<V, float>("engineRPM", [](V& _c) { return static_cast<float>(_c.GetEngineRPM()); }, [](V&, const float&) {}, 0.f, 0.f, true).Tooltip("Engine speed now. Read only.");
		_info.AddAccessor<V, int>("currentGear", [](V& _c) { return _c.GetCurrentGear(); }, [](V&, const int&) {}, 0.f, 0.f, true).Tooltip("Gear now: -1 reverse, 0 neutral, 1.. forward. Read only.");
		_info.AddAccessor<V, int>("wheelsOnGround", [](V& _c) { return _c.GetWheelsOnGround(); }, [](V&, const int&) {}, 0.f, 0.f, true).Tooltip("Wheels touching the ground now. Read only.");
		_info.AddAccessor<V, bool>("drifting", [](V& _c) { return _c.IsDrifting(); }, [](V&, const bool&) {}, 0.f, 0.f, true).Tooltip("The rear slides sideways (top-down) or a wheel spins / is locked (side view). Read only.");

		_info.AddProperty<V, EventList>("onGearChange", &V::onGearChangeCalls).Tooltip("Functions called after each gear change.");
		_info.AddProperty<V, EventList>("onLand", &V::onLandCalls).Tooltip("Functions called when all wheels touch the ground again after a jump.").VisibleIf<V>(_side);
		_info.AddProperty<V, EventList>("onAirborne", &V::onAirborneCalls).Tooltip("Functions called when no wheel has touched the ground for a moment.").VisibleIf<V>(_side);
		_info.AddFunction<V, float>("SetThrottleInput", [](V& _c, const float& _v) { _c.SetThrottleInput(_v); });
		_info.AddFunction<V, float>("SetBrakeInput", [](V& _c, const float& _v) { _c.SetBrakeInput(_v); });
		_info.AddFunction<V, float>("SetSteeringInput", [](V& _c, const float& _v) { _c.SetSteeringInput(_v); });
		_info.AddFunction<V, bool>("SetHandbrakeInput", [](V& _c, const bool& _v) { _c.SetHandbrakeInput(_v); });
		_info.AddFunction<V, bool>("SetParked", [](V& _c, const bool& _v) { _c.SetParked(_v); });
		_info.AddFunction<V>("ShiftUp", [](V& _c) { _c.ShiftUp(); });
		_info.AddFunction<V>("ShiftDown", [](V& _c) { _c.ShiftDown(); });
		_info.AddFunction<V, int>("SetTargetGear", [](V& _c, const int& _v) { _c.SetTargetGear(_v); });
		_info.AddFunction<V, bool>("SetVehicleEnabled", [](V& _c, const bool& _v) { _c.vehicleEnabled = _v; });
		AddDebugProperty<V>(_info).Tooltip("Draws a debug outline of this component in the Viewport (Debug builds only, in the editor too).");	// wheels, suspensions, tire forces, center of mass, velocity
	}
	}
}
