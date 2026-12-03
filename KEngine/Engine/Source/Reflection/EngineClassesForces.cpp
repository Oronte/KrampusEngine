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
			_info.AddProperty<C, Actor*>("target", &C::target);
			_info.AddProperty<C, FVector2>("anchor", &C::anchor);
			_info.AddProperty<C, bool>("attachEnd", &C::attachEnd);
			_info.SetLastPropertyVisible<C>([](C& _c) { return _c.target == nullptr; });
			_info.AddProperty<C, FVector2>("targetAnchor", &C::targetAnchor);
			_info.SetLastPropertyVisible<C>([](C& _c) { return _c.target != nullptr || _c.attachEnd; });
			_info.AddProperty<C, float>("length", &C::length, 0.f, 100000.f);
			_info.AddProperty<C, int>("segments", &C::segments, 2.f, 100.f);
			_info.AddProperty<C, float>("thickness", &C::thickness, 1.f, 200.f);
			_info.AddProperty<C, float>("density", &C::density, 0.01f, 100.f);
			_info.AddProperty<C, float>("friction", &C::friction, 0.f, 2.f);
			_info.AddProperty<C, Color>("color", &C::color);
			_info.AddProperty<C, float>("breakForce", &C::breakForce, 0.f, 1e9f);
			_info.AddProperty<C, EventList>("onBreak", &C::onBreakCalls);
			AddDrawableProperties<C>(_info);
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
				[](C& _c, const int& _v) { _c.mode = static_cast<Mode>(std::clamp(_v, 0, 2)); }, 0.f, 2.f);
			_info.SetLastPropertyType(PropertyType::Enum, { "Directional", "Radial", "Buoyancy" });
			_info.AddAccessor<C, int>("zone",
				[](C& _c) { return static_cast<int>(_c.zone); },
				[](C& _c, const int& _v) { _c.zone = static_cast<C::Zone>(std::clamp(_v, 0, 1)); }, 0.f, 1.f);
			_info.SetLastPropertyType(PropertyType::Enum, { "Box", "Circle" });
			_info.AddProperty<C, FVector2>("size", &C::size);
			_info.SetLastPropertyVisible<C>([](C& _c) { return _c.zone == C::Zone::Box; });
			_info.AddProperty<C, float>("radius", &C::radius, 0.f, 100000.f);
			_info.SetLastPropertyVisible<C>([](C& _c) { return _c.zone == C::Zone::Circle; });

			const auto _pushes = [](C& _c) { return _c.mode != Mode::Buoyancy; };
			const auto _floats = [](C& _c) { return _c.mode == Mode::Buoyancy; };
			_info.AddProperty<C, float>("strength", &C::strength);
			_info.SetLastPropertyVisible<C>(_pushes);
			_info.AddProperty<C, bool>("ignoreMass", &C::ignoreMass);
			_info.SetLastPropertyVisible<C>(_pushes);
			_info.AddProperty<C, float>("direction", &C::direction, -360.f, 360.f);
			_info.SetLastPropertyVisible<C>([](C& _c) { return _c.mode == Mode::Directional; });
			_info.AddProperty<C, bool>("falloff", &C::falloff);
			_info.SetLastPropertyVisible<C>([](C& _c) { return _c.mode == Mode::Radial; });
			_info.AddProperty<C, float>("linearDrag", &C::linearDrag, 0.f, 100.f);
			_info.SetLastPropertyVisible<C>(_pushes);
			_info.AddProperty<C, float>("angularDrag", &C::angularDrag, 0.f, 100.f);
			_info.SetLastPropertyVisible<C>(_pushes);
			_info.AddProperty<C, float>("fluidDensity", &C::fluidDensity, 0.f, 100.f);
			_info.SetLastPropertyVisible<C>(_floats);
			_info.AddProperty<C, float>("fluidDrag", &C::fluidDrag, 0.f, 100.f);
			_info.SetLastPropertyVisible<C>(_floats);
			_info.AddProperty<C, float>("fluidAngularDrag", &C::fluidAngularDrag, 0.f, 100.f);
			_info.SetLastPropertyVisible<C>(_floats);
			_info.AddProperty<C, FVector2>("flow", &C::flow);
			_info.SetLastPropertyVisible<C>(_floats);
			AddDebugProperty<C>(_info);
			_info.AddFunction<C, float>("SetStrength", [](C& _c, const float& _v) { _c.strength = _v; });
			_info.AddFunction<C, float>("SetDirection", [](C& _c, const float& _v) { _c.direction = _v; });
		}

		{
			using C = RadialImpulseComponent;
			ClassInfo& _info = Describe("RadialImpulseComponent", "Component");
			_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<C>(); };
			_info.AddProperty<C, float>("radius", &C::radius, 0.f, 100000.f);
			_info.AddProperty<C, float>("falloff", &C::falloff, 0.f, 100000.f);
			_info.AddProperty<C, float>("impulse", &C::impulse);
			_info.AddProperty<C, bool>("fireOnStart", &C::fireOnStart);
			_info.AddProperty<C, EventList>("onFire", &C::onFireCalls);
			AddDebugProperty<C>(_info);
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
				[](C& _c, const int& _v) { _c.mode = static_cast<Mode>(std::clamp(_v, 0, 1)); }, 0.f, 1.f);
			_info.SetLastPropertyType(PropertyType::Enum, { "Blob", "Grid" });
			_info.AddProperty<C, bool>("useSpriteShape", &C::useSpriteShape);
			const auto _own = [](C& _c) { return !_c.UsesSpriteShape(); };	// the shape is set here, not by the sprite
			_info.AddAccessor<C, int>("outline",
				[](C& _c) { return static_cast<int>(_c.outline); },
				[](C& _c, const int& _v) { _c.outline = static_cast<Outline>(std::clamp(_v, 0, 2)); }, 0.f, 2.f);
			_info.SetLastPropertyType(PropertyType::Enum, { "Circle", "Box", "Shape" });
			_info.SetLastPropertyVisible<C>([_blob, _own](C& _c) { return _blob(_c) && _own(_c); });
			_info.AddProperty<C, float>("radius", &C::radius, 1.f, 10000.f);
			_info.SetLastPropertyVisible<C>([_own](C& _c) { return _own(_c) && _c.mode == Mode::Blob && _c.outline == Outline::Circle; });
			_info.AddProperty<C, FVector2>("size", &C::size);
			_info.SetLastPropertyVisible<C>([_own](C& _c) { return _own(_c) && (_c.mode == Mode::Grid || _c.outline == Outline::Box); });
			_info.AddProperty<C, std::string>("polygon", &C::polygon);
			_info.SetLastPropertyType(PropertyType::Shape);
			_info.SetLastPropertyVisible<C>([_own](C& _c) { return _own(_c) && _c.mode == Mode::Blob && _c.outline == Outline::Shape; });
			_info.AddProperty<C, int>("points", &C::points, 6.f, 200.f);
			_info.SetLastPropertyVisible<C>(_blob);
			_info.AddProperty<C, int>("columns", &C::columns, 2.f, 40.f);
			_info.SetLastPropertyVisible<C>([](C& _c) { return _c.mode == Mode::Grid; });
			_info.AddProperty<C, int>("rows", &C::rows, 2.f, 40.f);
			_info.SetLastPropertyVisible<C>([](C& _c) { return _c.mode == Mode::Grid; });
			_info.AddProperty<C, float>("particleRadius", &C::particleRadius, 1.f, 100.f);
			_info.AddProperty<C, float>("stiffness", &C::stiffness, 0.f, 60.f);
			_info.AddProperty<C, float>("damping", &C::damping, 0.f, 2.f);
			_info.AddProperty<C, float>("pressure", &C::pressure, 0.f, 20.f);
			_info.SetLastPropertyVisible<C>(_blob);
			_info.AddProperty<C, float>("density", &C::density, 0.01f, 100.f);
			_info.AddProperty<C, float>("friction", &C::friction, 0.f, 2.f);
			_info.AddProperty<C, float>("restitution", &C::restitution, 0.f, 1.f);
			_info.AddProperty<C, float>("gravityScale", &C::gravityScale, -10.f, 10.f);
			_info.AddProperty<C, bool>("useSpriteTexture", &C::useSpriteTexture);
			_info.AddProperty<C, std::string>("texture", &C::texture);
			_info.SetLastPropertyType(PropertyType::Texture, { "(color)" });
			_info.SetLastPropertyVisible<C>([](C& _c) { return !_c.useSpriteTexture; });
			_info.AddProperty<C, Color>("fillColor", &C::fillColor);
			_info.AddProperty<C, Color>("outlineColor", &C::outlineColor);
			_info.AddProperty<C, float>("outlineThickness", &C::outlineThickness, 0.f, 50.f);
			_info.AddProperty<C, float>("moveSpeed", &C::moveSpeed, 0.f, 10000.f);
			_info.AddProperty<C, float>("moveAcceleration", &C::moveAcceleration, 0.f, 100000.f);
			_info.AddProperty<C, float>("airControl", &C::airControl, 0.f, 1.f);
			_info.AddProperty<C, float>("jumpSpeed", &C::jumpSpeed, 0.f, 10000.f);
			_info.AddProperty<C, EventList>("onHit", &C::onHitCalls);
			_info.AddProperty<C, EventList>("onLand", &C::onLandCalls);
			AddDrawableProperties<C>(_info);
			_info.AddFunction<C, FVector2>("AddForce", [](C& _c, const FVector2& _v) { _c.AddForce(_v); });
			_info.AddFunction<C, FVector2>("AddImpulse", [](C& _c, const FVector2& _v) { _c.AddImpulse(_v); });
			_info.AddFunction<C, float>("AddTorque", [](C& _c, const float& _v) { _c.AddTorque(_v); });
			_info.AddFunction<C, FVector2>("SetVelocity", [](C& _c, const FVector2& _v) { _c.SetVelocity(_v); });
			_info.AddFunction<C, float>("Move", [](C& _c, const float& _v) { _c.Move(_v); });
			_info.AddFunction<C>("Jump", [](C& _c) { _c.Jump(); });
			_info.AddFunction<C>("Build", [](C& _c) { _c.Build(); });
		}
	}

	std::span<const TooltipEntry> ForceTooltips()
	{
		static const TooltipEntry TOOLTIPS[] =
		{
			// ================= Rope (made when the game starts)
			{ "RopeComponent", "target",		"The actor at the other end (it needs a PhysicsComponent to be pulled). None: a point of the world, or a free end." },
			{ "RopeComponent", "anchor",		"Where the rope holds this actor: pixels from its position (turned and scaled with it). Green circle in the debug view." },
			{ "RopeComponent", "attachEnd",		"Without target: the other end is held at targetAnchor, a point of the world. Off: it hangs free." },
			{ "RopeComponent", "targetAnchor",	"Where the rope holds the target: pixels from its position. Without target: a point of the world." },
			{ "RopeComponent", "length",		"Length in pixels. 0: the distance between the ends (200 for a free end). Longer than the gap: the rope sags." },
			{ "RopeComponent", "segments",		"Pieces of the rope: more is smoother but heavier to simulate (12 to 30 is fine)." },
			{ "RopeComponent", "thickness",		"Width of the rope in pixels, drawn and in collisions." },
			{ "RopeComponent", "density",		"Weight of the rope, like PhysicsComponent's density. A light rope swings more under what hangs on it." },
			{ "RopeComponent", "friction",		"How much the rope grips what it touches (0 slides)." },
			{ "RopeComponent", "color",			"Color the rope is drawn with." },
			{ "RopeComponent", "breakForce",	"A piece pulled harder than this snaps and calls onBreak (force like AddForce: about mass x gravity holds a weight). 0: never." },
			{ "RopeComponent", "onBreak",		"Functions called when the rope snaps or is cut." },
			{ "RopeComponent", "useDebug",		"Draws the ends (green: this actor, yellow: the held end, white: a free end)." },

			// ================= Force field
			{ "ForceFieldComponent", "mode",		"Directional: pushes one way (wind). Radial: pushes away from the center, or pulls with a negative strength. Buoyancy: water, bodies float." },
			{ "ForceFieldComponent", "zone",		"Shape of the zone, centered on this actor (never turned)." },
			{ "ForceFieldComponent", "size",		"Width and height of the zone in pixels." },
			{ "ForceFieldComponent", "radius",		"Radius of the zone in pixels." },
			{ "ForceFieldComponent", "strength",	"How hard it pushes: px/s² with ignoreMass (gravity is about 980), else a force like AddForce's. Negative: the other way." },
			{ "ForceFieldComponent", "ignoreMass",	"Every body gets the same speed up, like gravity. Off: light bodies fly more than heavy ones." },
			{ "ForceFieldComponent", "direction",	"Where it pushes: degrees from this actor's x axis (0 right, 90 down, -90 up), turned with the actor." },
			{ "ForceFieldComponent", "falloff",		"Weaker toward the edge of the zone, 0 at the edge." },
			{ "ForceFieldComponent", "linearDrag",	"Slows the bodies in the zone (per second, 0: not at all)." },
			{ "ForceFieldComponent", "angularDrag",	"Slows the turning of the bodies in the zone." },
			{ "ForceFieldComponent", "fluidDensity","How heavy the fluid is: a body of half this density floats half under (a PhysicsComponent has density 1 by default)." },
			{ "ForceFieldComponent", "fluidDrag",	"Slows the bodies in the fluid, more the deeper they are." },
			{ "ForceFieldComponent", "fluidAngularDrag", "Slows the turning of the bodies in the fluid." },
			{ "ForceFieldComponent", "flow",		"Current of the fluid in px/s: the bodies drift with it." },
			{ "ForceFieldComponent", "useDebug",	"Draws the zone (and the direction of the push), in the editor too." },

			// ================= Explosion
			{ "RadialImpulseComponent", "radius",		"Bodies within this many pixels get the full push." },
			{ "RadialImpulseComponent", "falloff",		"Pixels past the radius where the push fades to nothing." },
			{ "RadialImpulseComponent", "impulse",		"Push per pixel of the side facing the blast (AddImpulse's units). Negative: pulls in (implosion)." },
			{ "RadialImpulseComponent", "fireOnStart",	"Explodes once when the game starts." },
			{ "RadialImpulseComponent", "onFire",		"Functions called when it explodes." },
			{ "RadialImpulseComponent", "useDebug",		"Draws the radius (red, cyan for a pull) and the falloff (yellow), in the editor too." },

			// ================= Soft body (made when the game starts; the actor follows it: no PhysicsComponent on it)
			{ "SoftBodyComponent", "mode",				"Blob: balls on an outline around a center, with a pressure that keeps the volume (slime, jelly ball). Grid: a lattice that bends everywhere (jelly block, soft bridge)." },
			{ "SoftBodyComponent", "useSpriteShape",	"Takes the shape and size of the SpriteComponent (circle, rectangle or polygon; a grid fills its rectangle). Off, or without sprite: set them below." },
			{ "SoftBodyComponent", "outline",			"The shape of the blob: a circle, a box, or a Shape of Content/Shapes." },
			{ "SoftBodyComponent", "radius",			"Radius of the blob in pixels (the drawn outline)." },
			{ "SoftBodyComponent", "size",				"Width and height in pixels (the drawn outline)." },
			{ "SoftBodyComponent", "polygon",			"The Shape the blob takes (Content/Shapes, edited in the Shape Editor)." },
			{ "SoftBodyComponent", "points",			"Balls on the outline: more is rounder and heavier to simulate (16 to 40 is fine)." },
			{ "SoftBodyComponent", "columns",			"Balls across the grid." },
			{ "SoftBodyComponent", "rows",				"Balls down the grid." },
			{ "SoftBodyComponent", "particleRadius",	"Radius of the balls in pixels: they collide, the drawn outline goes around them. Smaller than the gaps between balls lets thin things through." },
			{ "SoftBodyComponent", "stiffness",			"How firm the springs are: oscillations per second (2 jelly, 8 rubber, 20 nearly hard)." },
			{ "SoftBodyComponent", "damping",			"How fast the wobble stops: 0 wobbles long, 1 no wobble." },
			{ "SoftBodyComponent", "pressure",			"How hard the blob keeps its area when squashed (0: it can flatten like a sack)." },
			{ "SoftBodyComponent", "density",			"Like PhysicsComponent's: the soft body weighs as much as a full body of this shape." },
			{ "SoftBodyComponent", "friction",			"How much it grips what it touches (0 slides)." },
			{ "SoftBodyComponent", "restitution",		"How much it bounces (0 none, 1 all)." },
			{ "SoftBodyComponent", "gravityScale",		"Gravity multiplier (0 floats, negative goes up)." },
			{ "SoftBodyComponent", "useSpriteTexture",	"Draws the SpriteComponent's texture bent with the body; the sprite itself is hidden in the game." },
			{ "SoftBodyComponent", "texture",			"Texture bent with the body (Content/Textures). None: fillColor." },
			{ "SoftBodyComponent", "fillColor",			"Color of the body without texture." },
			{ "SoftBodyComponent", "outlineColor",		"Color of the outline." },
			{ "SoftBodyComponent", "outlineThickness",	"Width of the outline in pixels (0: none)." },
			{ "SoftBodyComponent", "moveSpeed",			"Speed in px/s that Move(1) aims for (Move(-1) to the left)." },
			{ "SoftBodyComponent", "moveAcceleration",	"How fast Move reaches its speed (px/s²)." },
			{ "SoftBodyComponent", "airControl",		"Share of the acceleration Move has in the air (0 none, 1 as on the ground)." },
			{ "SoftBodyComponent", "jumpSpeed",			"Speed in px/s Jump gives upward (only on the ground)." },
			{ "SoftBodyComponent", "onHit",				"Functions called when it hits something hard enough (the world's hit threshold)." },
			{ "SoftBodyComponent", "onLand",			"Functions called when it touches the ground after being in the air." },
			{ "SoftBodyComponent", "useDebug",			"Draws the balls (green, the center yellow) and the springs (grey), in the editor too." },
		};
		return TOOLTIPS;
	}
}
