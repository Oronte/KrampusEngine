#include "EngineClassHelpers.h"

// How the Inspector groups the properties of the engine's big classes, their units and the icons of their groups.
// Read by the Inspector and the Settings window only: nothing here changes a value nor what a scene saves.
// Only classes with many properties get categories (a class of 5 values reads fine as one list).
// Units are only shown: they say what the value already is (read from the property's tooltip), nothing is converted.
using namespace Krampus;

namespace
{
	PropertyInfo* Own(ClassInfo& _class, const char* _name)
	{
		PropertyInfo* _property = _class.FindOwnProperty(_name);
		assert(_property && "RegisterCategories: no property of that name in that class (renamed?)");
		return _property;
	}

	/// <summary>Puts the properties _names of _class in _category; _icon (EditorIcons name) on the first one: the icon of the group.</summary>
	void Group(ClassInfo& _class, const char* _category, std::initializer_list<const char*> _names, const char* _icon = nullptr)
	{
		bool _first = true;
		for (const char* _name : _names)
			if (PropertyInfo* _property = Own(_class, _name))
			{
				_property->category = _category;
				if (_first && _icon) _property->icon = _icon;
				_first = false;
			}
	}

	void Unit(ClassInfo& _class, const char* _unit, std::initializer_list<const char*> _names)
	{
		for (const char* _name : _names)
			if (PropertyInfo* _property = Own(_class, _name)) _property->unit = _unit;
	}

	/// <summary>The properties _names are greyed while the bool property _switch of the same class is off (they keep their value).</summary>
	void EditableWhen(ClassInfo& _class, const char* _switch, std::initializer_list<const char*> _names)
	{
		const PropertyInfo* _on = Own(_class, _switch);
		assert(_on && _on->type == PropertyType::Bool);
		if (!_on || _on->type != PropertyType::Bool) return;
		const auto _get = _on->get;	// a copy: the function does not depend on where the property is stored
		for (const char* _name : _names)
			if (PropertyInfo* _property = Own(_class, _name))
				_property->editable = [_get](IGameObject* _object) { const PropertyValue _value = _get(_object); return std::get<bool>(_value); };
	}

	ClassInfo& Class(const char* _name)
	{
		ClassInfo* _class = ClassRegistry::Find(_name);
		assert(_class && "RegisterCategories: unknown class");
		return *_class;
	}

	constexpr const char* PX	= "px";
	constexpr const char* PXS	= "px/s";
	constexpr const char* PXS2	= "px/s\xC2\xB2";
	constexpr const char* DEG	= "deg";
	constexpr const char* DEGS	= "deg/s";
	constexpr const char* SEC	= "s";
	constexpr const char* HZ	= "Hz";
	constexpr const char* PER_S	= "/s";

	// SpriteComponent and ImageWidgetComponent: the same helper declares their shape, texture and material.
	void ShapeObjectGroups(ClassInfo& _c)
	{
		Group(_c, "Shape", { "shape", "polygon", "size", "radius", "pointCount", "pivot" }, "Measure");
		Group(_c, "Texture", { "texture", "textureRectPosition", "textureRectSize", "isSmooth", "isRepeated" }, "Sprite");
		Group(_c, "Appearance", { "color", "zOrder" });
		Group(_c, "Material", { "shader", "shaderParams", "materialFile" }, "Effect");
		Group(_c, "Debug", { "useDebug" }, "Info");
		Unit(_c, PX, { "size", "radius", "textureRectPosition", "textureRectSize" });
	}

	void LabelGroups(ClassInfo& _c)
	{
		Group(_c, "Text", { "font", "text", "characterSize", "style", "letterSpacing", "lineSpacing", "origin" });
		Group(_c, "Appearance", { "fillColor", "outlineColor", "outlineThickness", "zOrder" }, "Sprite");
		Group(_c, "Debug", { "useDebug" }, "Info");
		Unit(_c, PX, { "characterSize", "outlineThickness", "origin" });
	}
}

namespace
{
	/// <summary>How Add Component shows an engine class: its group, one sentence, an icon, other words a search finds it by.</summary>
	void Present(const char* _class, const char* _category, const char* _description, const char* _icon = "", const char* _keywords = "")
	{
		ClassInfo& _info = Class(_class);
		_info.category = _category;
		_info.description = _description;
		_info.icon = _icon;
		_info.keywords = _keywords;
	}

	void DescribeComponents()
	{
		// Rendering
		Present("SpriteComponent", "Rendering", "A shape or a picture drawn at the actor's place.", "Sprite", "image texture picture renderer mesh");
		Present("LabelComponent", "Rendering", "A text drawn in the world.", "Sprite", "text font string label");
		Present("ParticleComponent", "Rendering", "Throws many small sprites: smoke, sparks, rain, dust.", "Effect", "particles emitter vfx fx niagara");
		Present("AnimationComponent", "Rendering", "Plays the sprite animations made in the Animation Editor.", "Sprite", "animator flipbook frames");
		Present("AnimationComponentSM", "Rendering", "Animations chosen by a state machine (Animation Graph).", "Sprite", "animator state machine graph transitions blend");
		Present("SkeletalComponent", "Rendering", "A 2D skeletal character: bones, slots, skins and sockets of a Skeleton asset.", "Sprite", "skeleton bones rig spine dragonbones skin slot socket cutout");
		Present("SocketAttachmentComponent", "Rendering", "Holds the actor on a socket of a skeletal character (a weapon in a hand).", "Sprite", "socket attach weapon hold hand bone follow");
		Present("PostProcessComponent", "Rendering", "A full-screen shader over the world: vignette, CRT, blur, color grading.", "Effect", "post process volume screen effect bloom");
		Present("StainComponent", "Rendering", "Keeps marks painted on the actor's sprite (blood, paint, scorch).", "Sprite", "decal paint marks splat");
		Present("CameraComponent", "Rendering", "The view the game is seen through.", "Camera", "view viewport zoom follow");
		Present("BillboardComponent", "Rendering", "An icon in the editor's Viewport to click an actor nothing shows. Never drawn in the game.", "Bookmark", "icon gizmo editor sprite");
		// Lighting
		Present("GlobalLightComponent", "Lighting", "The light of the whole scene: its color and how dark it is.", "Light", "ambient sun global illumination darkness");
		Present("PointLightComponent", "Lighting", "A light that shines all around its actor.", "Light", "lamp torch point light");
		Present("SpotLightComponent", "Lighting", "A light shining in a cone.", "Light", "cone flashlight spot");
		Present("ShadowCasterComponent", "Lighting", "The actor's sprite stops point lights and casts a shadow.", "Light", "shadow occluder blocker");
		// Physics
		Present("PhysicsComponent", "Physics", "A Box2D body: it falls, collides and bounces.", "ObjectSnap", "rigidbody rigid body collider collision box2d dynamic static kinematic");
		Present("SoftBodyComponent", "Physics", "A soft body made of small balls and springs: jelly, slime, a ball of rubber.", "ObjectSnap", "jelly blob slime deformable");
		Present("RopeComponent", "Physics", "A rope of linked bodies between this actor and a target.", "Pivot", "chain cable string");
		Present("ForceFieldComponent", "Physics", "Pushes, pulls or slows the bodies in a zone (wind, water, magnet).", "Move", "wind water buoyancy magnet zone volume");
		Present("RadialImpulseComponent", "Physics", "An explosion: pushes the bodies around it away, or pulls them in.", "Effect", "explosion blast bomb implosion");
		Present("GrabComponent", "Physics", "Grabs a body and pulls it toward a point, like a hand or the mouse.", "Select", "drag pick throw mouse joint hand");
		Present("HingeJointComponent", "Physics", "Joins two bodies at a point they turn around (a door, a wheel).", "Pivot", "revolute joint hinge axle");
		Present("SliderJointComponent", "Physics", "Joins two bodies that slide along an axis (a piston, an elevator).", "Pivot", "prismatic joint slider piston");
		Present("SpringJointComponent", "Physics", "Keeps two bodies at a distance, rigid or springy.", "Pivot", "distance joint spring");
		Present("WheelJointComponent", "Physics", "A wheel on a suspension: turns and bounces along an axis.", "Pivot", "wheel suspension car joint");
		Present("WeldJointComponent", "Physics", "Glues two bodies together, rigid or a little soft.", "Pivot", "fixed weld glue joint");
		Present("MotorJointComponent", "Physics", "Drives a body toward an offset from another one.", "Pivot", "motor joint");
		// Movement
		Present("PlayerMovementComponent", "Movement", "Walks, jumps, dashes and slides on walls: a platformer or top-down character.", "Move", "character controller player platformer walk jump");
		Present("ProjectileMovementComponent", "Movement", "Flies, falls, bounces and homes in: bullets, arrows, grenades.", "Move", "bullet arrow projectile homing");
		Present("VehicleMovementComponent", "Movement", "A car with wheels, engine, gears and suspension.", "Move", "car vehicle drive kart");
		// Navigation
		Present("NavAgentComponent", "Navigation", "Moves its actor along navigation paths and around other agents.", "Move", "ai pathfinding navmesh agent move to");
		Present("NavMeshBoundsComponent", "Navigation", "The zone where a navigation mesh is built.", "Grid", "navmesh bounds volume");
		Present("NavModifierComponent", "Navigation", "Blocks the navigation or makes it cost more (water, lava, a door).", "Grid", "obstacle area cost navmesh");
		Present("NavLinkComponent", "Navigation", "A shortcut paths may take: a jump, a ladder, a teleporter.", "Pivot", "off mesh link jump ladder teleport");
		Present("NavTestComponent", "Navigation", "Shows the path from its actor to a goal while editing.", "Measure", "debug path test");
		// Audio
		Present("SpatialSoundComponent", "Audio", "A sound played at the actor's place, quieter when far.", "Sound", "audio source sfx 3d spatial");
		Present("AudioListenerComponent", "Audio", "The ears of the game: sounds are heard from here.", "Sound", "listener ears");
		// Input, gameplay, network
		Present("InputComponent", "Input", "Calls functions when keys, buttons or input actions are used.", "Settings", "keyboard gamepad controller bindings actions");
		Present("GameplayTagComponent", "Gameplay", "The gameplay tags of the actor (Status.Burning, Team.Red...).", "Bookmark", "tags labels");
		Present("NetworkSyncComponent", "Networking", "Sends the actor's place and values to the other players.", "Resolution", "replication multiplayer sync network");
		Present("NetworkEventsComponent", "Networking", "Calls functions when players connect, leave or send messages.", "Resolution", "multiplayer lobby messages network");
		// HUD widget components
		Present("ImageWidgetComponent", "UI", "A shape or a picture of the HUD.", "Sprite", "image texture panel");
		Present("LabelWidgetComponent", "UI", "A text of the HUD.", "Sprite", "text font label");
		Present("ButtonWidgetComponent", "UI", "Makes the widget clickable: hover and click events.", "Select", "button click hover");
		Present("AnimationWidgetComponent", "UI", "Plays sprite animations on the widget.", "Sprite", "animator flipbook");
	}
}

void Krampus::EngineClassHelpers::RegisterCategories()
{
	DescribeComponents();

	// ---- Rendering
	ShapeObjectGroups(Class("SpriteComponent"));
	ShapeObjectGroups(Class("ImageWidgetComponent"));
	LabelGroups(Class("LabelComponent"));
	LabelGroups(Class("LabelWidgetComponent"));
	{
		ClassInfo& _c = Class("SkeletalComponent");
		Group(_c, "Skeleton", { "skeleton", "skins" }, "Sprite");
		Group(_c, "Animation", { "animation", "playOnStart", "playMode", "playbackSpeed", "controlRig" }, "Play");
		Group(_c, "Rendering", { "zOrder" });
		Group(_c, "Debug", { "useDebug" }, "Info");
	}
	{
		ClassInfo& _c = Class("ParticleComponent");
		Group(_c, "General", { "preset", "presetFile", "playOnStart", "looping", "duration", "worldSpace", "previewInEditor", "destroyOwnerWhenDone" }, "Effect");
		Group(_c, "Emission", { "rate", "rateOverCycle", "burst", "maxParticles" });
		Group(_c, "Shape", { "shape", "shapeRadius", "shapeSize", "fromEdge", "radial" }, "Measure");
		Group(_c, "Lifetime", { "lifetimeMin", "lifetimeMax" });
		Group(_c, "Movement", { "speedMin", "speedMax", "direction", "spread", "gravity", "drag", "stretch" }, "Move");
		Group(_c, "Size", { "sizeStart", "sizeEnd", "sizeRandom", "sizeOverLife" }, "Scale");
		Group(_c, "Rotation", { "rotationMin", "rotationMax", "spinMin", "spinMax" }, "Rotate");
		Group(_c, "Color", { "colorStart", "colorEnd", "colorOverLife" });
		Group(_c, "Stains", { "stainMode", "stainColor", "stainSize", "stainStyle", "stainChance" });
		Group(_c, "Rendering", { "texture", "blend", "zOrder", "shader", "shaderParams", "materialFile" }, "Sprite");
		Group(_c, "Debug", { "useDebug" }, "Info");
		Unit(_c, SEC, { "duration", "lifetimeMin", "lifetimeMax" });
		Unit(_c, PER_S, { "rate", "drag" });
		Unit(_c, PX, { "shapeRadius", "shapeSize", "sizeStart", "sizeEnd", "stainSize" });
		Unit(_c, PXS, { "speedMin", "speedMax" });
		Unit(_c, PXS2, { "gravity" });
		Unit(_c, DEG, { "direction", "spread", "rotationMin", "rotationMax" });
		Unit(_c, DEGS, { "spinMin", "spinMax" });
	}

	// ---- Physics
	{
		ClassInfo& _c = Class("PhysicsComponent");
		Group(_c, "Shape", { "matchSprite", "shape", "polygon", "size", "radius", "length", "cornerRadius", "chainLoop", "chainFlip", "shapeOffset", "shapeAngle" }, "Measure");
		Group(_c, "Material", { "density", "friction", "restitution", "rollingResistance", "tangentSpeed", "oneWay" });
		Group(_c, "Body", { "bodyType", "fixedRotation", "bullet", "enabled" }, "Actor");
		Group(_c, "Movement", { "linearDamping", "angularDamping", "gravityScale", "linearVelocity", "angularVelocity" }, "Move");
		Group(_c, "Mass", { "mass", "rotationalInertia", "centerOfMass" });
		Group(_c, "Simulation", { "sleepingAllowed", "sleepThreshold", "awake" }, "Settings");
		Group(_c, "Collision", { "contactEvents", "trigger", "hitEvents", "filterCategory", "filterMask", "filterGroup", "ignoredActor" }, "ObjectSnap");
		Group(_c, "Events", { "onCollisionBegin", "onCollisionEnd", "onHit", "onTriggerBegin", "onTriggerEnd" }, "Play");
		Group(_c, "Debug", { "useDebug" }, "Info");
		Unit(_c, PX, { "size", "radius", "length", "cornerRadius", "shapeOffset" });
		Unit(_c, DEG, { "shapeAngle" });
		Unit(_c, PXS, { "tangentSpeed" });
		Unit(_c, "m/s", { "linearVelocity" });		// Box2D meters (1 m = 100 px), as its tooltip says
		Unit(_c, "rad/s", { "angularVelocity" });
	}
	{
		ClassInfo& _c = Class("SoftBodyComponent");
		Group(_c, "Shape", { "mode", "useSpriteShape", "outline", "radius", "size", "polygon", "points", "columns", "rows", "particleRadius" }, "Measure");
		Group(_c, "Material", { "stiffness", "damping", "pressure", "density", "friction", "restitution", "gravityScale" });
		Group(_c, "Appearance", { "useSpriteTexture", "texture", "fillColor", "outlineColor", "outlineThickness", "zOrder" }, "Sprite");
		Group(_c, "Movement", { "moveSpeed", "moveAcceleration", "airControl", "jumpSpeed" }, "Move");
		Group(_c, "Events", { "onHit", "onLand" }, "Play");
		Group(_c, "Debug", { "useDebug" }, "Info");
		Unit(_c, PX, { "radius", "size", "particleRadius", "outlineThickness" });
		Unit(_c, HZ, { "stiffness" });
		Unit(_c, PXS, { "moveSpeed", "jumpSpeed" });
		Unit(_c, PXS2, { "moveAcceleration" });
	}
	{
		ClassInfo& _c = Class("RopeComponent");
		Group(_c, "Attachment", { "target", "anchor", "attachEnd", "targetAnchor" }, "Pivot");
		Group(_c, "Rope", { "length", "segments", "thickness", "density", "friction", "breakForce" });
		Group(_c, "Appearance", { "color", "zOrder" }, "Sprite");
		Group(_c, "Events", { "onBreak" }, "Play");
		Group(_c, "Debug", { "useDebug" }, "Info");
		Unit(_c, PX, { "anchor", "targetAnchor", "length", "thickness" });
	}
	{
		ClassInfo& _c = Class("ForceFieldComponent");
		Group(_c, "Zone", { "zone", "size", "radius" }, "Measure");
		Group(_c, "Force", { "mode", "strength", "ignoreMass", "direction", "falloff" }, "Move");
		Group(_c, "Drag", { "linearDrag", "angularDrag" });
		Group(_c, "Fluid", { "fluidDensity", "fluidDrag", "fluidAngularDrag", "flow" });
		Group(_c, "Debug", { "useDebug" }, "Info");
		Unit(_c, PX, { "size", "radius" });
		Unit(_c, DEG, { "direction" });
		Unit(_c, PER_S, { "linearDrag" });
		Unit(_c, PXS, { "flow" });
	}
	{
		ClassInfo& _c = Class("GrabComponent");
		Group(_c, "Target", { "followMouse", "targetOffset" });
		Group(_c, "Pull", { "maxForce", "stiffness", "damping" });
		Group(_c, "Events", { "onGrab", "onRelease" }, "Play");
		Group(_c, "Debug", { "useDebug" }, "Info");
		Unit(_c, PX, { "targetOffset" });
		Unit(_c, HZ, { "stiffness" });
	}

	// ---- Joints: the base's connection, then each joint's limits, motor and spring (greyed while switched off).
	{
		ClassInfo& _c = Class("JointComponent");
		Group(_c, "Connection", { "target", "anchor", "autoTargetAnchor", "targetAnchor", "collideConnected" }, "Pivot");
		Group(_c, "Breaking", { "breakForce", "breakTorque", "onBreak" });
		Group(_c, "Debug", { "useDebug" }, "Info");
		Unit(_c, PX, { "anchor", "targetAnchor" });
	}
	{
		ClassInfo& _c = Class("HingeJointComponent");
		Group(_c, "Limits", { "useLimits", "lowerAngle", "upperAngle" });
		Group(_c, "Motor", { "useMotor", "motorSpeed", "maxMotorTorque" });
		Group(_c, "Spring", { "useSpring", "targetAngle", "springHertz", "springDamping" });
		EditableWhen(_c, "useLimits", { "lowerAngle", "upperAngle" });
		EditableWhen(_c, "useMotor", { "motorSpeed", "maxMotorTorque" });
		EditableWhen(_c, "useSpring", { "targetAngle", "springHertz", "springDamping" });
		Unit(_c, DEG, { "lowerAngle", "upperAngle", "targetAngle" });
		Unit(_c, DEGS, { "motorSpeed" });
		Unit(_c, HZ, { "springHertz" });
	}
	{
		ClassInfo& _c = Class("SliderJointComponent");
		Group(_c, "Limits", { "axisAngle", "useLimits", "lowerTranslation", "upperTranslation" });
		Group(_c, "Motor", { "useMotor", "motorSpeed", "maxMotorForce" });
		Group(_c, "Spring", { "useSpring", "targetTranslation", "springHertz", "springDamping" });
		EditableWhen(_c, "useLimits", { "lowerTranslation", "upperTranslation" });
		EditableWhen(_c, "useMotor", { "motorSpeed", "maxMotorForce" });
		EditableWhen(_c, "useSpring", { "targetTranslation", "springHertz", "springDamping" });
		Unit(_c, DEG, { "axisAngle" });
		Unit(_c, PX, { "lowerTranslation", "upperTranslation", "targetTranslation" });
		Unit(_c, PXS, { "motorSpeed" });
		Unit(_c, HZ, { "springHertz" });
	}
	{
		ClassInfo& _c = Class("SpringJointComponent");
		Group(_c, "Spring", { "length", "useSpring", "springHertz", "springDamping" });
		Group(_c, "Limits", { "useLimits", "minLength", "maxLength" });
		Group(_c, "Motor", { "useMotor", "motorSpeed", "maxMotorForce" });
		EditableWhen(_c, "useSpring", { "springHertz", "springDamping" });
		EditableWhen(_c, "useLimits", { "minLength", "maxLength" });
		EditableWhen(_c, "useMotor", { "motorSpeed", "maxMotorForce" });
		Unit(_c, PX, { "length", "minLength", "maxLength" });
		Unit(_c, PXS, { "motorSpeed" });
		Unit(_c, HZ, { "springHertz" });
	}
	{
		ClassInfo& _c = Class("WheelJointComponent");
		Group(_c, "Spring", { "axisAngle", "useSpring", "springHertz", "springDamping" });
		Group(_c, "Limits", { "useLimits", "lowerTranslation", "upperTranslation" });
		Group(_c, "Motor", { "useMotor", "motorSpeed", "maxMotorTorque" });
		EditableWhen(_c, "useSpring", { "springHertz", "springDamping" });
		EditableWhen(_c, "useLimits", { "lowerTranslation", "upperTranslation" });
		EditableWhen(_c, "useMotor", { "motorSpeed", "maxMotorTorque" });
		Unit(_c, DEG, { "axisAngle" });
		Unit(_c, PX, { "lowerTranslation", "upperTranslation" });
		Unit(_c, DEGS, { "motorSpeed" });
		Unit(_c, HZ, { "springHertz" });
	}
	Unit(Class("WeldJointComponent"), HZ, { "linearHertz" });

	// ---- Movement
	{
		ClassInfo& _c = Class("PlayerMovementComponent");
		Group(_c, "General", { "movementType", "movementEnabled", "useDefaultInput", "inputDeadZone" }, "Actor");
		Group(_c, "Collision", { "useOwnerShape", "capsuleRadius", "capsuleHalfHeight", "collisionChannels" }, "ObjectSnap");
		Group(_c, "Walking", { "maxWalkSpeed", "acceleration", "deceleration", "turnAroundMultiplier", "walkableFloorAngle", "maxStepHeight",
			"canWalkOffLedges", "canWalkOffLedgesWhenCrouching", "impartPlatformVelocity" }, "Move");
		Group(_c, "Jumping", { "maxJumpCount", "variableJumpHeight", "jumpHeight", "jumpCutMultiplier", "coyoteTime", "jumpBufferTime" });
		Group(_c, "Falling", { "airControl", "airDeceleration", "gravityScale", "fallGravityMultiplier", "maxFallSpeed" });
		Group(_c, "Walls", { "wallSlide", "wallSlideSpeed", "wallJump", "wallJumpVelocity", "wallJumpInputLockTime" });
		Group(_c, "Crouch and Sprint", { "canCrouch", "crouchedHalfHeight", "maxCrouchSpeed", "canSprint", "maxSprintSpeed" });
		Group(_c, "Dash", { "canDash", "dashSpeed", "dashDuration", "dashCooldown", "maxAirDashes", "dashAllDirections" });
		Group(_c, "Platforms", { "oneWayPlatformTag", "dropThroughTime" });
		Group(_c, "Rotation", { "rotateToMovement", "rotationRate", "rotationOffset" }, "Rotate");
		Group(_c, "Physics Interaction", { "enablePhysicsInteraction", "mass", "maxPushForce" });
		Group(_c, "Advanced", { "driveAnimation", "maxSimulationTimeStep" }, "Settings");
		Group(_c, "State", { "movementMode", "velocity", "crouching", "sprinting", "wallSliding" }, "Info");
		Group(_c, "Events", { "onJump", "onLand", "onDash", "onWallJump" }, "Play");
		Group(_c, "Debug", { "useDebug" }, "Info");
		EditableWhen(_c, "wallSlide", { "wallSlideSpeed" });
		EditableWhen(_c, "wallJump", { "wallJumpVelocity", "wallJumpInputLockTime" });
		EditableWhen(_c, "canCrouch", { "crouchedHalfHeight", "maxCrouchSpeed", "canWalkOffLedgesWhenCrouching" });
		EditableWhen(_c, "canSprint", { "maxSprintSpeed" });
		EditableWhen(_c, "canDash", { "dashSpeed", "dashDuration", "dashCooldown", "maxAirDashes", "dashAllDirections" });
		EditableWhen(_c, "enablePhysicsInteraction", { "mass", "maxPushForce" });
		EditableWhen(_c, "rotateToMovement", { "rotationRate" });
		Unit(_c, PX, { "capsuleRadius", "capsuleHalfHeight", "maxStepHeight", "jumpHeight", "crouchedHalfHeight" });
		Unit(_c, PXS, { "maxWalkSpeed", "maxSprintSpeed", "maxCrouchSpeed", "maxFallSpeed", "wallSlideSpeed", "wallJumpVelocity", "dashSpeed", "velocity" });
		Unit(_c, PXS2, { "acceleration", "deceleration", "airDeceleration" });
		Unit(_c, SEC, { "coyoteTime", "jumpBufferTime", "wallJumpInputLockTime", "dashDuration", "dashCooldown", "dropThroughTime", "maxSimulationTimeStep" });
		Unit(_c, DEG, { "walkableFloorAngle", "rotationOffset" });
		Unit(_c, DEGS, { "rotationRate" });
	}
	{
		ClassInfo& _c = Class("ProjectileMovementComponent");
		Group(_c, "General", { "autoActivate", "simulationEnabled", "destroyOnStop" }, "Actor");
		Group(_c, "Velocity", { "initialSpeed", "maxSpeed", "velocity", "initialVelocityInLocalSpace", "gravityScale" }, "Move");
		Group(_c, "Rotation", { "rotationFollowsVelocity", "rotationOffset" }, "Rotate");
		Group(_c, "Collision", { "sweepCollision", "collisionChannels", "useOwnerShape", "collisionRadius", "ignoredActor" }, "ObjectSnap");
		Group(_c, "Bounce", { "shouldBounce", "bounciness", "friction", "bounceAngleAffectsFriction", "minFrictionFraction", "bounceVelocityStopSimulatingThreshold", "maxBounces" });
		Group(_c, "Homing", { "isHomingProjectile", "homingAccelerationMagnitude", "homingTarget", "homingTargetTag", "homingSearchRadius" }, "Focus");
		Group(_c, "Constraints", { "constrainToPlane", "planeConstraintNormal" });
		Group(_c, "Fluid", { "buoyancy", "fluidFriction" });
		Group(_c, "Simulation", { "forceSubStepping", "maxSimulationTimeStep", "maxSimulationIterations" }, "Settings");
		Group(_c, "State", { "speed", "simulating", "sliding", "bounceCount" }, "Info");
		Group(_c, "Events", { "onBounce", "onStop" }, "Play");
		Group(_c, "Debug", { "debugPredictionTime", "useDebug" }, "Info");
		EditableWhen(_c, "shouldBounce", { "bounciness", "friction", "bounceAngleAffectsFriction", "minFrictionFraction", "bounceVelocityStopSimulatingThreshold", "maxBounces" });
		EditableWhen(_c, "isHomingProjectile", { "homingAccelerationMagnitude", "homingTarget", "homingTargetTag", "homingSearchRadius" });
		EditableWhen(_c, "constrainToPlane", { "planeConstraintNormal" });
		Unit(_c, PXS, { "maxSpeed", "velocity", "bounceVelocityStopSimulatingThreshold", "speed" });
		Unit(_c, PXS2, { "homingAccelerationMagnitude" });
		Unit(_c, PX, { "collisionRadius", "homingSearchRadius" });
		Unit(_c, DEG, { "rotationOffset" });
		Unit(_c, PER_S, { "fluidFriction" });
		Unit(_c, SEC, { "maxSimulationTimeStep", "debugPredictionTime" });
	}
	{
		ClassInfo& _c = Class("VehicleMovementComponent");
		Group(_c, "General", { "vehicleType", "vehicleEnabled", "useDefaultInput", "forwardDirection", "driveAnimation" }, "Actor");
		Group(_c, "Body", { "mass", "centerOfMassOffset", "centerOfMassHeight", "collisionChannels", "dragCoefficient", "downforceCoefficient", "topDownGravity" });
		Group(_c, "Wheels", { "frontWheelPosition", "rearWheelPosition", "wheelRadius", "wheelMass", "frontGrip", "rearGrip", "slidingFriction", "peakSlipAngle",
			"rollingResistance", "wheelTexture", "frontLeftWheel", "frontRightWheel", "rearLeftWheel", "rearRightWheel" });
		Group(_c, "Suspension", { "suspensionSweep", "suspensionMaxRaise", "suspensionMaxDrop", "suspensionFrequency", "suspensionDampingRatio" });
		Group(_c, "Air", { "airControl", "maxAirAngularSpeed" });
		Group(_c, "Engine", { "maxTorque", "maxRPM", "idleRPM", "torqueCurve", "engineTorqueCurve", "engineBrakeTorque", "engineRevUpRate", "engineRevDownRate" }, "Settings");
		Group(_c, "Transmission", { "automaticTransmission", "gearRatios", "reverseGearRatio", "finalDriveRatio", "changeUpRPM", "changeDownRPM", "gearChangeTime",
			"transmissionEfficiency", "brakeToReverse", "driveType", "frontTorqueSplit" });
		Group(_c, "Steering", { "maxSteerAngle", "steeringRiseRate", "steeringReturnRate", "highSpeedSteerFactor", "highSpeedSteerSpeed", "ackermannAccuracy", "steerAngleBySpeed" }, "Rotate");
		Group(_c, "Brakes", { "brakeTorque", "frontBrakeBias", "handbrakeTorque", "handbrakeGrip", "absEnabled", "tractionControl", "autoHoldBrake" });
		Group(_c, "State", { "speedKmh", "engineRPM", "currentGear", "wheelsOnGround", "drifting" }, "Info");
		Group(_c, "Events", { "onGearChange", "onLand", "onAirborne" }, "Play");
		Group(_c, "Debug", { "useDebug" }, "Info");
		EditableWhen(_c, "automaticTransmission", { "changeUpRPM", "changeDownRPM" });
		Unit(_c, PX, { "centerOfMassOffset", "centerOfMassHeight", "frontWheelPosition", "rearWheelPosition", "wheelRadius", "suspensionMaxRaise", "suspensionMaxDrop" });
		Unit(_c, DEG, { "peakSlipAngle", "maxSteerAngle" });
		Unit(_c, "deg/s\xC2\xB2", { "airControl" });
		Unit(_c, DEGS, { "maxAirAngularSpeed" });
		Unit(_c, HZ, { "suspensionFrequency" });
		Unit(_c, "RPM/s", { "engineRevUpRate", "engineRevDownRate" });
		Unit(_c, PER_S, { "steeringRiseRate" });
		Unit(_c, SEC, { "gearChangeTime" });
	}
	{
		ClassInfo& _c = Class("NavAgentComponent");
		Group(_c, "Movement", { "speed", "acceleration", "stoppingDistance", "rotateToMovement", "rotationSpeed" }, "Move");
		Group(_c, "Avoidance", { "radius", "avoidance" });
		Group(_c, "Pathfinding", { "repathInterval", "linkMode" });
		Group(_c, "Events", { "onArrived", "onFailed" }, "Play");
		Unit(_c, PXS, { "speed" });
		Unit(_c, PXS2, { "acceleration" });
		Unit(_c, PX, { "stoppingDistance" });
		Unit(_c, DEGS, { "rotationSpeed" });
		Unit(_c, SEC, { "repathInterval" });
	}

	// ---- Audio, network
	{
		ClassInfo& _c = Class("SpatialSoundComponent");
		Group(_c, "Sound", { "sound", "volume", "pitch", "loop", "playOnBeginPlay" }, "Sound");
		Group(_c, "Spatialization", { "attenuation", "attenuationCurve", "isTopDown" });
	}
	{
		ClassInfo& _c = Class("NetworkSyncComponent");
		Group(_c, "Identity", { "networkId" });
		Group(_c, "Replication", { "syncPosition", "syncRotation", "syncScale", "properties" });
		Group(_c, "Sending", { "sendRate", "smoothing", "reliable" });
		Unit(_c, HZ, { "sendRate" });
	}

	// ---- HUD widgets
	{
		ClassInfo& _c = Class("SliderWidget");
		Group(_c, "Value", { "minValue", "maxValue", "step", "value", "vertical" });
		Group(_c, "Appearance", { "trackColor", "fillColor", "handleColor", "handleSize" }, "Sprite");
		Group(_c, "Events", { "onValueChanged" }, "Play");
		Unit(_c, PX, { "handleSize" });
	}
	{
		ClassInfo& _c = Class("TextEntryWidget");
		Group(_c, "Text", { "maxLength", "text", "placeholder", "password" });
		Group(_c, "Appearance", { "characterSize", "textColor", "placeholderColor", "focusColor" }, "Sprite");
		Group(_c, "Events", { "onTextChanged", "onSubmit" }, "Play");
		Unit(_c, PX, { "characterSize" });
	}
	{
		ClassInfo& _c = Class("CheckBoxWidget");
		Group(_c, "State", { "text", "group", "checked" });
		Group(_c, "Appearance", { "boxColor", "checkColor", "textColor", "characterSize" }, "Sprite");
		Group(_c, "Events", { "onChecked", "onUnchecked" }, "Play");
		Unit(_c, PX, { "characterSize" });
	}

	// ---- Units of the smaller classes (no categories: a short list reads fine as it is)
	Unit(Class("AudioListenerComponent"), DEG, { "coneInnerAngle", "coneOuterAngle" });
	Unit(Class("BillboardComponent"), PX, { "size" });
	Unit(Class("CameraComponent"), PX, { "size" });
	Unit(Class("DropdownWidget"), PX, { "characterSize" });
	Unit(Class("ProgressBarWidget"), PX, { "characterSize" });
	Unit(Class("ControlWidget"), PX, { "size", "outlineThickness" });
	Unit(Class("DiegeticWidget"), PX, { "screenPosition" });
	Unit(Class("DiegeticWidget"), DEG, { "screenRotation" });
	Unit(Class("GridWidget"), PX, { "cellSize" });
	Unit(Class("PanelWidget"), PX, { "padding", "spacing" });
	Unit(Class("ScrollBoxWidget"), PX, { "scroll", "scrollSpeed" });
	Unit(Class("MotorJointComponent"), PX, { "linearOffset" });
	Unit(Class("MotorJointComponent"), DEG, { "angularOffset" });
	Unit(Class("NavLinkComponent"), PX, { "startOffset", "endOffset" });
	Unit(Class("NavMeshBoundsComponent"), PX, { "size", "cellSize" });
	Unit(Class("NavModifierComponent"), PX, { "size", "radius" });
	Unit(Class("NavTestComponent"), PX, { "pathLength" });
	Unit(Class("PointLightComponent"), PX, { "radius" });
	Unit(Class("SpotLightComponent"), PX, { "radius" });
	Unit(Class("SpotLightComponent"), DEG, { "angle" });
	Unit(Class("RadialImpulseComponent"), PX, { "radius", "falloff" });
	Unit(Class("StainComponent"), PER_S, { "fadeSpeed" });
}
