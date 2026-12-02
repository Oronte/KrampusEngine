#pragma once
#include "JointComponent.h"

// The joints of box2d as components (see JointComponent for the target, the anchors and breaking). Units: pixels, degrees,
// forces and torques in the Inspector's units (a motor's max force of 1 000 000 holds about 10 kg up). Positive angles and
// motor speeds turn clockwise on screen, like the rotation of an actor.
namespace Krampus
{
	// ================= Hinge (revolute): turns around the anchor (door, wheel without suspension, pendulum, arm)
	struct HingeJointSettings
	{
		bool	useLimits		= false;
		float	lowerAngle		= -45.f;	// degrees from the angle at the start
		float	upperAngle		= 45.f;
		bool	useMotor		= false;
		float	motorSpeed		= 90.f;		// degrees per second
		float	maxMotorTorque	= 10000.f;
		bool	useSpring		= false;	// pulls back toward targetAngle
		float	targetAngle		= 0.f;		// degrees from the angle at the start
		float	springHertz		= 4.f;		// stiffness: oscillations per second
		float	springDamping	= 0.5f;		// 0: bounces for ever, 1: no bounce

		bool operator==(const HingeJointSettings&) const = default;
	};

	class HingeJointComponent : public JointComponentOf<HingeJointSettings>
	{
	public:
		explicit HingeJointComponent(Actor* _owner) : JointComponentOf(_owner) { name = NAME_OF(HingeJointComponent); }
		/// <summary>Angle of this actor relative to the target since the start (degrees).</summary>
		Float GetAngle() const;

	protected:
		b2JointId Create(b2WorldId _world, const Frame& _frame) override;
		void Apply() override;
		void DrawExtra(const FVector2& _anchor, const FVector2& _targetAnchor) override;
	};

	// ================= Slider (prismatic): slides along an axis, never turns (elevator, piston, sliding door)
	struct SliderJointSettings
	{
		float	axisAngle			= 0.f;		// degrees from this actor's x axis (90: up and down)
		bool	useLimits			= false;
		float	lowerTranslation	= -100.f;	// pixels from the start along the axis
		float	upperTranslation	= 100.f;
		bool	useMotor			= false;
		float	motorSpeed			= 100.f;	// pixels per second
		float	maxMotorForce		= 1000000.f;
		bool	useSpring			= false;	// pulls back toward targetTranslation
		float	targetTranslation	= 0.f;
		float	springHertz			= 4.f;
		float	springDamping		= 0.5f;

		bool operator==(const SliderJointSettings&) const = default;
	};

	class SliderJointComponent : public JointComponentOf<SliderJointSettings>
	{
	public:
		explicit SliderJointComponent(Actor* _owner) : JointComponentOf(_owner) { name = NAME_OF(SliderJointComponent); }
		/// <summary>How far this actor slid since the start along the axis (pixels).</summary>
		Float GetTranslation() const;

	protected:
		b2JointId Create(b2WorldId _world, const Frame& _frame) override;
		void Apply() override;
		void DrawExtra(const FVector2& _anchor, const FVector2& _targetAnchor) override;
	};

	// ================= Spring (distance): keeps the anchors at a distance, springy or rigid (spring, elastic, rod, rope)
	struct SpringJointSettings
	{
		float	length			= 0.f;		// pixels; 0: the distance at the start
		bool	useSpring		= true;		// off: a rigid rod
		float	springHertz		= 2.f;
		float	springDamping	= 0.3f;
		bool	useLimits		= false;	// a rope: min 0, max its length
		float	minLength		= 0.f;
		float	maxLength		= 200.f;
		bool	useMotor		= false;	// pulls the anchors toward or away from each other
		float	motorSpeed		= 100.f;	// pixels per second (positive: longer)
		float	maxMotorForce	= 1000000.f;

		bool operator==(const SpringJointSettings&) const = default;
	};

	class SpringJointComponent : public JointComponentOf<SpringJointSettings>
	{
	public:
		explicit SpringJointComponent(Actor* _owner) : JointComponentOf(_owner) { name = NAME_OF(SpringJointComponent); }
		/// <summary>Distance between the anchors now (pixels).</summary>
		Float GetCurrentLength() const;

	protected:
		b2JointId Create(b2WorldId _world, const Frame& _frame) override;
		void Apply() override;
		bool AutoAnchorAtTargetOrigin() const override { return true; }
	};

	// ================= Weld: glues the two bodies, rigid or soft (assemblies, things that break apart)
	struct WeldJointSettings
	{
		float	linearHertz		= 0.f;		// 0: rigid; more: a soft link that springs back
		float	linearDamping	= 1.f;
		float	angularHertz	= 0.f;
		float	angularDamping	= 1.f;

		bool operator==(const WeldJointSettings&) const = default;
	};

	class WeldJointComponent : public JointComponentOf<WeldJointSettings>
	{
	public:
		explicit WeldJointComponent(Actor* _owner) : JointComponentOf(_owner) { name = NAME_OF(WeldJointComponent); }

	protected:
		b2JointId Create(b2WorldId _world, const Frame& _frame) override;
		void Apply() override;
	};

	// ================= Wheel: put on the wheel, the target is the vehicle (suspension along an axis + a motor that spins it)
	struct WheelJointSettings
	{
		float	axisAngle		= 90.f;		// suspension, degrees from the wheel's x axis (90: up and down)
		bool	useSpring		= true;
		float	springHertz		= 4.f;
		float	springDamping	= 0.7f;
		bool	useLimits		= false;
		float	lowerTranslation = -20.f;	// pixels along the axis
		float	upperTranslation = 20.f;
		bool	useMotor		= false;
		float	motorSpeed		= 360.f;	// degrees per second (positive: clockwise, the vehicle goes right)
		float	maxMotorTorque	= 10000.f;

		bool operator==(const WheelJointSettings&) const = default;
	};

	class WheelJointComponent : public JointComponentOf<WheelJointSettings>
	{
	public:
		explicit WheelJointComponent(Actor* _owner) : JointComponentOf(_owner) { name = NAME_OF(WheelJointComponent); }

	protected:
		b2JointId Create(b2WorldId _world, const Frame& _frame) override;
		void Apply() override;
		void DrawExtra(const FVector2& _anchor, const FVector2& _targetAnchor) override;
	};

	// ================= Motor: pushes this actor toward a place and an angle relative to the target (physical follow, driven platform)
	struct MotorJointSettings
	{
		bool		autoOffset			= true;		// keep where it is relative to the target at the start
		FVector2	linearOffset;					// pixels, in the target's frame (the world's without target)
		float		angularOffset		= 0.f;		// degrees
		float		maxForce			= 1000000.f;
		float		maxTorque			= 10000.f;
		float		correctionFactor	= 0.3f;		// 0 to 1: how fast it goes back to the offset

		bool operator==(const MotorJointSettings&) const = default;
	};

	class MotorJointComponent : public JointComponentOf<MotorJointSettings>
	{
	public:
		explicit MotorJointComponent(Actor* _owner) : JointComponentOf(_owner) { name = NAME_OF(MotorJointComponent); }
		bool UsesAnchors() const override { return false; }

	protected:
		b2JointId Create(b2WorldId _world, const Frame& _frame) override;
		void Apply() override;
	};
}
