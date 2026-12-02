#include "TestComponent.h"

namespace Krampus
{

TestComponent::TestComponent(Actor* _owner)
	: Component(_owner)
{
	name = NAME_OF(TestComponent);

}

void TestComponent::Construct()
{
	Component::Construct();

	SetScale(FVector2(10.0f, 10.0f));
}

void TestComponent::Tick(const Float& _deltaTime)
{
	Component::Tick(_deltaTime);
}

}
