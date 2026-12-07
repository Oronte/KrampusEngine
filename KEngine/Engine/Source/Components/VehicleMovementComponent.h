#pragma once
#include "Component.h"
#include "Reflection/EventList.h"
#include "Input/InputPlayer.h"
#include "Curves/CurveAssets.h"
#include "Utilities/Math/Physics.h"
#include "Utilities/System/Debuggable.h"
#include "box2d/box2d.h"

namespace Krampus
{
	/// <summary>How the vehicle is seen (saved as an int: never reorder).</summary>
	enum class VehicleType : int
	{
		SideView	= 0,	// from the side: 2 wheels on suspensions, gravity, slopes, jumps, leaning in the air
		TopDown		= 1,	// from above: 4 wheels, steering, grip and drifts, weight transfer
	};

	/// <summary>Where the front of the car is in its picture (saved as an int: never reorder).</summary>
	enum class VehicleForward : int { Right = 0, Up = 1, Left = 2, Down = 3 };

	/// <summary>Which wheels the engine turns (saved as an int: never reorder).</summary>
	enum class VehicleDrive : int { RearWheelDrive = 0, FrontWheelDrive = 1, AllWheelDrive = 2 };

	/// <summary>How a side-view wheel looks for the ground (saved as an int: never reorder).</summary>
	enum class VehicleSweep : int { Raycast = 0, Circle = 1 };

	/// <summary>What a wheel does now (read it with GetWheel; units: pixels, radians, newtons).</summary>
	struct VehicleWheelState
	{
		FVector2	localPosition;				// on the car, as placed (pixels, the car not rotated)
		bool		front			= false;
		bool		left			= false;	// top-down: the left wheel of its axle
		bool		driven			= false;	// turned by the engine
		float		steerAngle		= 0.f;		// radians, + = toward the car's right
		float		angularVelocity	= 0.f;		// radians / second, + = rolling forward
		float		spinAngle		= 0.f;		// radians, for the wheel picture
		bool		grounded		= false;
		bool		sliding			= false;	// the tire slips (skid, burnout, drift)
		float		compression		= 0.f;		// side view: pixels the suspension is pushed in from fully extended
		float		normalLoad		= 0.f;		// newtons pressing the tire on the ground
		float		longitudinalSlip = 0.f;		// m/s: tire surface speed - ground speed
		float		lateralSlip		= 0.f;		// m/s sideways (top-down)
		float		driveTorque		= 0.f;		// N.m from the engine this step
		FVector2	center;						// pixels, in the world
		FVector2	contactPoint;				// pixels, in the world
		FVector2	contactNormal	= FVector2(0.f, -1.f);
		FVector2	tireForce;					// newtons, in the world
		class Actor* hitActor		= nullptr;	// what the wheel stands on (this step only)
	};

	/// <summary>
	/// Drives a car like Unreal's Chaos Vehicle (WheeledVehicleMovementComponent), in 2D. The actor needs a DYNAMIC PhysicsComponent
	/// (the chassis): the component pushes it with forces every physics step, box2d does the rest (collisions, crates, slopes).
	///  - Engine: torque curve, idle / max RPM, rev limiter, engine braking.
	///  - Transmission: gear ratios, final drive, automatic or manual, shift time, reverse on the brake key (like Unreal).
	///  - Differential: rear, front or all-wheel drive. Brakes (front bias), handbrake (rear), ABS, traction control.
	///  - Tires: friction circle, grip that drops when sliding (burnouts, locked wheels, drifts), rolling resistance.
	///  - SideView: suspension per wheel (frequency + damping, ray or circle sweep), air control (lean), landing / airborne events.
	///  - TopDown: Ackermann steering slower at speed, lateral grip per axle, handbrake drifts, weight transfer.
	///  - Aerodynamics: drag and downforce.
	/// Wheel pictures: actors given in front/rear wheel slots are placed and turned every frame; with only wheelTexture set, wheel
	/// sprites are made at Play. The debug outline shows the wheels, suspensions and tire forces, in edit mode too.
	///
	/// Input (useDefaultInput: player 0 gets the context _internal/VehicleDefault of KEngine/Content/Input): throttle Up / Z / W (side view also Right / D), brake and reverse Down / S (side view also Left / Q / A),
	/// steering Left / Right / Q / A / D, handbrake Space; gamepad: RT throttle, LT brake, left stick steering, A handbrake.
	/// Scripts: SetThrottleInput, SetBrakeInput, SetSteeringInput, SetHandbrakeInput, ShiftUp / ShiftDown, SetParked.
	///
	/// Units: pixels in the Inspector (100 px = 1 m, as box2d), kilograms, newtons, N.m, RPM, km/h for the speeds shown.
	/// </summary>
	class VehicleMovementComponent : public Component, public IDebuggable
	{
	public:
		// ---- General
		int			vehicleType				= 0;		// VehicleType
		bool		vehicleEnabled			= true;
		bool		useDefaultInput			= true;
		int			forwardDirection		= 0;		// VehicleForward: the front of the car in its picture
		float		mass					= 1200.f;	// kg given to the chassis body (0: the body's own mass)
		FVector2	centerOfMassOffset;					// pixels from the actor's origin (lower = steadier)
		int			collisionChannels		= -1;		// what the wheels stand on (CollisionChannel bits)

		// ---- Wheels
		FVector2	frontWheelPosition		= FVector2(70.f, 30.f);		// wheel center, car not rotated (top-down: the right wheel; the left one is mirrored)
		FVector2	rearWheelPosition		= FVector2(-70.f, 30.f);
		float		wheelRadius				= 30.f;		// pixels
		float		wheelMass				= 20.f;		// kg (how fast a wheel spins up or locks)
		float		frontGrip				= 1.0f;		// friction coefficient of the front tires
		float		rearGrip				= 1.0f;
		float		slidingFriction			= 0.75f;	// part of the grip left once a tire slides
		float		peakSlipAngle			= 8.f;		// degrees (top-down): sideways slip at which the grip starts to drop
		float		rollingResistance		= 0.015f;
		std::string	wheelTexture;						// a picture for the wheels made at Play (when a slot below is empty)
		class Actor* frontLeftWheel			= nullptr;	// side view: frontLeftWheel / rearLeftWheel are THE front / rear wheel
		class Actor* frontRightWheel		= nullptr;
		class Actor* rearLeftWheel			= nullptr;
		class Actor* rearRightWheel			= nullptr;

		// ---- Suspension (side view)
		int			suspensionSweep			= 1;		// VehicleSweep
		float		suspensionMaxRaise		= 12.f;		// pixels the wheel can go up from where it is placed
		float		suspensionMaxDrop		= 14.f;		// pixels it can go down
		float		suspensionFrequency		= 2.2f;		// Hz: stiffness (higher = harder)
		float		suspensionDampingRatio	= 0.55f;	// 1 = no bounce
		float		airControl				= 260.f;	// degrees / s / s of lean in the air (throttle = nose up, brake = nose down)
		float		maxAirAngularSpeed		= 260.f;	// degrees / s

		// ---- Engine
		float		maxTorque				= 420.f;	// N.m at the top of the curve
		float		maxRPM					= 7000.f;
		float		idleRPM					= 900.f;
		std::string	torqueCurve				= "0:0.55;0.25:0.8;0.5:0.95;0.7:1;0.9:0.9;1:0.75";	// rpm / maxRPM : torque / maxTorque
		CurveFloat	engineTorqueCurve;					// optional, replaces torqueCurve: time = rpm / maxRPM (0 to 1), value = torque / maxTorque
		float		engineBrakeTorque		= 70.f;		// N.m slowing the car when the throttle is released
		float		engineRevUpRate			= 9000.f;	// RPM / s when nothing holds the engine (neutral, gear change)
		float		engineRevDownRate		= 5000.f;

		// ---- Transmission
		bool		automaticTransmission	= true;
		std::string	gearRatios				= "3.6;2.2;1.5;1.15;0.92";
		float		reverseGearRatio		= 3.4f;
		float		finalDriveRatio			= 3.4f;
		float		changeUpRPM				= 6200.f;
		float		changeDownRPM			= 2800.f;
		float		gearChangeTime			= 0.25f;	// seconds without drive during a shift
		float		transmissionEfficiency	= 0.9f;
		bool		brakeToReverse			= true;		// automatic: the brake key reverses once stopped (Unreal's bReverseAsBrake)

		// ---- Differential
		int			driveType				= 0;		// VehicleDrive
		float		frontTorqueSplit		= 0.4f;		// all-wheel drive: part of the torque sent to the front

		// ---- Steering (top-down)
		float		maxSteerAngle			= 35.f;		// degrees
		float		steeringRiseRate		= 4.f;		// steering input per second when turning the wheel
		float		steeringReturnRate		= 6.f;		// back to the center
		float		highSpeedSteerFactor	= 0.4f;		// part of the angle left at highSpeedSteerSpeed
		float		highSpeedSteerSpeed		= 130.f;	// km/h
		CurveFloat	steerAngleBySpeed;					// optional, replaces the two above: time = km/h, value = part of maxSteerAngle left
		float		ackermannAccuracy		= 1.f;		// 1: the inner wheel turns more (no tire scrub)

		// ---- Brakes
		float		brakeTorque				= 2500.f;	// N.m per wheel (with the ABS, the tires limit it)
		float		frontBrakeBias			= 0.6f;		// part of the braking on the front
		float		handbrakeTorque			= 2500.f;	// N.m on the rear wheels
		float		handbrakeGrip			= 0.45f;	// top-down: rear sideways grip with the handbrake (drift)
		bool		absEnabled				= true;		// brakes never lock the wheels
		bool		tractionControl			= false;	// the engine never spins the wheels
		bool		autoHoldBrake			= true;		// stopped without input: brakes (holds on slopes)

		// ---- Aerodynamics and weight
		float		dragCoefficient			= 0.35f;	// N per (m/s)^2
		float		downforceCoefficient	= 0.6f;		// N per (m/s)^2
		float		topDownGravity			= 980.f;	// px / s / s: the weight on the tires seen from above (no box2d gravity)
		float		centerOfMassHeight		= 40.f;		// pixels (top-down): weight transfer when braking / turning

		bool		driveAnimation			= true;		// AnimationComponentSM parameters: Speed, ForwardSpeed, RPM, Gear, Throttle, Brake, Steering, Grounded, Drifting

		// ---- Events
		Event<const int&, const int&>	onGearChanged;	// old, new (-1 reverse, 0 neutral)
		Event<const Float&>				onLanded;		// side view: all wheels down again, the speed it hit the ground at (px / s)
		Event<>							onAirborne;		// side view: no wheel touches anymore
		EventList	onGearChangeCalls;
		EventList	onLandCalls;
		EventList	onAirborneCalls;

		VehicleMovementComponent(Actor* _owner);

		void BeginPlay() override;
		void Tick(const Float& _deltaTime) override;
		void Deconstruct() override;

		// ---- Input (kept until changed, as Unreal; the default input sets them every frame)
		void SetThrottleInput(const Float& _value)	{ throttleInput = std::clamp(_value, 0.f, 1.f); }
		void SetBrakeInput(const Float& _value)		{ brakeInput = std::clamp(_value, 0.f, 1.f); }
		void SetSteeringInput(const Float& _value)	{ steeringInput = std::clamp(_value, -1.f, 1.f); }	// + = right
		void SetHandbrakeInput(const bool& _on)		{ handbrakeInput = _on; }
		void SetParked(const bool& _parked)			{ parked = _parked; }
		void ShiftUp();
		void ShiftDown();
		/// <summary>-1 reverse, 0 neutral, 1..N. Manual gearbox, or a forced gear with the automatic one.</summary>
		void SetTargetGear(const int& _gear, const bool _immediate = false);

		// ---- State
		int GetCurrentGear() const				{ return gear; }
		int GetGearCount() const				{ return static_cast<int>(ratios.size()); }
		bool IsShifting() const					{ return shiftTimer > 0.f; }
		Float GetEngineRPM() const				{ return engineRPM; }
		/// <summary>Speed along the car's front, km/h (negative backwards).</summary>
		Float GetForwardSpeed() const			{ return forwardSpeed * 3.6f; }
		Float GetSpeedKmh() const				{ return std::abs(forwardSpeed) * 3.6f; }
		Float GetThrottle() const				{ return appliedThrottle; }
		Float GetBrake() const					{ return appliedBrake; }
		Float GetSteering() const				{ return steering; }
		int GetWheelCount() const				{ return static_cast<int>(wheels.size()); }
		/// <summary>Side view: 0 front, 1 rear. Top-down: 0 front left, 1 front right, 2 rear left, 3 rear right. Built at Play (before: an empty wheel).</summary>
		const VehicleWheelState& GetWheel(const int _index) const;
		int GetWheelsOnGround() const;
		bool IsGrounded() const					{ return GetWheelsOnGround() > 0; }
		/// <summary>Top-down: the rear slides sideways. Side view: a driven wheel spins or a wheel is locked.</summary>
		bool IsDrifting() const;
		bool IsParked() const					{ return parked; }
		/// <summary>The front of the car and its right side, unit vectors in the world (the right side is "down" in side view).</summary>
		FVector2 GetForwardVector() const;
		FVector2 GetRightVector() const			{ const FVector2 _f = GetForwardVector(); return FVector2(-_f.y, _f.x); }

	private:
		std::vector<VehicleWheelState>	wheels;
		std::vector<float>				ratios;						// gearRatios parsed
		std::vector<std::pair<float, float>> curve;					// torqueCurve parsed
		std::string						parsedRatios, parsedCurve;	// what they were parsed from
		FVector2						builtFront, builtRear;		// what the wheels were built from (rebuilt when edited while playing)
		int								builtType = -1, builtDrive = -1, builtForward = -1;
		bool			started				= false;
		bool			visualsPending		= false;	// wheel sprites to make in the next Tick (not during BeginPlay)
		bool			spawnedVisual[4]	= { };		// slots filled with a sprite made by the component (destroyed with it)
		bool			defaultShiftUp		= false, defaultShiftDown = false;	// keys held last frame (manual gearbox)
		HeldInputContext		defaultInput;	// _internal/VehicleDefault while useDefaultInput
		InputActionInstance*	defaultActions[6] = { };	// throttle, brake, steer, handbrake, shift up, shift down
		Event<const float&>::ListenerHandle	stepHandle;
		Event<>::ListenerHandle			resolveHandle;

		// Input and drivetrain
		float			throttleInput		= 0.f, brakeInput = 0.f, steeringInput = 0.f;
		bool			handbrakeInput		= false, parked = false;
		bool			holding				= false;	// autoHoldBrake engaged
		float			steering			= 0.f;		// smoothed steering input
		float			appliedThrottle		= 0.f, appliedBrake = 0.f, appliedHandbrake = 0.f;
		float			leanInput			= 0.f;
		int				gear				= 1, targetGear = 1;
		float			shiftTimer			= 0.f;
		float			engineRPM			= 900.f;
		float			forwardSpeed		= 0.f;		// m/s
		float			longitudinalAccel	= 0.f, lateralAccel = 0.f;	// m/s/s, filtered (weight transfer)
		FVector2		lastVelocity;					// m/s, last step (top-down weight transfer)
		FVector2		centerOfMassLocal;				// pixels, the body's (static loads)
		FVector2		stepGravity;					// m/s/s the chassis gets during this step (the tires hold against it)
		float			airTime				= 0.f;
		bool			wasAirborne			= false;
		float			landingSpeed		= 0.f;
		int				pendingGearFrom		= 0, pendingGearTo = 0;
		bool			gearEvent = false, landEvent = false, airborneEvent = false;

		void StartVehicle();
		void BuildWheels();
		void ParseSettings();
		void SpawnWheelVisuals();
		bool IsSideView() const { return static_cast<VehicleType>(vehicleType) == VehicleType::SideView; }
		class PhysicsComponent* Chassis() const;
		void ReadDefaultInput();
		void UpdateInput(const Float& _dt);
		void UpdateVisuals();
		void FireEvents();
		void FeedAnimation();
		FVector2 LocalForward() const;
		float TorqueCurve(const float& _rpmFraction) const;
		float CurrentRatio() const;
		void StartShift(const int& _gear);

		// Physics, every box2d step (VehiclePhysics.cpp)
		void OnPhysicsStep(const float& _dt);
		void ApplyMass(b2BodyId _body);
		void UpdateDrivetrain(const float& _dt);
		void UpdateSteering();
		float StaticLoad(const VehicleWheelState& _wheel, const float& _weight) const;
		bool CastSuspension(VehicleWheelState& _wheel, const b2Transform& _transform, const b2Vec2& _up, float& _travel, RaycastHitInfo& _hit) const;
		void StepSideView(b2BodyId _body, const float& _dt);
		void StepTopDown(b2BodyId _body, const float& _dt);
		void SolveTire(b2BodyId _body, VehicleWheelState& _wheel, const b2Vec2& _point, const b2Vec2& _heading, const b2Vec2& _side,
			const b2Vec2& _groundVelocity, const float& _load, const float& _grip, const float& _lateralGrip, const int& _grounded, const float& _dt, const bool _lateral);
		void DrawDebug() override;
	};
}
