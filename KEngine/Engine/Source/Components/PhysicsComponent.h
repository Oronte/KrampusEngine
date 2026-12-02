#pragma once
#include "Component.h"
#include "Utilities/System/Debuggable.h"
#include "Utilities/System/CollisionChannel.h"
#include "Graphics/Shapes/ShapeObject.h"
#include "Reflection/EventList.h"
#include "box2d/box2d.h"

namespace Krampus
{
	class PhysicsComponent;

	/// <summary>
	/// What a physics event tells: the other body, where and how hard (point, normal and speed are only set by onCollisionBegin
	/// and onHit; the normal points from this body toward the other one).
	/// </summary>
	struct PhysicsContact
	{
		PhysicsComponent*	other		= nullptr;
		class Actor*		otherActor	= nullptr;
		FVector2			point;				// pixels, in the world
		FVector2			normal;				// from this body toward the other one
		Float				speed		= 0.f;	// pixels / second the bodies came closer at (onHit)
	};

	/// <summary>
	/// Component that integrates Box2D 2D rigid body physics simulation with an actor.
	/// </summary>
    class PhysicsComponent : public Component, public IDebuggable
    {
        b2BodyId    bodyId;
		b2ShapeId   shapeId;

        Event<>::ListenerHandle collisionResolveHandle;
        Event<FVector2>::ListenerHandle moveHandle;
        Event<Angle>::ListenerHandle rotateHandle;
        Event<FVector2>::ListenerHandle scaleHandle;

    public:
		// ---- Events (broadcast after the physics step, never while box2d is working)
		// A body made of several shapes (a concave polygon) tells once per other body, not once per shape.

		/// <summary>Another body starts touching this one (not for a trigger).</summary>
		Event<const PhysicsContact&>	onCollisionBegin;
		/// <summary>The other body does not touch this one anymore (or it was destroyed).</summary>
		Event<const PhysicsContact&>	onCollisionEnd;
		/// <summary>Another body hits this one faster than the hit threshold of the world (SetHitEventsEnabled must be on for one of the two).</summary>
		Event<const PhysicsContact&>	onHit;
		/// <summary>A body enters this trigger, or this body enters a trigger.</summary>
		Event<const PhysicsContact&>	onTriggerBegin;
		/// <summary>A body leaves this trigger, or this body leaves a trigger.</summary>
		Event<const PhysicsContact&>	onTriggerEnd;

		/// <summary>The same moments, as functions to call set in the Inspector (GetLastContact gives the other body).</summary>
		EventList						onCollisionBeginCalls;
		EventList						onCollisionEndCalls;
		EventList						onHitCalls;
		EventList						onTriggerBeginCalls;
		EventList						onTriggerEndCalls;

		/// <summary>
		/// A trigger (box2d sensor) does not collide: it only tells what enters and leaves it (onTriggerBegin / onTriggerEnd).
		/// </summary>
		void SetTrigger(const bool& _trigger);
		bool IsTrigger() const { return trigger; }

		/// <summary>onHit needs it on one of the two bodies (off by default: box2d computes the speed of every contact for it).</summary>
		void SetHitEventsEnabled(const bool& _enable);
		bool AreHitEventsEnabled() const { return hitEvents; }

		/// <summary>The bodies that touch this one now.</summary>
		const std::vector<PhysicsComponent*>& GetTouching() const { return touching; }
		/// <summary>The bodies in this trigger now, or the triggers this body is in.</summary>
		const std::vector<PhysicsComponent*>& GetOverlapping() const { return overlapping; }
		bool IsTouching(const PhysicsComponent* _other) const;
		bool IsOverlapping(const PhysicsComponent* _other) const;

		/// <summary>The contact of the last event of this body (for the functions of the event lists).</summary>
		const PhysicsContact& GetLastContact() const { return lastContact; }

		/// <summary>
		/// Constructs a PhysicsComponent that always has the shape of the owner's SpriteComponent (see SetMatchSprite).
		/// Without a sprite it is a box of 100 x 100 until one is added.
		/// </summary>
		/// <param name="_owner">Pointer to owning Actor.</param>
        PhysicsComponent(Actor* _owner);

		/// <summary>
		/// Constructs a PhysicsComponent with a circular Box2D body of the specified radius (a custom shape: it does not follow the sprite).
		/// </summary>
		/// <param name="_owner">Pointer to owning Actor.</param>
		/// <param name="_radius">Radius of the physics circle.</param>
        PhysicsComponent(Actor* _owner, const Float& _radius);

		/// <summary>
		/// Constructs a PhysicsComponent with a box Box2D body of the specified dimensions (a custom shape: it does not follow the sprite).
		/// </summary>
		/// <param name="_owner">Pointer to owning Actor.</param>
		/// <param name="_size">Width and height of the physics box.</param>
        PhysicsComponent(Actor* _owner, const FVector2& _size);

		void Construct() override;

		/// <summary>
		/// Follows the sprite: its shape is changed when the sprite's one is (checked every frame).
		/// </summary>
		void Tick(const Float& _deltaTime) override;

		/// <summary>
		/// Lifecycle callback invoked when the component is deconstructed, destroying the Box2D body.
		/// </summary>
		void Deconstruct() override;

		/// <summary>
		/// Callback invoked after collision resolution to synchronize transforms.
		/// </summary>
        void OnCollisionResolve();

		/// <summary>
		/// Body type as box2d numbers it: 0 static, 1 kinematic, 2 dynamic.
		/// </summary>
		int GetBodyType() const;

		/// <summary>
		/// Sets the body type (0 static, 1 kinematic, 2 dynamic).
		/// </summary>
		void SetBodyType(const int& _type);

		/// <summary>
		/// Configures the Box2D body type as dynamic (fully simulated by forces and gravity).
		/// </summary>
        void SetDynamic();

		/// <summary>
		/// Configures the Box2D body type as static (immovable, unaffected by forces).
		/// </summary>
        void SetStatic();

		/// <summary>
		/// Configures the Box2D body type as kinematic (moved only by script/velocity, unaffected by forces).
		/// </summary>
        void SetKinematic();

		/// <summary>
		/// Sets the linear velocity of an object.
		/// </summary>
		/// <param name="_velocity">The new linear velocity to set, represented as an FVector2.</param>
		void SetLinearVelocity(const FVector2& _velocity);

		/// <summary>
		/// Retrieves the current linear velocity as a 2D vector.
		/// </summary>
		/// <returns>A FVector2 representing the current linear velocity.</returns>
		FVector2 GetLinearVelocity() const;

		/// <summary>
		/// Sets the angular velocity to the specified value.
		/// </summary>
		/// <param name="_velocity">The new angular velocity to set.</param>
		void SetAngularVelocity(const Float& _velocity);

		/// <summary>
		/// Retrieves the current angular velocity.
		/// </summary>
		/// <returns>The current angular velocity as a Float.</returns>
		Float GetAngularVelocity() const;

		/// <summary>
		/// Sets the linear damping value.
		/// </summary>
		/// <param name="_damping">The linear damping value to set.</param>
		void SetLinearDamping(const Float& _damping);

		/// <summary>
		/// Retrieves the linear damping value.
		/// </summary>
		/// <returns>The linear damping value as a Float.</returns>
		Float GetLinearDamping() const;

		/// <summary>
		/// Sets the angular damping value.
		/// </summary>
		/// <param name="_damping">The new angular damping value to set.</param>
		void SetAngularDamping(const Float& _damping);

		/// <summary>
		/// Retrieves the angular damping value.
		/// </summary>
		/// <returns>The current angular damping as a Float.</returns>
		Float GetAngularDamping() const;

		/// <summary>
		/// Sets the gravity scale factor.
		/// </summary>
		/// <param name="_scale">The new gravity scale to apply.</param>
		void SetGravityScale(const Float& _scale);

		/// <summary>
		/// Retrieves the current gravity scale value.
		/// </summary>
		/// <returns>The gravity scale as a Float.</returns>
		Float GetGravityScale() const;

		/// <summary>
		/// Sets the mass data, including mass, inertia, and center of mass for an object.
		/// </summary>
		/// <param name="_mass">The mass value to set.</param>
		/// <param name="_inertia">The moment of inertia to set.</param>
		/// <param name="_center">The center of mass as a 2D vector.</param>
		void SetMassData(const Float& _mass, const Float& _inertia, const FVector2& _center);
		
		/// <summary>
		/// Retrieves the mass, inertia, and center of mass data.
		/// </summary>
		/// <param name="_mass">Reference to a variable that will receive the mass value.</param>
		/// <param name="_inertia">Reference to a variable that will receive the inertia value.</param>
		/// <param name="_center">Reference to a variable that will receive the center of mass as a 2D vector.</param>
		void GetMassData(Float& _mass, Float& _inertia, FVector2& _center) const;
		
		/// <summary>
		/// Calculates and applies the mass of an object based on its constituent shapes.
		/// </summary>
		void ApplyMassFromShapes();

		/// <summary>
		/// Sets whether the rotation is fixed.
		/// </summary>
		/// <param name="_fixed">A boolean value indicating if the rotation should be fixed (true) or not (false).</param>
		void SetFixedRotation(const bool& _fixed);

		/// <summary>
		/// Enables or disables sleeping for the physics object.
		/// </summary>
		/// <param name="_enable">A boolean value indicating if sleeping should be enabled (true) or disabled (false).</param>
		void EnableSleeping(const bool& _enable);
		
		/// <summary>
		/// Checks if sleeping is allowed for the physics object.
		/// </summary>
		/// <returns>A boolean value indicating if sleeping is allowed (true) or not (false).</returns>
		bool IsSleepingAllowed() const;
		
		/// <summary>
		/// Sets the sleep threshold for the physics object.
		/// </summary>
		/// <param name="_threshold">The sleep threshold value.</param>
		void SetSleepThreshold(const Float& _threshold);
		
		/// <summary>
		/// Retrieves the sleep threshold for the physics object.
		/// </summary>
		/// <returns>The sleep threshold value.</returns>
		Float GetSleepThreshold() const;
		
		/// <summary>
		/// Sets the awake state for the physics object.
		/// </summary>
		/// <param name="_awake">A boolean value indicating if the object should be awake (true) or asleep (false).</param>
		void SetAwake(const bool& _awake);
		
		/// <summary>
		/// Checks if the object is currently awake.
		/// </summary>
		/// <returns>true if the object is awake; otherwise, false.</returns>
		bool IsAwake() const;
		
		/// <summary>
		/// Enables the physics component.
		/// </summary>
		void Enable();
		
		/// <summary>
		/// Disables the physics component.
		/// </summary>
		void Disable();
		
		/// <summary>
		/// Enables or disables contact events for the physics object.
		/// </summary>
		/// <param name="_enable">A boolean value indicating if contact events should be enabled (true) or disabled (false).</param>
		void EnableContactEvents(bool _enable);
		
		/// <summary>
		/// Sets the bullet state for the physics object.
		/// </summary>
		/// <param name="_bullet">A boolean value indicating if the object should be treated as a bullet (true) or not (false).</param>
		void SetBullet(const bool& _bullet);

		/// <summary>
		/// Sets the collision filter for the physics object, defining its category, mask, and group index.
		/// </summary>
		/// <param name="_category"></param>
		/// <param name="_mask"></param>
		/// <param name="groupIndex"></param>
		void SetFilter(const CollisionChannel& _category, const CollisionChannel& _mask, int32_t groupIndex = 0);

		/// <summary>Whether the rotation is fixed.</summary>
		bool IsFixedRotation() const;

		/// <summary>Whether the body takes part in the simulation (see Enable / Disable).</summary>
		bool IsEnabled() const;

		/// <summary>Whether the shape reports contact events.</summary>
		bool AreContactEventsEnabled() const;

		/// <summary>Whether the body is treated as a bullet (continuous collision against other dynamic bodies).</summary>
		bool IsBullet() const;

		/// <summary>Gets the collision filter set by SetFilter.</summary>
		void GetFilter(CollisionChannel& _category, CollisionChannel& _mask, int32_t& _groupIndex) const;

		// ---- Shape of the body (the body keeps its velocity and settings when its shape changes)
		// Sizes are given without the scale of the actor: the body is always scaled like the actor (and its sprite).

		/// <summary>
		/// True (the default): the shape is always the one of the owner's SpriteComponent (type, size, radius, polygon).
		/// False: a custom shape, set with the functions below. Setting a shape turns it off.
		/// </summary>
		void SetMatchSprite(const bool& _match);
		bool IsMatchingSprite() const { return matchSprite; }

		/// <summary>Takes the shape of the sprite at once if it changed (done every frame by Tick when the shape matches the sprite).</summary>
		void SyncWithSprite();

		/// <summary>A box of this size, centered on the actor (a custom shape).</summary>
		void SetShapeBox(const FVector2& _size);

		/// <summary>A circle of this radius, centered on the actor (a custom shape).</summary>
		void SetShapeCircle(const Float& _radius);

		/// <summary>
		/// The polygon of a shape of Content/Shapes (concave included: box2d gets it as several convex pieces of at most 8 points).
		/// A custom shape.
		/// </summary>
		void SetShapePolygon(const std::string& _shapeName);

		/// <summary>Turns the shape into a box, a circle or a polygon of about the same size (a custom shape).</summary>
		void SetShapeType(const ShapeType& _type);

		/// <summary>Every shape a body can have (the "shape" property: saved as this number, never reorder).</summary>
		enum class BodyShape { Box, Circle, Polygon, Capsule, Segment, Chain };

		/// <summary>A capsule filling a box of this size: its round ends are on the short sides (a custom shape).</summary>
		void SetShapeCapsule(const FVector2& _size);

		/// <summary>A line of this length along the x axis of the actor. No mass and no inside: for static bodies (a custom shape).</summary>
		void SetShapeSegment(const Float& _length);

		/// <summary>
		/// The outline of a shape of Content/Shapes as a box2d chain: one-sided segments, smooth to slide on (terrain, walls of a level).
		/// No mass and never a trigger: for static bodies. A loop collides on its outside, an open chain on the side of its ticks
		/// (debug view); SetChainFlip turns that around. A custom shape.
		/// </summary>
		void SetShapeChain(const std::string& _shapeName);
		void SetChainLoop(const bool& _loop);
		bool IsChainLoop() const { return chainLoop; }
		void SetChainFlip(const bool& _flip);
		bool IsChainFlipped() const { return chainFlip; }

		/// <summary>Turns the shape into another one of about the same size (a custom shape).</summary>
		void SetBodyShape(const BodyShape& _shape);
		BodyShape GetBodyShape() const { return bodyShape; }

		/// <summary>Moves the shape away from the actor's position (pixels, before the scale of the actor). Any shape.</summary>
		void SetShapeOffset(const FVector2& _offset);
		FVector2 GetShapeOffset() const { return shapeOffset; }

		/// <summary>Turns the shape on the body (degrees). Any shape.</summary>
		void SetShapeAngle(const Float& _degrees);
		Float GetShapeAngle() const { return shapeAngle; }

		/// <summary>Rounds the corners of a box (pixels; the box keeps its size).</summary>
		void SetCornerRadius(const Float& _radius);
		Float GetCornerRadius() const { return cornerRadius; }

		/// <summary>The nearest of box, circle and polygon (a capsule or a segment is a box, a chain a polygon).</summary>
		ShapeType GetShapeType() const;
		FVector2 GetBoxSize() const { return debugSize; }			// box and capsule
		Float GetSegmentLength() const { return debugSize.x; }
		Float GetCircleRadius() const { return debugRadius; }
		const std::string& GetPolygonName() const { return polygonName; }	// polygon and chain

		// ---- Surface (every shape of the body)

		/// <summary>Kilograms per square meter (1 m = 100 px). Computes the mass again from the shape.</summary>
		void SetDensity(const Float& _density);
		Float GetDensity() const { return density; }

		/// <summary>0: ice, about 0.6: most things, 1 and more: rubber. Two touching bodies use the mean of theirs.</summary>
		void SetFriction(const Float& _friction);
		Float GetFriction() const { return material.friction; }

		/// <summary>Bounciness: 0 does not bounce, 1 bounces back as high. Two touching bodies use the larger one.</summary>
		void SetRestitution(const Float& _restitution);
		Float GetRestitution() const { return material.restitution; }

		/// <summary>Slows a rolling circle or capsule down (0: rolls for ever, about 0.1: grass).</summary>
		void SetRollingResistance(const Float& _resistance);
		Float GetRollingResistance() const { return material.rollingResistance; }

		/// <summary>Speed of the surface (pixels / second, clockwise: the top goes right): what stands on it is carried, like a conveyor belt.</summary>
		void SetTangentSpeed(const Float& _speed);
		Float GetTangentSpeed() const { return -material.tangentSpeed * PX_TO_M; }

		/// <summary>
		/// A one-way platform: other bodies only collide with it from above (the top of the actor, turned with it); they go
		/// through it from below and from the sides. PlayerMovementComponent stands on it and drops through it with down + jump.
		/// </summary>
		void SetOneWay(const bool& _oneWay);
		bool IsOneWay() const { return oneWay; }

		// ---- Forces, in the units of the Inspector: an impulse changes the velocity by impulse / mass (px/s) at once, a force
		// by force / mass every second. A torque or an angular impulse turns it the same way with the rotational inertia.
		// A force lasts one physics step: apply it every frame. They wake the body up. A static body ignores them.

		void AddForce(const FVector2& _force);
		void AddForceAtPoint(const FVector2& _force, const FVector2& _worldPoint);	// also turns the body (pixels, in the world)
		void AddImpulse(const FVector2& _impulse);
		void AddImpulseAtPoint(const FVector2& _impulse, const FVector2& _worldPoint);
		void AddTorque(const Float& _torque);				// positive: clockwise on screen
		void AddAngularImpulse(const Float& _impulse);

		// ---- Bodies this one never collides with (a box2d filter joint between the two; both bodies still collide with the rest)

		void IgnoreCollisionWith(const PhysicsComponent* _other, const bool& _ignore = true);
		bool IsIgnoring(const PhysicsComponent* _other) const;

		/// <summary>The actor of the "ignoredActor" property (its PhysicsComponent is ignored). nullptr: none.</summary>
		void SetIgnoredActor(Actor* _actor);
		Actor* GetIgnoredActor() const { return ignoredActor; }

		/// <summary>Whether a world position (pixels) is inside the box2d shape of the body (every piece of a concave polygon).</summary>
		bool ContainsPoint(const FVector2& _worldPosition) const;

		// ---- Driven by a movement component (PlayerMovementComponent; PhysicsComponentDriving.cpp). At run time only, never saved.

		/// <summary>
		/// The body becomes a vertical capsule (halfHeight <= radius: a circle) until ClearShapeOverride or another shape is set:
		/// what other bodies touch is the shape the movement sweeps. The saved shape (sprite's or custom) does not change.
		/// </summary>
		void SetCapsuleOverride(const Float& _radius, const Float& _halfHeight, const FVector2& _centerOffset = FVector2());
		void ClearShapeOverride();
		bool HasShapeOverride() const { return capsuleOverride; }

		/// <summary>
		/// A kinematic body follows the actor by VELOCITY during the next physics step (box2d pushes what it meets smoothly and
		/// knows how fast it goes), instead of being teleported each time the actor moves. Call it every frame; a long move
		/// (a respawn) teleports. Another body type is placed at once.
		/// </summary>
		void DriveTo(const FVector2& _position, const Angle& _rotation, const Float& _deltaTime);
		/// <summary>Back to teleporting with the actor (the movement component is gone), velocity cleared.</summary>
		void StopDriving();
		bool IsDrivenByMovement() const { return drivenByMovement; }
		/// <summary>
		/// Driven dynamic body: how much what it met during the physics steps changed its velocity (px/s): the hit a character
		/// takes (a car, a crate), box2d having used the body's real mass. Zero for a kinematic body.
		/// </summary>
		FVector2 GetDriveKnock() const;

		/// <summary>The box2d body (its shapes give the sweep of a ProjectileMovementComponent).</summary>
		b2BodyId GetBodyId() const { return bodyId; }

		/// <summary>Center of mass of the body, in world pixels (drawn as a yellow cross by the debug outline).</summary>
		FVector2 GetWorldCenterOfMass() const;

    private:
        void DrawDebug() override;	// outline of the box2d shape, where the body is

        BodyShape   bodyShape   = BodyShape::Box;			// what the box2d shapes are, to rebuild them
        Float       debugRadius = 0.f;						// without the scale
        FVector2    debugSize;								// without the scale (a segment: its length in x)
        std::string polygonName = ShapeAssets::DEFAULT_NAME;
        bool        matchSprite = true;
        FVector2    builtScale  = FVector2(1.f, 1.f);		// scale of the actor when the box2d shapes were made
        FVector2    shapeOffset;							// pixels, before the scale
        Float       shapeAngle  = 0.f;						// degrees
        Float       cornerRadius = 0.f;						// a box only, pixels
        bool        chainLoop   = true;
        bool        chainFlip   = false;
        b2ChainId   chainId     = b2_nullChainId;			// a chain shape: its segments are in shapeIds too
        std::vector<b2ShapeId>				shapeIds;		// every box2d shape of the body (shapeId is the first)
        Float                               density     = 1.f;
        b2SurfaceMaterial                   material    = b2DefaultShapeDef().material;
        bool                                oneWay      = false;
        Actor*                              ignoredActor = nullptr;		// the property (cleared by the reflection when it is destroyed)
        b2JointId                           ignoredJoint = b2_nullJointId;
        std::vector<b2JointId>              filterJoints;	// IgnoreCollisionWith (box2d destroys them with either body)
        b2Filter    filter      = b2DefaultFilter();		// kept: a new shape gets it too
        ListenerHandle shapeSavedHandle;
        bool        trigger     = false;
        bool        hitEvents   = false;
        bool        capsuleOverride		= false;	// SetCapsuleOverride (runtime only)
        Float       overrideRadius		= 0.f;
        Float       overrideHalfHeight	= 0.f;
        FVector2    overrideCenter;							// from the actor origin, pixels (a crouched capsule keeps its feet)
        bool        drivenByMovement	= false;	// DriveTo: the actor's moves do not teleport the body
        bool        followingBody		= false;	// OnCollisionResolve moves the actor: its move events leave the body alone
        b2Vec2      driveVelocity		= { 0.f, 0.f };	// m/s given by the last DriveTo

        // How many shapes of each other body touch (or overlap) a shape of this one: an event at 0 -> 1 and 1 -> 0 only.
        std::vector<std::pair<PhysicsComponent*, int>>	contactCounts;
        std::vector<std::pair<PhysicsComponent*, int>>	overlapCounts;
        std::vector<PhysicsComponent*>					touching;
        std::vector<PhysicsComponent*>					overlapping;
        PhysicsContact									lastContact;

        b2ShapeDef ShapeDef();	// density, trigger, events, user data: the same for every shape of the body
        bool IsAlive() const { return b2Body_IsValid(bodyId); }

        // Called by WorldPhysics with the events of a step (+1 begins, -1 ends).
        void CountContact(const PhysicsContact& _contact, const int& _delta);
        void CountOverlap(const PhysicsContact& _contact, const int& _delta);
        void Hit(const PhysicsContact& _contact);
        friend class WorldPhysics;

        void Init();
        bool BeginShape(const BodyShape& _shape);	// the old shapes destroyed; false without a body
        b2Vec2 ToBody(const FVector2& _local) const;	// a point of the shape (pixels) on the body (meters): turned, moved, scaled
        void MakeCircle(const Float& _radius);
        void MakeRectangle(const FVector2& _size);
        void MakePolygon(const std::string& _shapeName);
        void MakeCapsuleShape(const FVector2& _size);
        void MakeSegment(const Float& _length);
        void MakeChain(const std::string& _shapeName);
        void MakeCapsule();	// the override (SetCapsuleOverride)
        void Rebuild();	// the same shape again, at the scale of the actor
        void DestroyShapes();
        void AddShape(b2ShapeId _shape);
    };
}
