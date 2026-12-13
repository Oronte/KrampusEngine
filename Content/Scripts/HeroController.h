#pragma once
#include "Reflection/Reflection.h"
#include "Components/Component.h"

namespace Krampus
{
	class SkeletalComponent;

	// Drives a skeletal character from C++ (the §117 test of the skeletal system): Left / Right (or A / D) walk and play the walk
	// animation, standing still plays the idle one (crossfade); while the left mouse button is held, the IK target bone follows the
	// mouse. Put it on the actor that has the SkeletalComponent.
	class HeroController : public Component
	{
		KCOMPONENT(HeroController, Component)

	public:
		HeroController(Actor* _owner);

		KPROPERTY(String, idleAnimation) = "Hero_Idle";
		KPROPERTY(String, walkAnimation) = "Hero_Walk";
		KPROPERTY(String, ikTarget) = "ArmTarget";		// the target bone of an IK constraint of the skeleton
		KPROPERTY(Float, speed) = 150.f;				// pixels per second
		KPROPERTY(Float, crossfade) = 0.2f;				// seconds

		virtual void BeginPlay() override;
		virtual void Tick(const Float& _deltaTime) override;

	private:
		SkeletalComponent*	skeletal	= nullptr;
		int					targetBone	= -1;
		bool				walking		= false;

		FVector2 MouseWorld() const;
	};

}
