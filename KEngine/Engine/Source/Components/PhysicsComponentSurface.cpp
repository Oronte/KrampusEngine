// PhysicsComponent: the surface of its shapes (material, one-way), forces, and the bodies it ignores.
#include "PhysicsComponent.h"
#include "GameFramework/Level.h"

// ---- Surface

void Krampus::PhysicsComponent::SetDensity(const Float& _density)
{
    density = std::max(0.f, static_cast<float>(_density));
    for (const b2ShapeId _shape : shapeIds)
        if (b2Shape_IsValid(_shape)) b2Shape_SetDensity(_shape, density, false);
    if (b2Body_IsValid(bodyId)) b2Body_ApplyMassFromShapes(bodyId);
}

void Krampus::PhysicsComponent::SetFriction(const Float& _friction)
{
    material.friction = std::max(0.f, static_cast<float>(_friction));
    for (const b2ShapeId _shape : shapeIds)
        if (b2Shape_IsValid(_shape)) b2Shape_SetSurfaceMaterial(_shape, material);
}

void Krampus::PhysicsComponent::SetRestitution(const Float& _restitution)
{
    material.restitution = std::max(0.f, static_cast<float>(_restitution));
    for (const b2ShapeId _shape : shapeIds)
        if (b2Shape_IsValid(_shape)) b2Shape_SetSurfaceMaterial(_shape, material);
}

void Krampus::PhysicsComponent::SetRollingResistance(const Float& _resistance)
{
    material.rollingResistance = std::max(0.f, static_cast<float>(_resistance));
    for (const b2ShapeId _shape : shapeIds)
        if (b2Shape_IsValid(_shape)) b2Shape_SetSurfaceMaterial(_shape, material);
}

void Krampus::PhysicsComponent::SetTangentSpeed(const Float& _speed)
{
    material.tangentSpeed = -static_cast<float>(_speed) / PX_TO_M;	// box2d turns counterclockwise with y up: y goes down here
    for (const b2ShapeId _shape : shapeIds)
        if (b2Shape_IsValid(_shape)) b2Shape_SetSurfaceMaterial(_shape, material);
}

void Krampus::PhysicsComponent::SetOneWay(const bool& _oneWay)
{
    if (_oneWay == oneWay) return;
    oneWay = _oneWay;
    if (!capsuleOverride) Rebuild();	// box2d reads the pre-solve flag when a contact begins: new shapes, new contacts
}

// ---- Forces (the Inspector's units: mass and velocities are shown x PX_TO_M, the angular velocity too)

void Krampus::PhysicsComponent::AddForce(const FVector2& _force)
{
    if (!b2Body_IsValid(bodyId)) return;
    b2Body_ApplyForceToCenter(bodyId, b2Vec2(_force.x / (PX_TO_M * PX_TO_M), _force.y / (PX_TO_M * PX_TO_M)), true);
}

void Krampus::PhysicsComponent::AddForceAtPoint(const FVector2& _force, const FVector2& _worldPoint)
{
    if (!b2Body_IsValid(bodyId)) return;
    b2Body_ApplyForce(bodyId, b2Vec2(_force.x / (PX_TO_M * PX_TO_M), _force.y / (PX_TO_M * PX_TO_M)),
        b2Vec2(_worldPoint.x / PX_TO_M, _worldPoint.y / PX_TO_M), true);
}

void Krampus::PhysicsComponent::AddImpulse(const FVector2& _impulse)
{
    if (!b2Body_IsValid(bodyId)) return;
    b2Body_ApplyLinearImpulseToCenter(bodyId, b2Vec2(_impulse.x / (PX_TO_M * PX_TO_M), _impulse.y / (PX_TO_M * PX_TO_M)), true);
}

void Krampus::PhysicsComponent::AddImpulseAtPoint(const FVector2& _impulse, const FVector2& _worldPoint)
{
    if (!b2Body_IsValid(bodyId)) return;
    b2Body_ApplyLinearImpulse(bodyId, b2Vec2(_impulse.x / (PX_TO_M * PX_TO_M), _impulse.y / (PX_TO_M * PX_TO_M)),
        b2Vec2(_worldPoint.x / PX_TO_M, _worldPoint.y / PX_TO_M), true);
}

void Krampus::PhysicsComponent::AddTorque(const Float& _torque)
{
    if (b2Body_IsValid(bodyId)) b2Body_ApplyTorque(bodyId, static_cast<float>(_torque) / PX_TO_M, true);
}

void Krampus::PhysicsComponent::AddAngularImpulse(const Float& _impulse)
{
    if (b2Body_IsValid(bodyId)) b2Body_ApplyAngularImpulse(bodyId, static_cast<float>(_impulse) / PX_TO_M, true);
}

// ---- Ignored bodies

void Krampus::PhysicsComponent::IgnoreCollisionWith(const PhysicsComponent* _other, const bool& _ignore)
{
    std::erase_if(filterJoints, [](const b2JointId& _joint) { return !b2Joint_IsValid(_joint); });	// gone with the other body
    if (!_other || _other == this || !b2Body_IsValid(bodyId) || !b2Body_IsValid(_other->bodyId)) return;
    if (IsIgnoring(_other) == _ignore) return;
    if (_ignore)
    {
        b2FilterJointDef _def = b2DefaultFilterJointDef();
        _def.bodyIdA = bodyId;
        _def.bodyIdB = _other->bodyId;
        filterJoints.push_back(b2CreateFilterJoint(GetLevel()->GetWorldPhysics().GetPhysicsWorldID(), &_def));
        return;
    }
    for (const b2JointId& _joint : filterJoints)
        if (B2_ID_EQUALS(b2Joint_GetBodyB(_joint), _other->bodyId)) b2DestroyJoint(_joint);
    std::erase_if(filterJoints, [](const b2JointId& _joint) { return !b2Joint_IsValid(_joint); });
}

bool Krampus::PhysicsComponent::IsIgnoring(const PhysicsComponent* _other) const
{
    if (!_other) return false;
    if (b2Joint_IsValid(ignoredJoint) && B2_ID_EQUALS(b2Joint_GetBodyB(ignoredJoint), _other->bodyId)) return true;
    for (const b2JointId& _joint : filterJoints)
        if (b2Joint_IsValid(_joint) && B2_ID_EQUALS(b2Joint_GetBodyB(_joint), _other->bodyId)) return true;
    return false;
}

void Krampus::PhysicsComponent::SetIgnoredActor(Actor* _actor)
{
    // The old actor may be dying (the reflection clears the property then): only the joint is touched, never the actor.
    if (b2Joint_IsValid(ignoredJoint)) b2DestroyJoint(ignoredJoint);
    ignoredJoint = b2_nullJointId;
    ignoredActor = _actor;
    const PhysicsComponent* _other = _actor ? _actor->GetComponent<PhysicsComponent>() : nullptr;
    if (!_other || _other == this || !b2Body_IsValid(bodyId) || !b2Body_IsValid(_other->bodyId)) return;
    // shortcut: made once, when the property is set; a PhysicsComponent added to that actor later is not ignored (set it again).
    b2FilterJointDef _def = b2DefaultFilterJointDef();
    _def.bodyIdA = bodyId;
    _def.bodyIdB = _other->bodyId;
    ignoredJoint = b2CreateFilterJoint(GetLevel()->GetWorldPhysics().GetPhysicsWorldID(), &_def);
}
