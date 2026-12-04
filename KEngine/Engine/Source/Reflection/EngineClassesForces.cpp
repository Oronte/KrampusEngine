#include "EngineClassHelpers.h"

// RopeComponent, ForceFieldComponent, RadialImpulseComponent and SoftBodyComponent: their properties, functions (event lists)
// and tooltips.
using namespace Krampus;
using namespace Krampus::EngineClassHelpers;

namespace Krampus::EngineClassHelpers
{
	void RegisterForceClasses()
	{
		{
			using C = RopeComponent;
			ClassInfo& _info = Describe("RopeComponent", "Component");
			_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<C>(); };
			_info.AddProperty<C, Actor*>("target", &C::target).Tooltip("The actor at the other end (it needs a PhysicsComponent to be pulled). None: a point of the world, or a free end.");
			_info.AddProperty<C, FVector2>("anchor", &C::anchor).Tooltip("Where the rope holds this actor: pixels from its position (turned and scaled with it). Green circle in the debug view.");
			_info.AddProperty<C, bool>("attachEnd", &C::attachEnd).Tooltip("Without target: the other end is held at targetAnchor, a point of the world. Off: it hangs free.").VisibleIf<C>([](C& _c) { return _c.target == nullptr; });
			_info.AddProperty<C, FVector2>("targetAnchor", &C::targetAnchor).Tooltip("Where the rope holds the target: pixels from its position. Without target: a point of the world.").VisibleIf<C>([](C& _c) { return _c.target != nullptr || _c.attachEnd; });
			_info.AddProperty<C, float>("length", &C::length, 0.f, 100000.f).Tooltip("Length in pixels. 0: the distance between the ends (200 for a free end). Longer than the gap: the rope sags.");
			_info.AddProperty<C, int>("segments", &C::segments, 2.f, 100.f).Tooltip("Pieces of the rope: more is smoother but heavier to simulate (12 to 30 is fine).");
			_info.AddProperty<C, float>("thickness", &C::thickness, 1.f, 200.f).Tooltip("Width of the rope in pixels, drawn and in collisions.");
			_info.AddProperty<C, float>("density", &C::density, 0.01f, 100.f).Tooltip("Weight of the rope, like PhysicsComponent's density. A light rope swings more under what hangs on it.");
			_info.AddProperty<C, float>("friction", &C::friction, 0.f, 2.f).Tooltip("How much the rope grips what it touches (0 slides).");
			_info.AddProperty<C, Color>("color", &C::color).Tooltip("Color the rope is drawn with.");
			_info.AddProperty<C, float>("breakForce", &C::breakForce, 0.f, 1e9f).Tooltip("A piece pulled harder than this snaps and calls onBreak (force like AddForce: about mass x gravity holds a weight). 0: never.");
			_info.AddProperty<C, EventList>("onBreak", &C::onBreakCalls).Tooltip("Functions called when the rope snaps or is cut.");
			AddDrawableProperties<C>(_info);
			_info.SetPropertyTooltip("useDebug", "Draws the ends (green: this actor, yellow: the held end, white: a free end).");
			_info.AddFunction<C>("Cut", [](C& _c) { _c.Cut(); });
			_info.AddFunction<C>("Attach", [](C& _c) { _c.Attach(); });
		}

		{
			using C = ForceFieldComponent;
			using Mode = C::Mode;
			ClassInfo& _info = Describe("ForceFieldComponent", "Component");
			_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<C>(); };
			_info.AddAccessor<C, int>("mode",
				[](C& _c) { return static_cast<int>(_c.mode); },
				[](C& _c, const int& _v) { _c.mode = static_cast<Mode>(std::clamp(_v, 0, 2)); }, 0.f, 2.f).Tooltip("Directional: pushes one way (wind). Radial: pushes away from the center, or pulls with a negative strength. Buoyancy: water, bodies float.").Type(PropertyType::Enum, { "Directional", "Radial", "Buoyancy" });
			_info.AddAccessor<C, int>("zone",
				[](C& _c) { return static_cast<int>(_c.zone); },
				[](C& _c, const int& _v) { _c.zone = static_cast<C::Zone>(std::clamp(_v, 0, 1)); }, 0.f, 1.f).Tooltip("Shape of the zone, centered on this actor (never turned).").Type(PropertyType::Enum, { "Box", "Circle" });
			_info.AddProperty<C, FVector2>("size", &C::size).Tooltip("Width and height of the zone in pixels.").VisibleIf<C>([](C& _c) { return _c.zone == C::Zone::Box; });
			_info.AddProperty<C, float>("radius", &C::radius, 0.f, 100000.f).Tooltip("Radius of the zone in pixels.").VisibleIf<C>([](C& _c) { return _c.zone == C::Zone::Circle; });

			const auto _pushes = [](C& _c) { return _c.mode != Mode::Buoyancy; };
			const auto _floats = [](C& _c) { return _c.mode == Mode::Buoyancy; };
			_info.AddProperty<C, float>("strength", &C::strength).Tooltip("How hard it pushes: px/s² with ignoreMass (gravity is about 980), else a force like AddForce's. Negative: the other way.").VisibleIf<C>(_pushes);
			_info.AddProperty<C, bool>("ignoreMass", &C::ignoreMass).Tooltip("Every body gets the same speed up, like gravity. Off: light bodies fly more than heavy ones.").VisibleIf<C>(_pushes);
			_info.AddProperty<C, float>("direction", &C::direction, -360.f, 360.f).Tooltip("Where it pushes: degrees from this actor's x axis (0 right, 90 down, -90 up), turned with the actor.").VisibleIf<C>([](C& _c) { return _c.mode == Mode::Directional; });
			_info.AddProperty<C, bool>("falloff", &C::falloff).Tooltip("Weaker toward the edge of the zone, 0 at the edge.").VisibleIf<C>([](C& _c) { return _c.mode == Mode::Radial; });
			_info.AddProperty<C, float>("linearDrag", &C::linearDrag, 0.f, 100.f).Tooltip("Slows the bodies in the zone (per second, 0: not at all).").VisibleIf<C>(_pushes);
			_info.AddProperty<C, float>("angularDrag", &C::angularDrag, 0.f, 100.f).Tooltip("Slows the turning of the bodies in the zone.").VisibleIf<C>(_pushes);
			_info.AddProperty<C, float>("fluidDensity", &C::fluidDensity, 0.f, 100.f).Tooltip("How heavy the fluid is: a body of half this density floats half under (a PhysicsComponent has density 1 by default).").VisibleIf<C>(_floats);
			_info.AddProperty<C, float>("fluidDrag", &C::fluidDrag, 0.f, 100.f).Tooltip("Slows the bodies in the fluid, more the deeper they are.").VisibleIf<C>(_floats);
			_info.AddProperty<C, float>("fluidAngularDrag", &C::fluidAngularDrag, 0.f, 100.f).Tooltip("Slows the turning of the bodies in the fluid.").VisibleIf<C>(_floats);
			_info.AddProperty<C, FVector2>("flow", &C::flow).Tooltip("Current of the fluid in px/s: the bodies drift with it.").VisibleIf<C>(_floats);
			AddDebugProperty<C>(_info).Tooltip("Draws the zone (and the direction of the push), in the editor too.");
			_info.AddFunction<C, float>("SetStrength", [](C& _c, const float& _v) { _c.strength = _v; });
			_info.AddFunction<C, float>("SetDirection", [](C& _c, const float& _v) { _c.direction = _v; });
		}

		{
			using C = RadialImpulseComponent;
			ClassInfo& _info = Describe("RadialImpulseComponent", "Component");
			_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<C>(); };
			_info.AddProperty<C, float>("radius", &C::radius, 0.f, 100000.f).Tooltip("Bodies within this many pixels get the full push.");
			_info.AddProperty<C, float>("falloff", &C::falloff, 0.f, 100000.f).Tooltip("Pixels past the radius where the push fades to nothing.");
			_info.AddProperty<C, float>("impulse", &C::impulse).Tooltip("Push per pixel of the side facing the blast (AddImpulse's units). Negative: pulls in (implosion).");
			_info.AddProperty<C, bool>("fireOnStart", &C::fireOnStart).Tooltip("Explodes once when the game starts.");
			_info.AddProperty<C, EventList>("onFire", &C::onFireCalls).Tooltip("Functions called when it explodes.");
			AddDebugProperty<C>(_info).Tooltip("Draws the radius (red, cyan for a pull) and the falloff (yellow), in the editor too.");
			_info.AddFunction<C>("Fire", [](C& _c) { _c.Fire(); });
		}

		{
			using C = SoftBodyComponent;
			using Mode = C::Mode;
			using Outline = C::Outline;
			ClassInfo& _info = Describe("SoftBodyComponent", "Component");
			_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<C>(); };
			const auto _blob = [](C& _c) { return _c.mode == Mode::Blob; };
			_info.AddAccessor<C, int>("mode",
				[](C& _c) { return static_cast<int>(_c.mode); },
				[](C& _c, const int& _v) { _c.mode = static_cast<Mode>(std::clamp(_v, 0, 1)); }, 0.f, 1.f).Tooltip("Blob: balls on an outline around a center, with a pressure that keeps the volume (slime, jelly ball). Grid: a lattice that bends everywhere (jelly block, soft bridge).").Type(PropertyType::Enum, { "Blob", "Grid" });
			_info.AddProperty<C, bool>("useSpriteShape", &C::useSpriteShape).Tooltip("Takes the shape and size of the SpriteComponent (circle, rectangle or polygon; a grid fills its rectangle). Off, or without sprite: set them below.");
			const auto _own = [](C& _c) { return !_c.UsesSpriteShape(); };	// the shape is set here, not by the sprite
			_info.AddAccessor<C, int>("outline",
				[](C& _c) { return static_cast<int>(_c.outline); },
				[](C& _c, const int& _v) { _c.outline = static_cast<Outline>(std::clamp(_v, 0, 2)); }, 0.f, 2.f).Tooltip("The shape of the blob: a circle, a box, or a Shape of Content/Shapes.").Type(PropertyType::Enum, { "Circle", "Box", "Shape" }).VisibleIf<C>([_blob, _own](C& _c) { return _blob(_c) && _own(_c); });
			_info.AddProperty<C, float>("radius", &C::radius, 1.f, 10000.f).Tooltip("Radius of the blob in pixels (the drawn outline).").VisibleIf<C>([_own](C& _c) { return _own(_c) && _c.mode == Mode::Blob && _c.outline == Outline::Circle; });
			_info.AddProperty<C, FVector2>("size", &C::size).Tooltip("Width and height in pixels (the drawn outline).").VisibleIf<C>([_own](C& _c) { return _own(_c) && (_c.mode == Mode::Grid || _c.outline == Outline::Box); });
			_info.AddProperty<C, std::string>("polygon", &C::polygon).Tooltip("The Shape the blob takes (Content/Shapes, edited in the Shape Editor).").Type(PropertyType::Shape).VisibleIf<C>([_own](C& _c) { return _own(_c) && _c.mode == Mode::Blob && _c.outline == Outline::Shape; });
			_info.AddProperty<C, int>("points", &C::points, 6.f, 200.f).Tooltip("Balls on the outline: more is rounder and heavier to simulate (16 to 40 is fine).").VisibleIf<C>(_blob);
			_info.AddProperty<C, int>("columns", &C::columns, 2.f, 40.f).Tooltip("Balls across the grid.").VisibleIf<C>([](C& _c) { return _c.mode == Mode::Grid; });
			_info.AddProperty<C, int>("rows", &C::rows, 2.f, 40.f).Tooltip("Balls down the grid.").VisibleIf<C>([](C& _c) { return _c.mode == Mode::Grid; });
			_info.AddProperty<C, float>("particleRadius", &C::particleRadius, 1.f, 100.f).Tooltip("Radius of the balls in pixels: they collide, the drawn outline goes around them. Smaller than the gaps between balls lets thin things through.");
			_info.AddProperty<C, float>("stiffness", &C::stiffness, 0.f, 60.f).Tooltip("How firm the springs are: oscillations per second (2 jelly, 8 rubber, 20 nearly hard).");
			_info.AddProperty<C, float>("damping", &C::damping, 0.f, 2.f).Tooltip("How fast the wobble stops: 0 wobbles long, 1 no wobble.");
			_info.AddProperty<C, float>("pressure", &C::pressure, 0.f, 20.f).Tooltip("How hard the blob keeps its area when squashed (0: it can flatten like a sack).").VisibleIf<C>(_blob);
			_info.AddProperty<C, float>("density", &C::density, 0.01f, 100.f).Tooltip("Like PhysicsComponent's: the soft body weighs as much as a full body of this shape.");
			_info.AddProperty<C, float>("friction", &C::friction, 0.f, 2.f).Tooltip("How much it grips what it touches (0 slides).");
			_info.AddProperty<C, float>("restitution", &C::restitution, 0.f, 1.f).Tooltip("How much it bounces (0 none, 1 all).");
			_info.AddProperty<C, float>("gravityScale", &C::gravityScale, -10.f, 10.f).Tooltip("Gravity multiplier (0 floats, negative goes up).");
			_info.AddProperty<C, bool>("useSpriteTexture", &C::useSpriteTexture).Tooltip("Draws the SpriteComponent's texture bent with the body; the sprite itself is hidden in the game.");
			_info.AddProperty<C, std::string>("texture", &C::texture).Tooltip("Texture bent with the body (Content/Textures). None: fillColor.").Type(PropertyType::Texture, { "(color)" }).VisibleIf<C>([](C& _c) { return !_c.useSpriteTexture; });
			_info.AddProperty<C, Color>("fillColor", &C::fillColor).Tooltip("Color of the body without texture.");
			_info.AddProperty<C, Color>("outlineColor", &C::outlineColor).Tooltip("Color of the outline.");
			_info.AddProperty<C, float>("outlineThickness", &C::outlineThickness, 0.f, 50.f).Tooltip("Width of the outline in pixels (0: none).");
			_info.AddProperty<C, float>("moveSpeed", &C::moveSpeed, 0.f, 10000.f).Tooltip("Speed in px/s that Move(1) aims for (Move(-1) to the left).");
			_info.AddProperty<C, float>("moveAcceleration", &C::moveAcceleration, 0.f, 100000.f).Tooltip("How fast Move reaches its speed (px/s²).");
			_info.AddProperty<C, float>("airControl", &C::airControl, 0.f, 1.f).Tooltip("Share of the acceleration Move has in the air (0 none, 1 as on the ground).");
			_info.AddProperty<C, float>("jumpSpeed", &C::jumpSpeed, 0.f, 10000.f).Tooltip("Speed in px/s Jump gives upward (only on the ground).");
			_info.AddProperty<C, EventList>("onHit", &C::onHitCalls).Tooltip("Functions called when it hits something hard enough (the world's hit threshold).");
			_info.AddProperty<C, EventList>("onLand", &C::onLandCalls).Tooltip("Functions called when it touches the ground after being in the air.");
			AddDrawableProperties<C>(_info);
			_info.SetPropertyTooltip("useDebug", "Draws the balls (green, the center yellow) and the springs (grey), in the editor too.");
			_info.AddFunction<C, FVector2>("AddForce", [](C& _c, const FVector2& _v) { _c.AddForce(_v); });
			_info.AddFunction<C, FVector2>("AddImpulse", [](C& _c, const FVector2& _v) { _c.AddImpulse(_v); });
			_info.AddFunction<C, float>("AddTorque", [](C& _c, const float& _v) { _c.AddTorque(_v); });
			_info.AddFunction<C, FVector2>("SetVelocity", [](C& _c, const FVector2& _v) { _c.SetVelocity(_v); });
			_info.AddFunction<C, float>("Move", [](C& _c, const float& _v) { _c.Move(_v); });
			_info.AddFunction<C>("Jump", [](C& _c) { _c.Jump(); });
			_info.AddFunction<C>("Build", [](C& _c) { _c.Build(); });
		}
	}
}
