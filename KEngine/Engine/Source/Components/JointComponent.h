#pragma once
#include "Component.h"
#include "Utilities/System/Debuggable.h"
#include "Reflection/EventList.h"
#include "box2d/box2d.h"

namespace Krampus
{
	/// <summary>
	/// What every joint has: the other actor, where the joint holds on each of them, when it breaks.
	/// Units are the Inspector's: pixels, degrees, a force in mass x px/s² (AddForce's), a torque like AddTorque's.
	/// </summary>
	struct JointCommon
	{
		Actor*		target				= nullptr;	// the other actor (its PhysicsComponent); nullptr: the joint holds on to the world
		FVector2	anchor;							// on this actor, pixels from its position (turned and scaled with it)
		bool		autoTargetAnchor	= true;		// the target holds where the anchor is at the start (a spring: at the target's position)
		FVector2	targetAnchor;					// on the target, pixels from its position; without target: a point of the world
		bool		collideConnected	= false;	// the two bodies still collide with each other
		float		breakForce			= 0.f;		// pulled harder than this, the joint breaks (onBreak); 0: never
		float		breakTorque			= 0.f;		// twisted harder than this, it breaks; 0: never

		bool operator==(const JointCommon&) const = default;
	};

	/// <summary>
	/// Base of the joint components (HingeJointComponent, SliderJointComponent...): links the PhysicsComponent of its actor to
	/// the one of another actor, or to the world. The box2d joint is made at BeginPlay (in the editor: when Play starts), from
	/// where the actors are then. Settings changed during the game are applied at the next Tick; changing the target or the
	/// anchors makes the joint again. Never two joints of the same kind on one actor: put the joint on the other actor.
	/// </summary>
	class JointComponent : public Component, public IDebuggable
	{
	public:
		JointCommon		common;
		Event<>			onBreak;		// broke (breakForce, breakTorque, Break) or the other body was destroyed
		EventList		onBreakCalls;

		void BeginPlay() override;
		void Tick(const Float& _deltaTime) override;
		void Deconstruct() override;

		/// <summary>Makes the joint now, from where the actors are (again after a break). Done at BeginPlay.</summary>
		void Attach();
		/// <summary>Destroys the joint and calls onBreak.</summary>
		void Break();
		/// <summary>Destroys the joint quietly.</summary>
		void Detach();

		bool IsAttached() const { return b2Joint_IsValid(jointId); }
		b2JointId GetJointId() const { return jointId; }

		/// <summary>How hard the joint pulls to hold the bodies together (the Inspector's force units), last physics step.</summary>
		FVector2 GetConstraintForce() const;
		/// <summary>How hard it twists to hold them (torque units of AddTorque), last physics step.</summary>
		Float GetConstraintTorque() const;

		/// <summary>False for a joint without anchors (MotorJointComponent): the Inspector hides them.</summary>
		virtual bool UsesAnchors() const { return true; }

	protected:
		explicit JointComponent(Actor* _owner);

		// A is the target (or the world), B this actor: a motor turns this actor relative to the target, an axis is the target's.
		struct Frame
		{
			b2BodyId	a, b;
			b2Vec2		localA, localB;		// the anchors, meters, in each body
			float		referenceAngle;		// angle of B minus angle of A at the start (radians)
		};

		virtual b2JointId Create(b2WorldId _world, const Frame& _frame) = 0;	// the joint of this kind, with all its settings
		virtual void Apply() = 0;			// the settings to the existing joint (they changed)
		virtual bool SettingsChanged() const = 0;
		virtual void SettingsApplied() = 0;
		virtual bool AutoAnchorAtTargetOrigin() const { return false; }			// a spring holds the target's position, not the same point
		virtual void DrawExtra(const FVector2& _anchor, const FVector2& _targetAnchor) { }	// what the debug outline adds (limits, axis)

		/// <summary>An axis given in degrees from this actor's x axis, in the world: where the joint has it once made.</summary>
		FVector2 AxisInWorld(const float& _degrees) const;
		/// <summary>The angle the limits of a hinge count from (radians): this actor's at the start, turned with the target.</summary>
		float FrameAngle() const;

		static float ToRadians(const float& _degrees) { return _degrees * 3.14159265f / 180.f; }
		static float ToDegrees(const float& _radians) { return _radians * 180.f / 3.14159265f; }
		static float Force(const float& _force) { return _force / (PX_TO_M * PX_TO_M); }	// the Inspector's units to box2d's
		static float Torque(const float& _torque) { return _torque / PX_TO_M; }

		b2JointId	jointId			= b2_nullJointId;
		bool		rebuild			= false;	// set by Apply when a setting box2d cannot change in place changed

	private:
		JointCommon	built;						// common when the joint was made
		bool		attached		= false;	// a joint was made and has not been destroyed by us
		bool		warned			= false;	// one warning about missing bodies
		float		builtReference	= 0.f;

		bool Bodies(b2BodyId& _a, b2BodyId& _b);
		void Anchors(FVector2& _anchor, FVector2& _targetAnchor) const;	// world pixels (the joint's, or the settings' before Play)
		void DrawDebug() override;
	};

	/// <summary>A joint with its own settings (a struct with ==): `settings` is what the Inspector shows and scripts change.</summary>
	template <typename S>
	class JointComponentOf : public JointComponent
	{
	public:
		using Settings = S;
		S settings;

	protected:
		using JointComponent::JointComponent;
		S applied;

		bool SettingsChanged() const override { return !(settings == applied); }
		void SettingsApplied() override { applied = settings; }
	};
}
