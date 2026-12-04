#include "EngineClassHelpers.h"

// The joint components and the GrabComponent: their properties, their functions (event lists) and their tooltips.
using namespace Krampus;
using namespace Krampus::EngineClassHelpers;

namespace
{
	// A value of the `settings` of a joint (JointComponentOf), shown only while _visible says so.
	template <typename C, typename T>
	PropertyBuilder Field(ClassInfo& _info, const char* _name, T C::Settings::* _member, std::function<bool(C&)> _visible = { })
	{
		PropertyBuilder _property = _info.AddAccessor<C, T>(_name, [_member](C& _c) { return _c.settings.*_member; }, [_member](C& _c, const T& _v) { _c.settings.*_member = _v; });
		if (_visible) _property.VisibleIf<C>(_visible);
		return _property;
	}

	template <typename C>
	ClassInfo& DescribeJoint(const char* _name)
	{
		ClassInfo& _info = Describe(_name, "JointComponent");
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<C>(); };
		return _info;
	}

	template <typename C>
	void AddMotorFunctions(ClassInfo& _info)
	{
		_info.AddFunction<C, float>("SetMotorSpeed", [](C& _c, const float& _speed) { _c.settings.motorSpeed = _speed; });
		_info.AddFunction<C, bool>("EnableMotor", [](C& _c, const bool& _on) { _c.settings.useMotor = _on; });
	}
}

namespace Krampus::EngineClassHelpers
{
	void RegisterJointClasses()
	{
		{
			ClassInfo& _info = Describe("JointComponent", "Component");	// the base: not added by itself
			_info.AddReference<JointComponent, Actor>("target",
				[](JointComponent& _c) { return _c.common.target; },
				[](JointComponent& _c, Actor* _actor) { _c.common.target = _actor; }).Tooltip("The other actor (it needs a PhysicsComponent). None: the joint holds on to the world.");
			_info.AddAccessor<JointComponent, FVector2>("anchor",
				[](JointComponent& _c) { return _c.common.anchor; },
				[](JointComponent& _c, const FVector2& _v) { _c.common.anchor = _v; }).Tooltip("Where the joint holds this actor: pixels from its position (turned and scaled with it). Green circle in the debug view.").VisibleIf<JointComponent>([](JointComponent& _c) { return _c.UsesAnchors(); });
			_info.AddAccessor<JointComponent, bool>("autoTargetAnchor",
				[](JointComponent& _c) { return _c.common.autoTargetAnchor; },
				[](JointComponent& _c, const bool& _v) { _c.common.autoTargetAnchor = _v; }).Tooltip("The target holds the same point as the anchor at the start (a spring: the target's position). Off: set targetAnchor.").VisibleIf<JointComponent>([](JointComponent& _c) { return _c.UsesAnchors(); });
			_info.AddAccessor<JointComponent, FVector2>("targetAnchor",
				[](JointComponent& _c) { return _c.common.targetAnchor; },
				[](JointComponent& _c, const FVector2& _v) { _c.common.targetAnchor = _v; }).Tooltip("Where the joint holds the target: pixels from its position. Without target: a point of the world. Yellow circle.").VisibleIf<JointComponent>([](JointComponent& _c) { return _c.UsesAnchors() && !_c.common.autoTargetAnchor; });
			_info.AddAccessor<JointComponent, bool>("collideConnected",
				[](JointComponent& _c) { return _c.common.collideConnected; },
				[](JointComponent& _c, const bool& _v) { _c.common.collideConnected = _v; }).Tooltip("The two bodies still collide with each other (off: they go through each other).");
			_info.AddAccessor<JointComponent, float>("breakForce",
				[](JointComponent& _c) { return _c.common.breakForce; },
				[](JointComponent& _c, const float& _v) { _c.common.breakForce = std::max(0.f, _v); }).Tooltip("Pulled harder than this, the joint breaks and calls onBreak. About mass x gravity holds the weight of what hangs on it. 0: never.");
			_info.AddAccessor<JointComponent, float>("breakTorque",
				[](JointComponent& _c) { return _c.common.breakTorque; },
				[](JointComponent& _c, const float& _v) { _c.common.breakTorque = std::max(0.f, _v); }).Tooltip("Twisted harder than this, the joint breaks and calls onBreak. 0: never.");
			_info.AddProperty<JointComponent, EventList>("onBreak", &JointComponent::onBreakCalls).Tooltip("Functions called when the joint breaks, or when the body of the other actor is destroyed.");
			AddDebugProperty<JointComponent>(_info).Tooltip("Draws the anchors (green: this actor, yellow: the target), the limits and the axis, in the editor too.");	// green: this actor's anchor, yellow: the target's
			_info.AddFunction<JointComponent>("Break", [](JointComponent& _c) { _c.Break(); });
			_info.AddFunction<JointComponent>("Attach", [](JointComponent& _c) { _c.Attach(); });
		}

		{
			using C = HingeJointComponent;
			ClassInfo& _info = DescribeJoint<C>("HingeJointComponent");
			Field<C>(_info, "useLimits", &C::Settings::useLimits).Tooltip("The joint cannot go past the lower and upper limits.");
			Field<C>(_info, "lowerAngle", &C::Settings::lowerAngle, [](C& _c) { return _c.settings.useLimits; }).Tooltip("Lowest angle, degrees from the angle at the start (positive: clockwise).");
			Field<C>(_info, "upperAngle", &C::Settings::upperAngle, [](C& _c) { return _c.settings.useLimits; }).Tooltip("Highest angle, degrees from the angle at the start (positive: clockwise).");
			Field<C>(_info, "useMotor", &C::Settings::useMotor).Tooltip("A motor drives the joint at motorSpeed, as hard as its max force or torque allows.");
			Field<C>(_info, "motorSpeed", &C::Settings::motorSpeed, [](C& _c) { return _c.settings.useMotor; }).Tooltip("Degrees per second the motor turns this actor around the anchor (positive: clockwise).");
			Field<C>(_info, "maxMotorTorque", &C::Settings::maxMotorTorque, [](C& _c) { return _c.settings.useMotor; }).Tooltip("How hard the motor can turn (torque, like AddTorque).");
			Field<C>(_info, "useSpring", &C::Settings::useSpring).Tooltip("A spring pulls the joint back toward its rest position.");
			Field<C>(_info, "targetAngle", &C::Settings::targetAngle, [](C& _c) { return _c.settings.useSpring; }).Tooltip("Angle the spring pulls back to, degrees from the angle at the start.");
			Field<C>(_info, "springHertz", &C::Settings::springHertz, [](C& _c) { return _c.settings.useSpring; }).Tooltip("Stiffness of the spring: oscillations per second (higher: harder).");
			Field<C>(_info, "springDamping", &C::Settings::springDamping, [](C& _c) { return _c.settings.useSpring; }).Tooltip("How fast the spring stops bouncing: 0 never, 1 without bouncing.");
			AddMotorFunctions<C>(_info);
		}

		{
			using C = SliderJointComponent;
			ClassInfo& _info = DescribeJoint<C>("SliderJointComponent");
			Field<C>(_info, "axisAngle", &C::Settings::axisAngle).Tooltip("Direction it slides along: degrees from this actor's x axis (0: left-right, 90: up-down).");
			Field<C>(_info, "useLimits", &C::Settings::useLimits).Tooltip("The joint cannot go past the lower and upper limits.");
			Field<C>(_info, "lowerTranslation", &C::Settings::lowerTranslation, [](C& _c) { return _c.settings.useLimits; }).Tooltip("How far it slides back along the axis, pixels from the start.");
			Field<C>(_info, "upperTranslation", &C::Settings::upperTranslation, [](C& _c) { return _c.settings.useLimits; }).Tooltip("How far it slides forward along the axis, pixels from the start.");
			Field<C>(_info, "useMotor", &C::Settings::useMotor).Tooltip("A motor drives the joint at motorSpeed, as hard as its max force or torque allows.");
			Field<C>(_info, "motorSpeed", &C::Settings::motorSpeed, [](C& _c) { return _c.settings.useMotor; }).Tooltip("Pixels per second the motor slides it along the axis.");
			Field<C>(_info, "maxMotorForce", &C::Settings::maxMotorForce, [](C& _c) { return _c.settings.useMotor; }).Tooltip("How hard the motor can push (force, like AddForce: 1 000 000 lifts about 10 kg).");
			Field<C>(_info, "useSpring", &C::Settings::useSpring).Tooltip("A spring pulls the joint back toward its rest position.");
			Field<C>(_info, "targetTranslation", &C::Settings::targetTranslation, [](C& _c) { return _c.settings.useSpring; }).Tooltip("Where the spring pulls it back to, pixels from the start along the axis.");
			Field<C>(_info, "springHertz", &C::Settings::springHertz, [](C& _c) { return _c.settings.useSpring; }).Tooltip("Stiffness of the spring: oscillations per second (higher: harder).");
			Field<C>(_info, "springDamping", &C::Settings::springDamping, [](C& _c) { return _c.settings.useSpring; }).Tooltip("How fast the spring stops bouncing: 0 never, 1 without bouncing.");
			AddMotorFunctions<C>(_info);
		}

		{
			using C = SpringJointComponent;
			ClassInfo& _info = DescribeJoint<C>("SpringJointComponent");
			Field<C>(_info, "length", &C::Settings::length).Tooltip("Rest distance between the anchors, pixels. 0: the distance at the start.");
			Field<C>(_info, "useSpring", &C::Settings::useSpring).Tooltip("A spring pulls the joint back toward its rest position.");
			Field<C>(_info, "springHertz", &C::Settings::springHertz, [](C& _c) { return _c.settings.useSpring; }).Tooltip("Stiffness of the spring: oscillations per second (higher: harder).");
			Field<C>(_info, "springDamping", &C::Settings::springDamping, [](C& _c) { return _c.settings.useSpring; }).Tooltip("How fast the spring stops bouncing: 0 never, 1 without bouncing.");
			Field<C>(_info, "useLimits", &C::Settings::useLimits).Tooltip("The joint cannot go past the lower and upper limits.");
			Field<C>(_info, "minLength", &C::Settings::minLength, [](C& _c) { return _c.settings.useLimits; }).Tooltip("The anchors never get closer than this (pixels).");
			Field<C>(_info, "maxLength", &C::Settings::maxLength, [](C& _c) { return _c.settings.useLimits; }).Tooltip("The anchors never get further apart than this (pixels): a rope with min 0 and the spring off.");
			Field<C>(_info, "useMotor", &C::Settings::useMotor).Tooltip("A motor drives the joint at motorSpeed, as hard as its max force or torque allows.");
			Field<C>(_info, "motorSpeed", &C::Settings::motorSpeed, [](C& _c) { return _c.settings.useMotor; }).Tooltip("Pixels per second the motor makes it longer (negative: shorter): a winch.");
			Field<C>(_info, "maxMotorForce", &C::Settings::maxMotorForce, [](C& _c) { return _c.settings.useMotor; }).Tooltip("How hard the motor can push (force, like AddForce: 1 000 000 lifts about 10 kg).");
			AddMotorFunctions<C>(_info);
			_info.AddFunction<C, float>("SetLength", [](C& _c, const float& _length) { _c.settings.length = _length; });
		}

		{
			using C = WeldJointComponent;
			ClassInfo& _info = DescribeJoint<C>("WeldJointComponent");
			Field<C>(_info, "linearHertz", &C::Settings::linearHertz).Tooltip("0: glued rigidly. More: the bodies can move apart a little and spring back (oscillations per second).");
			Field<C>(_info, "linearDamping", &C::Settings::linearDamping).Tooltip("How fast that spring stops bouncing: 0 never, 1 without bouncing.");
			Field<C>(_info, "angularHertz", &C::Settings::angularHertz).Tooltip("0: never turns relative to the target. More: it can bend a little and spring back.");
			Field<C>(_info, "angularDamping", &C::Settings::angularDamping).Tooltip("How fast the bending stops bouncing: 0 never, 1 without bouncing.");
		}

		{
			using C = WheelJointComponent;
			ClassInfo& _info = DescribeJoint<C>("WheelJointComponent");
			Field<C>(_info, "axisAngle", &C::Settings::axisAngle).Tooltip("Direction of the suspension: degrees from the wheel's x axis (90: up-down).");
			Field<C>(_info, "useSpring", &C::Settings::useSpring).Tooltip("A spring pulls the joint back toward its rest position.");
			Field<C>(_info, "springHertz", &C::Settings::springHertz, [](C& _c) { return _c.settings.useSpring; }).Tooltip("Stiffness of the spring: oscillations per second (higher: harder).");
			Field<C>(_info, "springDamping", &C::Settings::springDamping, [](C& _c) { return _c.settings.useSpring; }).Tooltip("How fast the spring stops bouncing: 0 never, 1 without bouncing.");
			Field<C>(_info, "useLimits", &C::Settings::useLimits).Tooltip("The joint cannot go past the lower and upper limits.");
			Field<C>(_info, "lowerTranslation", &C::Settings::lowerTranslation, [](C& _c) { return _c.settings.useLimits; }).Tooltip("How far the suspension goes back along the axis, pixels.");
			Field<C>(_info, "upperTranslation", &C::Settings::upperTranslation, [](C& _c) { return _c.settings.useLimits; }).Tooltip("How far the suspension goes forward along the axis, pixels.");
			Field<C>(_info, "useMotor", &C::Settings::useMotor).Tooltip("A motor drives the joint at motorSpeed, as hard as its max force or torque allows.");
			Field<C>(_info, "motorSpeed", &C::Settings::motorSpeed, [](C& _c) { return _c.settings.useMotor; }).Tooltip("Degrees per second the motor spins the wheel (positive: clockwise, the vehicle goes right).");
			Field<C>(_info, "maxMotorTorque", &C::Settings::maxMotorTorque, [](C& _c) { return _c.settings.useMotor; }).Tooltip("How hard the motor can turn (torque, like AddTorque).");
			AddMotorFunctions<C>(_info);
		}

		{
			using C = MotorJointComponent;
			ClassInfo& _info = DescribeJoint<C>("MotorJointComponent");
			Field<C>(_info, "autoOffset", &C::Settings::autoOffset).Tooltip("Keeps the place and angle it has relative to the target at the start. Off: set the offsets.");
			Field<C>(_info, "linearOffset", &C::Settings::linearOffset, [](C& _c) { return !_c.settings.autoOffset; }).Tooltip("Where it is pushed to: pixels from the target, in the target's frame (the world's without target).");
			Field<C>(_info, "angularOffset", &C::Settings::angularOffset, [](C& _c) { return !_c.settings.autoOffset; }).Tooltip("Angle it is turned to, degrees from the target's.");
			Field<C>(_info, "maxForce", &C::Settings::maxForce).Tooltip("How hard it can be pushed (force, like AddForce).");
			Field<C>(_info, "maxTorque", &C::Settings::maxTorque).Tooltip("How hard it can be turned (torque, like AddTorque).");
			Field<C>(_info, "correctionFactor", &C::Settings::correctionFactor).Tooltip("0 to 1: how fast it goes back to its offset (1: at once).");
			_info.AddFunction<C, FVector2>("SetLinearOffset", [](C& _c, const FVector2& _offset) { _c.settings.autoOffset = false; _c.settings.linearOffset = _offset; });
		}

		{
			using C = GrabComponent;
			ClassInfo& _info = Describe("GrabComponent", "Component");
			_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<C>(); };
			_info.AddProperty<C, bool>("followMouse", &C::followMouse).Tooltip("What is grabbed is pulled to the mouse. Off: to this actor's position + targetOffset (a hand).");
			_info.AddProperty<C, FVector2>("targetOffset", &C::targetOffset).Tooltip("Where things are pulled to: pixels from this actor's position, turned with it.").VisibleIf<C>([](C& _c) { return !_c.followMouse; });
			_info.AddProperty<C, float>("maxForce", &C::maxForce).Tooltip("How hard it pulls (force, like AddForce). 0: 1000 x the mass of what is grabbed.");
			_info.AddProperty<C, float>("stiffness", &C::stiffness).Tooltip("How tight the pull is: oscillations per second (higher: follows closer).");
			_info.AddProperty<C, float>("damping", &C::damping).Tooltip("How fast what is grabbed stops swinging: 0 never, 1 without swinging.");
			_info.AddProperty<C, EventList>("onGrab", &C::onGrabCalls).Tooltip("Functions called when something is grabbed (GrabUnderMouse, GrabAtTarget).");
			_info.AddProperty<C, EventList>("onRelease", &C::onReleaseCalls).Tooltip("Functions called when it is released, or destroyed while grabbed.");
			AddDebugProperty<C>(_info).Tooltip("Draws a debug outline of this component in the Viewport (Debug builds only, in the editor too).");
			_info.AddFunction<C>("GrabUnderMouse", [](C& _c) { _c.GrabUnderMouse(); });
			_info.AddFunction<C>("GrabAtTarget", [](C& _c) { _c.GrabAtTarget(); });
			_info.AddFunction<C>("Release", [](C& _c) { _c.Release(); });
		}
	}
}
