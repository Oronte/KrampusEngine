#pragma once
#include "Component.h"
#include "Utilities/System/Debuggable.h"
#include "Reflection/EventList.h"

namespace Krampus
{
	/// <summary>
	/// An explosion (box2d's b2World_Explode): pushes every dynamic body around this actor away from it, or pulls it in with a
	/// negative impulse. Fire it from an event list (Fire), from code, or once when the game starts (fireOnStart).
	/// The push is per pixel of the body's side that faces the blast: a big crate flies less far than a small one of the same
	/// weight. Bodies of this actor are pushed too.
	/// </summary>
	class RadialImpulseComponent : public Component, public IDebuggable
	{
	public:
		float		radius		= 200.f;	// pixels: full push inside
		float		falloff		= 100.f;	// pixels past the radius where the push fades to 0
		float		impulse		= 500.f;	// per pixel of facing side (AddImpulse's units); negative: pulls in
		bool		fireOnStart	= false;
		Event<>		onFire;
		EventList	onFireCalls;

		explicit RadialImpulseComponent(Actor* _owner);
		void BeginPlay() override;

		/// <summary>The explosion now, at this actor's position.</summary>
		void Fire();

	private:
		void DrawDebug() override;
	};
}
