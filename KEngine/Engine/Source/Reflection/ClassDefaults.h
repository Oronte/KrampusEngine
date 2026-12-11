#pragma once

// The default values of each class (what "Reset to default" goes back to), read from the first object of the class that is made,
// just after its Construct(): no object is ever made only to read them. Called by the places that make objects (ActorManager,
// HUD, SceneObject::CreateComponent / Construct). Nothing in Ship. Read them with ClassDefaults::Find (Reflection.h).
namespace Krampus
{
	class IGameObject;

	namespace ClassDefaults
	{
#ifdef SHIP
		inline void Note(IGameObject&, const bool&) { }
#else
		/// <summary>
		/// Keeps the values of _object's class the first time one is seen. _alone: made on its own (an actor, a widget, a component added
		/// to an object already constructed). Not alone (a component made in its owner's constructor) may hold values its owner chose:
		/// kept only until one made alone replaces it.
		/// </summary>
		void Note(IGameObject& _object, const bool& _alone);
#endif
	}
}
