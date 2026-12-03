#include "RadialImpulseComponent.h"
#include "GameFramework/Level.h"
#include "Utilities/Debug/Debug.h"
#include "box2d/box2d.h"

Krampus::RadialImpulseComponent::RadialImpulseComponent(Actor* _owner)
	: Component(_owner)
{
	name = NAME_OF(RadialImpulseComponent);
}

void Krampus::RadialImpulseComponent::BeginPlay()
{
	Component::BeginPlay();
	if (fireOnStart) Fire();
}

void Krampus::RadialImpulseComponent::Fire()
{
	const FVector2 _center = GetPosition() / PX_TO_M;
	b2ExplosionDef _def = b2DefaultExplosionDef();
	_def.position = b2Vec2(_center.x, _center.y);
	_def.radius = std::max(0.f, radius) / PX_TO_M;
	_def.falloff = std::max(0.f, falloff) / PX_TO_M;
	_def.impulsePerLength = impulse / PX_TO_M;	// impulse / PX_TO_M² per pixel = / PX_TO_M per meter
	b2World_Explode(GetLevel()->GetWorldPhysics().GetPhysicsWorldID(), &_def);
	onFire.Broadcast();
	onFireCalls.Invoke(this);
}

void Krampus::RadialImpulseComponent::DrawDebug()
{
#ifdef DEBUG
	Debug::DrawDebugCircle(GetLevel(), GetPosition(), std::max(0.f, radius), 32, impulse < 0.f ? Color::Cyan() : Color::Red());
	if (falloff > 0.f) Debug::DrawDebugCircle(GetLevel(), GetPosition(), std::max(0.f, radius) + falloff, 32, Color::Yellow());
#endif
}
