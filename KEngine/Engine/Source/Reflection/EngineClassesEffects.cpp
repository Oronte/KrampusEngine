#include "EngineClassHelpers.h"

using namespace Krampus;
using namespace Krampus::EngineClassHelpers;

namespace Krampus::EngineClassHelpers
{
	void RegisterEffectClasses()
	{

	{
		ClassInfo& _info = Describe("ParticleComponent", "Component");
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<ParticleComponent>(); };

		// The preset first: loading a scene applies it, then the saved values that were changed after it.
		_info.AddAccessor<ParticleComponent, int>("preset",
			[](ParticleComponent& _c) { return static_cast<int>(_c.GetPreset()); },
			[](ParticleComponent& _c, const int& _v) { if (_v != static_cast<int>(_c.GetPreset())) _c.ApplyPreset(static_cast<ParticlePreset>(std::clamp(_v, 0, 8))); }, 0.f, 8.f).Tooltip("A ready-made effect. Changing a value below makes it Custom.").Type(PropertyType::Enum, { "Custom", "Fire", "Smoke", "Sparks", "Explosion", "Snow", "Rain", "Magic", "Blood" });

		_info.AddAccessor<ParticleComponent, std::string>("presetFile",
			[](ParticleComponent& _c) { return _c.GetPresetFile(); },
			[](ParticleComponent& _c, const std::string& _v) { if (_v != _c.GetPresetFile()) _c.SetPresetFile(_v); }).Tooltip("A particle preset file (.kparticles) made in the Content browser: its values replace the ones below, and again each time it is saved.").Type(PropertyType::Asset, { ".kparticles", "(none)" });

		// Emission
		AddParticleProperty(_info, "playOnStart", &ParticleSettings::playOnStart).Tooltip("Starts emitting when the game starts.");
		AddParticleProperty(_info, "looping", &ParticleSettings::looping).Tooltip("Starts a new cycle when one ends (off: plays one cycle).");
		AddParticleProperty(_info, "duration", &ParticleSettings::duration, 0.01f, 60.f).Tooltip("Seconds of one cycle: a burst at its start, then 'rate' particles per second.");		// seconds of one cycle
		AddParticleProperty(_info, "rate", &ParticleSettings::rate, 0.f, 5000.f).Tooltip("Particles per second during a cycle.");				// particles per second
		AddParticleProperty(_info, "rateOverCycle", &ParticleSettings::rateOverCycle).Tooltip("Optional Float curve: rate is multiplied by it along one cycle (curve time 0 = start, 1 = end of the cycle). None: a steady rate.");
		AddParticleProperty(_info, "burst", &ParticleSettings::burst, 0.f, 10000.f).Tooltip("Particles at once at the start of each cycle.");			// at the start of each cycle
		AddParticleProperty(_info, "maxParticles", &ParticleSettings::maxParticles, 1.f, 50000.f).Tooltip("Size of the pool, reserved once: a full pool emits nothing more.");
		AddParticleProperty(_info, "worldSpace", &ParticleSettings::worldSpace).Tooltip("Particles stay where they were born when the actor moves (off: they follow it).");
		_info.AddProperty<ParticleComponent, bool>("previewInEditor", &ParticleComponent::previewInEditor).Tooltip("Plays in the Viewport while editing.");
		_info.AddProperty<ParticleComponent, bool>("destroyOwnerWhenDone", &ParticleComponent::destroyOwnerWhenDone).Tooltip("Destroys the actor when the effect has ended (not looping) and its last particle is gone.");

		// Shape of the emitter
		AddParticleProperty(_info, "shape", &ParticleSettings::shape, 0.f, 3.f).Tooltip("Where particles are born: a point, in a circle, in a rectangle or on a line.").Type(PropertyType::Enum, { "Point", "Circle", "Rectangle", "Line" });
		AddParticleProperty(_info, "shapeRadius", &ParticleSettings::shapeRadius, 0.f, 5000.f).Tooltip("Radius of the circle they are born in, in pixels.").VisibleIf<ParticleComponent>([](ParticleComponent& _c) { return ParticleShapeOf(_c) == ParticleShape::Circle; });
		AddParticleProperty(_info, "shapeSize", &ParticleSettings::shapeSize).Tooltip("Size of the rectangle (or length of the line) they are born in, in pixels.").VisibleIf<ParticleComponent>([](ParticleComponent& _c) { return ParticleShapeOf(_c) == ParticleShape::Rectangle || ParticleShapeOf(_c) == ParticleShape::Line; });
		AddParticleProperty(_info, "fromEdge", &ParticleSettings::fromEdge).Tooltip("Born on the outline of the shape instead of inside.").VisibleIf<ParticleComponent>([](ParticleComponent& _c) { return ParticleShapeOf(_c) == ParticleShape::Circle || ParticleShapeOf(_c) == ParticleShape::Rectangle; });
		AddParticleProperty(_info, "radial", &ParticleSettings::radial).Tooltip("Thrown away from the center (explosions) instead of along 'direction'.");					// thrown away from the center

		// At birth
		AddParticleProperty(_info, "lifetimeMin", &ParticleSettings::lifetimeMin, 0.01f, 60.f).Tooltip("Shortest life of a particle, in seconds.");
		AddParticleProperty(_info, "lifetimeMax", &ParticleSettings::lifetimeMax, 0.01f, 60.f).Tooltip("Longest life of a particle, in seconds.");
		AddParticleProperty(_info, "speedMin", &ParticleSettings::speedMin).Tooltip("Slowest speed at birth, pixels per second.");
		AddParticleProperty(_info, "speedMax", &ParticleSettings::speedMax).Tooltip("Fastest speed at birth, pixels per second.");
		AddParticleProperty(_info, "direction", &ParticleSettings::direction, -360.f, 360.f).Tooltip("Direction they are thrown in, in degrees (0 right, 90 down, -90 up).").VisibleIf<ParticleComponent>([](ParticleComponent& _c) { return !_c.Settings().radial; });	// degrees, -90 = up
		AddParticleProperty(_info, "spread", &ParticleSettings::spread, 0.f, 360.f).Tooltip("Total angle of the cone around 'direction', in degrees (360: all around).").VisibleIf<ParticleComponent>([](ParticleComponent& _c) { return !_c.Settings().radial; });	// degrees of the cone
		AddParticleProperty(_info, "sizeStart", &ParticleSettings::sizeStart, 0.f, 2000.f).Tooltip("Size of a particle at birth, in pixels.");
		AddParticleProperty(_info, "sizeEnd", &ParticleSettings::sizeEnd, 0.f, 2000.f).Tooltip("Size of a particle when it dies, in pixels.");
		AddParticleProperty(_info, "sizeRandom", &ParticleSettings::sizeRandom, 0.f, 1.f).Tooltip("0: all the same size, 0.5: from half to full size.");
		AddParticleProperty(_info, "rotationMin", &ParticleSettings::rotationMin, -360.f, 360.f).Tooltip("Smallest rotation at birth, in degrees.");
		AddParticleProperty(_info, "rotationMax", &ParticleSettings::rotationMax, -360.f, 360.f).Tooltip("Biggest rotation at birth, in degrees.");
		AddParticleProperty(_info, "spinMin", &ParticleSettings::spinMin).Tooltip("Slowest spin, degrees per second.");						// degrees per second
		AddParticleProperty(_info, "spinMax", &ParticleSettings::spinMax).Tooltip("Fastest spin, degrees per second.");
		AddParticleProperty(_info, "colorStart", &ParticleSettings::colorStart).Tooltip("Color at birth.");
		AddParticleProperty(_info, "colorEnd", &ParticleSettings::colorEnd).Tooltip("Color when it dies (alpha 0: fades out).");					// alpha 0: fades out
		AddParticleProperty(_info, "sizeOverLife", &ParticleSettings::sizeOverLife).Tooltip("Optional Float curve: how the size goes from sizeStart (value 0) to sizeEnd (value 1) along the life (curve time 0 = birth, 1 = death). None: a straight line.");
		AddParticleProperty(_info, "colorOverLife", &ParticleSettings::colorOverLife).Tooltip("Optional LinearColor curve: the color along the life (curve time 0 = birth, 1 = death). Replaces colorStart and colorEnd.");

		// During their life
		AddParticleProperty(_info, "gravity", &ParticleSettings::gravity).Tooltip("Acceleration during the life, pixels per second per second (negative y: rises).");
		AddParticleProperty(_info, "drag", &ParticleSettings::drag, 0.f, 20.f).Tooltip("Speed lost per second (0: none, 3: stops quickly).");
		AddParticleProperty(_info, "stretch", &ParticleSettings::stretch, 0.f, 1.f).Tooltip("Stretched along the speed (rain, sparks): extra length = speed x stretch.");			// streaks along the speed

		// Marks on the actors that have a StainComponent
		const auto _stains = [](ParticleComponent& _c) { return _c.Settings().stainMode != static_cast<int>(ParticleStainMode::None); };
		AddParticleProperty(_info, "stainMode", &ParticleSettings::stainMode, 0.f, 2.f).Tooltip("Marks left on actors that have a StainComponent: none, where a particle dies, or where it hits (it stops there).").Type(PropertyType::Enum, { "None", "On death", "On hit (stops there)" });
		AddParticleProperty(_info, "stainColor", &ParticleSettings::stainColor).Tooltip("Color of the marks.").VisibleIf<ParticleComponent>(_stains);
		AddParticleProperty(_info, "stainSize", &ParticleSettings::stainSize, 0.5f, 500.f).Tooltip("Radius of a mark, in pixels.").VisibleIf<ParticleComponent>(_stains);	// radius in pixels
		AddParticleProperty(_info, "stainStyle", &ParticleSettings::stainStyle, 0.f, 2.f).Tooltip("Look of the marks: soft, splat, scorch.").Type(PropertyType::Enum, { "Soft", "Splat", "Scorch" }).VisibleIf<ParticleComponent>(_stains);
		AddParticleProperty(_info, "stainChance", &ParticleSettings::stainChance, 0.f, 1.f).Tooltip("Part of the particles that leave a mark (fewer marks, less work).").VisibleIf<ParticleComponent>(_stains);

		// Look
		AddParticleProperty(_info, "texture", &ParticleSettings::texture).Tooltip("Picture of a particle (Content/Textures); none: a soft round dot.").Type(PropertyType::Texture, { "(soft dot)" });	// the name of the empty choice
		AddParticleProperty(_info, "blend", &ParticleSettings::blend, 0.f, 1.f).Tooltip("Alpha: normal. Add: colors add up (glow, fire, sparks).").Type(PropertyType::Enum, { "Alpha", "Add (glow)" });
		AddDrawableProperties<ParticleComponent>(_info);

		_info.AddFunction<ParticleComponent>("Play", [](ParticleComponent& _c) { _c.Play(); });
		_info.AddFunction<ParticleComponent>("Stop", [](ParticleComponent& _c) { _c.Stop(); });
		_info.AddFunction<ParticleComponent>("Restart", [](ParticleComponent& _c) { _c.Restart(); });
		_info.AddFunction<ParticleComponent, int>("Burst", [](ParticleComponent& _c, const int& _count) { _c.Burst(_count); });
	}

	{
		ClassInfo& _info = Describe("StainComponent", "Component");	// lets particles and code mark the actor's sprite
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<StainComponent>(); };
		_info.AddProperty<StainComponent, float>("resolution", &StainComponent::resolution, 0.05f, 4.f).Tooltip("Pixels of the marks picture per pixel of the sprite (lower: less memory, softer marks).");
		_info.AddProperty<StainComponent, float>("fadeSpeed", &StainComponent::fadeSpeed, 0.f, 5.f).Tooltip("How fast the marks fade, per second (0: they stay).");	// 0: marks stay
		_info.AddProperty<StainComponent, float>("strength", &StainComponent::strength, 0.f, 1.f).Tooltip("Multiplies the opacity of every mark it gets (0: it cannot be marked).");
		_info.AddFunction<StainComponent>("Clear", [](StainComponent& _c) { _c.Clear(); });
	}

	{
		ClassInfo& _info = Describe("AudioListenerComponent", "Component");
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<AudioListenerComponent>(); };
		_info.AddAccessor<AudioListenerComponent, bool>("topView",
			[](AudioListenerComponent& _c) { return static_cast<bool>(_c.IsTopView()); },
			[](AudioListenerComponent& _c, const bool& _v) { _c.SetTopView(_v); }).Tooltip("Top-down game: sounds are placed on the plane (off: side view, left / right only).");
		_info.AddAccessor<AudioListenerComponent, bool>("listening",
			[](AudioListenerComponent& _c) { return static_cast<bool>(_c.AudioListenerComponent::IsActive()); },
			[](AudioListenerComponent& _c, const bool& _v) { _c.AudioListenerComponent::SetActive(_v); }).Tooltip("This actor is the ears of the game (one listener at a time).");

		// The hearing cone (SetCone takes the three together): sound inside the inner angle is heard fully, outside the outer angle at outerGain.
		_info.AddAccessor<AudioListenerComponent, float>("coneInnerAngle",		// degrees
			[](AudioListenerComponent& _c) { return _c.GetCone().innerAngle.asDegrees(); },
			[](AudioListenerComponent& _c, const float& _v) { sf::Listener::Cone _cone = _c.GetCone(); _cone.innerAngle = sf::degrees(std::clamp(_v, 0.f, 360.f)); _c.SetCone(_cone); }, 0.f, 360.f).Tooltip("Degrees in front of the listener where sounds have their full volume.");
		_info.AddAccessor<AudioListenerComponent, float>("coneOuterAngle",		// degrees
			[](AudioListenerComponent& _c) { return _c.GetCone().outerAngle.asDegrees(); },
			[](AudioListenerComponent& _c, const float& _v) { sf::Listener::Cone _cone = _c.GetCone(); _cone.outerAngle = sf::degrees(std::clamp(_v, 0.f, 360.f)); _c.SetCone(_cone); }, 0.f, 360.f).Tooltip("Degrees in front of the listener outside which sounds have the outer gain.");
		_info.AddAccessor<AudioListenerComponent, float>("coneOuterGain",		// 0 silent, 1 full volume
			[](AudioListenerComponent& _c) { return _c.GetCone().outerGain; },
			[](AudioListenerComponent& _c, const float& _v) { sf::Listener::Cone _cone = _c.GetCone(); _cone.outerGain = std::clamp(_v, 0.f, 1.f); _c.SetCone(_cone); }, 0.f, 1.f).Tooltip("Volume of the sounds behind the listener (0 silent, 1 full volume).");
		AddDebugProperty<AudioListenerComponent>(_info).Tooltip("Draws a debug outline of this component in the Viewport (Debug builds only, in the editor too).");	// the cone and its direction
	}

	{
		ClassInfo& _info = Describe("SpatialSoundComponent", "Component");
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<SpatialSoundComponent>(); };
		_info.AddAccessor<SpatialSoundComponent, std::string>("sound",
			[](SpatialSoundComponent& _c) { return _c.soundFile.empty() ? std::string() : _c.soundFile + (_c.soundType == AudioExtensionType::WAV ? ".wav" : ".mp3"); },
			[](SpatialSoundComponent& _c, const std::string& _v)
			{
				const bool _hasExtension = _v.size() > 4 && _v[_v.size() - 4] == '.';
				const bool _wav = _hasExtension && (_v.compare(_v.size() - 4, 4, ".wav") == 0 || _v.compare(_v.size() - 4, 4, ".WAV") == 0);
				_c.SetSoundFile(String(_hasExtension ? _v.substr(0, _v.size() - 4) : _v), _wav ? AudioExtensionType::WAV : AudioExtensionType::MP3);
			}).Tooltip("The sound file (Content/Audio).").Type(PropertyType::Sound);
		_info.AddAccessor<SpatialSoundComponent, float>("volume",
			[](SpatialSoundComponent& _c) { return _c.GetVolume(); },
			[](SpatialSoundComponent& _c, const float& _v) { _c.SetVolume(_v); }, 0.f, 100.f).Tooltip("Volume, 0 to 100.");
		_info.AddAccessor<SpatialSoundComponent, bool>("loop",
			[](SpatialSoundComponent& _c) { return _c.GetSound().IsLooping(); },
			[](SpatialSoundComponent& _c, const bool& _v) { _c.GetSound().SetLoop(_v); }).Tooltip("Plays again from the start when it ends.");
		_info.AddAccessor<SpatialSoundComponent, float>("pitch",
			[](SpatialSoundComponent& _c) { return _c.GetSound().GetPitch(); },
			[](SpatialSoundComponent& _c, const float& _v) { _c.GetSound().SetPitch(std::max(0.01f, _v)); }).Tooltip("Speed and height of the sound (1 normal, 2 one octave higher).");
		_info.AddAccessor<SpatialSoundComponent, float>("attenuation",
			[](SpatialSoundComponent& _c) { return _c.GetAttenuation(); },
			[](SpatialSoundComponent& _c, const float& _v) { _c.SetAttenuation(_v); }).Tooltip("How fast the volume drops with the distance to the listener (0: same volume everywhere). Hidden when attenuationCurve is set.").VisibleIf<SpatialSoundComponent>([](SpatialSoundComponent& _c) { return _c.attenuationCurve.name.empty(); });
		_info.AddProperty<SpatialSoundComponent, CurveFloat>("attenuationCurve", &SpatialSoundComponent::attenuationCurve).Tooltip("Optional Float curve that replaces attenuation while playing: time = distance to the listener in pixels, value = part of the volume heard (1 all, 0 silent).");
		_info.AddProperty<SpatialSoundComponent, Bool>("isTopDown", &SpatialSoundComponent::isTopDown).Tooltip("Placed for a top-down game (off: side view).");
		_info.AddProperty<SpatialSoundComponent, Bool>("playOnBeginPlay", &SpatialSoundComponent::playOnBeginPlay).Tooltip("Starts playing when the game starts.");
	}

	{
		ClassInfo& _info = Describe("AnimationComponent", "Component");
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<AnimationComponent>(); };
		AddAnimationProperties<AnimationComponent>(_info);
	}

	{
		ClassInfo& _info = Describe("AnimationComponentSM", "Component");
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<AnimationComponentSM>(); };
		AddAnimationProperties<AnimationComponentSM>(_info);
		_info.AddAccessor<AnimationComponentSM, std::string>("animationGraph",
			[](AnimationComponentSM& _c) { return std::string(_c.animationGraph); },
			[](AnimationComponentSM& _c, const std::string& _v) { _c.animationGraph = String(_v); _c.ApplyGraph(); }).Tooltip("An animation graph file (.kanimgraph, made in the Animation Graph): its parameters and transitions are used instead of the component's own graph.").Type(PropertyType::Asset, { ".kanimgraph", "(own graph)" });
		_info.AddAccessor<AnimationComponentSM, std::string>("graph",		// edited in the Animation Graph window
			[](AnimationComponentSM& _c) { return AnimationGraph::Encode(_c.graph); },
			[](AnimationComponentSM& _c, const std::string& _v) { _c.graph = AnimationGraph::Decode(_v); _c.ResetParameters(); }).Tooltip("The state machine (states, parameters, transitions), edited in Tools > Animation Graph.").VisibleIf<AnimationComponentSM>([](AnimationComponentSM&) { return false; });
		_info.AddFunction<AnimationComponentSM, std::string>("SetTrigger", [](AnimationComponentSM& _c, const std::string& _name) { _c.SetTrigger(_name); });
		_info.AddFunction<AnimationComponentSM, std::string>("PlayAnimation", [](AnimationComponentSM& _c, const std::string& _name) { _c.PlayAnimation(String(_name)); });
		// "name=value" (jump=1, speed=2.5): one argument only for the event lists.
		_info.AddFunction<AnimationComponentSM, std::string>("SetParameter", [](AnimationComponentSM& _c, const std::string& _text)
		{
			const size_t _equal = _text.find('=');
			if (_equal == std::string::npos) { LOG_WARNING("SetParameter: write name=value, e.g. jump=1"); return; }
			const std::string _name = _text.substr(0, _equal);
			const float _value = std::strtof(_text.c_str() + _equal + 1, nullptr);
			const AnimationParameter* _parameter = _c.graph.FindParameter(_name);
			if (_parameter && _parameter->type == static_cast<int>(AnimationParameterType::Int)) _c.SetInt(_name, static_cast<int>(std::round(_value)));
			else if (_parameter && _parameter->type == static_cast<int>(AnimationParameterType::Bool)) _c.SetBool(_name, _value != 0.f);
			else if (_parameter && _parameter->type == static_cast<int>(AnimationParameterType::Trigger)) { if (_value != 0.f) _c.SetTrigger(_name); else _c.ResetTrigger(_name); }
			else _c.SetFloat(_name, _value);
		});
	}

	{
		ClassInfo& _info = Describe("InputComponent", "Component");
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<InputComponent>(); };
		_info.AddAccessor<InputComponent, std::string>("bindings",
			[](InputComponent& _c) { return InputComponent::EncodeBindings(_c.bindings); },
			[](InputComponent& _c, const std::string& _v) { _c.bindings = InputComponent::DecodeBindings(_v); _c.ApplyBindings(); }).Tooltip("Inputs (key, mouse, gamepad, system) or input actions, and the functions each one calls.").Type(PropertyType::InputBindings);
		_info.AddProperty<InputComponent, std::string>("contexts", &InputComponent::contexts).Tooltip("Input contexts (Content/Input, comma separated) the player has while this actor plays: added when it starts, removed when it is destroyed.").Type(PropertyType::InputContexts);
		_info.AddAccessor<InputComponent, int>("playerIndex", [](InputComponent& _c) { return _c.playerIndex; },
			[](InputComponent& _c, const int& _v) { _c.playerIndex = _v; _c.ApplyBindings(); }, 0.f, 3.f).Tooltip("The local player whose actions this component listens to and gets the contexts (0 in a solo game).");
	}

	{
		using C = SkeletalComponent;
		ClassInfo& _info = Describe("SkeletalComponent", "Component");
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<C>(); };
		_info.AddAccessor<C, std::string>("skeleton",
			[](C& _c) { return _c.skeleton; },
			[](C& _c, const std::string& _v) { if (_v != _c.skeleton) _c.SetSkeleton(_v); }).Tooltip("A skeleton file (.kskel): bones, slots, skins and sockets, shared by every character that uses it.").Type(PropertyType::Asset, { SkeletonAsset::EXTENSION, "(none)" });
		_info.AddAccessor<C, std::string>("skins",
			[](C& _c) { return _c.skins; },
			[](C& _c, const std::string& _v) { if (_v != _c.skins) _c.SetSkins(_v); }).Tooltip("Skins worn, comma separated (\"Knight, Helmet\"): an attachment is taken from the last one that has it, then from the skin \"default\".");
		_info.AddAccessor<C, std::string>("animation", [](C& _c) { return _c.animation; }, [](C& _c, const std::string& _v) { _c.animation = _v; })
			.Tooltip("A skeletal animation (.kskanim) played when the game starts (if playOnStart).").Type(PropertyType::Asset, { SkeletalAnimation::EXTENSION, "(none)" });
		_info.AddAccessor<C, std::string>("controlRig", [](C& _c) { return _c.controlRig; }, [](C& _c, const std::string& _v) { if (_v != _c.controlRig) _c.SetControlRig(_v); })
			.Tooltip("A Control Rig (.krig) made for this skeleton: solved after the animation, before the skeleton's IK.").Type(PropertyType::Asset, { ControlRigAsset::EXTENSION, "(none)" });
		_info.AddProperty<C, bool>("playOnStart", &C::playOnStart).Tooltip("Plays the animation above when the game starts.");
		_info.AddAccessor<C, int>("playMode",
			[](C& _c) { return static_cast<int>(_c.playMode); },
			[](C& _c, const int& _v) { _c.playMode = static_cast<PlayMode>(std::clamp(_v, 0, 2)); }, 0.f, 2.f).Tooltip("At the end of the animation: stop (Once), start again (Loop) or turn back (PingPong).").Type(PropertyType::Enum, { "Once", "Loop", "PingPong" });
		_info.AddAccessor<C, float>("playbackSpeed", [](C& _c) { return _c.playbackSpeed; }, [](C& _c, const float& _v) { _c.SetPlaybackSpeed(_v); }, -10.f, 10.f)
			.Tooltip("Time scale of the animation: 1 normal, 0.5 half speed, negative backward.");
		AddDrawableProperties<C>(_info);
		_info.SetPropertyTooltip("useDebug", "Draws the bones (their color), the links to their parent (grey) and the sockets (yellow), in the editor too.");
		_info.AddFunction<C, std::string>("SetSkins", [](C& _c, const std::string& _v) { _c.SetSkins(_v); });
		_info.AddFunction<C, std::string>("PlayAnimation", [](C& _c, const std::string& _v) { _c.PlayAnimation(_v, 0.f, _c.playMode); });
		_info.AddFunction<C>("StopAnimation", [](C& _c) { _c.StopAnimation(); });
		// "control=value" (Grip=0.5) and "control=x y" (a position in the level): one argument only for the event lists.
		_info.AddFunction<C, std::string>("SetControl", [](C& _c, const std::string& _text)
		{
			const size_t _equal = _text.find('=');
			if (_equal == std::string::npos) { LOG_WARNING("SetControl: write control=value, e.g. Grip=0.5"); return; }
			_c.SetControlValue(_text.substr(0, _equal), std::strtof(_text.c_str() + _equal + 1, nullptr));
		});
		_info.AddFunction<C, std::string>("SetControlPosition", [](C& _c, const std::string& _text)
		{
			const size_t _equal = _text.find('=');
			float _x = 0.f, _y = 0.f;
			if (_equal == std::string::npos || std::sscanf(_text.c_str() + _equal + 1, "%f %f", &_x, &_y) != 2) { LOG_WARNING("SetControlPosition: write control=x y, e.g. Hand=120 40"); return; }
			_c.SetControlPosition(_text.substr(0, _equal), FVector2(_x, _y));
		});
		// "ik=mix" (ArmIK=0.5): FK/IK blend of a constraint for this character; one argument only for the event lists.
		_info.AddFunction<C, std::string>("SetIkMix", [](C& _c, const std::string& _text)
		{
			const size_t _equal = _text.find('=');
			if (_equal == std::string::npos) { LOG_WARNING("SetIkMix: write ik=mix, e.g. ArmIK=0.5"); return; }
			_c.SetIkMix(_text.substr(0, _equal), std::strtof(_text.c_str() + _equal + 1, nullptr));
		});
		_info.AddFunction<C>("PauseAnimation", [](C& _c) { _c.PauseAnimation(); });
		_info.AddFunction<C>("ResumeAnimation", [](C& _c) { _c.ResumeAnimation(); });
		// "slot=attachment" (one argument only for the event lists); "slot=" hides the slot.
		_info.AddFunction<C, std::string>("SetAttachment", [](C& _c, const std::string& _text)
		{
			const size_t _equal = _text.find('=');
			if (_equal == std::string::npos) { LOG_WARNING("SetAttachment: write slot=attachment, e.g. Weapon=Sword"); return; }
			_c.SetAttachment(_text.substr(0, _equal), _text.substr(_equal + 1));
		});
	}

	{
		using C = SocketAttachmentComponent;
		ClassInfo& _info = Describe("SocketAttachmentComponent", "Component");
		_info.componentFactory = [](Actor* _owner) -> Component* { return _owner->AddComponent<C>(); };
		_info.AddProperty<C, Actor*>("character", &C::character).Tooltip("The actor with the SkeletalComponent this actor is held by.");
		_info.AddProperty<C, std::string>("socket", &C::socket).Tooltip("Name of one of the character skeleton's sockets.");
		_info.AddProperty<C, bool>("followScale", &C::followScale).Tooltip("Also takes the socket's scale (a mirrored character mirrors this actor).");
		_info.AddFunction<C>("Detach", [](C& _c) { _c.Detach(); });
	}

	}
}
