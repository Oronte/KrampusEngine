#pragma once
#include "Component.h"
#include "DrivenBody.h"
#include "GameplayTags/GameplayTag.h"
#include "Reflection/EventList.h"
#include "Input/InputPlayer.h"
#include "Utilities/Math/Physics.h"
#include "Utilities/System/Debuggable.h"
#include "box2d/box2d.h"

namespace Krampus
{
	/// <summary>How the player moves (saved as an int: never reorder).</summary>
	enum class PlayerMovementType : int
	{
		Platformer	= 0,	// side view: gravity, floor, jumps
		TopDown		= 1,	// seen from above: 8 directions, no gravity
	};

	/// <summary>What the movement is doing now.</summary>
	enum class PlayerMovementMode : int
	{
		None		= 0,	// no movement (disabled, or SetMovementMode)
		Walking		= 1,	// on a floor (platformer)
		Falling		= 2,	// in the air (platformer)
		TopDown		= 3,	// moving on the plane (top-down)
	};

	/// <summary>
	/// Moves a player (or any character) like Unreal's CharacterMovementComponent, in 2D. Two types:
	///  - Platformer: walking on floors and slopes (walkableFloorAngle), steps (maxStepHeight), falling with gravity, jumps (height, double
	///    jump, coyote time, jump buffer, variable height), air control, wall slide and wall jump, crouch (smaller capsule, cannot stand
	///    up under a ceiling), sprint, dash, one-way platforms (a Gameplay Tag; down + jump drops through), moving platforms.
	///  - TopDown: 8 directions with acceleration and deceleration, sprint, dash, turning toward the movement.
	/// Collisions: a capsule (or the shape of the actor's PhysicsComponent) is swept in the box2d world and slides along what it hits.
	/// It moves the ACTOR: a dynamic PhysicsComponent of the actor is made kinematic (it still pushes crates and is seen by triggers).
	///
	/// Input: by default (useDefaultInput) it gives player 0 the context _internal/PlayerDefault (KEngine/Content/Input) and reads its actions:
	///     move: arrows / ZQSD / WASD / left stick, jump: Space / A, sprint: Left Shift / LB, crouch: C / Left Ctrl (Down in a platformer),
	///     dash: F / B.
	/// Scripts drive it instead with AddMovementInput, Jump / StopJumping, Crouch / UnCrouch, StartSprint / StopSprint, Dash.
	/// With a NetworkSyncComponent that another machine owns, it does nothing (the network moves the actor).
	///
	/// Units: pixels, pixels / second, degrees. "Up" is against the gravity of the Physics settings.
	/// </summary>
	class PlayerMovementComponent : public Component, public IDebuggable
	{
	public:
		// ---- General
		int			movementType				= 0;		// PlayerMovementType
		bool		movementEnabled				= true;
		bool		useDefaultInput				= true;		// reads the keyboard / gamepad itself
		float		inputDeadZone				= 0.2f;		// stick values under this are ignored
		bool		useOwnerShape				= false;	// sweeps the PhysicsComponent's shape (else the capsule below; no crouch shrink)
		float		capsuleRadius				= 16.f;
		float		capsuleHalfHeight			= 32.f;		// half of the height (platformer); top-down uses a circle of capsuleRadius
		int			collisionChannels			= -1;		// what blocks it (CollisionChannel bits)

		// ---- Ground (platformer) and plane (top-down)
		float		maxWalkSpeed				= 300.f;
		float		maxSprintSpeed				= 500.f;
		float		maxCrouchSpeed				= 140.f;
		float		acceleration				= 2400.f;	// px / s / s toward the wanted speed
		float		deceleration				= 3000.f;	// px / s / s without input
		float		turnAroundMultiplier		= 2.f;		// acceleration times this when going the other way
		float		walkableFloorAngle			= 46.f;		// steeper is a wall: it slides down
		float		maxStepHeight				= 12.f;		// small ledges it walks up
		bool		canWalkOffLedges			= true;
		bool		canWalkOffLedgesWhenCrouching = false;
		bool		impartPlatformVelocity		= true;		// leaving a moving platform keeps its velocity

		// ---- Jump and air (platformer)
		float		jumpHeight					= 150.f;	// pixels reached by a full jump (the jump velocity comes from the gravity)
		int			maxJumpCount				= 1;		// 2 = double jump
		bool		variableJumpHeight			= true;		// releasing jump early cuts the jump
		float		jumpCutMultiplier			= 0.45f;	// upward speed kept when released
		float		coyoteTime					= 0.1f;		// seconds it can still jump after leaving a ledge
		float		jumpBufferTime				= 0.12f;	// a jump pressed this long before landing still happens
		float		airControl					= 0.8f;		// part of acceleration it has in the air
		float		airDeceleration				= 600.f;	// in the air without input
		float		gravityScale				= 1.f;
		float		fallGravityMultiplier		= 1.6f;		// falls faster than it rises (snappier jumps)
		float		maxFallSpeed				= 1400.f;

		// ---- Walls (platformer)
		bool		wallSlide					= false;	// pushing against a wall while falling slows the fall
		float		wallSlideSpeed				= 120.f;
		bool		wallJump					= false;
		FVector2	wallJumpVelocity			= FVector2(380.f, 620.f);	// x away from the wall, y up
		float		wallJumpInputLockTime		= 0.15f;	// the input toward the wall is ignored this long after a wall jump

		// ---- Crouch, sprint, dash
		bool		canCrouch					= true;
		float		crouchedHalfHeight			= 20.f;		// the capsule keeps its feet where they are
		bool		canSprint					= true;
		bool		canDash						= true;
		float		dashSpeed					= 950.f;
		float		dashDuration				= 0.15f;
		float		dashCooldown				= 0.45f;
		int			maxAirDashes				= 1;		// platformer: dashes before landing again
		bool		dashAllDirections			= false;	// platformer: dashes up / down too (top-down always)

		// ---- One-way platforms (platformer)
		GameplayTag	oneWayPlatformTag;						// actors with this tag are crossed from below and stood on
		float		dropThroughTime				= 0.25f;	// down + jump on one: falls through it this long

		// ---- Top-down
		bool		rotateToMovement			= false;
		float		rotationRate				= 720.f;	// degrees per second (0: at once)
		float		rotationOffset				= 0.f;		// a picture drawn pointing up: 90

		// ---- Animation: sets these parameters of an AnimationComponentSM of the actor when its graph has them:
		// Speed, VerticalSpeed, Grounded, Falling, Crouching, Sprinting, Dashing, WallSliding (floats / bools), Jump, Land (triggers).
		bool		driveAnimation				= true;

		// ---- Simulation
		float		maxSimulationTimeStep		= 1.f / 60.f;	// longer frames are cut in steps

		// ---- Physics objects (Unreal's bEnablePhysicsInteraction): dynamic bodies it walks into are pushed (by mass: a light
		// crate goes at its speed, a heavy one barely), what hits it pushes it back (a car knocks it away), its weight presses
		// on what it stands on.
		bool		enablePhysicsInteraction	= true;
		float		mass						= 80.f;		// kg
		float		maxPushForce				= 800.f;	// newtons it can push with (a person: 500 to 1000)

		// ---- Events
		Event<>											onJumped;
		Event<const Float&>								onLanded;			// the speed it hit the floor at
		Event<PlayerMovementMode, PlayerMovementMode>	onMovementModeChanged;	// old, new
		Event<const FVector2&>							onDashStarted;		// the direction
		Event<const FVector2&>							onWallJumped;		// the wall normal
		Event<const bool&>								onCrouchChanged;	// true: crouched
		EventList	onJumpCalls;		// set in the Inspector
		EventList	onLandCalls;
		EventList	onDashCalls;
		EventList	onWallJumpCalls;

		PlayerMovementComponent(Actor* _owner);

		void BeginPlay() override;
		void Tick(const Float& _deltaTime) override;
		void Deconstruct() override;

		// ---- Input (what a script or an event list calls)
		/// <summary>A direction to move this frame (added up, then used and cleared by the next Tick). Platformer: only x matters (y: crouch / drop).</summary>
		void AddMovementInput(const FVector2& _direction, const Float& _scale = 1.f);
		void Jump();
		void StopJumping();
		void Crouch();
		void UnCrouch();
		void StartSprint();
		void StopSprint();
		void Dash();

		// ---- Velocity
		FVector2 GetVelocity() const { return velocity; }
		void SetVelocity(const FVector2& _velocity) { velocity = _velocity; }
		/// <summary>Unreal's LaunchCharacter: adds _velocity, or replaces x / y. It leaves the floor when it goes up.</summary>
		void Launch(const FVector2& _velocity, const bool _overrideX = false, const bool _overrideY = false);
		/// <summary>The speed it tries to reach now (walk, sprint or crouch).</summary>
		Float GetMaxSpeed() const;

		// ---- State
		PlayerMovementMode GetMovementMode() const { return mode; }
		void SetMovementMode(const PlayerMovementMode& _mode);
		bool IsGrounded() const { return mode == PlayerMovementMode::Walking; }
		bool IsFalling() const { return mode == PlayerMovementMode::Falling; }
		bool IsCrouching() const { return crouched; }
		bool IsSprinting() const;
		bool IsDashing() const { return dashTimer > 0.f; }
		bool IsWallSliding() const { return wallSliding; }
		bool CanJump() const;
		/// <summary>-1 facing left, 1 facing right (the last horizontal input).</summary>
		int GetFacing() const { return facing; }
		FVector2 GetFloorNormal() const { return floorNormal; }
		FVector2 GetLastInputVector() const { return lastInput; }
		int GetJumpCount() const { return jumpCount; }
		/// <summary>Up (against the gravity) and right (along the floor), unit vectors.</summary>
		FVector2 GetUp() const;
		FVector2 GetRight() const { const FVector2 _up = GetUp(); return FVector2(-_up.y, _up.x); }

	private:
		PlayerMovementMode	mode			= PlayerMovementMode::None;
		FVector2		velocity;
		bool			started				= false;

		// Input of this frame
		FVector2		pendingInput;
		FVector2		lastInput;
		bool			jumpPressed			= false;	// edge, from Jump()
		bool			jumpHeld			= false;
		bool			wantsCrouch			= false;
		bool			wantsSprint			= false;
		bool			dashPressed			= false;
		bool			defaultJump			= false;	// keys held last frame (edges of the default input)
		bool			defaultDash			= false;
		HeldInputContext		defaultInput;	// _internal/PlayerDefault while useDefaultInput
		InputActionInstance*	defaultActions[5] = { };	// move, jump, sprint, crouch, dash
		FVector2		padStick;

		// Jump, dash, walls
		int				jumpCount			= 0;
		float			coyoteTimer			= 0.f;
		float			jumpBufferTimer		= 0.f;
		bool			jumpCutDone			= true;
		float			dashTimer			= 0.f;
		float			dashCooldownTimer	= 0.f;
		int				airDashes			= 0;
		FVector2		dashDirection;
		bool			wallSliding			= false;
		FVector2		wallNormal;
		float			wallLockTimer		= 0.f;
		float			dropTimer			= 0.f;
		bool			crouched			= false;
		int				facing				= 1;
		FVector2		moveDirection		= FVector2(1.f, 0.f);	// the last input direction (top-down dash)
		bool			jumpedThisFrame		= false;	// for the Jump / Land triggers of the animation
		bool			landedThisFrame		= false;

		// Floor
		FVector2		floorNormal			= FVector2(0.f, -1.f);
		b2BodyId		floorBody			= b2_nullBodyId;
		FVector2		floorBodyPosition;					// where the floor body was last frame (moving platforms)
		FVector2		platformVelocity;

		// Physics objects (PlayerMovementInteraction.cpp)
		DrivenBody		drivenBody;						// the PhysicsComponent, moved to follow the actor
		float			stepTime			= 0.f;		// of the simulation step running (pushes are impulses)
		float			pushBudget			= 0.f;		// N.s the player can still push with in this step (maxPushForce * stepTime)
		bool PushObject(const RaycastHitInfo& _hit, const FVector2& _normal, Float& _keepInto);
		void PressOnFloor(const Float& _dt);
		void UpdateBody(const Float& _dt);

		void StartMoving();
		void PrepareBody();
		void ReadDefaultInput();
		void UpdateTimers(const Float& _dt);
		void UpdateCrouch();
		void HandleJump();
		void HandleDash(const FVector2& _input);
		void DoJump();
		void Land(const Float& _impactSpeed);
		void FeedAnimation(const bool _jumped, const bool _landed);

		// Physics (PlayerMovementPhysics.cpp)
		struct FloorHit { bool found = false; FVector2 normal; Float distance = 0.f; class PhysicsComponent* component = nullptr; };
		struct MoveResult { bool hitWall = false; FVector2 wallNormal; bool hitCeiling = false; bool landed = false; FVector2 floorNormal; class PhysicsComponent* floor = nullptr; };
		void SimulatePlatformer(const Float& _dt, const FVector2& _input);
		void SimulateTopDown(const Float& _dt, const FVector2& _input);
		void PhysWalking(const Float& _dt, const Float& _inputX);
		void PhysFalling(const Float& _dt, const Float& _inputX);
		void PhysDash(const Float& _dt);
		void ApplyPlatform(const Float& _dt);
		MoveResult MoveWithSlide(const FVector2& _delta, const bool _walking);
		bool TryStepUp(const FVector2& _delta, const FVector2& _hitPoint);
		FloorHit FindFloor(const Float& _distance) const;
		bool IsWalkable(const FVector2& _normal) const;
		void SetFloor(const class PhysicsComponent* _component, const FVector2& _normal);
		void SnapToFloor(const FloorHit& _floor);
		bool ProbeWall(const Float& _side, FVector2& _normal) const;
		Float CurrentHalfHeight() const;
		FVector2 CapsuleCenter(const FVector2& _position) const;
		bool FitsAt(const FVector2& _position, const Float& _halfHeight) const;
		class MovementBody Body() const;		// the capsule (or the body's shapes) and the rules it collides by
		void Depenetrate();
		Float JumpVelocity() const;
		Float Gravity() const;
		void DrawDebug() override;
	};
}
