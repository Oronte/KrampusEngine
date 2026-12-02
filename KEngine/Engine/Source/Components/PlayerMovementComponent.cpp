#include "PlayerMovementComponent.h"
#include "MovementInternal.h"
#include "Actors/Actor.h"
#include "Components/AnimationComponentSM.h"
#include "Components/GameplayTagComponent.h"
#include "Components/NetworkSyncComponent.h"
#include "Components/PhysicsComponent.h"
#include "Core/Engine.h"
#include "GameFramework/Level.h"
#include "Managers/InputManager.h"
#include "Managers/WorldPhysics.h"
#include "Utilities/Debug/Debug.h"
#include <cmath>

using namespace Krampus;

PlayerMovementComponent::PlayerMovementComponent(Actor* _owner)
	: Component(_owner)
{
	name = NAME_OF(PlayerMovementComponent);
}

void PlayerMovementComponent::BeginPlay()
{
	Component::BeginPlay();
	StartMoving();
}

void PlayerMovementComponent::StartMoving()
{
	if (started) return;
	started = true;
	PrepareBody();
	velocity = FVector2();
	if (static_cast<PlayerMovementType>(movementType) == PlayerMovementType::TopDown) { mode = PlayerMovementMode::TopDown; return; }

	// On a floor at the start: walking, without a landing.
	Depenetrate();
	const FloorHit _floor = FindFloor(MovementInternal::SKIN * 3.f);
	mode = _floor.found ? PlayerMovementMode::Walking : PlayerMovementMode::Falling;
	if (_floor.found) SetFloor(_floor.component, _floor.normal);
}

void PlayerMovementComponent::PrepareBody()
{
	// The component moves the actor; its body follows it by velocity (UpdateBody). With physics interaction the body is dynamic,
	// of the player's mass (box2d exchanges the hits with the real masses), else kinematic (nothing moves the player).
	PhysicsComponent* _body = GetOwner()->GetComponent<PhysicsComponent>();
	if (!_body) return;
	if (enablePhysicsInteraction) PrepareInteractionBody(_body);
	else if (_body->GetBodyType() == 2)
	{
		_body->SetKinematic();
		_body->SetLinearVelocity(FVector2());
		_body->SetFixedRotation(true);
		LOG(VerbosityType::Verbose, "PlayerMovementComponent: the body of \"" + GetOwner()->GetName() + "\" is made kinematic (the movement moves it)");
	}
	// What the other bodies touch is what the movement sweeps (else a sprite-sized box pushed crates the capsule never reached).
	UpdateBody(0.f);
}

void PlayerMovementComponent::Deconstruct()
{
	if (PhysicsComponent* _body = GetOwner()->GetComponent<PhysicsComponent>())
	{
		_body->StopDriving();
		_body->ClearShapeOverride();
	}
	Component::Deconstruct();
}

bool PlayerMovementComponent::IsRemote()
{
	NetworkSyncComponent* _sync = GetOwner()->GetComponent<NetworkSyncComponent>();
	return _sync && !_sync->IsLocalOwner();
}

// ---- Input
void PlayerMovementComponent::AddMovementInput(const FVector2& _direction, const Float& _scale)
{
	pendingInput += _direction * _scale;
}

void PlayerMovementComponent::Jump()
{
	jumpPressed = true;
	jumpHeld = true;
	jumpBufferTimer = std::max(jumpBufferTime, 1e-3f);	// at least this frame
}

void PlayerMovementComponent::StopJumping()		{ jumpHeld = false; }
void PlayerMovementComponent::Crouch()			{ wantsCrouch = true; }
void PlayerMovementComponent::UnCrouch()		{ wantsCrouch = false; }
void PlayerMovementComponent::StartSprint()		{ wantsSprint = true; }
void PlayerMovementComponent::StopSprint()		{ wantsSprint = false; }
void PlayerMovementComponent::Dash()			{ dashPressed = true; }

void PlayerMovementComponent::ReadDefaultInput()
{
	Engine* _world = GetWorld();
	const bool _focus = _world->GetWindowRef().HasFocus();	// the keyboard of the whole computer is polled
	InputManager& _in = *_world->GetInputManager();
	const auto _held = [_focus](const InputManager::Input& _input) { return _focus && _input.IsPressed(); };

	FVector2 _direction;
	if (_held(_in.ArrowLeft) || _held(_in.Q) || _held(_in.A))	_direction.x -= 1.f;
	if (_held(_in.ArrowRight) || _held(_in.D))					_direction.x += 1.f;
	if (_held(_in.ArrowUp) || _held(_in.Z) || _held(_in.W))		_direction.y -= 1.f;
	if (_held(_in.ArrowDown) || _held(_in.S))					_direction.y += 1.f;

	// The first gamepad (SFML numbers the Xbox buttons A 0, B 1, X 2, Y 3, LB 4, RB 5).
	bool _padJump = false, _padSprint = false, _padDash = false;
	if (_focus && sf::Joystick::isConnected(0))
	{
		const FVector2 _stick(sf::Joystick::getAxisPosition(0, sf::Joystick::Axis::X) / 100.f, sf::Joystick::getAxisPosition(0, sf::Joystick::Axis::Y) / 100.f);
		if (_stick.Length() > inputDeadZone) _direction += _stick;
		_padJump = sf::Joystick::isButtonPressed(0, 0);
		_padDash = sf::Joystick::isButtonPressed(0, 1);
		_padSprint = sf::Joystick::isButtonPressed(0, 4);
	}
	AddMovementInput(_direction);

	const bool _jump = _held(_in.Space) || _padJump;
	if (_jump && !defaultJump) Jump();
	if (!_jump && defaultJump) StopJumping();
	defaultJump = _jump;

	const bool _dash = _held(_in.F) || _padDash;
	if (_dash && !defaultDash) Dash();
	defaultDash = _dash;

	wantsSprint = _held(_in.LShift) || _padSprint;
	const bool _platformer = static_cast<PlayerMovementType>(movementType) == PlayerMovementType::Platformer;
	wantsCrouch = _held(_in.C) || _held(_in.LControl) || (_platformer && _direction.y > 0.5f);
}

// ---- Tick
void PlayerMovementComponent::Tick(const Float& _deltaTime)
{
	Component::Tick(_deltaTime);
	if (GetWorld()->IsLevelPaused()) return;	// edit mode
	StartMoving();	// a component added while playing gets no BeginPlay
	if (!movementEnabled || mode == PlayerMovementMode::None || _deltaTime <= 0.f || IsRemote())
	{
		pendingInput = FVector2();
		jumpPressed = dashPressed = false;
		UpdateBody(_deltaTime);	// the body still follows the actor (moved by the network, a script...)
		return;
	}

	// Knocked by what hit the body during the last physics steps (box2d, with the real masses); pushed out of what moved into
	// it (a platform), even standing still.
	if (enablePhysicsInteraction)
		if (PhysicsComponent* _body = GetOwner()->GetComponent<PhysicsComponent>())
			if (const FVector2 _knock = _body->GetDriveKnock(); _knock.LengthSquared() > 25.f) Launch(_knock);
	Depenetrate();

	if (useDefaultInput) ReadDefaultInput();
	FVector2 _input = pendingInput;
	pendingInput = FVector2();
	if (_input.Length() > 1.f) _input = _input.Normalized();
	lastInput = _input;
	if (_input.Length() > inputDeadZone) moveDirection = _input.Normalized();

	const bool _platformer = static_cast<PlayerMovementType>(movementType) == PlayerMovementType::Platformer;
	if (_platformer)
	{
		if (std::abs(_input.x) > inputDeadZone) facing = _input.x > 0.f ? 1 : -1;
		// Just after a wall jump the push back toward the wall is ignored (else the jump would only climb the wall).
		if (wallLockTimer > 0.f && _input.x * wallNormal.Dot(GetRight()) < 0.f) _input.x = 0.f;
	}

	jumpedThisFrame = landedThisFrame = false;
	UpdateTimers(_deltaTime);
	UpdateCrouch();
	if (_platformer) HandleJump();
	HandleDash(_input);
	jumpPressed = false;
	if (_platformer) ApplyPlatform(_deltaTime);	// once a frame: the platform moved once

	const int _steps = std::clamp(static_cast<int>(std::ceil(_deltaTime / std::max(maxSimulationTimeStep, 1e-3f))), 1, 8);
	const Float _step = _deltaTime / static_cast<Float>(_steps);
	stepTime = static_cast<float>(_step);
	for (int _i = 0; _i < _steps && !GetOwner()->IsPendingDestroy(); ++_i)
	{
		pushBudget = std::max(maxPushForce, 0.f) * stepTime;
		if (_platformer) SimulatePlatformer(_step, _input);
		else SimulateTopDown(_step, _input);
	}
	if (_platformer) PressOnFloor(_deltaTime);

	// Turning toward the movement (top-down).
	if (!_platformer && rotateToMovement && velocity.LengthSquared() > 1.f)
	{
		const float _wanted = std::atan2(velocity.y, velocity.x) * 180.f / 3.14159265f + rotationOffset;
		const float _current = static_cast<float>(GetOwner()->GetRotation().ToDegrees());
		const float _difference = std::remainder(_wanted - _current, 360.f);
		const float _turn = rotationRate > 0.f ? std::clamp(_difference, -rotationRate * _deltaTime, rotationRate * _deltaTime) : _difference;
		GetOwner()->SetRotation(Angle::FromDegrees(_current + _turn));
	}
	if (driveAnimation) FeedAnimation(jumpedThisFrame, landedThisFrame);
	UpdateBody(_deltaTime);
}

void PlayerMovementComponent::UpdateTimers(const Float& _dt)
{
	if (mode == PlayerMovementMode::Falling) coyoteTimer = std::max(0.f, coyoteTimer - _dt);
	jumpBufferTimer = std::max(0.f, jumpBufferTimer - _dt);
	dashCooldownTimer = std::max(0.f, dashCooldownTimer - _dt);
	wallLockTimer = std::max(0.f, wallLockTimer - _dt);
	dropTimer = std::max(0.f, dropTimer - _dt);
}

void PlayerMovementComponent::UpdateCrouch()
{
	if (!canCrouch) { wantsCrouch = false; }
	if (wantsCrouch && !crouched && !IsDashing())
	{
		crouched = true;
		onCrouchChanged.Broadcast(true);
	}
	else if (!wantsCrouch && crouched)
	{
		// Stands up only with room above (the capsule grows upward, the feet stay).
		if (useOwnerShape || FitsAt(GetOwner()->GetPosition(), capsuleHalfHeight))
		{
			crouched = false;
			onCrouchChanged.Broadcast(false);
		}
	}
}

// ---- Jump
Float PlayerMovementComponent::JumpVelocity() const
{
	const Float _gravity = Gravity() > 1e-3f ? Gravity() : 980.f;
	return std::sqrt(2.f * _gravity * std::max(0.f, jumpHeight));
}

bool PlayerMovementComponent::CanJump() const
{
	if (static_cast<PlayerMovementType>(movementType) != PlayerMovementType::Platformer || !movementEnabled) return false;
	return mode == PlayerMovementMode::Walking || coyoteTimer > 0.f || std::max(jumpCount, 1) < maxJumpCount;
}

void PlayerMovementComponent::HandleJump()
{
	if (jumpBufferTimer <= 0.f || IsDashing()) return;
	const FVector2 _up = GetUp();

	// Down + jump on a one-way platform: falls through it.
	if (mode == PlayerMovementMode::Walking && lastInput.y > 0.5f && b2Body_IsValid(floorBody))
	{
		const PhysicsComponent* _floor = static_cast<PhysicsComponent*>(b2Body_GetUserData(floorBody));
		if (_floor && (_floor->IsOneWay() || (!oneWayPlatformTag.IsNone() && GameplayTagComponent::ActorHasTag(_floor->GetOwner(), oneWayPlatformTag))))
		{
			dropTimer = dropThroughTime;
			jumpBufferTimer = 0.f;
			coyoteTimer = 0.f;
			jumpCount = 1;	// dropping is not a jump, but it leaves the floor
			SetMovementMode(PlayerMovementMode::Falling);
			return;
		}
	}

	if (mode == PlayerMovementMode::Walking || coyoteTimer > 0.f)
	{
		DoJump();
		jumpCount = 1;
		return;
	}

	FVector2 _wall;
	if (wallJump && (ProbeWall(-1.f, _wall) || ProbeWall(1.f, _wall)))
	{
		velocity = _wall * wallJumpVelocity.x + _up * wallJumpVelocity.y;
		wallNormal = _wall;
		wallLockTimer = wallJumpInputLockTime;
		facing = _wall.Dot(GetRight()) > 0.f ? 1 : -1;
		jumpCount = 1;
		jumpCutDone = false;
		jumpBufferTimer = 0.f;
		wallSliding = false;
		jumpedThisFrame = true;
		onJumped.Broadcast();	// a wall jump is a jump too (sounds, effects)
		onJumpCalls.Invoke(this);
		onWallJumped.Broadcast(_wall);
		onWallJumpCalls.Invoke(this);
		return;
	}

	if (jumpCount == 0) jumpCount = 1;	// walked off a ledge: the first jump is spent
	if (jumpCount < maxJumpCount)
	{
		DoJump();
		++jumpCount;
	}
	// Else the buffer keeps it a moment: it jumps when it lands.
}

void PlayerMovementComponent::DoJump()
{
	const FVector2 _up = GetUp();
	const bool _fromFloor = mode == PlayerMovementMode::Walking;
	velocity = velocity - _up * velocity.Dot(_up) + _up * JumpVelocity();
	if (_fromFloor && impartPlatformVelocity) velocity += platformVelocity;
	SetMovementMode(PlayerMovementMode::Falling);
	coyoteTimer = 0.f;
	jumpBufferTimer = 0.f;
	jumpCutDone = false;
	jumpedThisFrame = true;
	onJumped.Broadcast();
	onJumpCalls.Invoke(this);
}

void PlayerMovementComponent::Land(const Float& _impactSpeed)
{
	SetMovementMode(PlayerMovementMode::Walking);
	jumpCount = 0;
	airDashes = 0;
	wallSliding = false;
	landedThisFrame = true;
	onLanded.Broadcast(_impactSpeed);
	onLandCalls.Invoke(this);
}

// ---- Dash
void PlayerMovementComponent::HandleDash(const FVector2& _input)
{
	if (!dashPressed) return;
	dashPressed = false;
	if (!canDash || dashCooldownTimer > 0.f || IsDashing()) return;
	const bool _platformer = static_cast<PlayerMovementType>(movementType) == PlayerMovementType::Platformer;
	if (_platformer && mode == PlayerMovementMode::Falling && airDashes >= maxAirDashes) return;

	FVector2 _direction;
	if (!_platformer) _direction = _input.Length() > inputDeadZone ? _input.Normalized() : moveDirection;
	else if (dashAllDirections && _input.Length() > inputDeadZone) _direction = _input.Normalized();
	else _direction = GetRight() * static_cast<float>(std::abs(_input.x) > inputDeadZone ? (_input.x > 0.f ? 1 : -1) : facing);

	dashDirection = _direction;
	dashTimer = dashDuration;
	dashCooldownTimer = dashCooldown + dashDuration;
	if (_platformer && mode == PlayerMovementMode::Falling) ++airDashes;
	velocity = _direction * dashSpeed;
	onDashStarted.Broadcast(_direction);
	onDashCalls.Invoke(this);
}

// ---- Velocity and state
void PlayerMovementComponent::Launch(const FVector2& _velocity, const bool _overrideX, const bool _overrideY)
{
	velocity.x = _overrideX ? _velocity.x : velocity.x + _velocity.x;
	velocity.y = _overrideY ? _velocity.y : velocity.y + _velocity.y;
	if (mode == PlayerMovementMode::Walking && velocity.Dot(GetUp()) > 1.f) SetMovementMode(PlayerMovementMode::Falling);
}

Float PlayerMovementComponent::GetMaxSpeed() const
{
	if (crouched) return maxCrouchSpeed;
	return IsSprinting() ? maxSprintSpeed : maxWalkSpeed;
}

bool PlayerMovementComponent::IsSprinting() const
{
	return canSprint && wantsSprint && !crouched && lastInput.Length() > inputDeadZone;
}

void PlayerMovementComponent::SetMovementMode(const PlayerMovementMode& _mode)
{
	if (_mode == mode) return;
	const PlayerMovementMode _old = mode;
	mode = _mode;
	if (_mode != PlayerMovementMode::Walking)
	{
		if (_old == PlayerMovementMode::Walking && _mode == PlayerMovementMode::Falling) coyoteTimer = jumpCount == 0 ? coyoteTime : 0.f;
		floorBody = b2_nullBodyId;
	}
	onMovementModeChanged.Broadcast(_old, _mode);
}

FVector2 PlayerMovementComponent::GetUp() const
{
	const FVector2 _gravity = GetLevel()->GetWorldPhysics().GetGravity() * (gravityScale < 0.f ? -1.f : 1.f);
	return _gravity.LengthSquared() > 1e-6f ? _gravity.Normalized() * -1.f : FVector2(0.f, -1.f);
}

Float PlayerMovementComponent::Gravity() const
{
	return GetLevel()->GetWorldPhysics().GetGravity().Length() * std::abs(gravityScale);
}

CollisionChannel PlayerMovementComponent::Channels() const
{
	return static_cast<CollisionChannel>(static_cast<std::uint64_t>(static_cast<std::uint32_t>(collisionChannels)));
}

// ---- Animation
void PlayerMovementComponent::FeedAnimation(const bool _jumped, const bool _landed)
{
	AnimationComponentSM* _animation = GetOwner()->GetComponent<AnimationComponentSM>();
	if (!_animation) return;
	const auto _set = [_animation](const char* _name, const float _value) { if (_animation->graph.FindParameter(_name)) _animation->SetFloat(_name, _value); };
	const auto _trigger = [_animation](const char* _name) { if (_animation->graph.FindParameter(_name)) _animation->SetTrigger(_name); };
	const bool _platformer = static_cast<PlayerMovementType>(movementType) == PlayerMovementType::Platformer;
	_set("Speed", _platformer ? std::abs(velocity.Dot(GetRight())) : velocity.Length());
	_set("VerticalSpeed", velocity.Dot(GetUp()));
	_set("Grounded", IsGrounded() ? 1.f : 0.f);
	_set("Falling", IsFalling() ? 1.f : 0.f);
	_set("Crouching", crouched ? 1.f : 0.f);
	_set("Sprinting", IsSprinting() ? 1.f : 0.f);
	_set("Dashing", IsDashing() ? 1.f : 0.f);
	_set("WallSliding", wallSliding ? 1.f : 0.f);
	if (_jumped) _trigger("Jump");
	if (_landed) _trigger("Land");
}

// ---- Debug: the capsule (green on a floor, orange in the air, cyan top-down), the velocity (white), the floor normal (yellow).
void PlayerMovementComponent::DrawDebug()
{
#ifdef DEBUG
	Level* _level = GetLevel();
	if (!_level) return;
	const FVector2 _center = CapsuleCenter(GetOwner()->GetPosition());
	const bool _platformer = static_cast<PlayerMovementType>(movementType) == PlayerMovementType::Platformer;
	const Color _color = !_platformer ? Color(80, 220, 255, 255) : (IsGrounded() ? Color(80, 230, 90, 255) : Color(255, 150, 40, 255));
	if (useOwnerShape && GetOwner()->GetComponent<PhysicsComponent>()) Debug::DrawDebugPoint(_level, _center, 4.f, _color);
	else if (!_platformer || CurrentHalfHeight() <= capsuleRadius) Debug::DrawDebugCircle(_level, _center, capsuleRadius, 24, _color);
	else
	{
		const float _segment = static_cast<float>(CurrentHalfHeight() - capsuleRadius);
		const FVector2 _top = _center - FVector2(0.f, _segment), _bottom = _center + FVector2(0.f, _segment);
		Debug::DrawDebugCircle(_level, _top, capsuleRadius, 20, _color);
		Debug::DrawDebugCircle(_level, _bottom, capsuleRadius, 20, _color);
		Debug::DrawDebugSegment(_level, _top - FVector2(capsuleRadius, 0.f), _bottom - FVector2(capsuleRadius, 0.f), _color);
		Debug::DrawDebugSegment(_level, _top + FVector2(capsuleRadius, 0.f), _bottom + FVector2(capsuleRadius, 0.f), _color);
	}
	if (velocity.LengthSquared() > 1.f)
		Debug::DrawDebugLine(_level, _center, velocity.Normalized(), std::min(150.f, velocity.Length() * 0.2f), 2.f, Color(255, 255, 255, 255));
	if (IsGrounded()) Debug::DrawDebugLine(_level, _center, floorNormal, 30.f, 2.f, Color(255, 230, 60, 255));
#endif
}
