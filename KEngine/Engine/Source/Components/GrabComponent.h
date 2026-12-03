#pragma once
#include "Component.h"
#include "Utilities/System/Debuggable.h"
#include "Reflection/EventList.h"
#include "box2d/box2d.h"

namespace Krampus
{
	class PhysicsComponent;

	/// <summary>
	/// Grabs a dynamic body and pulls it toward a point, like a hand or the mouse (a box2d mouse joint): drag and throw things.
	/// Bind GrabUnderMouse to a press and Release to its release in an InputComponent. The pull is springy: what is grabbed
	/// still collides and keeps its speed when it is released.
	/// </summary>
	class GrabComponent : public Component, public IDebuggable
	{
	public:
		bool		followMouse		= true;		// the point is the mouse; off: this actor's position + targetOffset
		FVector2	targetOffset;				// pixels from this actor's position, turned with it
		float		maxForce		= 0.f;		// the Inspector's force units; 0: 1000 x the mass of what is grabbed
		float		stiffness		= 5.f;		// oscillations per second of the pull
		float		damping			= 0.7f;		// 0: swings for ever, 1: no swing
		Event<>		onGrab;
		Event<>		onRelease;
		EventList	onGrabCalls;
		EventList	onReleaseCalls;

		explicit GrabComponent(Actor* _owner);
		void Tick(const Float& _deltaTime) override;
		void Deconstruct() override;

		/// <summary>Grabs the dynamic body under a point of the world (pixels), not this actor's, or the nearest ball of a soft body
		/// or piece of a rope within 24 pixels. False: nothing there.</summary>
		bool GrabAt(const FVector2& _worldPoint);
		/// <summary>Grabs this body by this point of the world (pixels). Releases what was grabbed before.</summary>
		bool Grab(PhysicsComponent* _body, const FVector2& _worldPoint);
		/// <summary>Grabs any dynamic box2d body (a ball of a SoftBodyComponent...) by this point of the world (pixels).</summary>
		bool GrabBody(const b2BodyId& _body, const FVector2& _worldPoint);
		bool GrabUnderMouse();
		bool GrabAtTarget();	// under the target point (the mouse, or this actor's position + targetOffset)
		void Release();

		bool IsGrabbing() const { return b2Joint_IsValid(jointId); }
		PhysicsComponent* GetGrabbed() const;
		/// <summary>Where what is grabbed is pulled to (pixels, in the world).</summary>
		FVector2 GetTargetPoint() const;
		FVector2 GetMouseWorldPosition() const;

	private:
		static constexpr float RawReach = 24.f;	// pixels: how far GrabAt looks for a body that is not a PhysicsComponent

		b2JointId	jointId		= b2_nullJointId;
		bool		grabbing	= false;	// to tell onRelease when box2d destroyed the joint with the body

		void DrawDebug() override;
	};
}
