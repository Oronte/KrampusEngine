#pragma once
#include "DrawnComponent.h"
#include "Utilities/System/Debuggable.h"
#include "Reflection/EventList.h"
#include "box2d/box2d.h"
#include <memory>
#include <tuple>

namespace sf { class Texture; }

namespace Krampus
{
	/// <summary>
	/// A soft body: small balls (box2d circles) held together by springs, that squash, wobble and take their shape back.
	/// Blob: balls on the outline of a circle, a box or a Shape, springs to a center and a pressure that keeps the volume (a slime,
	/// a jelly ball). Grid: a lattice of balls that bends everywhere (a jelly block, a soft bridge).
	/// The actor follows the soft body (its center and mean angle): put no PhysicsComponent on it. Drawn with the sprite's
	/// texture bent with it (the SpriteComponent is hidden in the game), another texture, or a color, with an outline.
	/// Made when the game starts; a setting of its shape changed during the game makes it again.
	/// </summary>
	class SoftBodyComponent : public DrawnComponent<Component>, public IDebuggable
	{
	public:
		enum class Mode { Blob, Grid };			// saved as ints in scenes: never reorder
		enum class Outline { Circle, Box, Shape };

		// Shape
		Mode		mode				= Mode::Blob;
		bool		useSpriteShape		= true;				// the SpriteComponent's shape and size (outline, radius, size, polygon follow it)
		Outline		outline				= Outline::Circle;	// Blob
		float		radius				= 60.f;				// pixels (Blob circle)
		FVector2	size				= FVector2(160.f, 120.f);	// pixels (Blob box, Grid)
		std::string	polygon				= "Hexagon";		// a Shape of Content/Shapes (Blob)
		int			points				= 24;				// balls on the outline (Blob)
		int			columns				= 7;				// balls across (Grid)
		int			rows				= 5;				// balls down (Grid)
		float		particleRadius		= 8.f;				// pixels: the balls (the outline is drawn around them)

		// Softness
		float		stiffness			= 8.f;		// spring oscillations per second: higher is firmer
		float		damping				= 0.4f;		// 0: wobbles long, 1: no wobble
		float		pressure			= 1.f;		// Blob: how hard it keeps its volume (0: none)

		// Matter
		float		density				= 1.f;		// like PhysicsComponent's: the mass of a full body of this shape
		float		friction			= 0.6f;
		float		restitution			= 0.1f;
		float		gravityScale		= 1.f;

		// Look
		bool		useSpriteTexture	= true;		// the SpriteComponent's texture (the sprite is hidden in the game)
		std::string	texture;						// "Folder/Name.png" of Content/Textures when not the sprite's; empty: fillColor
		Color		fillColor			= Color(110, 200, 120);	// without texture
		Color		outlineColor		= Color(40, 90, 50);
		float		outlineThickness	= 3.f;		// pixels; 0: none

		// Control (functions Move and Jump)
		float		moveSpeed			= 300.f;	// px/s Move(1) aims for
		float		moveAcceleration	= 1500.f;	// px/s² to get there
		float		airControl			= 0.3f;		// share of the acceleration off the ground
		float		jumpSpeed			= 600.f;	// px/s upward

		Event<>		onHit;		// hit something hard enough (the world's hit threshold)
		Event<>		onLand;		// touched the ground after being in the air
		EventList	onHitCalls;
		EventList	onLandCalls;

		explicit SoftBodyComponent(Actor* _owner);
		void BeginPlay() override;
		void Tick(const Float& _deltaTime) override;
		void Deconstruct() override;
		void Draw(Window& _window) override;

		/// <summary>Makes the soft body again where the actor is now (done at BeginPlay).</summary>
		void Build();
		/// <summary>Removes the soft body from the world.</summary>
		void Clear();
		bool IsBuilt() const { return !particles.empty(); }
		/// <summary>True when the shape comes from the SpriteComponent (useSpriteShape and the actor has one).</summary>
		bool UsesSpriteShape() const;

		// Forces in the Inspector's units (like PhysicsComponent's), spread over the whole body.
		void AddForce(const FVector2& _force);
		void AddImpulse(const FVector2& _impulse);
		void AddTorque(const float& _torque);
		void SetVelocity(const FVector2& _velocity);
		/// <summary>-1 left .. 1 right; kept until changed (Move(0) stops pushing).</summary>
		void Move(const float& _axis) { moveInput = std::clamp(_axis, -1.f, 1.f); }
		/// <summary>Jumps when on the ground. False: in the air.</summary>
		bool Jump();

		bool IsGrounded() const { return grounded; }
		FVector2 GetCenter() const;			// world pixels
		FVector2 GetVelocity() const;		// px/s, of the center
		float GetAngle() const;				// degrees turned since it was made
		/// <summary>How squashed: area now / area at rest (Blob; 1 for a grid).</summary>
		float GetVolumeRatio() const;
		float GetLastHitSpeed() const { return lastHitSpeed; }
		const std::vector<b2BodyId>& GetParticles() const { return particles; }

	private:
		struct Node
		{
			FVector2	rest;			// pixels from the rest center (scaled and turned like the actor at Build)
			FVector2	edge;			// where the drawn outline is, from the ball (pixels, rest frame)
			FVector2	uv;				// 0..1 in the texture rect
		};

		std::vector<b2BodyId>		particles;	// Blob: the outline balls then the center; Grid: row by row
		std::vector<b2JointId>		springs;
		std::vector<Node>			nodes;		// one per particle
		std::vector<int>			ring;		// the outline, in order (indices in particles)
		std::vector<int>			triangles;	// what is filled (indices, 3 by 3)
		float						restArea		= 0.f;	// m² (Blob)
		float						totalMass		= 0.f;	// kg
		float						restAngle		= 0.f;	// the actor's degrees at Build
		FVector2					restOffset;			// actor position - rest center, pixels, actor frame at Build
		float						angle			= 0.f;	// radians turned since Build (shape matching)
		float						moveInput		= 0.f;
		bool						grounded		= false;
		bool						landed			= false;	// for Tick: events found during the physics steps
		bool						hit				= false;
		float						lastHitSpeed	= 0.f;
		bool						spriteHidden	= false;
		std::shared_ptr<sf::Texture> loadedTexture;
		std::string					loadedName;

		Event<const float&>::ListenerHandle preStepHandle;
		Event<const float&>::ListenerHandle postStepHandle;

		using ShapeKey = std::tuple<Mode, Outline, float, FVector2, std::string, int, int, int, float, float>;
		ShapeKey Snapshot() const { return { mode, outline, radius, size, polygon, points, columns, rows, particleRadius, density }; }
		ShapeKey built;
		std::tuple<float, float, float, float, float> applied;	// stiffness, damping, friction, restitution, gravityScale

		// Building (SoftBodyBuild.cpp)
		struct Rest
		{
			std::vector<FVector2>	local;		// the balls, pixels from the actor's position (not scaled, not turned)
			std::vector<FVector2>	edge;		// the drawn outline from each ball (pixels)
			std::vector<FVector2>	uv;
			std::vector<int>		ring, triangles;
			float					area	= 0.f;	// px², signed like the ring's
			bool					center	= false;	// the last ball is a center (Blob)
		};
		Rest MakeRest() const;
		void ApplySettings();
		void SyncWithSprite();	// useSpriteShape: copies the sprite's shape into outline, radius, size and polygon

		// Physics (SoftBodyComponent.cpp)
		void OnPreStep(const float& _stepTime);
		void OnPostStep(const float& _stepTime);
		bool Owns(const b2ShapeId& _shape) const;
		float RingArea() const;		// m², signed
		void FollowBody();

		// Drawing (SoftBodyDraw.cpp)
		std::vector<FVector2> DrawnPositions(const Rest& _preview) const;	// the outline pushed out by the ball radius; before Play: _preview
		const sf::Texture* CurrentTexture(sf::FloatRect& _rect);
		void DrawDebug() override;
	};
}
