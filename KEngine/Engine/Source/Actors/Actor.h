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
		std::uint64_t id = 0;	// unique, saved in scenes: what references to this actor remember

	public:
		explicit Actor(Level* _level);

		/// <summary>
		/// The unique number of this actor: random when it is spawned, read back from the scene file when it is loaded,
		/// so a reference to it (KPROPERTY(Actor*, ...)) finds it again.
		/// </summary>
		[[nodiscard]] std::uint64_t GetId() const { return id; }

		/// <summary>Used by scenes when they load the actor. Two actors of a level must not have the same id.</summary>
		void SetId(const std::uint64_t _id) { id = _id; }

		// Editor only (the eye and the lock of the Hierarchy), saved in the scene. The game ignores them.
		Bool editorHidden = false;	// not drawn while the editor camera looks, and not picked in the Viewport
		Bool editorLocked = false;	// not picked in the Viewport (the Hierarchy still selects it)
		Bool editorIsolatedOut = false;	// set every frame by the Isolation mode of the Viewport: hidden like editorHidden, never saved

		/// <returns>True when it or a parent is hidden in the editor.</returns>
		[[nodiscard]] Bool IsHiddenInEditor() const
		{
			for (const Actor* _actor = this; _actor; _actor = _actor->GetParent())
				if (_actor->editorHidden) return true;
			return editorIsolatedOut;
		}

		/// <returns>True when it or a parent is locked in the editor.</returns>
		[[nodiscard]] Bool IsLockedInEditor() const
		{
			for (const Actor* _actor = this; _actor; _actor = _actor->GetParent())
				if (_actor->editorLocked) return true;
			return false;
		}

		friend class ActorManager;

	protected:
		void OnDestroy() override;
		void OnComponentRemoved(Component* _component) override;
	};

	extern template class SceneObject<Actor, Component>;

}
