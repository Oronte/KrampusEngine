#include "GrabComponent.h"
#include "PhysicsComponent.h"
#include "CameraComponent.h"
#include "GameFramework/Level.h"
#include "Core/Engine.h"
#include "Graphics/Mouse.h"
#include "Utilities/Debug/Debug.h"

Krampus::GrabComponent::GrabComponent(Actor* _owner)
	: Component(_owner)
{
	name = NAME_OF(GrabComponent);
}

void Krampus::GrabComponent::Tick(const Float& _deltaTime)
{
	Component::Tick(_deltaTime);
	if (!grabbing) return;
	if (!b2Joint_IsValid(jointId))	// what was grabbed was destroyed
	{
		grabbing = false;
		jointId = b2_nullJointId;
		onRelease.Broadcast();
		onReleaseCalls.Invoke(this);
		return;
	}
	const FVector2 _target = GetTargetPoint() / PX_TO_M;
	b2MouseJoint_SetTarget(jointId, b2Vec2(_target.x, _target.y));
	b2MouseJoint_SetSpringHertz(jointId, std::max(0.f, stiffness));
	b2MouseJoint_SetSpringDampingRatio(jointId, std::max(0.f, damping));
	b2Body_SetAwake(b2Joint_GetBodyB(jointId), true);
}

void Krampus::GrabComponent::Deconstruct()
{
	Component::Deconstruct();
	if (b2Joint_IsValid(jointId)) b2DestroyJoint(jointId);
	jointId = b2_nullJointId;
	grabbing = false;
}

bool Krampus::GrabComponent::GrabAt(const FVector2& _worldPoint)
{
	for (PhysicsComponent* _body : GetLevel()->GetWorldPhysics().OverlapCircle(_worldPoint, 1.f))
		if (_body->GetOwner() != GetOwner() && _body->GetBodyType() == static_cast<int>(b2_dynamicBody) && _body->ContainsPoint(_worldPoint))
			return Grab(_body, _worldPoint);

	// Not a PhysicsComponent (a ball of a soft body, a piece of a rope): the nearest one within RawReach pixels.
	struct Nearest { b2Vec2 point; b2BodyId body = b2_nullBodyId; float distance = RawReach / PX_TO_M; } _nearest;
	_nearest.point = b2Vec2(_worldPoint.x / PX_TO_M, _worldPoint.y / PX_TO_M);
	const b2AABB _box{ b2Vec2(_nearest.point.x - _nearest.distance, _nearest.point.y - _nearest.distance), b2Vec2(_nearest.point.x + _nearest.distance, _nearest.point.y + _nearest.distance) };
	b2World_OverlapAABB(GetLevel()->GetWorldPhysics().GetPhysicsWorldID(), _box, b2DefaultQueryFilter(), [](b2ShapeId _shape, void* _context)
		{
			Nearest& _found = *static_cast<Nearest*>(_context);
			const b2BodyId _body = b2Shape_GetBody(_shape);
			if (b2Body_GetType(_body) != b2_dynamicBody || b2Body_GetUserData(_body) || b2Shape_IsSensor(_shape)) return true;
			const float _distance = b2Distance(b2Shape_GetClosestPoint(_shape, _found.point), _found.point);
			if (_distance < _found.distance) { _found.distance = _distance; _found.body = _body; }
			return true;
		}, &_nearest);
	return b2Body_IsValid(_nearest.body) && GrabBody(_nearest.body, _worldPoint);
}

bool Krampus::GrabComponent::Grab(PhysicsComponent* _body, const FVector2& _worldPoint)
{
	return _body && GrabBody(_body->GetBodyId(), _worldPoint);
}

bool Krampus::GrabComponent::GrabBody(const b2BodyId& _bodyId, const FVector2& _worldPoint)
{
	Release();
	if (!b2Body_IsValid(_bodyId)) return false;
	b2MouseJointDef _def = b2DefaultMouseJointDef();
	_def.bodyIdA = GetLevel()->GetWorldPhysics().GetGroundBody();
	_def.bodyIdB = _bodyId;
	_def.target = b2Vec2(_worldPoint.x / PX_TO_M, _worldPoint.y / PX_TO_M);	// box2d holds the body by this point
	_def.hertz = std::max(0.f, stiffness);
	_def.dampingRatio = std::max(0.f, damping);
	_def.maxForce = maxForce > 0.f ? maxForce / (PX_TO_M * PX_TO_M) : 1000.f * b2Body_GetMass(_bodyId);
	jointId = b2CreateMouseJoint(GetLevel()->GetWorldPhysics().GetPhysicsWorldID(), &_def);
	if (!b2Joint_IsValid(jointId)) return false;
	b2Body_SetAwake(_bodyId, true);
	grabbing = true;
	onGrab.Broadcast();
	onGrabCalls.Invoke(this);
	return true;
}

bool Krampus::GrabComponent::GrabUnderMouse()
{
	return GrabAt(GetMouseWorldPosition());
}

bool Krampus::GrabComponent::GrabAtTarget()
{
	return GrabAt(GetTargetPoint());
}

void Krampus::GrabComponent::Release()
{
	const bool _was = grabbing;
	if (b2Joint_IsValid(jointId)) b2DestroyJoint(jointId);
	jointId = b2_nullJointId;
	grabbing = false;
	if (!_was) return;
	onRelease.Broadcast();
	onReleaseCalls.Invoke(this);
}

Krampus::PhysicsComponent* Krampus::GrabComponent::GetGrabbed() const
{
	if (!b2Joint_IsValid(jointId)) return nullptr;
	return static_cast<PhysicsComponent*>(b2Body_GetUserData(b2Joint_GetBodyB(jointId)));
}

Krampus::FVector2 Krampus::GrabComponent::GetTargetPoint() const
{
	if (followMouse) return GetMouseWorldPosition();
	const float _radians = static_cast<float>(GetRotation().ToRadians());
	const float _c = std::cos(_radians), _s = std::sin(_radians);
	return GetPosition() + FVector2(targetOffset.x * _c - targetOffset.y * _s, targetOffset.x * _s + targetOffset.y * _c);
}

Krampus::FVector2 Krampus::GrabComponent::GetMouseWorldPosition() const
{
	// shortcut: through the level's current camera; the editor's free camera (view override) is not taken into account.
	const IVector2 _pixel = GetWorld()->GetMouse()->GetScreenPosition();
	const Window& _window = GetWorld()->GetWindowRef();
	const CameraComponent* _camera = GetLevel()->GetCameraManager().GetCurrent();
	return _camera && _camera->GetView() ? _window.MapPixelToCoords(_pixel, *_camera->GetView()) : _window.MapPixelToCoords(_pixel);
}

void Krampus::GrabComponent::DrawDebug()
{
#ifdef DEBUG
	const FVector2 _target = followMouse && !IsGrabbing() ? GetPosition() : GetTargetPoint();	// never follows the mouse in the editor
	Debug::DrawDebugCircle(GetLevel(), _target, 5.f, 12, Color::Green());
	if (!IsGrabbing()) return;
	const b2BodyId _body = b2Joint_GetBodyB(jointId);
	const b2Vec2 _held = b2Body_GetWorldPoint(_body, b2Joint_GetLocalAnchorB(jointId));
	Debug::DrawDebugSegment(GetLevel(), FVector2(_held.x, _held.y) * PX_TO_M, _target, Color::Green());
#endif
}
