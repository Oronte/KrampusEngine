#include "Actor.h"
#include "GameFramework/Level.h"

Krampus::Actor::Actor(Level* _level)
	: SceneObject(_level)
{
	name = NAME_OF(Actor);
}

void Krampus::Actor::OnDestroy()
{
	level->GetActorManager().MarkForDeleteActor(this);
	ForgetReferencesTo(level, this);	// a reference to it is nullptr from now on, not a pointer to a deleted actor
}

void Krampus::Actor::OnComponentRemoved(Component* _component)
{
	ForgetReferencesTo(level, _component);
}
