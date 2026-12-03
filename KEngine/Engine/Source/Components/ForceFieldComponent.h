#pragma once
#include "Component.h"
#include "Utilities/System/Debuggable.h"
#include "Utilities/System/Event.h"

namespace Krampus
{
	/// <summary>
	/// A zone that pushes the dynamic bodies inside it, every physics step: wind or a conveyor of air (Directional), an attractor
	/// or a repulsor (Radial), water (Buoyancy: bodies float by their density, with drag and a current). The zone is a box or a
	/// circle centered on this actor; it is never turned (only the direction turns with the actor). This actor's own body is
	/// never pushed. SetActive(false) stops it.
	/// </summary>
	class ForceFieldComponent : public Component, public IDebuggable
	{
	public:
		enum class Mode { Directional, Radial, Buoyancy };	// saved as an int in scenes: never reorder
		enum class Zone { Box, Circle };

		Mode		mode			= Mode::Directional;
		Zone		zone			= Zone::Box;
		FVector2	size			= FVector2(300.f, 300.f);	// pixels (box)
		float		radius			= 150.f;					// pixels (circle)

		// Directional and Radial
		float		strength		= 1000.f;	// px/s² with ignoreMass (gravity is about 980), else a force like AddForce's
		bool		ignoreMass		= true;		// every body gets the same acceleration (like gravity); off: light bodies fly more
		float		direction		= 0.f;		// Directional: degrees from this actor's x axis (90: down on screen)
		bool		falloff			= false;	// Radial: weaker toward the edge (0 at the edge)
		float		linearDrag		= 0.f;		// slows the bodies inside (per second)
		float		angularDrag		= 0.f;		// slows their turning (per second)

		// Buoyancy (the surface is the top of the zone)
		float		fluidDensity	= 2.f;		// a body of half this density floats half under (PhysicsComponent density: 1 by default)
		float		fluidDrag		= 2.f;		// slows the bodies in the fluid, by how deep they are (per second)
		float		fluidAngularDrag = 1.f;
		FVector2	flow;						// px/s: the current the fluid carries the bodies with

		explicit ForceFieldComponent(Actor* _owner);
		void BeginPlay() override;
		void Deconstruct() override;

		/// <summary>True when the point (world pixels) is in the zone.</summary>
		bool Contains(const FVector2& _point) const;

	private:
		Event<const float&>::ListenerHandle stepHandle;

		void OnPhysicsStep(const float& _stepTime);	// box2d clears forces after every step: they are given before each one
		void Push(uint64_t _body) const;
		void Buoy(uint64_t _body, const FVector2& _gravity) const;
		void DrawDebug() override;
	};
}
