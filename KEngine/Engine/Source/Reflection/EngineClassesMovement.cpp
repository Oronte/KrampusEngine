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
		_info.AddProperty<P, bool>("autoActivate", &P::autoActivate);
		_info.AddProperty<P, bool>("simulationEnabled", &P::simulationEnabled);
		_info.AddProperty<P, float>("initialSpeed", &P::initialSpeed, 0.f, 10000.f);
		_info.AddProperty<P, float>("maxSpeed", &P::maxSpeed, 0.f, 20000.f);
		_info.AddProperty<P, FVector2>("velocity", &P::velocity);
		_info.AddProperty<P, bool>("initialVelocityInLocalSpace", &P::initialVelocityInLocalSpace);
		_info.AddProperty<P, bool>("rotationFollowsVelocity", &P::rotationFollowsVelocity);
		_info.AddProperty<P, float>("rotationOffset", &P::rotationOffset, -180.f, 180.f);
		_info.SetLastPropertyVisible<P>([](P& _c) { return _c.rotationFollowsVelocity; });
		_info.AddProperty<P, float>("gravityScale", &P::gravityScale, -5.f, 5.f);

		// Collision
		_info.AddProperty<P, bool>("sweepCollision", &P::sweepCollision);
		_info.AddProperty<P, int>("collisionChannels", &P::collisionChannels);
		_info.SetLastPropertyType(PropertyType::Flags, ChannelNames());
		_info.AddProperty<P, bool>("useOwnerShape", &P::useOwnerShape);
		_info.AddProperty<P, float>("collisionRadius", &P::collisionRadius, 0.f, 512.f);
		_info.SetLastPropertyVisible<P>([](P& _c) { return !_c.useOwnerShape || !_c.GetOwner()->GetComponent<PhysicsComponent>(); });
		_info.AddProperty<P, Actor*>("ignoredActor", &P::ignoredActor);
		_info.AddProperty<P, bool>("destroyOnStop", &P::destroyOnStop);

		// Bounce
		_info.AddProperty<P, bool>("shouldBounce", &P::shouldBounce);
		_info.AddProperty<P, float>("bounciness", &P::bounciness, 0.f, 1.f);
		_info.SetLastPropertyVisible<P>(_bounce);
		_info.AddProperty<P, float>("friction", &P::friction, 0.f, 1.f);
		_info.SetLastPropertyVisible<P>(_bounce);
		_info.AddProperty<P, bool>("bounceAngleAffectsFriction", &P::bounceAngleAffectsFriction);
		_info.SetLastPropertyVisible<P>(_bounce);
		_info.AddProperty<P, float>("minFrictionFraction", &P::minFrictionFraction, 0.f, 1.f);
		_info.SetLastPropertyVisible<P>([](P& _c) { return _c.shouldBounce && _c.bounceAngleAffectsFriction; });
		_info.AddProperty<P, float>("bounceVelocityStopSimulatingThreshold", &P::bounceVelocityStopSimulatingThreshold, 0.f, 500.f);
		_info.SetLastPropertyVisible<P>(_bounce);
		_info.AddProperty<P, int>("maxBounces", &P::maxBounces, 0.f, 100.f);
		_info.SetLastPropertyVisible<P>(_bounce);

		// Homing
		_info.AddProperty<P, bool>("isHomingProjectile", &P::isHomingProjectile);
		_info.AddProperty<P, float>("homingAccelerationMagnitude", &P::homingAccelerationMagnitude, 0.f, 50000.f);
		_info.SetLastPropertyVisible<P>(_homing);
		_info.AddProperty<P, Actor*>("homingTarget", &P::homingTarget);
		_info.SetLastPropertyVisible<P>(_homing);
		_info.AddProperty<P, GameplayTag>("homingTargetTag", &P::homingTargetTag);
		_info.SetLastPropertyVisible<P>(_homing);
		_info.AddProperty<P, float>("homingSearchRadius", &P::homingSearchRadius, 0.f, 10000.f);
		_info.SetLastPropertyVisible<P>([](P& _c) { return _c.isHomingProjectile && !_c.homingTargetTag.IsNone(); });

		// Constraint, fluids, sub-stepping
		_info.AddProperty<P, bool>("constrainToPlane", &P::constrainToPlane);
		_info.AddProperty<P, FVector2>("planeConstraintNormal", &P::planeConstraintNormal);
		_info.SetLastPropertyVisible<P>([](P& _c) { return _c.constrainToPlane; });
		_info.AddProperty<P, float>("buoyancy", &P::buoyancy, 0.f, 2.f);
		_info.AddProperty<P, float>("fluidFriction", &P::fluidFriction, 0.f, 10.f);
		_info.AddProperty<P, bool>("forceSubStepping", &P::forceSubStepping);
		_info.AddProperty<P, float>("maxSimulationTimeStep", &P::maxSimulationTimeStep, 0.0166f, 0.5f);
		_info.SetLastPropertyVisible<P>([](P& _c) { return _c.forceSubStepping; });
		_info.AddProperty<P, int>("maxSimulationIterations", &P::maxSimulationIterations, 1.f, 25.f);
		_info.AddProperty<P, float>("debugPredictionTime", &P::debugPredictionTime, 0.f, 10.f);

		// State (read only, while playing)
		_info.AddAccessor<P, float>("speed", [](P& _c) { return static_cast<float>(_c.GetSpeed()); }, [](P&, const float&) {}, 0.f, 0.f, true);
		_info.AddAccessor<P, bool>("simulating", [](P& _c) { return _c.IsSimulating(); }, [](P&, const bool&) {}, 0.f, 0.f, true);
		_info.AddAccessor<P, bool>("sliding", [](P& _c) { return _c.IsSliding(); }, [](P&, const bool&) {}, 0.f, 0.f, true);
		_info.AddAccessor<P, int>("bounceCount", [](P& _c) { return _c.GetBounceCount(); }, [](P&, const int&) {}, 0.f, 0.f, true);

		_info.AddProperty<P, EventList>("onBounce", &P::onBounceCalls);
		_info.AddProperty<P, EventList>("onStop", &P::onStopCalls);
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
		AddDebugProperty<P>(_info);	// velocity + predicted path (orange), in the editor too
	}

	{
		using M = PlayerMovementComponent;
		ClassInfo& _info = Describe("PlayerMovementComponent", "Component");	// moves a player: platformer or top-down (Unreal's CharacterMovement)
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<M>(); };
		const auto _platformer = [](M& _c) { return _c.movementType == static_cast<int>(PlayerMovementType::Platformer); };
		const auto _topDown = [](M& _c) { return _c.movementType == static_cast<int>(PlayerMovementType::TopDown); };
		const auto _capsule = [](M& _c) { return !_c.useOwnerShape || !_c.GetOwner()->GetComponent<PhysicsComponent>(); };

		// General
		_info.AddProperty<M, int>("movementType", &M::movementType, 0.f, 1.f);
		_info.SetLastPropertyType(PropertyType::Enum, { "Platformer", "TopDown" });
		_info.AddProperty<M, bool>("movementEnabled", &M::movementEnabled);
		_info.AddProperty<M, bool>("useDefaultInput", &M::useDefaultInput);
		_info.AddProperty<M, float>("inputDeadZone", &M::inputDeadZone, 0.f, 0.9f);
		_info.AddProperty<M, bool>("useOwnerShape", &M::useOwnerShape);
		_info.AddProperty<M, float>("capsuleRadius", &M::capsuleRadius, 1.f, 512.f);
		_info.SetLastPropertyVisible<M>(_capsule);
		_info.AddProperty<M, float>("capsuleHalfHeight", &M::capsuleHalfHeight, 1.f, 1024.f);
		_info.SetLastPropertyVisible<M>([_capsule, _platformer](M& _c) { return _capsule(_c) && _platformer(_c); });
		_info.AddProperty<M, int>("collisionChannels", &M::collisionChannels);
		_info.SetLastPropertyType(PropertyType::Flags, ChannelNames());

		// Ground / plane
		_info.AddProperty<M, float>("maxWalkSpeed", &M::maxWalkSpeed, 0.f, 5000.f);
		_info.AddProperty<M, float>("maxSprintSpeed", &M::maxSprintSpeed, 0.f, 5000.f);
		_info.AddProperty<M, float>("maxCrouchSpeed", &M::maxCrouchSpeed, 0.f, 5000.f);
		_info.AddProperty<M, float>("acceleration", &M::acceleration, 0.f, 50000.f);
		_info.AddProperty<M, float>("deceleration", &M::deceleration, 0.f, 50000.f);
		_info.AddProperty<M, float>("turnAroundMultiplier", &M::turnAroundMultiplier, 1.f, 10.f);
		_info.AddProperty<M, float>("walkableFloorAngle", &M::walkableFloorAngle, 0.f, 89.f);
		_info.SetLastPropertyVisible<M>(_platformer);
		_info.AddProperty<M, float>("maxStepHeight", &M::maxStepHeight, 0.f, 128.f);
		_info.SetLastPropertyVisible<M>(_platformer);
		_info.AddProperty<M, bool>("canWalkOffLedges", &M::canWalkOffLedges);
		_info.SetLastPropertyVisible<M>(_platformer);
		_info.AddProperty<M, bool>("canWalkOffLedgesWhenCrouching", &M::canWalkOffLedgesWhenCrouching);
		_info.SetLastPropertyVisible<M>(_platformer);
		_info.AddProperty<M, bool>("impartPlatformVelocity", &M::impartPlatformVelocity);
		_info.SetLastPropertyVisible<M>(_platformer);

		// Jump and air
		const std::pair<const char*, float M::*> _airFloats[] =
		{
			{ "jumpHeight", &M::jumpHeight }, { "jumpCutMultiplier", &M::jumpCutMultiplier }, { "coyoteTime", &M::coyoteTime },
			{ "jumpBufferTime", &M::jumpBufferTime }, { "airControl", &M::airControl }, { "airDeceleration", &M::airDeceleration },
			{ "gravityScale", &M::gravityScale }, { "fallGravityMultiplier", &M::fallGravityMultiplier }, { "maxFallSpeed", &M::maxFallSpeed },
		};
		_info.AddProperty<M, int>("maxJumpCount", &M::maxJumpCount, 0.f, 10.f);
		_info.SetLastPropertyVisible<M>(_platformer);
		_info.AddProperty<M, bool>("variableJumpHeight", &M::variableJumpHeight);
		_info.SetLastPropertyVisible<M>(_platformer);
		for (const auto& [_name, _member] : _airFloats)
		{
			_info.AddProperty<M, float>(_name, _member);
			_info.SetLastPropertyVisible<M>(_platformer);
		}

		// Walls
		_info.AddProperty<M, bool>("wallSlide", &M::wallSlide);
		_info.SetLastPropertyVisible<M>(_platformer);
		_info.AddProperty<M, float>("wallSlideSpeed", &M::wallSlideSpeed, 0.f, 2000.f);
		_info.SetLastPropertyVisible<M>([_platformer](M& _c) { return _platformer(_c) && _c.wallSlide; });
		_info.AddProperty<M, bool>("wallJump", &M::wallJump);
		_info.SetLastPropertyVisible<M>(_platformer);
		_info.AddProperty<M, FVector2>("wallJumpVelocity", &M::wallJumpVelocity);
		_info.SetLastPropertyVisible<M>([_platformer](M& _c) { return _platformer(_c) && _c.wallJump; });
		_info.AddProperty<M, float>("wallJumpInputLockTime", &M::wallJumpInputLockTime, 0.f, 2.f);
		_info.SetLastPropertyVisible<M>([_platformer](M& _c) { return _platformer(_c) && _c.wallJump; });

		// Crouch, sprint, dash
		_info.AddProperty<M, bool>("canCrouch", &M::canCrouch);
		_info.AddProperty<M, float>("crouchedHalfHeight", &M::crouchedHalfHeight, 1.f, 1024.f);
		_info.SetLastPropertyVisible<M>([_platformer, _capsule](M& _c) { return _platformer(_c) && _capsule(_c) && _c.canCrouch; });
		_info.AddProperty<M, bool>("canSprint", &M::canSprint);
		_info.AddProperty<M, bool>("canDash", &M::canDash);
		const auto _dash = [](M& _c) { return _c.canDash; };
		_info.AddProperty<M, float>("dashSpeed", &M::dashSpeed, 0.f, 10000.f);
		_info.SetLastPropertyVisible<M>(_dash);
		_info.AddProperty<M, float>("dashDuration", &M::dashDuration, 0.01f, 2.f);
		_info.SetLastPropertyVisible<M>(_dash);
		_info.AddProperty<M, float>("dashCooldown", &M::dashCooldown, 0.f, 10.f);
		_info.SetLastPropertyVisible<M>(_dash);
		_info.AddProperty<M, int>("maxAirDashes", &M::maxAirDashes, 0.f, 10.f);
		_info.SetLastPropertyVisible<M>([_platformer](M& _c) { return _platformer(_c) && _c.canDash; });
		_info.AddProperty<M, bool>("dashAllDirections", &M::dashAllDirections);
		_info.SetLastPropertyVisible<M>([_platformer](M& _c) { return _platformer(_c) && _c.canDash; });

		// One-way platforms, top-down, animation, simulation
		_info.AddProperty<M, GameplayTag>("oneWayPlatformTag", &M::oneWayPlatformTag);
		_info.SetLastPropertyVisible<M>(_platformer);
		_info.AddProperty<M, float>("dropThroughTime", &M::dropThroughTime, 0.f, 2.f);
		_info.SetLastPropertyVisible<M>([_platformer](M& _c) { return _platformer(_c) && !_c.oneWayPlatformTag.IsNone(); });
		_info.AddProperty<M, bool>("rotateToMovement", &M::rotateToMovement);
		_info.SetLastPropertyVisible<M>(_topDown);
		_info.AddProperty<M, float>("rotationRate", &M::rotationRate, 0.f, 5000.f);
		_info.SetLastPropertyVisible<M>([_topDown](M& _c) { return _topDown(_c) && _c.rotateToMovement; });
		_info.AddProperty<M, float>("rotationOffset", &M::rotationOffset, -180.f, 180.f);
		_info.SetLastPropertyVisible<M>([_topDown](M& _c) { return _topDown(_c) && _c.rotateToMovement; });
		_info.AddProperty<M, bool>("driveAnimation", &M::driveAnimation);
		_info.AddProperty<M, float>("maxSimulationTimeStep", &M::maxSimulationTimeStep, 0.004f, 0.1f);
		_info.AddProperty<M, bool>("enablePhysicsInteraction", &M::enablePhysicsInteraction);
		_info.AddProperty<M, float>("mass", &M::mass, 1.f, 10000.f);
		_info.SetLastPropertyVisible<M>([](M& _c) { return _c.enablePhysicsInteraction; });
		_info.AddProperty<M, float>("maxPushForce", &M::maxPushForce, 0.f, 100000.f);
		_info.SetLastPropertyVisible<M>([](M& _c) { return _c.enablePhysicsInteraction; });

		// State (read only, while playing)
		_info.AddAccessor<M, int>("movementMode", [](M& _c) { return static_cast<int>(_c.GetMovementMode()); }, [](M&, const int&) {}, 0.f, 0.f, true);
		_info.SetLastPropertyType(PropertyType::Enum, { "None", "Walking", "Falling", "TopDown" });
		_info.AddAccessor<M, FVector2>("velocity", [](M& _c) { return _c.GetVelocity(); }, [](M&, const FVector2&) {}, 0.f, 0.f, true);
		_info.AddAccessor<M, bool>("crouching", [](M& _c) { return _c.IsCrouching(); }, [](M&, const bool&) {}, 0.f, 0.f, true);
		_info.AddAccessor<M, bool>("sprinting", [](M& _c) { return _c.IsSprinting(); }, [](M&, const bool&) {}, 0.f, 0.f, true);
		_info.AddAccessor<M, bool>("wallSliding", [](M& _c) { return _c.IsWallSliding(); }, [](M&, const bool&) {}, 0.f, 0.f, true);

		_info.AddProperty<M, EventList>("onJump", &M::onJumpCalls);
		_info.AddProperty<M, EventList>("onLand", &M::onLandCalls);
		_info.AddProperty<M, EventList>("onDash", &M::onDashCalls);
		_info.AddProperty<M, EventList>("onWallJump", &M::onWallJumpCalls);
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
		AddDebugProperty<M>(_info);	// the capsule (green on a floor, orange in the air), velocity, floor normal
	}

	{
		using V = VehicleMovementComponent;
		ClassInfo& _info = Describe("VehicleMovementComponent", "Component");	// a car like Unreal's Chaos Vehicle
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<V>(); };
		const auto _side = [](V& _c) { return static_cast<VehicleType>(_c.vehicleType) == VehicleType::SideView; };
		const auto _topDown = [](V& _c) { return static_cast<VehicleType>(_c.vehicleType) == VehicleType::TopDown; };
		const auto _addFloat = [&_info](const char* _name, float V::* _member, const float _min, const float _max)
		{
			_info.AddProperty<V, float>(_name, _member, _min, _max);
		};

		// General
		_info.AddProperty<V, int>("vehicleType", &V::vehicleType, 0.f, 1.f);
		_info.SetLastPropertyType(PropertyType::Enum, { "SideView", "TopDown" });
		_info.AddProperty<V, bool>("vehicleEnabled", &V::vehicleEnabled);
		_info.AddProperty<V, bool>("useDefaultInput", &V::useDefaultInput);
		_info.AddProperty<V, int>("forwardDirection", &V::forwardDirection, 0.f, 3.f);
		_info.SetLastPropertyType(PropertyType::Enum, { "Right", "Up", "Left", "Down" });
		_addFloat("mass", &V::mass, 0.f, 100000.f);
		_info.AddProperty<V, FVector2>("centerOfMassOffset", &V::centerOfMassOffset);
		_info.AddProperty<V, int>("collisionChannels", &V::collisionChannels);
		_info.SetLastPropertyType(PropertyType::Flags, ChannelNames());

		// Wheels
		_info.AddProperty<V, FVector2>("frontWheelPosition", &V::frontWheelPosition);
		_info.AddProperty<V, FVector2>("rearWheelPosition", &V::rearWheelPosition);
		_addFloat("wheelRadius", &V::wheelRadius, 1.f, 512.f);
		_addFloat("wheelMass", &V::wheelMass, 0.5f, 500.f);
		_addFloat("frontGrip", &V::frontGrip, 0.f, 4.f);
		_addFloat("rearGrip", &V::rearGrip, 0.f, 4.f);
		_addFloat("slidingFriction", &V::slidingFriction, 0.f, 1.f);
		_addFloat("peakSlipAngle", &V::peakSlipAngle, 0.5f, 45.f);
		_info.SetLastPropertyVisible<V>(_topDown);
		_addFloat("rollingResistance", &V::rollingResistance, 0.f, 0.5f);
		_info.AddProperty<V, std::string>("wheelTexture", &V::wheelTexture);
		_info.SetLastPropertyType(PropertyType::Texture);
		_info.AddProperty<V, Actor*>("frontLeftWheel", &V::frontLeftWheel);
		_info.AddProperty<V, Actor*>("frontRightWheel", &V::frontRightWheel);
		_info.SetLastPropertyVisible<V>(_topDown);
		_info.AddProperty<V, Actor*>("rearLeftWheel", &V::rearLeftWheel);
		_info.AddProperty<V, Actor*>("rearRightWheel", &V::rearRightWheel);
		_info.SetLastPropertyVisible<V>(_topDown);

		// Suspension and air (side view)
		_info.AddProperty<V, int>("suspensionSweep", &V::suspensionSweep, 0.f, 1.f);
		_info.SetLastPropertyType(PropertyType::Enum, { "Raycast", "Circle" });
		_info.SetLastPropertyVisible<V>(_side);
		const std::tuple<const char*, float V::*, float, float> _sideFloats[] =
		{
			{ "suspensionMaxRaise", &V::suspensionMaxRaise, 0.f, 256.f }, { "suspensionMaxDrop", &V::suspensionMaxDrop, 0.f, 256.f },
			{ "suspensionFrequency", &V::suspensionFrequency, 0.2f, 10.f }, { "suspensionDampingRatio", &V::suspensionDampingRatio, 0.f, 2.f },
			{ "airControl", &V::airControl, 0.f, 2000.f }, { "maxAirAngularSpeed", &V::maxAirAngularSpeed, 0.f, 2000.f },
		};
		for (const auto& [_name, _member, _min, _max] : _sideFloats)
		{
			_addFloat(_name, _member, _min, _max);
			_info.SetLastPropertyVisible<V>(_side);
		}

		// Engine
		_addFloat("maxTorque", &V::maxTorque, 0.f, 10000.f);
		_addFloat("maxRPM", &V::maxRPM, 500.f, 25000.f);
		_addFloat("idleRPM", &V::idleRPM, 0.f, 5000.f);
		_info.AddProperty<V, std::string>("torqueCurve", &V::torqueCurve);
		_info.SetLastPropertyVisible<V>([](V& _c) { return _c.engineTorqueCurve.name.empty(); });
		_info.AddProperty<V, CurveFloat>("engineTorqueCurve", &V::engineTorqueCurve);
		_addFloat("engineBrakeTorque", &V::engineBrakeTorque, 0.f, 2000.f);
		_addFloat("engineRevUpRate", &V::engineRevUpRate, 0.f, 100000.f);
		_addFloat("engineRevDownRate", &V::engineRevDownRate, 0.f, 100000.f);

		// Transmission and differential
		_info.AddProperty<V, bool>("automaticTransmission", &V::automaticTransmission);
		_info.AddProperty<V, std::string>("gearRatios", &V::gearRatios);
		_addFloat("reverseGearRatio", &V::reverseGearRatio, 0.1f, 20.f);
		_addFloat("finalDriveRatio", &V::finalDriveRatio, 0.1f, 20.f);
		_addFloat("changeUpRPM", &V::changeUpRPM, 500.f, 25000.f);
		_info.SetLastPropertyVisible<V>([](V& _c) { return _c.automaticTransmission; });
		_addFloat("changeDownRPM", &V::changeDownRPM, 0.f, 25000.f);
		_info.SetLastPropertyVisible<V>([](V& _c) { return _c.automaticTransmission; });
		_addFloat("gearChangeTime", &V::gearChangeTime, 0.f, 2.f);
		_addFloat("transmissionEfficiency", &V::transmissionEfficiency, 0.1f, 1.f);
		_info.AddProperty<V, bool>("brakeToReverse", &V::brakeToReverse);
		_info.SetLastPropertyVisible<V>([](V& _c) { return _c.automaticTransmission; });
		_info.AddProperty<V, int>("driveType", &V::driveType, 0.f, 2.f);
		_info.SetLastPropertyType(PropertyType::Enum, { "RearWheelDrive", "FrontWheelDrive", "AllWheelDrive" });
		_addFloat("frontTorqueSplit", &V::frontTorqueSplit, 0.f, 1.f);
		_info.SetLastPropertyVisible<V>([](V& _c) { return static_cast<VehicleDrive>(_c.driveType) == VehicleDrive::AllWheelDrive; });

		// Steering (top-down)
		const std::tuple<const char*, float V::*, float, float> _steerFloats[] =
		{
			{ "maxSteerAngle", &V::maxSteerAngle, 0.f, 80.f }, { "steeringRiseRate", &V::steeringRiseRate, 0.f, 50.f },
			{ "steeringReturnRate", &V::steeringReturnRate, 0.f, 50.f }, { "highSpeedSteerFactor", &V::highSpeedSteerFactor, 0.f, 1.f },
			{ "highSpeedSteerSpeed", &V::highSpeedSteerSpeed, 1.f, 500.f }, { "ackermannAccuracy", &V::ackermannAccuracy, 0.f, 1.f },
		};
		for (const auto& [_name, _member, _min, _max] : _steerFloats)
		{
			_addFloat(_name, _member, _min, _max);
			const bool _replaced = _member == &V::highSpeedSteerFactor || _member == &V::highSpeedSteerSpeed;	// by steerAngleBySpeed
			_info.SetLastPropertyVisible<V>([_topDown, _replaced](V& _c) { return _topDown(_c) && (!_replaced || _c.steerAngleBySpeed.name.empty()); });
		}
		_info.AddProperty<V, CurveFloat>("steerAngleBySpeed", &V::steerAngleBySpeed);
		_info.SetLastPropertyVisible<V>(_topDown);

		// Brakes
		_addFloat("brakeTorque", &V::brakeTorque, 0.f, 20000.f);
		_addFloat("frontBrakeBias", &V::frontBrakeBias, 0.f, 1.f);
		_addFloat("handbrakeTorque", &V::handbrakeTorque, 0.f, 20000.f);
		_addFloat("handbrakeGrip", &V::handbrakeGrip, 0.f, 1.f);
		_info.SetLastPropertyVisible<V>(_topDown);
		_info.AddProperty<V, bool>("absEnabled", &V::absEnabled);
		_info.AddProperty<V, bool>("tractionControl", &V::tractionControl);
		_info.AddProperty<V, bool>("autoHoldBrake", &V::autoHoldBrake);

		// Aerodynamics and weight
		_addFloat("dragCoefficient", &V::dragCoefficient, 0.f, 20.f);
		_addFloat("downforceCoefficient", &V::downforceCoefficient, 0.f, 20.f);
		_addFloat("topDownGravity", &V::topDownGravity, 1.f, 10000.f);
		_info.SetLastPropertyVisible<V>(_topDown);
		_addFloat("centerOfMassHeight", &V::centerOfMassHeight, 0.f, 512.f);
		_info.SetLastPropertyVisible<V>(_topDown);
		_info.AddProperty<V, bool>("driveAnimation", &V::driveAnimation);

		// State (read only, while playing)
		_info.AddAccessor<V, float>("speedKmh", [](V& _c) { return static_cast<float>(_c.GetForwardSpeed()); }, [](V&, const float&) {}, 0.f, 0.f, true);
		_info.AddAccessor<V, float>("engineRPM", [](V& _c) { return static_cast<float>(_c.GetEngineRPM()); }, [](V&, const float&) {}, 0.f, 0.f, true);
		_info.AddAccessor<V, int>("currentGear", [](V& _c) { return _c.GetCurrentGear(); }, [](V&, const int&) {}, 0.f, 0.f, true);
		_info.AddAccessor<V, int>("wheelsOnGround", [](V& _c) { return _c.GetWheelsOnGround(); }, [](V&, const int&) {}, 0.f, 0.f, true);
		_info.AddAccessor<V, bool>("drifting", [](V& _c) { return _c.IsDrifting(); }, [](V&, const bool&) {}, 0.f, 0.f, true);

		_info.AddProperty<V, EventList>("onGearChange", &V::onGearChangeCalls);
		_info.AddProperty<V, EventList>("onLand", &V::onLandCalls);
		_info.SetLastPropertyVisible<V>(_side);
		_info.AddProperty<V, EventList>("onAirborne", &V::onAirborneCalls);
		_info.SetLastPropertyVisible<V>(_side);
		_info.AddFunction<V, float>("SetThrottleInput", [](V& _c, const float& _v) { _c.SetThrottleInput(_v); });
		_info.AddFunction<V, float>("SetBrakeInput", [](V& _c, const float& _v) { _c.SetBrakeInput(_v); });
		_info.AddFunction<V, float>("SetSteeringInput", [](V& _c, const float& _v) { _c.SetSteeringInput(_v); });
		_info.AddFunction<V, bool>("SetHandbrakeInput", [](V& _c, const bool& _v) { _c.SetHandbrakeInput(_v); });
		_info.AddFunction<V, bool>("SetParked", [](V& _c, const bool& _v) { _c.SetParked(_v); });
		_info.AddFunction<V>("ShiftUp", [](V& _c) { _c.ShiftUp(); });
		_info.AddFunction<V>("ShiftDown", [](V& _c) { _c.ShiftDown(); });
		_info.AddFunction<V, int>("SetTargetGear", [](V& _c, const int& _v) { _c.SetTargetGear(_v); });
		_info.AddFunction<V, bool>("SetVehicleEnabled", [](V& _c, const bool& _v) { _c.vehicleEnabled = _v; });
		AddDebugProperty<V>(_info);	// wheels, suspensions, tire forces, center of mass, velocity
	}
	}
}
