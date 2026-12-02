#pragma once
#include "Core/KrampusObject.h"
#include "Utilities/Math/Physics.h"
#include "box2d/box2d.h"
#include <unordered_map>

namespace Krampus
{
	class PhysicsComponent;

	/// <summary>
	/// Manages broad-phase and narrow-phase collision checks and multi-step collision resolution between colliders.
	/// </summary>
	class WorldPhysics : public KrampusObject
	{
		b2WorldId							physicsWorldID;
		b2BodyId							groundBody = b2_nullBodyId;	// GetGroundBody
		int									subStepsCount = 8;

		static constexpr float				MaxStepTime	= 1.f / 60.f;	// the longest step given to box2d
		static constexpr int				MaxSteps	= 8;			// steps per frame at most (a very slow frame is slowed down instead)

		// The body of each box2d shape, for the events: box2d reports the end of a contact with the ids of shapes that may be
		// destroyed already. A destroyed shape stays known two steps (retiredShapes) for that.
		std::unordered_map<uint64_t, PhysicsComponent*>	shapeOwners;
		std::vector<std::pair<uint64_t, uint64_t>>		retiredShapes;	// shape, step it was destroyed at
		uint64_t										stepCount	= 0;

		void DispatchEvents();	// the contact and trigger events of the last step, to the PhysicsComponents
		PhysicsComponent* OwnerOf(const b2ShapeId& _shape) const;

	public:
		/// <summary>
		/// Event broadcast when all collisions have been resolved for the current frame.
		/// </summary>
		Event<>								onResolveCollision;

		/// <summary>
		/// Broadcast before each box2d step with the step time (a frame can have several steps). Forces that must follow the
		/// body closely (vehicle suspension and tires) are applied here: box2d clears the forces after every step.
		/// </summary>
		Event<const float&>					onPreStep;

		/// <summary>
		/// Broadcast after each box2d step with the step time, before its contact events. The impulses of that step can be read
		/// (b2Body_GetContactData): a kinematic character reacts to what hit it there.
		/// </summary>
		Event<const float&>					onPostStep;

		/// <summary>
		/// Constructs a CollisionManager associated with the engine world.
		/// </summary>
		/// <param name="_engine">Pointer to Engine world.</param>
		WorldPhysics(Engine* _engine);

		/// <summary>
		/// Destroys the CollisionManager object and releases any associated resources.	
		/// </summary>
		~WorldPhysics();

		/// <summary>
		/// Executes multi-step collision detection and resolution across all registered colliders.
		/// </summary>
		void Update();

		/// <summary>
		/// Gets the Box2D physics world identifier.
		/// </summary>
		/// <returns>b2WorldId identifying the Box2D world.</returns>
		b2WorldId GetPhysicsWorldID()
		{
			return physicsWorldID;
		}

		/// <summary>
		/// Sets the gravity vector for the physics world.
		/// </summary>
		/// <param name="_gravity">The gravity vector to set, in pixel units.</param>
		void SetGravity(const FVector2& _gravity)
		{
			const FVector2& _meterGravity = _gravity / PX_TO_M;
			b2World_SetGravity(physicsWorldID, b2Vec2(_meterGravity.x, _meterGravity.y));
		}

		/// <summary>
		/// Retrieves the gravity vector from the physics world and converts it to the appropriate units.
		/// </summary>
		/// <returns>A FVector2 representing the gravity vector in the converted units.</returns>
		FVector2 GetGravity()
		{
			b2Vec2 _gravity = b2World_GetGravity(physicsWorldID);
			return FVector2(_gravity.x, _gravity.y) * PX_TO_M;
		}

		/// <summary>
		/// Enables or disables the sleeping feature in the physics world.
		/// </summary>
		/// <param name="_enable">If true, enables sleeping; if false, disables sleeping.</param>
		void EnableSleeping(bool _enable)
		{
			b2World_EnableSleeping(physicsWorldID, _enable);
		}

		/// <summary>
		/// Checks if sleeping is enabled in the physics world.
		/// </summary>
		/// <returns>True if sleeping is enabled; otherwise, false.</returns>
		bool IsSleepingEnabled()
		{
			return b2World_IsSleepingEnabled(physicsWorldID);
		}

		/// <summary>
		/// Enables or disables continuous physics simulation in the physics world.
		/// </summary>
		/// <param name="_enable">A boolean value indicating whether to enable (true) or disable (false) continuous physics.</param>
		void EnableContinuousPhysics(bool _enable)
		{
			b2World_EnableContinuous(physicsWorldID, _enable);
		}
		
		/// <summary>
		/// Checks if continuous physics simulation is enabled in the physics world.
		/// </summary>
		/// <returns>True if continuous physics is enabled; otherwise, false.</returns>
		bool IsContinuousPhysicsEnabled()
		{
			return b2World_IsContinuousEnabled(physicsWorldID);
		}

		/// <summary>
		/// Enables or disables warm starting in the physics simulation.
		/// </summary>
		/// <param name="_enable">A boolean value indicating whether to enable (true) or disable (false) warm starting.</param>
		void EnableWarmStarting(bool _enable)
		{
			b2World_EnableWarmStarting(physicsWorldID, _enable);
		}

		/// <summary>
		/// Checks if warm starting is enabled for the physics world.
		/// </summary>
		/// <returns>True if warm starting is enabled; otherwise, false.</returns>
		bool IsWarmStartingEnabled()
		{
			return b2World_IsWarmStartingEnabled(physicsWorldID);
		}

		/// <summary>
		/// Sets the number of sub-steps.
		/// </summary>
		/// <param name="_count">The number of sub-steps to set.</param>
		void SetSubStepsCount(int _count)
		{
			subStepsCount = _count;
		}

		/// <summary>
		/// Returns the number of sub-steps.
		/// </summary>
		/// <returns>The current value of subStepsCount.</returns>
		[[nodiscard]] int GetSubStepsCount()
		{
			return subStepsCount;
		}

		/// <summary>
		/// Sets the maximum linear speed for the physics world.
		/// </summary>
		/// <param name="_maxSpeed">The maximum linear speed to set.</param>
		void SetMaximumLinearSpeed(float _maxSpeed)
		{
			b2World_SetMaximumLinearSpeed(physicsWorldID, _maxSpeed);
		}

		/// <summary>
		/// Retrieves the maximum linear speed allowed in the physics world.
		/// </summary>
		/// <returns>The maximum linear speed as a float value.</returns>
		float GetMaximumLinearSpeed()
		{
			return b2World_GetMaximumLinearSpeed(physicsWorldID);
		}

		/// <summary>
		/// Sets the restitution threshold for the physics world.
		/// </summary>
		/// <param name="_threshold">The restitution threshold value to set.</param>
		void SetRestitutionThreshold(float _threshold)
		{
			b2World_SetRestitutionThreshold(physicsWorldID, _threshold);
		}

		/// <summary>
		/// Retrieves the restitution threshold value for the current physics world.
		/// </summary>
		/// <returns>The restitution threshold as a float value.</returns>
		float GetRestitutionThreshold()
		{
			return b2World_GetRestitutionThreshold(physicsWorldID);
		}

		/// <summary>
		/// Sets the hit event threshold for the physics world.
		/// </summary>
		/// <param name="_threshold">The threshold value to set for hit events.</param>
		void SetHitEventThreshold(float _threshold)
		{
			b2World_SetHitEventThreshold(physicsWorldID, _threshold);
		}

		/// <summary>
		/// Retrieves the hit event threshold value for the current physics world.
		/// </summary>
		/// <returns>The hit event threshold as a float value.</returns>
		float GetHitEventThreshold()
		{
			return b2World_GetHitEventThreshold(physicsWorldID);
		}

		/// <summary>
		/// Sets the contact tuning parameters for the physics world.
		/// </summary>
		/// <param name="_hertz">The frequency in Hertz for the contact solver.</param>
		/// <param name="_dampingRatio">The damping ratio for the contact solver.</param>
		/// <param name="_pushSpeed">The push speed for resolving contacts.</param>
		void SetContactTuning(float _hertz, float _dampingRatio, float _pushSpeed)
		{
			b2World_SetContactTuning(physicsWorldID, _hertz, _dampingRatio, _pushSpeed);
		}

		/// <summary>
		/// Rebuilds the static tree structure in the physics world.
		/// </summary>
		void RebuildStaticTree()
		{
			b2World_RebuildStaticTree(physicsWorldID);
		}

		/// <summary>
		/// Triggers an explosion using the provided explosion information.
		/// </summary>
		/// <param name="_info">The ExplosionInfo structure containing details about the explosion.</param>
		void Explode(ExplosionInfo _info);

		/// <summary>
		/// The first body on the segment _from -> _to (pixels). _channels: the collision channels it can hit (CollisionChannel bits,
		/// all by default). _ignore: an actor the ray goes through (the one that shoots it).
		/// </summary>
		RaycastHitInfo Raycast(const FVector2& _from, const FVector2& _to, const CollisionChannel& _channels = AllChannels(), const class Actor* _ignore = nullptr) const;

		/// <summary>
		/// Every body on the segment _from -> _to, the nearest first.
		/// </summary>
		std::vector<RaycastHitInfo> RaycastAll(const FVector2& _from, const FVector2& _to, const CollisionChannel& _channels = AllChannels(), const class Actor* _ignore = nullptr) const;

		/// <summary>
		/// The bodies with a shape touching the rectangle (pixels, not rotated).
		/// </summary>
		std::vector<class PhysicsComponent*> OverlapBox(const FVector2& _center, const FVector2& _size, const CollisionChannel& _channels = AllChannels()) const;

		/// <summary>
		/// The bodies with a shape touching the circle (pixels).
		/// </summary>
		std::vector<class PhysicsComponent*> OverlapCircle(const FVector2& _center, const Float& _radius, const CollisionChannel& _channels = AllChannels()) const;

		/// <summary>
		/// A static body without shape at the origin of the world: what a joint holds on to when it has no other actor
		/// (a pendulum hung in the air, a mouse joint). Made the first time it is asked for.
		/// </summary>
		b2BodyId GetGroundBody();

		/// <summary>For PhysicsComponent: a shape made, destroyed, a body gone (its shapes are forgotten at once).</summary>
		void RegisterShape(const b2ShapeId& _shape, PhysicsComponent* _owner);
		void RetireShape(const b2ShapeId& _shape);
		void Forget(const PhysicsComponent* _owner);

		/// <summary>Every collision channel.</summary>
		static constexpr CollisionChannel AllChannels() { return static_cast<CollisionChannel>(~0ull); }
	};
}