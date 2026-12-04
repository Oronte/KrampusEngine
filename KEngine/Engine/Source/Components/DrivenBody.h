#pragma once
#include "Utilities/Math/Vector2D.h"

namespace Krampus
{
	class Actor;
	class PhysicsComponent;

	/// <summary>
	/// The PhysicsComponent of an actor, driven by its movement component (PlayerMovementComponent). The movement moves the ACTOR;
	/// the body follows it by velocity so that box2d meets the other bodies with it:
	///  - interaction: DYNAMIC, of the player's mass, without gravity or rotation: what hits it (a car, a crate) is solved by box2d
	///    with the real masses, and the change of its velocity is the knock the player takes (Knock);
	///  - else KINEMATIC: nothing moves the player.
	/// Begin once, Follow every frame, End when the movement goes (Deconstruct): End gives back the saved shape and teleporting.
	/// The PhysicsComponent is looked up at each call (it can be removed in the editor): no pointer is kept.
	/// </summary>
	class DrivenBody
	{
	public:
		void Begin(Actor* _owner, const bool _interaction);
		/// <summary>The shape (_radius <= 0: the body's own), the mass (interaction) and, when _dt > 0, the velocity that takes the body to the actor.</summary>
		void Follow(const Float& _radius, const Float& _halfHeight, const FVector2& _centerOffset, const float _mass, const Float& _dt) const;
		/// <returns>Dynamic body: the velocity change box2d gave it since the last Follow (px/s). Else zero.</returns>
		FVector2 Knock() const;
		void End();

	private:
		Actor*	owner		= nullptr;
		bool	interaction	= false;

		PhysicsComponent* Body() const;
	};
}
