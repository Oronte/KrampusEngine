#include "EngineClassHelpers.h"

using namespace Krampus;
using namespace Krampus::EngineClassHelpers;

namespace Krampus::EngineClassHelpers
{
	void RegisterComponentClasses()
	{
	// ================= Actor components =================
	{
		ClassInfo& _info = Describe("SpriteComponent", "Component");
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<SpriteComponent>(RectangleShapeData()); };
		AddShapeProperties<SpriteComponent>(_info);
	}

	{
		ClassInfo& _info = Describe("PhysicsComponent", "Component");
		_info.componentFactory = [](Actor* _owner) -> Component*
		{
			// The body takes the shape of the sprite (and keeps it) when there is one.
			if (_owner->GetComponent<SpriteComponent>())
				return _owner->AddComponent<PhysicsComponent>();
			return _owner->AddComponent<PhysicsComponent>(FVector2(100.f, 100.f));
		};

		// The shape of the body first: changing it computes the mass again from the shape (the mass properties below come after).
		// matchSprite before the shape: while it is on, the saved shape is the sprite's and is not set again (it would turn it off).
		_info.AddAccessor<PhysicsComponent, bool>("matchSprite",	// the shape is always the sprite's (scale included); off: a custom shape
			[](PhysicsComponent& _c) { return _c.IsMatchingSprite(); },
			[](PhysicsComponent& _c, const bool& _v) { if (_v != _c.IsMatchingSprite()) _c.SetMatchSprite(_v); }).Tooltip("The body always takes the shape of the actor's sprite (scale included). Off: a custom shape below.");
		const auto _customShape = [](PhysicsComponent& _c) { return !_c.IsMatchingSprite() || !_c.GetOwner()->GetComponent<SpriteComponent>(); };
		using BodyShape = PhysicsComponent::BodyShape;
		const auto _is = [_customShape](BodyShape _a, BodyShape _b = BodyShape::Chain, bool _two = false)
		{
			return [=](PhysicsComponent& _c) { return _customShape(_c) && (_c.GetBodyShape() == _a || (_two && _c.GetBodyShape() == _b)); };
		};
		_info.AddAccessor<PhysicsComponent, int>("shape",	// PhysicsComponent::BodyShape (0 box, 1 circle, 2 polygon: as the sprite's)
			[](PhysicsComponent& _c) { return static_cast<int>(_c.GetBodyShape()); },
			[](PhysicsComponent& _c, const int& _v) { if (!_c.IsMatchingSprite()) _c.SetBodyShape(static_cast<BodyShape>(std::clamp(_v, 0, 5))); }, 0.f, 5.f).Tooltip("Shape of the body: box, circle, polygon of Content/Shapes (concave ones are cut in pieces), capsule, segment (a line), or chain (the outline of a shape, for terrain).").Type(PropertyType::Enum, { "Rectangle", "Circle", "Polygon", "Capsule", "Segment", "Chain" }).VisibleIf<PhysicsComponent>(_customShape);
		_info.AddAccessor<PhysicsComponent, std::string>("polygon",	// the polygon, or the outline of a chain
			[](PhysicsComponent& _c) { return _c.GetPolygonName(); },
			[](PhysicsComponent& _c, const std::string& _v)
			{
				if (_c.IsMatchingSprite() || _v == _c.GetPolygonName()) return;
				if (_c.GetBodyShape() == BodyShape::Polygon) _c.SetShapePolygon(_v);
				else if (_c.GetBodyShape() == BodyShape::Chain) _c.SetShapeChain(_v);
			}).Tooltip("The shape of Content/Shapes: the polygon of the body, or the outline of the chain.").Type(PropertyType::Shape).VisibleIf<PhysicsComponent>(_is(BodyShape::Polygon, BodyShape::Chain, true));
		_info.AddAccessor<PhysicsComponent, FVector2>("size",	// without the scale of the actor (box and capsule)
			[](PhysicsComponent& _c) { return _c.GetBoxSize(); },
			[](PhysicsComponent& _c, const FVector2& _v)
			{
				if (_c.IsMatchingSprite() || _v == _c.GetBoxSize()) return;
				const FVector2 _size(std::max(1.f, _v.x), std::max(1.f, _v.y));
				if (_c.GetBodyShape() == BodyShape::Box) _c.SetShapeBox(_size);
				else if (_c.GetBodyShape() == BodyShape::Capsule) _c.SetShapeCapsule(_size);
			}).Tooltip("Size of the box, or of the box the capsule fills (its round ends on the short sides), in pixels before the scale of the actor.").VisibleIf<PhysicsComponent>(_is(BodyShape::Box, BodyShape::Capsule, true));
		_info.AddAccessor<PhysicsComponent, float>("radius",	// without the scale of the actor
			[](PhysicsComponent& _c) { return static_cast<float>(_c.GetCircleRadius()); },
			[](PhysicsComponent& _c, const float& _v) { if (!_c.IsMatchingSprite() && _c.GetBodyShape() == BodyShape::Circle && _v != static_cast<float>(_c.GetCircleRadius())) _c.SetShapeCircle(std::max(1.f, _v)); }).Tooltip("Radius of the circle in pixels, before the scale of the actor.").VisibleIf<PhysicsComponent>(_is(BodyShape::Circle));
		_info.AddAccessor<PhysicsComponent, float>("length",
			[](PhysicsComponent& _c) { return static_cast<float>(_c.GetSegmentLength()); },
			[](PhysicsComponent& _c, const float& _v) { if (!_c.IsMatchingSprite() && _c.GetBodyShape() == BodyShape::Segment && _v != static_cast<float>(_c.GetSegmentLength())) _c.SetShapeSegment(std::max(1.f, _v)); }).Tooltip("Length of the segment in pixels, along the x axis of the actor. A segment has no mass: for static bodies.").VisibleIf<PhysicsComponent>(_is(BodyShape::Segment));
		_info.AddAccessor<PhysicsComponent, float>("cornerRadius",
			[](PhysicsComponent& _c) { return static_cast<float>(_c.GetCornerRadius()); },
			[](PhysicsComponent& _c, const float& _v) { _c.SetCornerRadius(_v); }).Tooltip("Rounds the corners of the box (pixels). The box keeps its size; round corners slide over bumps.").VisibleIf<PhysicsComponent>([](PhysicsComponent& _c) { return _c.GetBodyShape() == BodyShape::Box; });
		_info.AddAccessor<PhysicsComponent, bool>("chainLoop",
			[](PhysicsComponent& _c) { return _c.IsChainLoop(); },
			[](PhysicsComponent& _c, const bool& _v) { _c.SetChainLoop(_v); }).Tooltip("On: the outline is closed and collides on its outside. Off: an open line (the last side is left out).").VisibleIf<PhysicsComponent>(_is(BodyShape::Chain));
		_info.AddAccessor<PhysicsComponent, bool>("chainFlip",
			[](PhysicsComponent& _c) { return _c.IsChainFlipped(); },
			[](PhysicsComponent& _c, const bool& _v) { _c.SetChainFlip(_v); }).Tooltip("Turns around the side the chain collides on (the ticks of the debug outline show it).").VisibleIf<PhysicsComponent>(_is(BodyShape::Chain));
		_info.AddAccessor<PhysicsComponent, FVector2>("shapeOffset",
			[](PhysicsComponent& _c) { return _c.GetShapeOffset(); },
			[](PhysicsComponent& _c, const FVector2& _v) { _c.SetShapeOffset(_v); }).Tooltip("Moves the shape away from the actor's position (pixels, before the scale of the actor).");
		_info.AddAccessor<PhysicsComponent, float>("shapeAngle",
			[](PhysicsComponent& _c) { return static_cast<float>(_c.GetShapeAngle()); },
			[](PhysicsComponent& _c, const float& _v) { _c.SetShapeAngle(_v); }).Tooltip("Turns the shape on the body (degrees).");

		// Surface: the density before the mass below (it computes the mass again).
		_info.AddAccessor<PhysicsComponent, float>("density",
			[](PhysicsComponent& _c) { return static_cast<float>(_c.GetDensity()); },
			[](PhysicsComponent& _c, const float& _v) { _c.SetDensity(_v); }).Tooltip("Kilograms per square meter (1 m = 100 px): the mass is computed again from it and the shape.");
		_info.AddAccessor<PhysicsComponent, float>("friction",
			[](PhysicsComponent& _c) { return static_cast<float>(_c.GetFriction()); },
			[](PhysicsComponent& _c, const float& _v) { _c.SetFriction(_v); }).Tooltip("0: ice, about 0.6: most things, 1 and more: rubber. Two bodies touching use the mean of theirs.");
		_info.AddAccessor<PhysicsComponent, float>("restitution",
			[](PhysicsComponent& _c) { return static_cast<float>(_c.GetRestitution()); },
			[](PhysicsComponent& _c, const float& _v) { _c.SetRestitution(_v); }).Tooltip("Bounciness: 0 does not bounce, 1 bounces back as high. Two bodies touching use the larger one.");
		_info.AddAccessor<PhysicsComponent, float>("rollingResistance",
			[](PhysicsComponent& _c) { return static_cast<float>(_c.GetRollingResistance()); },
			[](PhysicsComponent& _c, const float& _v) { _c.SetRollingResistance(_v); }).Tooltip("Slows a rolling circle or capsule down (0: rolls for ever, about 0.1: grass).");
		_info.AddAccessor<PhysicsComponent, float>("tangentSpeed",
			[](PhysicsComponent& _c) { return static_cast<float>(_c.GetTangentSpeed()); },
			[](PhysicsComponent& _c, const float& _v) { _c.SetTangentSpeed(_v); }).Tooltip("Speed of the surface along itself (pixels per second, positive: the top goes right): what stands on it is carried, like a conveyor belt.");
		_info.AddAccessor<PhysicsComponent, bool>("oneWay",
			[](PhysicsComponent& _c) { return _c.IsOneWay(); },
			[](PhysicsComponent& _c, const bool& _v) { _c.SetOneWay(_v); }).Tooltip("One-way platform: bodies collide only with its top (turned with the actor), coming from above. Down + jump drops a PlayerMovementComponent through it.");
		_info.AddAccessor<PhysicsComponent, int>("bodyType",	// 0 static, 1 kinematic, 2 dynamic
			[](PhysicsComponent& _c) { return _c.GetBodyType(); },
			[](PhysicsComponent& _c, const int& _v) { _c.SetBodyType(std::clamp(_v, 0, 2)); }, 0.f, 2.f).Tooltip("Static: never moves (walls). Kinematic: moved by code, pushes others, not pushed. Dynamic: gravity, forces and collisions.").Type(PropertyType::Enum, { "Static", "Kinematic", "Dynamic" });
		_info.AddAccessor<PhysicsComponent, float>("linearDamping",
			[](PhysicsComponent& _c) { return static_cast<float>(_c.GetLinearDamping()); },
			[](PhysicsComponent& _c, const float& _v) { _c.SetLinearDamping(_v); }).Tooltip("Slows the movement down over time, like air resistance (0: none).");
		_info.AddAccessor<PhysicsComponent, float>("angularDamping",
			[](PhysicsComponent& _c) { return static_cast<float>(_c.GetAngularDamping()); },
			[](PhysicsComponent& _c, const float& _v) { _c.SetAngularDamping(_v); }).Tooltip("Slows the rotation down over time (0: none).");
		_info.AddAccessor<PhysicsComponent, float>("gravityScale",
			[](PhysicsComponent& _c) { return static_cast<float>(_c.GetGravityScale()); },
			[](PhysicsComponent& _c, const float& _v) { _c.SetGravityScale(_v); }).Tooltip("Times the gravity of Settings > Physics (0: floats, -1: falls up).");
		_info.AddAccessor<PhysicsComponent, FVector2>("linearVelocity",
			[](PhysicsComponent& _c) { return _c.GetLinearVelocity(); },
			[](PhysicsComponent& _c, const FVector2& _v) { _c.SetLinearVelocity(_v); }).Tooltip("Speed in meters per second (1 m = 100 px), at the start or now.");
		_info.AddAccessor<PhysicsComponent, float>("angularVelocity",
			[](PhysicsComponent& _c) { return static_cast<float>(_c.GetAngularVelocity()); },
			[](PhysicsComponent& _c, const float& _v) { _c.SetAngularVelocity(_v); }).Tooltip("Rotation speed in radians per second.");

		// Mass data: each value is changed alone, the two others are kept (SetMassData takes the three together).
		_info.AddAccessor<PhysicsComponent, float>("mass",
			[](PhysicsComponent& _c) { Float _m, _i; FVector2 _center; _c.GetMassData(_m, _i, _center); return static_cast<float>(_m); },
			[](PhysicsComponent& _c, const float& _v) { Float _m, _i; FVector2 _center; _c.GetMassData(_m, _i, _center); _c.SetMassData(Float(std::max(0.f, _v)), _i, _center); }).Tooltip("Mass in kg (computed from the shape; changing the shape computes it again).");
		_info.AddAccessor<PhysicsComponent, float>("rotationalInertia",
			[](PhysicsComponent& _c) { Float _m, _i; FVector2 _center; _c.GetMassData(_m, _i, _center); return static_cast<float>(_i); },
			[](PhysicsComponent& _c, const float& _v) { Float _m, _i; FVector2 _center; _c.GetMassData(_m, _i, _center); _c.SetMassData(_m, Float(std::max(0.f, _v)), _center); }).Tooltip("How hard it is to make the body turn.");
		_info.AddAccessor<PhysicsComponent, FVector2>("centerOfMass",
			[](PhysicsComponent& _c) { Float _m, _i; FVector2 _center; _c.GetMassData(_m, _i, _center); return _center; },
			[](PhysicsComponent& _c, const FVector2& _v) { Float _m, _i; FVector2 _center; _c.GetMassData(_m, _i, _center); _c.SetMassData(_m, _i, _v); }).Tooltip("Where the body is balanced, in meters from the actor's position.");

		_info.AddAccessor<PhysicsComponent, bool>("fixedRotation",
			[](PhysicsComponent& _c) { return _c.IsFixedRotation(); },
			[](PhysicsComponent& _c, const bool& _v) { _c.SetFixedRotation(_v); }).Tooltip("The body never turns (characters).");
		_info.AddAccessor<PhysicsComponent, bool>("sleepingAllowed",
			[](PhysicsComponent& _c) { return _c.IsSleepingAllowed(); },
			[](PhysicsComponent& _c, const bool& _v) { _c.EnableSleeping(_v); }).Tooltip("A body at rest sleeps (no simulation) until something touches it. Saves time.");
		_info.AddAccessor<PhysicsComponent, float>("sleepThreshold",
			[](PhysicsComponent& _c) { return static_cast<float>(_c.GetSleepThreshold()); },
			[](PhysicsComponent& _c, const float& _v) { _c.SetSleepThreshold(_v); }).Tooltip("Speed (m/s) under which the body may fall asleep.");
		_info.AddAccessor<PhysicsComponent, bool>("awake",
			[](PhysicsComponent& _c) { return _c.IsAwake(); },
			[](PhysicsComponent& _c, const bool& _v) { _c.SetAwake(_v); }).Tooltip("Whether the body is simulated now (a sleeping body wakes up on contact).");
		_info.AddAccessor<PhysicsComponent, bool>("enabled",	// a disabled body is out of the simulation
			[](PhysicsComponent& _c) { return _c.IsEnabled(); },
			[](PhysicsComponent& _c, const bool& _v) { if (_v) _c.Enable(); else _c.Disable(); }).Tooltip("Off: the body is out of the simulation (no collision, no movement).");
		_info.AddAccessor<PhysicsComponent, bool>("contactEvents",
			[](PhysicsComponent& _c) { return _c.AreContactEventsEnabled(); },
			[](PhysicsComponent& _c, const bool& _v) { _c.EnableContactEvents(_v); }).Tooltip("Reports contacts (onCollisionBegin / onCollisionEnd).");
		_info.AddAccessor<PhysicsComponent, bool>("bullet",
			[](PhysicsComponent& _c) { return _c.IsBullet(); },
			[](PhysicsComponent& _c, const bool& _v) { _c.SetBullet(_v); }).Tooltip("Continuous collision against other moving bodies: a fast body cannot go through them. Costs more.");
		_info.AddAccessor<PhysicsComponent, bool>("trigger",	// a trigger does not collide: it tells what enters and leaves it
			[](PhysicsComponent& _c) { return _c.IsTrigger(); },
			[](PhysicsComponent& _c, const bool& _v) { _c.SetTrigger(_v); }).Tooltip("Does not collide: only tells what enters and leaves it (onTriggerBegin / onTriggerEnd).");
		_info.AddAccessor<PhysicsComponent, bool>("hitEvents",	// onHit when a body hits this one fast enough
			[](PhysicsComponent& _c) { return _c.AreHitEventsEnabled(); },
			[](PhysicsComponent& _c, const bool& _v) { _c.SetHitEventsEnabled(_v); }).Tooltip("Reports hard hits (onHit) faster than the hit threshold of Settings > Physics.");
		_info.AddProperty<PhysicsComponent, EventList>("onCollisionBegin", &PhysicsComponent::onCollisionBeginCalls).Tooltip("Functions called when another body starts touching this one.");
		_info.AddProperty<PhysicsComponent, EventList>("onCollisionEnd", &PhysicsComponent::onCollisionEndCalls).Tooltip("Functions called when another body stops touching this one.");
		_info.AddProperty<PhysicsComponent, EventList>("onHit", &PhysicsComponent::onHitCalls).Tooltip("Functions called when a body hits this one hard (hitEvents on).");
		_info.AddProperty<PhysicsComponent, EventList>("onTriggerBegin", &PhysicsComponent::onTriggerBeginCalls).Tooltip("Functions called when a body enters this trigger, or this body enters a trigger.");
		_info.AddProperty<PhysicsComponent, EventList>("onTriggerEnd", &PhysicsComponent::onTriggerEndCalls).Tooltip("Functions called when a body leaves this trigger, or this body leaves a trigger.");

		// Collision filter (SetFilter takes the three together).
		_info.AddAccessor<PhysicsComponent, int>("filterCategory",
			[](PhysicsComponent& _c) { CollisionChannel _cat, _mask; int32_t _group; _c.GetFilter(_cat, _mask, _group); return ChannelToInt(_cat); },
			[](PhysicsComponent& _c, const int& _v) { CollisionChannel _cat, _mask; int32_t _group; _c.GetFilter(_cat, _mask, _group); _c.SetFilter(IntToChannel(_v), _mask, _group); }).Tooltip("What this body is (collision channels). Others collide with it if their mask has one of these.").Type(PropertyType::Flags, ChannelNames());
		_info.AddAccessor<PhysicsComponent, int>("filterMask",
			[](PhysicsComponent& _c) { CollisionChannel _cat, _mask; int32_t _group; _c.GetFilter(_cat, _mask, _group); return ChannelToInt(_mask); },
			[](PhysicsComponent& _c, const int& _v) { CollisionChannel _cat, _mask; int32_t _group; _c.GetFilter(_cat, _mask, _group); _c.SetFilter(_cat, IntToChannel(_v), _group); }).Tooltip("The channels this body collides with.").Type(PropertyType::Flags, ChannelNames());
		_info.AddAccessor<PhysicsComponent, int>("filterGroup",	// bodies of the same negative group never collide, of the same positive group always do
			[](PhysicsComponent& _c) { CollisionChannel _cat, _mask; int32_t _group; _c.GetFilter(_cat, _mask, _group); return static_cast<int>(_group); },
			[](PhysicsComponent& _c, const int& _v) { CollisionChannel _cat, _mask; int32_t _group; _c.GetFilter(_cat, _mask, _group); _c.SetFilter(_cat, _mask, static_cast<int32_t>(_v)); }).Tooltip("Bodies of the same negative group never collide, of the same positive group always collide. 0: use the channels.");
		_info.AddReference<PhysicsComponent, Actor>("ignoredActor",
			[](PhysicsComponent& _c) { return _c.GetIgnoredActor(); },
			[](PhysicsComponent& _c, Actor* _actor) { _c.SetIgnoredActor(_actor); }).Tooltip("This body never collides with the body of that actor (both still collide with the rest).");
		AddDebugProperty<PhysicsComponent>(_info).Tooltip("Draws a debug outline of this component in the Viewport (Debug builds only, in the editor too).");	// cyan outline of the box2d shape
	}



	{
		ClassInfo& _info = Describe("CameraComponent", "Component");
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<CameraComponent>(); };
		_info.AddProperty<CameraComponent, Bool>("attachedToOwner", &CameraComponent::attachedToOwner).Tooltip("The view follows the actor (off: the view stays where it is).");
		_info.AddProperty<CameraComponent, Bool>("freezePostition", &CameraComponent::freezePostition).Tooltip("The view does not follow the actor's position.");
		_info.AddProperty<CameraComponent, Bool>("freezeRotation", &CameraComponent::freezeRotation).Tooltip("The view does not turn with the actor.");
		_info.AddAccessor<CameraComponent, FVector2>("size",
			[](CameraComponent& _c) { return FVector2(_c.GetView()->getSize().x, _c.GetView()->getSize().y); },
			[](CameraComponent& _c, const FVector2& _v) { _c.SetSize(_v); }).Tooltip("Size of the area shown, in pixels of the world (smaller: zoomed in).");
		AddDebugProperty<CameraComponent>(_info).Tooltip("Draws a debug outline of this component in the Viewport (Debug builds only, in the editor too).");	// yellow outline of the area it shows
	}

	{
		ClassInfo& _info = Describe("LabelComponent", "Component");
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<LabelComponent>(TextData()); };
		AddLabelProperties<LabelComponent>(_info);
	}

	// ---- Shaders
	AddMaterialProperties<SpriteComponent>(Describe("SpriteComponent", "Component"));
	AddMaterialProperties<ParticleComponent>(Describe("ParticleComponent", "Component"));
	AddMaterialProperties<ImageWidgetComponent>(Describe("ImageWidgetComponent", "WidgetComponent"));
	{
		ClassInfo& _info = Describe("PostProcessComponent", "Component");	// a full-screen effect on the world
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<PostProcessComponent>(); };
		_info.AddProperty<PostProcessComponent, int>("priority", &PostProcessComponent::priority, -100.f, 100.f).Tooltip("Order of the full-screen effects: lower first.");
		_info.AddProperty<PostProcessComponent, bool>("applyInEditor", &PostProcessComponent::applyInEditor).Tooltip("Also shows the effect in the Viewport while editing.");
		AddMaterialProperties<PostProcessComponent>(_info);
	}
	Describe("PostProcessVolume", "Actor").factory = [](Level* _level) -> Actor*
	{
		EmptyActor* _actor = _level->SpawnActor<EmptyActor>();
		_actor->SetName("PostProcessVolume");
		_actor->AddComponent<PostProcessComponent>()->material.shader = "_internal/Post/Vignette";
		_actor->AddComponent<BillboardComponent>(BillboardIcon::Effect);
		return _actor;
	};

	// ---- 2D lights
	{
		ClassInfo& _info = Describe("PointLightComponent", "Component");	// a round light around the actor
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<PointLightComponent>(); };
		_info.AddProperty<PointLightComponent, Color>("color", &PointLightComponent::color).Tooltip("Color of the light.");
		_info.AddProperty<PointLightComponent, float>("intensity", &PointLightComponent::intensity, 0.f, 4.f).Tooltip("Strength of the light (2: twice as bright, the color saturates).");
		_info.AddProperty<PointLightComponent, float>("radius", &PointLightComponent::radius, 1.f, 4000.f).Tooltip("Reach of the light in pixels: it fades with the distance and stops there.");
		_info.AddProperty<PointLightComponent, bool>("castShadows", &PointLightComponent::castShadows).Tooltip("ShadowCasterComponents stop the light and cast a shadow behind them.");
	}
	{
		ClassInfo& _info = Describe("GlobalLightComponent", "Component");	// the light everywhere (ambient)
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<GlobalLightComponent>(); };
		_info.AddProperty<GlobalLightComponent, Color>("color", &GlobalLightComponent::color).Tooltip("Color of the ambient light: what no light reaches takes this color (black without it).");
		_info.AddProperty<GlobalLightComponent, float>("intensity", &GlobalLightComponent::intensity, 0.f, 4.f).Tooltip("Strength of the ambient light.");
	}
	{
		ClassInfo& _info = Describe("SpotLightComponent", "Component");	// a cone of light, along the rotation of the actor
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<SpotLightComponent>(); };
		_info.AddProperty<SpotLightComponent, Color>("color", &SpotLightComponent::color).Tooltip("Color of the light.");
		_info.AddProperty<SpotLightComponent, float>("intensity", &SpotLightComponent::intensity, 0.f, 4.f).Tooltip("Strength of the light (2: twice as bright, the color saturates).");
		_info.AddProperty<SpotLightComponent, float>("radius", &SpotLightComponent::radius, 1.f, 4000.f).Tooltip("Reach of the light in pixels: it fades with the distance and stops there.");
		_info.AddProperty<SpotLightComponent, float>("angle", &SpotLightComponent::angle, 1.f, 360.f).Tooltip("Total opening of the cone in degrees (60 = 30 on each side of the actor's rotation).");
		_info.AddProperty<SpotLightComponent, float>("softness", &SpotLightComponent::softness, 0.f, 1.f).Tooltip("Softness of the cone's edges: 0 sharp, 1 fades from the middle.");
		_info.AddProperty<SpotLightComponent, bool>("castShadows", &SpotLightComponent::castShadows).Tooltip("ShadowCasterComponents stop the light and cast a shadow behind them.");
		AddDebugProperty<SpotLightComponent>(_info).Tooltip("Draws a debug outline of this component in the Viewport (Debug builds only, in the editor too).");	// the outline of the cone
	}
	{
		ClassInfo& _info = Describe("GameplayTagComponent", "Component");	// the gameplay tags of the actor
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<GameplayTagComponent>(); };
		_info.AddAccessor<GameplayTagComponent, GameplayTagContainer>("tags",
			[](GameplayTagComponent& _c) { return _c.GetTags(); },
			[](GameplayTagComponent& _c, const GameplayTagContainer& _v) { _c.SetTags(_v); }).Tooltip("The gameplay tags the actor starts with (Tools > Gameplay Tags). Tags are counted: added twice, removed twice.");
		_info.AddProperty<GameplayTagComponent, EventList>("onTagAdded", &GameplayTagComponent::onTagAddedCalls).Tooltip("Functions called when a tag appears.");
		_info.AddProperty<GameplayTagComponent, EventList>("onTagRemoved", &GameplayTagComponent::onTagRemovedCalls).Tooltip("Functions called when a tag disappears.");
		_info.AddFunction<GameplayTagComponent, GameplayTag>("AddTag", [](GameplayTagComponent& _c, const GameplayTag& _tag) { _c.AddTag(_tag); });
		_info.SetLastFunctionArgumentType(PropertyType::GameplayTag);
		_info.AddFunction<GameplayTagComponent, GameplayTag>("RemoveTag", [](GameplayTagComponent& _c, const GameplayTag& _tag) { _c.RemoveTag(_tag); });
		_info.SetLastFunctionArgumentType(PropertyType::GameplayTag);
		_info.AddFunction<GameplayTagComponent>("ClearTags", [](GameplayTagComponent& _c) { _c.ClearTags(); });
	}
	Describe("ShadowCasterComponent", "Component").componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<ShadowCasterComponent>(); };
	Describe("Light", "Actor").factory = [](Level* _level) -> Actor*
	{
		EmptyActor* _actor = _level->SpawnActor<EmptyActor>();
		_actor->SetName("Light");
		_actor->AddComponent<PointLightComponent>();
		_actor->AddComponent<BillboardComponent>(BillboardIcon::Light);
		return _actor;
	};
	Describe("SpotLight", "Actor").factory = [](Level* _level) -> Actor*
	{
		EmptyActor* _actor = _level->SpawnActor<EmptyActor>();
		_actor->SetName("SpotLight");
		_actor->AddComponent<SpotLightComponent>();
		_actor->AddComponent<BillboardComponent>(BillboardIcon::Light);
		return _actor;
	};
	Describe("GlobalLight", "Actor").factory = [](Level* _level) -> Actor*
	{
		EmptyActor* _actor = _level->SpawnActor<EmptyActor>();
		_actor->SetName("GlobalLight");
		_actor->AddComponent<GlobalLightComponent>();
		_actor->AddComponent<BillboardComponent>(BillboardIcon::Light);
		return _actor;
	};

	// ---- Navigation
	{
		ClassInfo& _info = Describe("NavMeshBoundsComponent", "Component");	// where a navigation mesh is built
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<NavMeshBoundsComponent>(); };
		_info.AddProperty<NavMeshBoundsComponent, FVector2>("size", &NavMeshBoundsComponent::size).Tooltip("The area where the navigation mesh is built, in pixels.");
		_info.AddProperty<NavMeshBoundsComponent, float>("cellSize", &NavMeshBoundsComponent::cellSize, 2.f, 128.f).Tooltip("Size of a cell of the mesh in pixels: smaller is more precise and slower to build.");
		_info.AddProperty<NavMeshBoundsComponent, float>("agentRadius", &NavMeshBoundsComponent::agentRadius, 0.f, 512.f).Tooltip("Room kept around obstacles: the radius of the agents that walk on it.");
		_info.AddProperty<NavMeshBoundsComponent, int>("tileSize", &NavMeshBoundsComponent::tileSize, 8.f, 128.f).Tooltip("Cells per tile: a change rebuilds only the tiles it touches.");
		_info.AddProperty<NavMeshBoundsComponent, bool>("erodeEdges", &NavMeshBoundsComponent::erodeEdges).Tooltip("Keeps the agentRadius away from the edges of the area too.");
		_info.AddFunction<NavMeshBoundsComponent>("Rebuild", [](NavMeshBoundsComponent& _c) { _c.Rebuild(); });
	}
	{
		ClassInfo& _info = Describe("NavModifierComponent", "Component");	// blocks the navigation, or makes it cost more or less
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<NavModifierComponent>(); };
		_info.AddProperty<NavModifierComponent, int>("area", &NavModifierComponent::area, 0.f, 1.f).Tooltip("Blocked: agents never go there. Cost: they go there only if it is worth it.").Type(PropertyType::Enum, { "Blocked", "Cost" });
		_info.AddProperty<NavModifierComponent, float>("cost", &NavModifierComponent::cost, 0.05f, 100.f).Tooltip("Cost of walking there (2: twice as long as normal ground, 0.5: preferred).").VisibleIf<NavModifierComponent>([](NavModifierComponent& _c) { return _c.area == static_cast<int>(NavArea::Cost); });
		_info.AddProperty<NavModifierComponent, bool>("useOwnerShape", &NavModifierComponent::useOwnerShape).Tooltip("Uses the shape of the actor's sprite or body (off: the box or circle below).");
		_info.AddProperty<NavModifierComponent, int>("shape", &NavModifierComponent::shape, 0.f, 1.f).Tooltip("Box or circle.").Type(PropertyType::Enum, { "Box", "Circle" }).VisibleIf<NavModifierComponent>([](NavModifierComponent& _c) { return !_c.useOwnerShape; });
		_info.AddProperty<NavModifierComponent, FVector2>("size", &NavModifierComponent::size).Tooltip("Size of the box, in pixels.").VisibleIf<NavModifierComponent>([](NavModifierComponent& _c) { return !_c.useOwnerShape && _c.shape == 0; });
		_info.AddProperty<NavModifierComponent, float>("radius", &NavModifierComponent::radius, 1.f, 5000.f).Tooltip("Radius of the circle, in pixels.").VisibleIf<NavModifierComponent>([](NavModifierComponent& _c) { return !_c.useOwnerShape && _c.shape == 1; });
	}
	{
		ClassInfo& _info = Describe("NavLinkComponent", "Component");	// a jump, a ladder, a teleporter
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<NavLinkComponent>(); };
		_info.AddProperty<NavLinkComponent, FVector2>("startOffset", &NavLinkComponent::startOffset).Tooltip("Start of the link (jump, ladder, teleporter) from the actor's position, in pixels.");
		_info.AddProperty<NavLinkComponent, FVector2>("endOffset", &NavLinkComponent::endOffset).Tooltip("End of the link from the actor's position, in pixels.");
		_info.AddProperty<NavLinkComponent, bool>("bidirectional", &NavLinkComponent::bidirectional).Tooltip("Usable both ways (off: from start to end only).");
		_info.AddProperty<NavLinkComponent, float>("cost", &NavLinkComponent::cost, 0.05f, 100.f).Tooltip("Cost of taking the link, compared to walking the same distance.");
	}
	{
		ClassInfo& _info = Describe("NavAgentComponent", "Component");	// moves its actor along paths
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<NavAgentComponent>(); };
		_info.AddProperty<NavAgentComponent, float>("speed", &NavAgentComponent::speed, 0.f, 5000.f).Tooltip("Top speed, pixels per second.");
		_info.AddProperty<NavAgentComponent, float>("acceleration", &NavAgentComponent::acceleration, 0.f, 50000.f).Tooltip("Pixels per second per second (0: at full speed at once).");
		_info.AddProperty<NavAgentComponent, float>("stoppingDistance", &NavAgentComponent::stoppingDistance, 0.f, 1000.f).Tooltip("Arrived when this close to the goal, in pixels.");
		_info.AddProperty<NavAgentComponent, float>("radius", &NavAgentComponent::radius, 0.f, 512.f).Tooltip("Size of the agent: picks the mesh and the room it takes when avoiding others.");
		_info.AddProperty<NavAgentComponent, bool>("rotateToMovement", &NavAgentComponent::rotateToMovement).Tooltip("Turns the actor toward where it goes.");
		_info.AddProperty<NavAgentComponent, float>("rotationSpeed", &NavAgentComponent::rotationSpeed, 0.f, 5000.f).Tooltip("Turning speed, degrees per second.").VisibleIf<NavAgentComponent>([](NavAgentComponent& _c) { return _c.rotateToMovement; });
		_info.AddProperty<NavAgentComponent, bool>("avoidance", &NavAgentComponent::avoidance).Tooltip("Steers around the other agents.");
		_info.AddProperty<NavAgentComponent, float>("repathInterval", &NavAgentComponent::repathInterval, 0.05f, 10.f).Tooltip("Seconds between two new paths while following a moving actor.");
		_info.AddProperty<NavAgentComponent, int>("linkMode", &NavAgentComponent::linkMode, 0.f, 1.f).Tooltip("How links are taken: moving along them, or teleporting to their end.").Type(PropertyType::Enum, { "Move along", "Teleport" });
		_info.AddProperty<NavAgentComponent, EventList>("onArrived", &NavAgentComponent::onArrivedCalls).Tooltip("Functions called when it reaches its goal.");
		_info.AddProperty<NavAgentComponent, EventList>("onFailed", &NavAgentComponent::onFailedCalls).Tooltip("Functions called when no path exists.");
		_info.AddFunction<NavAgentComponent, FVector2>("MoveTo", [](NavAgentComponent& _c, const FVector2& _goal) { _c.MoveTo(_goal); });
		_info.AddFunction<NavAgentComponent, std::string>("MoveToActor", [](NavAgentComponent& _c, const std::string& _name)
		{
			for (const std::unique_ptr<Actor>& _actor : _c.GetLevel()->GetActorManager().GetActors())
				if (_actor->GetName() == _name && !_actor->IsPendingDestroy()) { _c.MoveToActor(_actor.get()); return; }
			LOG_WARNING("NavAgentComponent: MoveToActor: no actor named \"" + _name + "\"");
		});
		_info.AddFunction<NavAgentComponent, float>("Wander", [](NavAgentComponent& _c, const float& _radius) { _c.Wander(_radius); });
		_info.AddFunction<NavAgentComponent>("Stop", [](NavAgentComponent& _c) { _c.Stop(); });
	}
	{
		ClassInfo& _info = Describe("NavTestComponent", "Component");	// shows a path in the editor
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<NavTestComponent>(); };
		_info.AddProperty<NavTestComponent, FVector2>("goalOffset", &NavTestComponent::goalOffset).Tooltip("The goal of the test path, from the actor's position.");
		_info.AddProperty<NavTestComponent, float>("agentRadius", &NavTestComponent::agentRadius, 0.f, 512.f).Tooltip("Radius of the agent the path is made for.");
		_info.AddAccessor<NavTestComponent, float>("pathLength", [](NavTestComponent& _c) { return _c.Compute().length; }, [](NavTestComponent&, const float&) {}, 0.f, 0.f, true).Tooltip("Length of the path found, in pixels (read only).");
		_info.AddAccessor<NavTestComponent, bool>("reachable", [](NavTestComponent& _c) { const NavPath _p = _c.Compute(); return _p.found && !_p.partial; }, [](NavTestComponent&, const bool&) {}, 0.f, 0.f, true).Tooltip("Whether the goal can be reached (read only).");
	}
	// Ready-made actors for the Add Actor list (saved as EmptyActors with these components).
	Describe("NavMeshBoundsVolume", "Actor").factory = [](Level* _level) -> Actor*
	{
		EmptyActor* _actor = _level->SpawnActor<EmptyActor>();
		_actor->SetName("NavMeshBoundsVolume");
		_actor->AddComponent<NavMeshBoundsComponent>();
		_actor->AddComponent<BillboardComponent>(BillboardIcon::Logic);
		return _actor;
	};
	Describe("NavigationTestActor", "Actor").factory = [](Level* _level) -> Actor*
	{
		EmptyActor* _actor = _level->SpawnActor<EmptyActor>();
		_actor->SetName("NavigationTestActor");
		_actor->AddComponent<NavTestComponent>();
		_actor->AddComponent<BillboardComponent>(BillboardIcon::Spawn);
		return _actor;
	};

	{
		ClassInfo& _info = Describe("BillboardComponent", "Component");	// an icon to click in the editor, never shown in the game
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<BillboardComponent>(); };
		_info.AddProperty<BillboardComponent, int>("icon", &BillboardComponent::icon, 0.f, 7.f).Tooltip("The icon shown in the Viewport to click the actor. Never shown in the game.").Type(PropertyType::Enum, { "Actor", "Camera", "Sound", "Light", "Effect", "Spawn", "Logic", "Star" }).VisibleIf<BillboardComponent>([](BillboardComponent& _c) { return _c.texture.empty(); });
		_info.AddProperty<BillboardComponent, std::string>("texture", &BillboardComponent::texture).Tooltip("A picture to show instead of the icon (Content/Textures).").Type(PropertyType::Texture, { "(icon)" });
		_info.AddProperty<BillboardComponent, float>("size", &BillboardComponent::size, 8.f, 256.f).Tooltip("Size of the icon on the screen, in pixels (it does not zoom).");	// pixels on the screen
		_info.AddProperty<BillboardComponent, Color>("tint", &BillboardComponent::tint).Tooltip("Color of the icon.");
	}
	}
}
