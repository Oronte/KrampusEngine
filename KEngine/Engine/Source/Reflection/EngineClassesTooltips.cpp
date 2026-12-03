#include "EngineClassHelpers.h"

// The help shown when the mouse is over a property of an engine class in the Inspector or the Settings window (English).
// One line per property: { "Class", "property", "text" }. Several classes sharing a property: "ClassA|ClassB". "*" = any engine
// class that has a property of that name and no tooltip yet (generic ones: zOrder, useDebug...).
// A property of an engine class without a tooltip is listed in the log at start (Log verbosity): add it here.
using namespace Krampus;

namespace
{
	using Tooltip = EngineClassHelpers::TooltipEntry;	// the movement components have their own table (EngineClassesTooltipsMovement.cpp)

	constexpr const char* SPRITE_IMAGE = "SpriteComponent|ImageWidgetComponent";
	constexpr const char* LABELS = "LabelComponent|LabelWidgetComponent";
	constexpr const char* ANIMATIONS = "AnimationComponent|AnimationComponentSM|AnimationWidgetComponent";
	constexpr const char* LIGHTS = "PointLightComponent|SpotLightComponent";

	const Tooltip TOOLTIPS[] =
	{
		// ================= Generic =================
		{ "*", "zOrder",			"Draw order: 0 is drawn behind, 255 in front. Same value: the order of creation." },
		{ "*", "useDebug",			"Draws a debug outline of this component in the Viewport (Debug builds only, in the editor too)." },
		{ "*", "shader",			"The shader of the material (Content/Shaders). Picked in the Material section." },
		{ "*", "shaderParams",		"Values of the shader parameters (edited in the Material section)." },
		{ "*", "onPress",			"Functions called when the mouse button is pressed on it." },
		{ "*", "onRelease",			"Functions called when the mouse button is released on it (a click)." },
		{ "*", "onHover",			"Functions called when the mouse enters it." },
		{ "*", "onUnhover",			"Functions called when the mouse leaves it." },
		{ "*", "textColor",			"Color of the text." },
		{ "*", "characterSize",		"Height of the letters, in pixels." },

		// ================= Shapes: SpriteComponent / ImageWidgetComponent =================
		{ SPRITE_IMAGE, "shape",				"Rectangle, circle, or a polygon made in the Shape Editor (Content/Shapes)." },
		{ SPRITE_IMAGE, "polygon",				"The polygon shape (Content/Shapes), edited in Tools > Shape Editor." },
		{ SPRITE_IMAGE, "size",					"Width and height in pixels, before the scale of the owner." },
		{ SPRITE_IMAGE, "radius",				"Radius of the circle in pixels, before the scale of the owner." },
		{ SPRITE_IMAGE, "pointCount",			"Number of points of the circle outline: more points, rounder circle." },
		{ SPRITE_IMAGE, "texture",				"The picture drawn on the shape (Content/Textures)." },
		{ SPRITE_IMAGE, "textureRectPosition",	"Top-left corner (pixels of the picture) of the part of the picture shown. Animations change it." },
		{ SPRITE_IMAGE, "textureRectSize",		"Size (pixels of the picture) of the part of the picture shown. Animations change it." },
		{ SPRITE_IMAGE, "isSmooth",				"Smooths the picture when it is scaled (off: sharp pixels, for pixel art). Shared by every user of this file." },
		{ SPRITE_IMAGE, "isRepeated",			"Repeats the picture when the shown part is bigger than it (tiling). Shared by every user of this file." },
		{ SPRITE_IMAGE, "color",				"Multiplies the picture: white shows it as it is. Also tints placeholder textures; alpha = opacity." },

		// ================= Labels =================
		{ LABELS, "font",				"The font (Content/Fonts, .ttf or .otf)." },
		{ LABELS, "text",				"The text shown." },
		{ LABELS, "fillColor",			"Color of the letters." },
		{ LABELS, "outlineColor",		"Color of the outline around the letters (needs outlineThickness > 0)." },
		{ LABELS, "outlineThickness",	"Thickness of the outline around the letters, in pixels (0: none)." },
		{ LABELS, "letterSpacing",		"Space between the letters (1 = normal)." },
		{ LABELS, "lineSpacing",		"Space between the lines (1 = normal)." },
		{ LABELS, "style",				"Bold, italic, underlined, struck through (any mix)." },
		{ LABELS, "origin",				"The point of the text (pixels from its top-left corner) placed on the owner's position." },

		// ================= Animations =================
		{ ANIMATIONS, "animations",			"The animation clips (frames of the sprite sheet), edited in the Animation Editor." },
		{ ANIMATIONS, "startAnimation",		"The clip shown first." },
		{ ANIMATIONS, "playOnBeginPlay",	"Starts playing the start animation when the game starts." },
		{ "AnimationComponentSM", "graph",	"The state machine (states, parameters, transitions), edited in Tools > Animation Graph." },

		// ================= PhysicsComponent =================
		{ "PhysicsComponent", "matchSprite",		"The body always takes the shape of the actor's sprite (scale included). Off: a custom shape below." },
		{ "PhysicsComponent", "shape",				"Shape of the body: box, circle, polygon of Content/Shapes (concave ones are cut in pieces), capsule, segment (a line), or chain (the outline of a shape, for terrain)." },
		{ "PhysicsComponent", "polygon",			"The shape of Content/Shapes: the polygon of the body, or the outline of the chain." },
		{ "PhysicsComponent", "size",				"Size of the box, or of the box the capsule fills (its round ends on the short sides), in pixels before the scale of the actor." },
		{ "PhysicsComponent", "radius",				"Radius of the circle in pixels, before the scale of the actor." },
		{ "PhysicsComponent", "length",				"Length of the segment in pixels, along the x axis of the actor. A segment has no mass: for static bodies." },
		{ "PhysicsComponent", "cornerRadius",		"Rounds the corners of the box (pixels). The box keeps its size; round corners slide over bumps." },
		{ "PhysicsComponent", "chainLoop",			"On: the outline is closed and collides on its outside. Off: an open line (the last side is left out)." },
		{ "PhysicsComponent", "chainFlip",			"Turns around the side the chain collides on (the ticks of the debug outline show it)." },
		{ "PhysicsComponent", "shapeOffset",		"Moves the shape away from the actor's position (pixels, before the scale of the actor)." },
		{ "PhysicsComponent", "shapeAngle",			"Turns the shape on the body (degrees)." },
		{ "PhysicsComponent", "density",			"Kilograms per square meter (1 m = 100 px): the mass is computed again from it and the shape." },
		{ "PhysicsComponent", "friction",			"0: ice, about 0.6: most things, 1 and more: rubber. Two bodies touching use the mean of theirs." },
		{ "PhysicsComponent", "restitution",		"Bounciness: 0 does not bounce, 1 bounces back as high. Two bodies touching use the larger one." },
		{ "PhysicsComponent", "rollingResistance",	"Slows a rolling circle or capsule down (0: rolls for ever, about 0.1: grass)." },
		{ "PhysicsComponent", "tangentSpeed",		"Speed of the surface along itself (pixels per second, positive: the top goes right): what stands on it is carried, like a conveyor belt." },
		{ "PhysicsComponent", "oneWay",				"One-way platform: bodies collide only with its top (turned with the actor), coming from above. Down + jump drops a PlayerMovementComponent through it." },
		{ "PhysicsComponent", "ignoredActor",		"This body never collides with the body of that actor (both still collide with the rest)." },
		{ "PhysicsComponent", "bodyType",			"Static: never moves (walls). Kinematic: moved by code, pushes others, not pushed. Dynamic: gravity, forces and collisions." },
		{ "PhysicsComponent", "linearDamping",		"Slows the movement down over time, like air resistance (0: none)." },
		{ "PhysicsComponent", "angularDamping",		"Slows the rotation down over time (0: none)." },
		{ "PhysicsComponent", "gravityScale",		"Times the gravity of Settings > Physics (0: floats, -1: falls up)." },
		{ "PhysicsComponent", "linearVelocity",		"Speed in meters per second (1 m = 100 px), at the start or now." },
		{ "PhysicsComponent", "angularVelocity",	"Rotation speed in radians per second." },
		{ "PhysicsComponent", "mass",				"Mass in kg (computed from the shape; changing the shape computes it again)." },
		{ "PhysicsComponent", "rotationalInertia",	"How hard it is to make the body turn." },
		{ "PhysicsComponent", "centerOfMass",		"Where the body is balanced, in meters from the actor's position." },
		{ "PhysicsComponent", "fixedRotation",		"The body never turns (characters)." },
		{ "PhysicsComponent", "sleepingAllowed",	"A body at rest sleeps (no simulation) until something touches it. Saves time." },
		{ "PhysicsComponent", "sleepThreshold",		"Speed (m/s) under which the body may fall asleep." },
		{ "PhysicsComponent", "awake",				"Whether the body is simulated now (a sleeping body wakes up on contact)." },
		{ "PhysicsComponent", "enabled",			"Off: the body is out of the simulation (no collision, no movement)." },
		{ "PhysicsComponent", "contactEvents",		"Reports contacts (onCollisionBegin / onCollisionEnd)." },
		{ "PhysicsComponent", "bullet",				"Continuous collision against other moving bodies: a fast body cannot go through them. Costs more." },
		{ "PhysicsComponent", "trigger",			"Does not collide: only tells what enters and leaves it (onTriggerBegin / onTriggerEnd)." },
		{ "PhysicsComponent", "hitEvents",			"Reports hard hits (onHit) faster than the hit threshold of Settings > Physics." },
		{ "PhysicsComponent", "onCollisionBegin",	"Functions called when another body starts touching this one." },
		{ "PhysicsComponent", "onCollisionEnd",		"Functions called when another body stops touching this one." },
		{ "PhysicsComponent", "onHit",				"Functions called when a body hits this one hard (hitEvents on)." },
		{ "PhysicsComponent", "onTriggerBegin",		"Functions called when a body enters this trigger, or this body enters a trigger." },
		{ "PhysicsComponent", "onTriggerEnd",		"Functions called when a body leaves this trigger, or this body leaves a trigger." },
		{ "PhysicsComponent", "filterCategory",		"What this body is (collision channels). Others collide with it if their mask has one of these." },
		{ "PhysicsComponent", "filterMask",			"The channels this body collides with." },
		{ "PhysicsComponent", "filterGroup",		"Bodies of the same negative group never collide, of the same positive group always collide. 0: use the channels." },

		// ================= Camera, audio =================
		{ "CameraComponent", "attachedToOwner",		"The view follows the actor (off: the view stays where it is)." },
		{ "CameraComponent", "freezePostition",		"The view does not follow the actor's position." },
		{ "CameraComponent", "freezeRotation",		"The view does not turn with the actor." },
		{ "CameraComponent", "size",				"Size of the area shown, in pixels of the world (smaller: zoomed in)." },
		{ "AudioListenerComponent", "topView",		"Top-down game: sounds are placed on the plane (off: side view, left / right only)." },
		{ "AudioListenerComponent", "listening",	"This actor is the ears of the game (one listener at a time)." },
		{ "AudioListenerComponent", "coneInnerAngle", "Degrees in front of the listener where sounds have their full volume." },
		{ "AudioListenerComponent", "coneOuterAngle", "Degrees in front of the listener outside which sounds have the outer gain." },
		{ "AudioListenerComponent", "coneOuterGain",	"Volume of the sounds behind the listener (0 silent, 1 full volume)." },
		{ "SpatialSoundComponent", "sound",			"The sound file (Content/Audio)." },
		{ "SpatialSoundComponent", "volume",		"Volume, 0 to 100." },
		{ "SpatialSoundComponent", "loop",			"Plays again from the start when it ends." },
		{ "SpatialSoundComponent", "pitch",			"Speed and height of the sound (1 normal, 2 one octave higher)." },
		{ "SpatialSoundComponent", "attenuation",	"How fast the volume drops with the distance to the listener (0: same volume everywhere). Hidden when attenuationCurve is set." },
		{ "SpatialSoundComponent", "attenuationCurve", "Optional Float curve that replaces attenuation while playing: time = distance to the listener in pixels, value = part of the volume heard (1 all, 0 silent)." },
		{ "SpatialSoundComponent", "isTopDown",		"Placed for a top-down game (off: side view)." },
		{ "SpatialSoundComponent", "playOnBeginPlay", "Starts playing when the game starts." },

		// ================= Effects =================
		{ "BillboardComponent", "icon",				"The icon shown in the Viewport to click the actor. Never shown in the game." },
		{ "BillboardComponent", "texture",			"A picture to show instead of the icon (Content/Textures)." },
		{ "BillboardComponent", "size",				"Size of the icon on the screen, in pixels (it does not zoom)." },
		{ "BillboardComponent", "tint",				"Color of the icon." },
		{ "PostProcessComponent", "priority",		"Order of the full-screen effects: lower first." },
		{ "PostProcessComponent", "applyInEditor",	"Also shows the effect in the Viewport while editing." },
		{ "StainComponent", "resolution",			"Pixels of the marks picture per pixel of the sprite (lower: less memory, softer marks)." },
		{ "StainComponent", "fadeSpeed",			"How fast the marks fade, per second (0: they stay)." },
		{ "StainComponent", "strength",				"Multiplies the opacity of every mark it gets (0: it cannot be marked)." },
		{ LIGHTS, "color",							"Color of the light." },
		{ LIGHTS, "intensity",						"Strength of the light (2: twice as bright, the color saturates)." },
		{ LIGHTS, "radius",							"Reach of the light in pixels: it fades with the distance and stops there." },
		{ LIGHTS, "castShadows",					"ShadowCasterComponents stop the light and cast a shadow behind them." },
		{ "SpotLightComponent", "angle",			"Total opening of the cone in degrees (60 = 30 on each side of the actor's rotation)." },
		{ "SpotLightComponent", "softness",			"Softness of the cone's edges: 0 sharp, 1 fades from the middle." },
		{ "GlobalLightComponent", "color",			"Color of the ambient light: what no light reaches takes this color (black without it)." },
		{ "GlobalLightComponent", "intensity",		"Strength of the ambient light." },
		{ "GameplayTagComponent", "tags",			"The gameplay tags the actor starts with (Tools > Gameplay Tags). Tags are counted: added twice, removed twice." },
		{ "GameplayTagComponent", "onTagAdded",		"Functions called when a tag appears." },
		{ "GameplayTagComponent", "onTagRemoved",	"Functions called when a tag disappears." },
		{ "InputComponent", "bindings",				"Inputs (key, mouse, gamepad, system) and the functions each one calls." },

		// ================= Particles =================
		{ "ParticleComponent", "preset",			"A ready-made effect. Changing a value below makes it Custom." },
		{ "ParticleComponent", "playOnStart",		"Starts emitting when the game starts." },
		{ "ParticleComponent", "looping",			"Starts a new cycle when one ends (off: plays one cycle)." },
		{ "ParticleComponent", "duration",			"Seconds of one cycle: a burst at its start, then 'rate' particles per second." },
		{ "ParticleComponent", "rate",				"Particles per second during a cycle." },
		{ "ParticleComponent", "burst",				"Particles at once at the start of each cycle." },
		{ "ParticleComponent", "maxParticles",		"Size of the pool, reserved once: a full pool emits nothing more." },
		{ "ParticleComponent", "worldSpace",		"Particles stay where they were born when the actor moves (off: they follow it)." },
		{ "ParticleComponent", "previewInEditor",	"Plays in the Viewport while editing." },
		{ "ParticleComponent", "destroyOwnerWhenDone", "Destroys the actor when the effect has ended (not looping) and its last particle is gone." },
		{ "ParticleComponent", "shape",				"Where particles are born: a point, in a circle, in a rectangle or on a line." },
		{ "ParticleComponent", "shapeRadius",		"Radius of the circle they are born in, in pixels." },
		{ "ParticleComponent", "shapeSize",			"Size of the rectangle (or length of the line) they are born in, in pixels." },
		{ "ParticleComponent", "fromEdge",			"Born on the outline of the shape instead of inside." },
		{ "ParticleComponent", "radial",			"Thrown away from the center (explosions) instead of along 'direction'." },
		{ "ParticleComponent", "lifetimeMin",		"Shortest life of a particle, in seconds." },
		{ "ParticleComponent", "lifetimeMax",		"Longest life of a particle, in seconds." },
		{ "ParticleComponent", "speedMin",			"Slowest speed at birth, pixels per second." },
		{ "ParticleComponent", "speedMax",			"Fastest speed at birth, pixels per second." },
		{ "ParticleComponent", "direction",			"Direction they are thrown in, in degrees (0 right, 90 down, -90 up)." },
		{ "ParticleComponent", "spread",			"Total angle of the cone around 'direction', in degrees (360: all around)." },
		{ "ParticleComponent", "sizeStart",			"Size of a particle at birth, in pixels." },
		{ "ParticleComponent", "sizeEnd",			"Size of a particle when it dies, in pixels." },
		{ "ParticleComponent", "sizeRandom",		"0: all the same size, 0.5: from half to full size." },
		{ "ParticleComponent", "rotationMin",		"Smallest rotation at birth, in degrees." },
		{ "ParticleComponent", "rotationMax",		"Biggest rotation at birth, in degrees." },
		{ "ParticleComponent", "spinMin",			"Slowest spin, degrees per second." },
		{ "ParticleComponent", "spinMax",			"Fastest spin, degrees per second." },
		{ "ParticleComponent", "colorStart",		"Color at birth." },
		{ "ParticleComponent", "colorEnd",			"Color when it dies (alpha 0: fades out)." },
		{ "ParticleComponent", "sizeOverLife",		"Optional Float curve: how the size goes from sizeStart (value 0) to sizeEnd (value 1) along the life (curve time 0 = birth, 1 = death). None: a straight line." },
		{ "ParticleComponent", "colorOverLife",		"Optional LinearColor curve: the color along the life (curve time 0 = birth, 1 = death). Replaces colorStart and colorEnd." },
		{ "ParticleComponent", "rateOverCycle",		"Optional Float curve: rate is multiplied by it along one cycle (curve time 0 = start, 1 = end of the cycle). None: a steady rate." },
		{ "ParticleComponent", "gravity",			"Acceleration during the life, pixels per second per second (negative y: rises)." },
		{ "ParticleComponent", "drag",				"Speed lost per second (0: none, 3: stops quickly)." },
		{ "ParticleComponent", "stretch",			"Stretched along the speed (rain, sparks): extra length = speed x stretch." },
		{ "ParticleComponent", "stainMode",			"Marks left on actors that have a StainComponent: none, where a particle dies, or where it hits (it stops there)." },
		{ "ParticleComponent", "stainColor",		"Color of the marks." },
		{ "ParticleComponent", "stainSize",			"Radius of a mark, in pixels." },
		{ "ParticleComponent", "stainStyle",		"Look of the marks: soft, splat, scorch." },
		{ "ParticleComponent", "stainChance",		"Part of the particles that leave a mark (fewer marks, less work)." },
		{ "ParticleComponent", "texture",			"Picture of a particle (Content/Textures); none: a soft round dot." },
		{ "ParticleComponent", "blend",				"Alpha: normal. Add: colors add up (glow, fire, sparks)." },

		// ================= Navigation =================
		{ "NavMeshBoundsComponent", "size",			"The area where the navigation mesh is built, in pixels." },
		{ "NavMeshBoundsComponent", "cellSize",		"Size of a cell of the mesh in pixels: smaller is more precise and slower to build." },
		{ "NavMeshBoundsComponent", "agentRadius",	"Room kept around obstacles: the radius of the agents that walk on it." },
		{ "NavMeshBoundsComponent", "tileSize",		"Cells per tile: a change rebuilds only the tiles it touches." },
		{ "NavMeshBoundsComponent", "erodeEdges",	"Keeps the agentRadius away from the edges of the area too." },
		{ "NavModifierComponent", "area",			"Blocked: agents never go there. Cost: they go there only if it is worth it." },
		{ "NavModifierComponent", "cost",			"Cost of walking there (2: twice as long as normal ground, 0.5: preferred)." },
		{ "NavModifierComponent", "useOwnerShape",	"Uses the shape of the actor's sprite or body (off: the box or circle below)." },
		{ "NavModifierComponent", "shape",			"Box or circle." },
		{ "NavModifierComponent", "size",			"Size of the box, in pixels." },
		{ "NavModifierComponent", "radius",			"Radius of the circle, in pixels." },
		{ "NavLinkComponent", "startOffset",		"Start of the link (jump, ladder, teleporter) from the actor's position, in pixels." },
		{ "NavLinkComponent", "endOffset",			"End of the link from the actor's position, in pixels." },
		{ "NavLinkComponent", "bidirectional",		"Usable both ways (off: from start to end only)." },
		{ "NavLinkComponent", "cost",				"Cost of taking the link, compared to walking the same distance." },
		{ "NavAgentComponent", "speed",				"Top speed, pixels per second." },
		{ "NavAgentComponent", "acceleration",		"Pixels per second per second (0: at full speed at once)." },
		{ "NavAgentComponent", "stoppingDistance",	"Arrived when this close to the goal, in pixels." },
		{ "NavAgentComponent", "radius",			"Size of the agent: picks the mesh and the room it takes when avoiding others." },
		{ "NavAgentComponent", "rotateToMovement",	"Turns the actor toward where it goes." },
		{ "NavAgentComponent", "rotationSpeed",		"Turning speed, degrees per second." },
		{ "NavAgentComponent", "avoidance",			"Steers around the other agents." },
		{ "NavAgentComponent", "repathInterval",	"Seconds between two new paths while following a moving actor." },
		{ "NavAgentComponent", "linkMode",			"How links are taken: moving along them, or teleporting to their end." },
		{ "NavAgentComponent", "onArrived",			"Functions called when it reaches its goal." },
		{ "NavAgentComponent", "onFailed",			"Functions called when no path exists." },
		{ "NavTestComponent", "goalOffset",			"The goal of the test path, from the actor's position." },
		{ "NavTestComponent", "agentRadius",		"Radius of the agent the path is made for." },
		{ "NavTestComponent", "pathLength",			"Length of the path found, in pixels (read only)." },
		{ "NavTestComponent", "reachable",			"Whether the goal can be reached (read only)." },

		// ================= Network =================
		{ "NetworkSyncComponent", "networkId",		"Identifies the actor on every machine. 0: made from the actor's name (give synced actors unique names)." },
		{ "NetworkSyncComponent", "syncPosition",	"Shares the position." },
		{ "NetworkSyncComponent", "syncRotation",	"Shares the rotation." },
		{ "NetworkSyncComponent", "syncScale",		"Shares the scale." },
		{ "NetworkSyncComponent", "sendRate",		"How many times per second the owner sends its state." },
		{ "NetworkSyncComponent", "smoothing",		"The copies glide to the new state instead of jumping." },
		{ "NetworkSyncComponent", "reliable",		"Sends through TCP (never lost, but slower) instead of UDP." },
		{ "NetworkSyncComponent", "properties",		"More values to share: \"ClassName.property; ClassName.property\" (the actor's class or one of its components)." },
		{ "NetworkEventsComponent", "onHosted",		"Functions called when this machine starts hosting a game." },
		{ "NetworkEventsComponent", "onConnected",	"Functions called when this machine joined a game." },
		{ "NetworkEventsComponent", "onConnectionFailed", "Functions called when joining a game failed." },
		{ "NetworkEventsComponent", "onDisconnected", "Functions called when the connection is lost or closed." },
		{ "NetworkEventsComponent", "onPlayerJoined", "Functions called when another player joins (host)." },
		{ "NetworkEventsComponent", "onPlayerLeft",	"Functions called when a player leaves." },
		{ "NetworkEventsComponent", "onSharedChanged", "Functions called when a shared value changes." },
		{ "NetworkEventsComponent", "onLanGameFound", "Functions called when a game is found on the local network." },
		{ "NetworkEventsComponent", "messages",		"Network messages (by name) and the functions each one calls when it arrives." },

		// ================= HUD widgets =================
		{ "DiegeticWidget", "screenPosition",		"Where it stays on the screen, in window pixels." },
		{ "DiegeticWidget", "screenRotation",		"Rotation on the screen, in degrees." },
		{ "ButtonWidget", "action",					"What a click does without code: nothing, open a scene, or quit the game." },
		{ "ButtonWidget", "targetScene",			"The scene opened by a click (action: Open scene)." },
		{ "ControlWidget", "size",					"Width and height in HUD pixels (1920 x 1080), before the scale." },
		{ "ControlWidget", "backgroundColor",		"Color of the background (alpha 0: none)." },
		{ "ControlWidget", "outlineColor",			"Color of the outline." },
		{ "ControlWidget", "outlineThickness",		"Thickness of the outline, in pixels (0: none)." },
		{ "PanelWidget", "padding",					"Space between the edge of the panel and its children, in pixels." },
		{ "PanelWidget", "spacing",					"Space between two children, in pixels." },
		{ "PanelWidget", "alignment",				"Where the children are placed across the panel: start, center or end." },
		{ "PanelWidget", "fitContent",				"The size follows the children (with the padding) instead of the size property." },
		{ "BoxWidget", "justify",					"Where the children are placed along the box: start, center or end." },
		{ "GridWidget", "columns",					"Number of cells in a row." },
		{ "GridWidget", "cellSize",					"Size of a cell in pixels (0: the size of the biggest child)." },
		{ "ScrollBoxWidget", "scroll",				"How far the content is scrolled, in pixels." },
		{ "ScrollBoxWidget", "scrollSpeed",			"Pixels scrolled per turn of the mouse wheel." },
		{ "ScrollBoxWidget", "showScrollBar",		"Shows a scroll bar when the content is longer than the box." },
		{ "ScrollBoxWidget", "scrollBarColor",		"Color of the scroll bar." },
		{ "ProgressBarWidget", "value",				"How full the bar is, from 0 to 1." },
		{ "ProgressBarWidget", "fillColor",			"Color of the filled part." },
		{ "ProgressBarWidget", "direction",			"The side the bar fills from." },
		{ "ProgressBarWidget", "showText",			"Writes the percentage on the bar." },
		{ "SliderWidget", "minValue",				"Value at the start of the track." },
		{ "SliderWidget", "maxValue",				"Value at the end of the track." },
		{ "SliderWidget", "step",					"The value moves by this much (0: any value)." },
		{ "SliderWidget", "value",					"The current value." },
		{ "SliderWidget", "vertical",				"A vertical slider (bottom = minValue)." },
		{ "SliderWidget", "trackColor",				"Color of the track." },
		{ "SliderWidget", "fillColor",				"Color of the track up to the handle." },
		{ "SliderWidget", "handleColor",			"Color of the handle." },
		{ "SliderWidget", "handleSize",				"Size of the handle, in pixels." },
		{ "SliderWidget", "onValueChanged",			"Functions called when the value changes." },
		{ "CheckBoxWidget", "text",					"The text next to the box." },
		{ "CheckBoxWidget", "group",				"Not empty: a radio button. Checking one unchecks the others of the same group." },
		{ "CheckBoxWidget", "checked",				"Whether the box is checked." },
		{ "CheckBoxWidget", "boxColor",				"Color of the box." },
		{ "CheckBoxWidget", "checkColor",			"Color of the check mark." },
		{ "CheckBoxWidget", "onChecked",			"Functions called when it gets checked." },
		{ "CheckBoxWidget", "onUnchecked",			"Functions called when it gets unchecked." },
		{ "TextEntryWidget", "maxLength",			"Most characters that can be typed (0: no limit)." },
		{ "TextEntryWidget", "text",				"The text typed." },
		{ "TextEntryWidget", "placeholder",			"Grey text shown while it is empty." },
		{ "TextEntryWidget", "password",			"Shows * instead of the characters." },
		{ "TextEntryWidget", "placeholderColor",	"Color of the placeholder text." },
		{ "TextEntryWidget", "focusColor",			"Color of the outline while typing in it." },
		{ "TextEntryWidget", "onTextChanged",		"Functions called at each change of the text." },
		{ "TextEntryWidget", "onSubmit",			"Functions called when Enter is pressed." },
		{ "DropdownWidget", "options",				"The choices, separated by ';' (Easy;Normal;Hard)." },
		{ "DropdownWidget", "selected",				"Index of the chosen option (0 = the first)." },
		{ "DropdownWidget", "itemColor",			"Background color of the options in the open list." },
		{ "DropdownWidget", "hoverColor",			"Color of the option under the mouse." },
		{ "DropdownWidget", "onSelectionChanged",	"Functions called when another option is chosen." },

		// ================= Settings =================
		{ "LoggerSettings", "verboseLogging",		"Logs the Verbose messages (repeated details: component added, property edited...)." },
		{ "LoggerSettings", "veryVerboseLogging",	"Logs the VeryVerbose messages too (very frequent: collision exits, drags...)." },
		{ "LoggerSettings", "colorText",			"Colors the lines of the console window by importance." },
		{ "LoggerSettings", "playSounds",			"Plays a sound for the messages below." },
		{ "LoggerSettings", "messageSound",			"A sound for each Display message." },
		{ "LoggerSettings", "warningSound",			"A sound for each warning." },
		{ "LoggerSettings", "errorSound",			"A sound for each error." },
		{ "LoggerSettings", "fatalSound",			"A sound for a fatal error." },
		{ "PhysicsSettings", "gravity",				"Gravity of the world, pixels per second per second (positive y: down)." },
		{ "PhysicsSettings", "subSteps",			"Box2D sub-steps per step: more is more stable (stacks, joints) and slower." },
		{ "PhysicsSettings", "sleeping",			"Bodies at rest fall asleep (not simulated) until touched. Saves time." },
		{ "PhysicsSettings", "continuous",			"Fast bodies cannot go through static bodies (walls)." },
		{ "PhysicsSettings", "warmStarting",		"Reuses the last step's contact forces: more stable stacks. Leave on." },
		{ "PhysicsSettings", "maxLinearSpeed",		"Speed limit of every body, meters per second (1 m = 100 px)." },
		{ "PhysicsSettings", "restitutionThreshold", "Slower than this (m/s), a hit does not bounce (stops jitter)." },
		{ "PhysicsSettings", "hitEventThreshold",	"A hit faster than this (m/s) fires onHit." },
		{ "PhysicsSettings", "contactHertz",		"Stiffness of the contacts (higher: harder, less overlap)." },
		{ "PhysicsSettings", "contactDampingRatio",	"Bounciness damping of the contacts (higher: less bounce when pushed apart)." },
		{ "PhysicsSettings", "maxContactPushSpeed",	"Fastest speed (m/s) overlapping bodies are pushed apart at." },
		{ "TimeSettings", "timeScale",				"Speed of the game time (0.5: slow motion, 2: twice as fast)." },
		{ "TimeSettings", "maxFrameRate",			"Frames per second at most (0: no limit)." },
		{ "WindowSettings", "verticalSync",			"Waits for the screen refresh: no tearing, frame rate capped at the screen's." },
		{ "AudioSettings", "globalVolume",			"Volume of every sound and music, 0 to 100." },
		{ "ShipSettings", "startScene",				"The scene the game (and the editor) opens first." },
		{ "ShipSettings", "gameName",				"Name of the game: the window title and the name of the packaged files." },
		{ "ShipSettings", "windowMode",				"How the packaged game opens: borderless at the desktop size, in a window, or fullscreen." },
		{ "ShipSettings", "windowWidth",			"Width of the window (Windowed / Fullscreen), in pixels." },
		{ "ShipSettings", "windowHeight",			"Height of the window (Windowed / Fullscreen), in pixels." },
		{ "ShipSettings", "showSplash",				"Shows the splash screen when the packaged game starts." },
		{ "ShipSettings", "icon",					"Icon of the game's exe and window (Content/Textures; none: the Krampus logo)." },
		{ "ShipSettings", "packageFolder",			"Where File > Package Game writes the game (empty: Bin/windows-x64/Ship/Package)." },
		{ "NetworkSettings", "port",				"TCP / UDP port the host listens on." },
		{ "NetworkSettings", "address",				"Address of the host to join (IP or name)." },
		{ "NetworkSettings", "playerName",			"Name of this player, seen by the others." },
		{ "NetworkSettings", "maxClients",			"Most players that can join a hosted game (the host not counted)." },
		{ "NetworkSettings", "timeout",				"Seconds without news before a connection is dropped." },
		{ "NetworkSettings", "discoveryPort",		"UDP port used to find games on the local network." },
		{ "NetworkSettings", "lanVisible",			"A hosted game answers the local network searches." },
		{ "NetworkSettings", "steamEnabled",		"Uses Steam (lobbies, invites, P2P) when Steam is running." },
		{ "NetworkSettings", "steamAppId",			"The Steam AppID of the game (480 = Valve's test app)." },
		{ "NetworkSettings", "steamFriendsOnly",	"Steam lobbies are visible to friends only." },
	};

	// "A|B|C" -> each name.
	std::vector<std::string> SplitClasses(const std::string& _text)
	{
		std::vector<std::string> _names;
		size_t _start = 0;
		while (_start <= _text.size())
		{
			const size_t _bar = _text.find('|', _start);
			_names.push_back(_text.substr(_start, _bar == std::string::npos ? std::string::npos : _bar - _start));
			if (_bar == std::string::npos) break;
			_start = _bar + 1;
		}
		return _names;
	}
}

namespace Krampus::EngineClassHelpers
{
	void RegisterTooltips()
	{
		const std::vector<ClassInfo*> _classes = ClassRegistry::GetAllClasses();
		std::vector<Tooltip> _all(std::begin(TOOLTIPS), std::end(TOOLTIPS));
		const std::span<const Tooltip> _movement = MovementTooltips();
		_all.insert(_all.end(), _movement.begin(), _movement.end());
		const std::span<const Tooltip> _joints = JointTooltips();
		_all.insert(_all.end(), _joints.begin(), _joints.end());
		const std::span<const Tooltip> _forces = ForceTooltips();
		_all.insert(_all.end(), _forces.begin(), _forces.end());
		for (const Tooltip& _tooltip : _all)
		{
			if (std::string(_tooltip.classes) == "*") continue;
			for (const std::string& _name : SplitClasses(_tooltip.classes))
			{
				ClassInfo* _class = ClassRegistry::Find(_name);
				if (!_class || !_class->SetPropertyTooltip(_tooltip.property, _tooltip.text))
					LOG_WARNING(std::string("Tooltips: ") + _name + "." + _tooltip.property + " does not exist (EngineClassesTooltips.cpp)");
			}
		}

		// Generic ones, then the list of what is still missing. Only the engine's classes: a script class is built later (KTOOLTIP).
		std::string _missing;
		int _missingCount = 0;
		for (ClassInfo* _class : _classes)
		{
			if (_class->HasDeclarers()) continue;
			for (const Tooltip& _tooltip : _all)
				if (std::string(_tooltip.classes) == "*") _class->SetPropertyTooltip(_tooltip.property, _tooltip.text, true);
			for (const PropertyInfo& _property : _class->GetOwnProperties())
				if (_property.tooltip.empty()) { _missing += " " + _class->name + "." + _property.name; ++_missingCount; }
		}
		if (_missingCount > 0)
			LOG(VerbosityType::Log, "Tooltips: " + std::to_string(_missingCount) + " engine properties have no tooltip:" + _missing);
	}
}
