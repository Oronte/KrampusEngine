
#include "PhysicsComponent.h"
#include "GameFramework/Level.h"
#include "Utilities/Debug/Debug.h"

Krampus::PhysicsComponent::PhysicsComponent(Actor* _owner)
    : Component(_owner)
{
	name = NAME_OF(PhysicsComponent);

    Init();

    // The shape of the sprite, now and when it changes (Tick). Without a sprite: a box until one is added.
    if (!_owner->GetComponent<SpriteComponent>())
        LOG_WARNING("PhysicsComponent: \"" + _owner->GetName() + "\" has no SpriteComponent yet: its body is a box of 100 x 100 until it gets one");
    MakeRectangle(FVector2(100.f, 100.f));
    SyncWithSprite();
}

Krampus::PhysicsComponent::PhysicsComponent(Actor* _owner, const Float& _radius)
    : Component(_owner)
{
    name = NAME_OF(PhysicsComponent);
    matchSprite = false;
    Init();
    MakeCircle(_radius);
}

Krampus::PhysicsComponent::PhysicsComponent(Actor* _owner, const FVector2& _size)
    : Component(_owner)
{
	name = NAME_OF(PhysicsComponent);
    matchSprite = false;
    Init();
    MakeRectangle(_size);
}

void Krampus::PhysicsComponent::Construct()
{
    Component::Construct();

    FVector2 _meterPos = GetPosition() / PX_TO_M;
    b2Body_SetTransform(bodyId, b2Vec2(_meterPos.x, _meterPos.y), b2MakeRot(GetRotation()));
    SyncWithSprite();
}

void Krampus::PhysicsComponent::Tick(const Float& _deltaTime)
{
    Component::Tick(_deltaTime);
    SyncWithSprite();
}

void Krampus::PhysicsComponent::Deconstruct()
{
	Component::Deconstruct();

	// The body is gone after this: nothing may reach it anymore (the physics step of this frame still broadcasts, and the actor
	// can still move until it is deleted at the end of the frame).
	collisionResolveHandle.Disconnect();
	moveHandle.Disconnect();
	rotateHandle.Disconnect();
	scaleHandle.Disconnect();

	shapeSavedHandle.Disconnect();

	// The bodies this one touched get their end event now (box2d would report shapes that are already gone).
	const std::vector<PhysicsComponent*> _touching = touching, _overlapping = overlapping;
	touching.clear(); overlapping.clear(); contactCounts.clear(); overlapCounts.clear();
	PhysicsContact _contact;
	_contact.other = this;
	_contact.otherActor = GetOwner();
	for (PhysicsComponent* _other : _touching) _other->CountContact(_contact, -1000);
	for (PhysicsComponent* _other : _overlapping) _other->CountOverlap(_contact, -1000);
	GetLevel()->GetWorldPhysics().Forget(this);

	if (b2Body_IsValid(bodyId))
		b2DestroyBody(bodyId);
	bodyId = b2_nullBodyId;
	shapeId = b2_nullShapeId;
	shapeIds.clear();
	chainId = b2_nullChainId;
	ignoredJoint = b2_nullJointId;	// box2d destroyed the joints with the body
	filterJoints.clear();
}

void Krampus::PhysicsComponent::OnCollisionResolve()
{
    if (!b2Body_IsValid(bodyId)) return;
    // Dynamic bodies move the actor. Kinematic ones too when they are given a velocity (a platform moved by SetLinearVelocity),
    // unless a movement component drives them (the actor is ahead of the body there: it is where the body is going).
    const b2BodyType _type = b2Body_GetType(bodyId);
    if (_type == b2_staticBody || (_type == b2_dynamicBody && drivenByMovement)) return;	// a driven body follows its actor
    if (_type == b2_kinematicBody)
    {
        const b2Vec2 _velocity = b2Body_GetLinearVelocity(bodyId);
        if (drivenByMovement || (_velocity.x == 0.f && _velocity.y == 0.f && b2Body_GetAngularVelocity(bodyId) == 0.f)) return;
    }

    b2Vec2 _pos = b2Body_GetPosition(bodyId);
    FVector2 _sfPos = FVector2(_pos.x, _pos.y) * PX_TO_M;
    float _angle = b2Rot_GetAngle(b2Body_GetRotation(bodyId));

    // The actor follows the body: its move events must not teleport the body back (SetPosition would put it at the old angle).
    followingBody = true;
    SetPosition(_sfPos);
    SetRotation(Angle(_angle));
    followingBody = false;
}

void Krampus::PhysicsComponent::SetDynamic()
{
    b2Body_SetType(bodyId, b2BodyType::b2_dynamicBody);
}

void Krampus::PhysicsComponent::SetStatic()
{
    b2Body_SetType(bodyId, b2BodyType::b2_staticBody);
}

void Krampus::PhysicsComponent::SetKinematic()
{
    b2Body_SetType(bodyId, b2BodyType::b2_kinematicBody);
}

void Krampus::PhysicsComponent::SetLinearVelocity(const FVector2& _velocity)
{
	b2Body_SetLinearVelocity(bodyId, b2Vec2(_velocity.x / PX_TO_M, _velocity.y / PX_TO_M));
}

Krampus::FVector2 Krampus::PhysicsComponent::GetLinearVelocity() const
{
	b2Vec2 _velocity = b2Body_GetLinearVelocity(bodyId);
	return FVector2(_velocity.x * PX_TO_M, _velocity.y * PX_TO_M);
}

void Krampus::PhysicsComponent::SetAngularVelocity(const Float& _velocity)
{
	b2Body_SetAngularVelocity(bodyId, _velocity / PX_TO_M);
}

Float Krampus::PhysicsComponent::GetAngularVelocity() const
{
	return b2Body_GetAngularVelocity(bodyId) * PX_TO_M;
}

void Krampus::PhysicsComponent::SetLinearDamping(const Float& _damping)
{
	b2Body_SetLinearDamping(bodyId, _damping);
}

Float Krampus::PhysicsComponent::GetLinearDamping() const
{
	return b2Body_GetLinearDamping(bodyId);
}

void Krampus::PhysicsComponent::SetAngularDamping(const Float& _damping)
{
	b2Body_SetAngularDamping(bodyId, _damping);
}

Float Krampus::PhysicsComponent::GetAngularDamping() const
{
	return b2Body_GetAngularDamping(bodyId);
}

void Krampus::PhysicsComponent::SetGravityScale(const Float& _scale)
{
	b2Body_SetGravityScale(bodyId, _scale);
}

Float Krampus::PhysicsComponent::GetGravityScale() const
{
	return b2Body_GetGravityScale(bodyId);
}

void Krampus::PhysicsComponent::SetMassData(const Float& _mass, const Float& _inertia, const FVector2& _center)
{
	b2MassData _data;
	_data.center = b2Vec2(_center.x / PX_TO_M, _center.y / PX_TO_M);
	_data.mass = _mass / PX_TO_M;
	_data.rotationalInertia = _inertia;
	b2Body_SetMassData(bodyId, _data);
}

void Krampus::PhysicsComponent::GetMassData(Float& _mass, Float& _inertia, FVector2& _center) const
{
	b2MassData _data = b2Body_GetMassData(bodyId);
	_mass = _data.mass * PX_TO_M;
	_inertia = _data.rotationalInertia;
	_center = FVector2(_data.center.x * PX_TO_M, _data.center.y * PX_TO_M);
}

void Krampus::PhysicsComponent::ApplyMassFromShapes()
{
	b2Body_ApplyMassFromShapes(bodyId);
}

void Krampus::PhysicsComponent::SetFixedRotation(const bool& _fixed)
{
	b2Body_SetFixedRotation(bodyId, _fixed);
}

void Krampus::PhysicsComponent::EnableSleeping(const bool& _enable)
{
	b2Body_EnableSleep(bodyId, _enable);
}

bool Krampus::PhysicsComponent::IsSleepingAllowed() const
{
	return b2Body_IsSleepEnabled(bodyId);
}

void Krampus::PhysicsComponent::SetSleepThreshold(const Float& _threshold)
{
	b2Body_SetSleepThreshold(bodyId, _threshold);
}

Float Krampus::PhysicsComponent::GetSleepThreshold() const
{
	return b2Body_GetSleepThreshold(bodyId);
}

void Krampus::PhysicsComponent::SetAwake(const bool& _awake)
{
	b2Body_SetAwake(bodyId, _awake);
}

bool Krampus::PhysicsComponent::IsAwake() const
{
	return b2Body_IsAwake(bodyId);
}

void Krampus::PhysicsComponent::Enable()
{
	b2Body_Enable(bodyId);
}

void Krampus::PhysicsComponent::Disable()
{
	b2Body_Disable(bodyId);
}

void Krampus::PhysicsComponent::EnableContactEvents(bool _enable)
{
	b2Body_EnableContactEvents(bodyId, _enable);
}

void Krampus::PhysicsComponent::SetBullet(const bool& _bullet)
{
	b2Body_SetBullet(bodyId, _bullet);
}

void Krampus::PhysicsComponent::SetFilter(const CollisionChannel& _category, const CollisionChannel& _mask, int32_t groupIndex)
{
    filter = MakeFilter(_category, _mask, groupIndex);
    for (const b2ShapeId _shape : shapeIds)		// every piece of a concave polygon
        if (b2Shape_IsValid(_shape)) b2Shape_SetFilter(_shape, filter);
}

void Krampus::PhysicsComponent::Init()
{
    b2BodyDef _body = b2DefaultBodyDef();
    _body.type = b2BodyType::b2_dynamicBody;
    const FVector2 _pos = GetPosition() / PX_TO_M;
    _body.position = b2Vec2(_pos.x, _pos.y);
    _body.rotation = b2MakeRot(GetRotation());
    _body.userData = this;	// what a raycast or an overlap gives back (WorldPhysics::Raycast)

    bodyId = b2CreateBody(GetLevel()->GetWorldPhysics().GetPhysicsWorldID(), &_body);

    if (!b2Body_IsValid(bodyId))
    {
        LOG_ERROR("PhysicsComponent: box2d could not create the body of \"" + GetOwner()->GetName() + "\"");
        return;		// nothing below makes sense without a body
    }

     collisionResolveHandle = GetLevel()->GetWorldPhysics().onResolveCollision.AddListener(this, &PhysicsComponent::OnCollisionResolve);
     moveHandle = GetOwner()->onMove.AddListener([this] (FVector2 _pos)
     {
         if (drivenByMovement || followingBody) return;	// DriveTo moves it by velocity at the end of the frame
         FVector2 _meterPos = _pos / PX_TO_M;
         b2Body_SetTransform(bodyId, b2Vec2(_meterPos.x, _meterPos.y), b2MakeRot(GetRotation()));
     });
     rotateHandle = GetOwner()->onRotate.AddListener([this] (Angle _rot)
     {
         if (drivenByMovement || followingBody) return;
         FVector2 _meterPos = GetPosition() / PX_TO_M;
         b2Body_SetTransform(bodyId, b2Vec2(_meterPos.x, _meterPos.y), b2MakeRot(_rot));
     });

     // The body is scaled like the actor (and its sprite).
     scaleHandle = GetOwner()->onScale.AddListener([this](FVector2 _scale)
     {
         if (_scale != builtScale) Rebuild();
     });

     // A shape saved in the Shape Editor is rebuilt at once.
     shapeSavedHandle = ShapeAssets::OnChanged().AddListener([this](const std::string& _name)
     {
         if ((bodyShape == BodyShape::Polygon || bodyShape == BodyShape::Chain) && _name == polygonName && !capsuleOverride) Rebuild();
     });
}

void Krampus::PhysicsComponent::SetMatchSprite(const bool& _match)
{
    matchSprite = _match;
    SyncWithSprite();
}

void Krampus::PhysicsComponent::SyncWithSprite()
{
    if (!b2Body_IsValid(bodyId)) return;
    if (GetScale() != builtScale) Rebuild();
    if (!matchSprite || capsuleOverride) return;

    SpriteComponent* _sprite = GetOwner()->GetComponent<SpriteComponent>();
    if (!_sprite) return;

    // Rebuilt only when something differs: the box2d shapes are not made again every frame.
    switch (_sprite->GetShapeType())
    {
    case ShapeType::Circle:
        if (bodyShape != BodyShape::Circle || static_cast<float>(debugRadius) != static_cast<float>(_sprite->GetRadius()))
            MakeCircle(_sprite->GetRadius());
        break;
    case ShapeType::Rectangle:
        if (bodyShape != BodyShape::Box || debugSize != _sprite->GetSize())
            MakeRectangle(_sprite->GetSize());
        break;
    case ShapeType::Polygon:
        if (bodyShape != BodyShape::Polygon || polygonName != _sprite->GetShapeObject()->GetPolygonName())
            MakePolygon(_sprite->GetShapeObject()->GetPolygonName());
        break;
    }
}

void Krampus::PhysicsComponent::Rebuild()
{
    if (capsuleOverride) { MakeCapsule(); return; }
    switch (bodyShape)
    {
    case BodyShape::Box:		MakeRectangle(debugSize); break;
    case BodyShape::Circle:		MakeCircle(debugRadius); break;
    case BodyShape::Polygon:	MakePolygon(polygonName); break;
    case BodyShape::Capsule:	MakeCapsuleShape(debugSize); break;
    case BodyShape::Segment:	MakeSegment(debugSize.x); break;
    case BodyShape::Chain:		MakeChain(polygonName); break;
    }
}

void Krampus::PhysicsComponent::DestroyShapes()
{
    for (const b2ShapeId _shape : shapeIds)
    {
        GetLevel()->GetWorldPhysics().RetireShape(_shape);	// its end events come after the next step: still known as this body's
        if (!b2Chain_IsValid(chainId) && b2Shape_IsValid(_shape)) b2DestroyShape(_shape, false);
    }
    if (b2Chain_IsValid(chainId)) b2DestroyChain(chainId);	// its segments with it
    chainId = b2_nullChainId;
    shapeIds.clear();
    shapeId = b2_nullShapeId;
}

void Krampus::PhysicsComponent::AddShape(const b2ShapeId _shape)
{
    if (!b2Shape_IsValid(_shape)) return;
    b2Shape_SetFilter(_shape, filter);
    if (shapeIds.empty()) shapeId = _shape;
    shapeIds.push_back(_shape);
    GetLevel()->GetWorldPhysics().RegisterShape(_shape, this);
}

b2ShapeDef Krampus::PhysicsComponent::ShapeDef()
{
    b2ShapeDef _shape = b2DefaultShapeDef();
    _shape.density = density;
    _shape.material = material;
    _shape.enablePreSolveEvents = oneWay;	// WorldPhysics decides there which contacts of a one-way platform count
    _shape.isSensor = trigger;
    _shape.enableSensorEvents = true;		// triggers see this body (and a trigger sees the others)
    _shape.enableContactEvents = true;
    _shape.enableHitEvents = hitEvents;
    _shape.userData = this;
    return _shape;
}

void Krampus::PhysicsComponent::SetTrigger(const bool& _trigger)
{
    if (_trigger == trigger) return;
    trigger = _trigger;
    Rebuild();	// box2d sets it when a shape is made
}

void Krampus::PhysicsComponent::SetHitEventsEnabled(const bool& _enable)
{
    hitEvents = _enable;
    for (const b2ShapeId _shape : shapeIds)
        if (b2Shape_IsValid(_shape)) b2Shape_EnableHitEvents(_shape, _enable);
}

bool Krampus::PhysicsComponent::IsTouching(const PhysicsComponent* _other) const
{
    return std::find(touching.begin(), touching.end(), _other) != touching.end();
}

bool Krampus::PhysicsComponent::IsOverlapping(const PhysicsComponent* _other) const
{
    return std::find(overlapping.begin(), overlapping.end(), _other) != overlapping.end();
}

namespace
{
    // The count of _other goes up or down; true when it went from 0 to 1 (_began) or back to 0 (an end).
    bool Count(std::vector<std::pair<Krampus::PhysicsComponent*, int>>& _counts, std::vector<Krampus::PhysicsComponent*>& _list,
        Krampus::PhysicsComponent* _other, const int _delta, bool& _began)
    {
        auto _entry = std::find_if(_counts.begin(), _counts.end(), [&](const auto& _pair) { return _pair.first == _other; });
        const int _before = _entry == _counts.end() ? 0 : _entry->second;
        const int _after = std::max(0, _before + _delta);
        if (_after == _before) return false;
        if (_entry == _counts.end()) _counts.push_back({ _other, _after });
        else if (_after == 0) _counts.erase(_entry);
        else _entry->second = _after;
        _began = _before == 0;
        if (_before == 0) _list.push_back(_other);
        else if (_after == 0) std::erase(_list, _other);
        return _before == 0 || _after == 0;
    }
}

void Krampus::PhysicsComponent::CountContact(const PhysicsContact& _contact, const int& _delta)
{
    bool _began = false;
    if (!Count(contactCounts, touching, _contact.other, _delta, _began)) return;
    lastContact = _contact;
    if (_began) { onCollisionBegin.Broadcast(_contact); if (IsAlive()) onCollisionBeginCalls.Invoke(this); }
    else { onCollisionEnd.Broadcast(_contact); if (IsAlive()) onCollisionEndCalls.Invoke(this); }
}

void Krampus::PhysicsComponent::CountOverlap(const PhysicsContact& _contact, const int& _delta)
{
    bool _began = false;
    if (!Count(overlapCounts, overlapping, _contact.other, _delta, _began)) return;
    lastContact = _contact;
    if (_began) { onTriggerBegin.Broadcast(_contact); if (IsAlive()) onTriggerBeginCalls.Invoke(this); }
    else { onTriggerEnd.Broadcast(_contact); if (IsAlive()) onTriggerEndCalls.Invoke(this); }
}

void Krampus::PhysicsComponent::Hit(const PhysicsContact& _contact)
{
    lastContact = _contact;
    onHit.Broadcast(_contact);
    if (IsAlive()) onHitCalls.Invoke(this);
}

bool Krampus::PhysicsComponent::ContainsPoint(const FVector2& _worldPosition) const
{
    if (!b2Body_IsValid(bodyId)) return false;
    const b2Vec2 _point = b2Vec2(_worldPosition.x / PX_TO_M, _worldPosition.y / PX_TO_M);
    for (const b2ShapeId _shape : shapeIds)
        if (b2Shape_IsValid(_shape) && b2Shape_TestPoint(_shape, _point)) return true;
    return false;
}

Krampus::FVector2 Krampus::PhysicsComponent::GetWorldCenterOfMass() const
{
    if (!b2Body_IsValid(bodyId)) return GetPosition();
    const b2Vec2 _center = b2Body_GetWorldCenterOfMass(bodyId);
    return FVector2(_center.x, _center.y) * PX_TO_M;
}

int Krampus::PhysicsComponent::GetBodyType() const
{
    return static_cast<int>(b2Body_GetType(bodyId));
}

void Krampus::PhysicsComponent::SetBodyType(const int& _type)
{
    b2Body_SetType(bodyId, static_cast<b2BodyType>(_type));
}

bool Krampus::PhysicsComponent::IsFixedRotation() const
{
	return b2Body_IsFixedRotation(bodyId);
}

bool Krampus::PhysicsComponent::IsEnabled() const
{
	return b2Body_IsEnabled(bodyId);
}

bool Krampus::PhysicsComponent::AreContactEventsEnabled() const
{
	return b2Shape_IsValid(shapeId) && b2Shape_AreContactEventsEnabled(shapeId);
}

bool Krampus::PhysicsComponent::IsBullet() const
{
	return b2Body_IsBullet(bodyId);
}

void Krampus::PhysicsComponent::GetFilter(CollisionChannel& _category, CollisionChannel& _mask, int32_t& _groupIndex) const
{
	_category = static_cast<CollisionChannel>(filter.categoryBits);
	_mask = static_cast<CollisionChannel>(filter.maskBits);
	_groupIndex = filter.groupIndex;
}
