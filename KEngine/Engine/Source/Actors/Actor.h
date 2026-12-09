#pragma once
#include "Components/Component.h"
#include "GameFramework/SceneObject.h"

namespace Krampus
{

	class Level;

	/// <summary>
	/// Sets to nullptr every reflected reference (KPROPERTY(Actor*, ...), KPROPERTY(SpriteComponent*, ...)) of the level that points to
	/// _object, or to a component of _object when it is an actor. Called when an actor is destroyed and when a component is removed.
	/// Defined in Reflection.cpp.
	/// </summary>
	void ForgetReferencesTo(Level* _level, IGameObject* _object);

	/// <summary>
	/// Base class for all interactive entities that can be placed or spawned in a level.
	/// </summary>
	class Actor : public SceneObject<Actor, Component>
	{
	public:
		explicit Actor(Level* _level);

		// Editor only, saved in the scene, ignored by the game: the World Outliner folder of the actor ("Gameplay/Enemies"),
		// empty at the scene root. Only organizes the Outliner: no transform, parent or runtime effect.
		String editorFolder;

		friend class ActorManager;

	protected:
		void OnDestroy() override;
		void OnComponentRemoved(Component* _component) override;
	};

	extern template class SceneObject<Actor, Component>;

}
