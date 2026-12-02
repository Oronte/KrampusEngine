#pragma once
#include "Reflection/Reflection.h"
#include "Components/Component.h"

namespace Krampus
{

	// Add it from the Inspector (Add Component) or from an actor constructor with CreateComponent<TestComponent>().
	class TestComponent : public Component
	{
		KCOMPONENT(TestComponent, Component)

	public:
		TestComponent(Actor* _owner);

		virtual void Construct() override;
		virtual void Tick(const Float& _deltaTime) override;
	};

}
