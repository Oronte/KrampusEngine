#pragma once
#include "DrawnComponent.h"
#include "Utilities/System/Debuggable.h"
#include "Reflection/EventList.h"
#include "box2d/box2d.h"
#include <tuple>

namespace Krampus
{
	/// <summary>
	/// A rope from this actor to another actor, to a point of the world, or hanging free: a chain of small capsules linked by
	/// hinges (box2d), so it swings, wraps around things and can be cut. A hidden limit keeps it from stretching past its length
	/// when both ends are held. Drawn as a thick line of `color`. Made when the game starts (a straight or sagging line in the
	/// editor). This actor needs a PhysicsComponent for the rope to pull it; without one the rope hangs from where it is.
	/// </summary>
	class RopeComponent : public DrawnComponent<Component>, public IDebuggable
	{
	public:
		Actor*		target		= nullptr;	// the other end's actor (with a PhysicsComponent); none: a point of the world or free
		FVector2	anchor;					// pixels from this actor's position (turned and scaled with it)
		FVector2	targetAnchor;			// pixels from the target's position; without target: a point of the world
		bool		attachEnd	= true;		// off: the other end hangs free
		float		length		= 0.f;		// pixels; 0: the distance between the ends (200 for a free end)
		int			segments	= 12;		// more: smoother and heavier to simulate
		float		thickness	= 6.f;		// pixels
		float		density		= 1.f;		// like PhysicsComponent's: weight of the rope
		float		friction	= 0.6f;
		Color		color		= Color(140, 100, 60);
		float		breakForce	= 0.f;		// a link pulled harder than this snaps (onBreak); 0: never
		Event<>		onBreak;
		EventList	onBreakCalls;

		explicit RopeComponent(Actor* _owner);
		void BeginPlay() override;
		void Tick(const Float& _deltaTime) override;
		void Deconstruct() override;
		void Draw(Window& _window) override;

		/// <summary>Makes the rope again from where the actors are now. Done at BeginPlay and when a setting changes.</summary>
		void Attach();
		/// <summary>Cuts the rope in the middle (onBreak).</summary>
		void Cut();
		/// <summary>Removes the rope from the world.</summary>
		void Detach();

		bool IsAttached() const { return !bodies.empty(); }
		/// <summary>The rope's points, from this actor's anchor to the other end (world pixels).</summary>
		std::vector<FVector2> GetPoints() const;

	private:
		std::vector<b2BodyId>	bodies;		// one per segment
		std::vector<b2JointId>	links;		// links[i] holds segment i to what comes before it; the last one holds the end
		b2JointId				limit		= b2_nullJointId;	// keeps the ends from going farther apart than the length
		float					segmentLength = 0.f;	// meters
		bool					warned		= false;

		using Settings = std::tuple<Actor*, FVector2, FVector2, bool, float, int, float, float, float>;
		Settings Snapshot() const { return { target, anchor, targetAnchor, attachEnd, length, segments, thickness, density, friction }; }
		Settings built;							// the settings the rope was made with: a change makes it again

		bool Ends(FVector2& _start, FVector2& _end, bool& _free) const;	// world pixels
		std::vector<FVector2> Path(float* _segmentLength = nullptr) const;	// where the segments' ends start (pixels), segments + 1 points
		void BreakLink(const size_t& _index);
		void DrawDebug() override;
	};
}
