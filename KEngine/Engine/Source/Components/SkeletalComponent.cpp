#include "SkeletalComponent.h"
#include "Actors/Actor.h"
#include "Core/TextAssets.h"
#include "Graphics/Window.h"
#include "Managers/TextureManager.h"
#include "Utilities/Debug/Debug.h"
#include "Skeletal/PoseOps.h"
#include <SFML/Graphics/RenderStates.hpp>
#include <SFML/Graphics/RenderTarget.hpp>
#include <SFML/Graphics/Texture.hpp>

using namespace Krampus;

namespace
{
	std::vector<std::string> SplitSkins(const std::string& _text)
	{
		std::vector<std::string> _names;
		size_t _from = 0;
		while (_from <= _text.size())
		{
			size_t _comma = _text.find(',', _from);
			if (_comma == std::string::npos) _comma = _text.size();
			std::string _name = _text.substr(_from, _comma - _from);
			const size_t _start = _name.find_first_not_of(" \t"), _end = _name.find_last_not_of(" \t");
			if (_start != std::string::npos) _names.push_back(_name.substr(_start, _end - _start + 1));
			_from = _comma + 1;
		}
		return _names;
	}
}

SkeletalComponent::SkeletalComponent(Actor* _owner) : DrawnComponent(_owner)
{
	name = NAME_OF(SkeletalComponent);
}

void SkeletalComponent::Construct()
{
	DrawnComponent::Construct();
	assetChangedHandle = TextAssets::OnChanged().AddListener([this](const std::string& _file)
	{
		if (!skeleton.empty() && _file == skeleton + SkeletonAsset::EXTENSION) { loadedSkeleton.clear(); Apply(); }
		else if (!controlRig.empty() && _file == controlRig + ControlRigAsset::EXTENSION) { BindRig(); UpdateWorld(); }
		else if (_file == currentAnimation + SkeletalAnimation::EXTENSION || _file == fadingAnimation + SkeletalAnimation::EXTENSION) Rebind();
	});
	Apply();
}

void SkeletalComponent::Deconstruct()
{
	assetChangedHandle = ListenerHandle();
	DrawnComponent::Deconstruct();
}

void SkeletalComponent::Apply()
{
	if (skeleton != loadedSkeleton || (!instance.GetAsset() && !skeleton.empty()))
	{
		loadedSkeleton = skeleton;
		instance.SetAsset(skeleton.empty() ? nullptr : SkeletonAsset::Shared(skeleton));
		Rebind();
	}
	BindRig();
	std::vector<std::string> _unknown;
	instance.SetSkins(SplitSkins(skins), &_unknown);
	for (const std::string& _skin : _unknown) LOG_WARNING(std::format("SkeletalComponent: skeleton \"{}\" has no skin \"{}\"", skeleton, _skin));
	UpdateWorld();
}

Affine2D SkeletalComponent::Root() const
{
	const Actor* _owner = GetOwner();
	BoneTransform _t;
	_t.position = _owner->GetPosition();
	_t.rotation = _owner->GetRotation().ToDegrees();
	_t.scale = _owner->GetScale();
	return Affine2D::FromBone(_t);
}

void SkeletalComponent::UpdateWorld()
{
	instance.UpdateWorld(Root(), &rig);		// the rig does nothing when it has no asset or a broken one
}

void SkeletalComponent::BindRig()
{
	// Bound again only when the rig file, or the skeleton it runs on, is another one (keeps the control values otherwise).
	std::shared_ptr<const ControlRigAsset> _asset = controlRig.empty() ? nullptr : ControlRigAsset::Shared(controlRig);
	const SkeletonAsset* _skeleton = instance.GetAsset();
	if (_asset == loadedRig && (!_asset || rig.GetSkeleton() == _skeleton)) return;
	loadedRig = _asset;
	if (!_asset || !_skeleton) { rig.SetAsset(nullptr, nullptr); return; }		// a missing or broken file is reported by Shared
	if (_asset->skeleton != skeleton)
	{
		LOG_WARNING(std::format("SkeletalComponent: rig \"{}\" is made for skeleton \"{}\", not \"{}\": not used", controlRig, _asset->skeleton, skeleton));
		rig.SetAsset(nullptr, nullptr);
		return;
	}
	// The instance's own skeleton: Shared() gives a new copy after any text asset is saved, and the rig runs only on the one it was bound to.
	if (!rig.SetAsset(_asset, instance.GetSharedAsset()))
		for (const std::string& _problem : rig.Problems()) LOG_WARNING(std::format("SkeletalComponent: rig \"{}\" does not run: {}", controlRig, _problem));
}

int SkeletalComponent::FindControl(const std::string& _name) const
{
	const int _i = rig.FindControl(_name);
	if (_i < 0) LOG_WARNING(std::format("SkeletalComponent: no control \"{}\" in rig \"{}\"", _name, controlRig));
	return _i;
}

bool SkeletalComponent::SetControlValue(const std::string& _control, float _value)
{
	const int _i = FindControl(_control);
	if (_i < 0) return false;
	if (rig.SetControlValue(_i, _value)) return true;
	LOG_WARNING(std::format("SkeletalComponent: control \"{}\" is not a Float, Integer or Bool control", _control));
	return false;
}

bool SkeletalComponent::SetControlVector(const std::string& _control, FVector2 _value)
{
	const int _i = FindControl(_control);
	if (_i < 0) return false;
	if (rig.SetControlVector(_i, _value)) return true;
	LOG_WARNING(std::format("SkeletalComponent: control \"{}\" is not a Vector control", _control));
	return false;
}

bool SkeletalComponent::SetControlTransform(const std::string& _control, const BoneTransform& _value)
{
	const int _i = FindControl(_control);
	if (_i < 0) return false;
	if (rig.SetControlTransform(_i, _value)) return true;
	LOG_WARNING(std::format("SkeletalComponent: control \"{}\" is not a transform control", _control));
	return false;
}

bool SkeletalComponent::SetControlPosition(const std::string& _control, FVector2 _worldPosition)
{
	const int _i = FindControl(_control);
	if (_i < 0) return false;
	Affine2D _global = rig.GetControlGlobal(_i);
	_global.tx = _worldPosition.x;
	_global.ty = _worldPosition.y;
	if (rig.SetControlGlobal(_i, _global)) return true;
	LOG_WARNING(std::format("SkeletalComponent: control \"{}\" is not a transform control", _control));
	return false;
}

void SkeletalComponent::BeginPlay()
{
	DrawnComponent::BeginPlay();
	if (playOnStart && !animation.empty()) PlayAnimation(animation, 0.f, playMode);
}

void SkeletalComponent::Tick(const Float& _deltaTime)
{
	DrawnComponent::Tick(_deltaTime);
	UpdateAnimation(_deltaTime);
	rig.Advance(_deltaTime);
	UpdateWorld();
	onPoseUpdated.Broadcast();
}

void SkeletalComponent::Rebind()
{
	// The playbacks keep their own copy of their animation: they go on with the new file from the same time.
	const auto _rebind = [&](AnimationBinding& _binding, AnimationPlayback& _playback, const std::string& _name)
	{
		if (_name.empty()) { _binding.Bind(nullptr, nullptr); return; }
		std::shared_ptr<const SkeletalAnimation> _animation = SkeletalAnimation::Shared(_name);
		if (_animation && _animation != _playback.GetAnimation())
		{
			const float _time = _playback.GetTime();
			const PlayMode _mode = _playback.mode;
			const float _speed = _playback.speed;
			_playback.Start(_animation, _mode, _time, fired);
			_playback.speed = _speed;
		}
		_binding.Bind(_playback.GetAnimation(), instance.GetAsset());
	};
	_rebind(binding, playback, currentAnimation);
	_rebind(fadingBinding, fading, fadingAnimation);
	Broadcast();
}

bool SkeletalComponent::PlayAnimation(const std::string& _name, float _crossfade, PlayMode _mode, float _startTime)
{
	std::shared_ptr<const SkeletalAnimation> _animation = SkeletalAnimation::Shared(_name);
	if (!_animation)
	{
		LOG_WARNING(std::format("SkeletalComponent: cannot play \"{}\" (missing or broken .kskanim)", _name));
		return false;
	}
	if (_crossfade > 0.f && playback.GetAnimation())
	{
		playback.EndStates(fired);		// the old animation's states end now: it is not heard any more
		fading = playback;
		fadingBinding = binding;
		fadingAnimation = currentAnimation;
		fadeTime = 0.f;
		fadeDuration = _crossfade;
		playback.Start(_animation, _mode, _startTime, discarded);
	}
	else
	{
		playback.Start(_animation, _mode, _startTime, fired);
		fading.Stop(discarded);
		fadingAnimation.clear();
		fadeDuration = 0.f;
	}
	playback.speed = playbackSpeed;
	currentAnimation = _name;
	finishedSent = false;
	binding.Bind(_animation, instance.GetAsset());
	if (binding.missing > 0) LOG_WARNING(std::format("SkeletalComponent: {} track(s) of \"{}\" target bones or slots \"{}\" does not have", binding.missing, _name, skeleton));
	Broadcast();
	return true;
}

void SkeletalComponent::StopAnimation()
{
	playback.Stop(fired);
	fading.Stop(discarded);
	fadingAnimation.clear();
	fadeDuration = 0.f;
	Broadcast();
}

void SkeletalComponent::SeekAnimation(float _time)
{
	playback.Seek(_time, fired);
	Broadcast();
}

void SkeletalComponent::UpdateAnimation(float _deltaTime)
{
	if (!binding.IsBound()) return;
	playback.Advance(_deltaTime, fired);
	std::vector<BoneTransform>& _pose = instance.GetPose();
	instance.ResetPose();
	binding.SampleBones(playback.GetTime(), _pose);

	const AnimationBinding* _slots = &binding;
	float _slotTime = playback.GetTime();
	if (fadeDuration > 0.f && fadingBinding.IsBound())
	{
		discarded.clear();
		fading.Advance(_deltaTime, discarded);		// its events are not heard any more
		RestPose(*instance.GetAsset(), fadePose);
		fadingBinding.SampleBones(fading.GetTime(), fadePose);
		fadeTime += std::max(0.f, _deltaTime);
		const float _weight = std::clamp(fadeTime / fadeDuration, 0.f, 1.f);
		BlendPose(fadePose, _pose, _weight, _pose);
		if (_weight < 0.5f) { _slots = &fadingBinding; _slotTime = fading.GetTime(); }
		if (_weight >= 1.f) { fading.Stop(discarded); fadingAnimation.clear(); fadeDuration = 0.f; }
	}
	_slots->ApplySlots(_slotTime, instance);
	Broadcast();
	if (playback.IsFinished() && !finishedSent)
	{
		finishedSent = true;
		onAnimationFinished.Broadcast();
	}
}

void SkeletalComponent::Broadcast()
{
	// Listeners may play another animation (which fills fired again): send a copy.
	broadcasting.swap(fired);
	fired.clear();
	for (const FiredEvent& _event : broadcasting) onAnimationEvent.Broadcast(_event);
	broadcasting.clear();
}

const sf::Texture* SkeletalComponent::TextureOf(const std::string& _name)
{
	if (_name.empty()) return nullptr;
	auto _it = textures.find(_name);
	if (_it == textures.end()) _it = textures.emplace(_name, M_TEXTURE.GetSharedTexture(String(_name))).first;
	return _it->second.get();
}

void SkeletalComponent::Draw(Window& _window)
{
	if (!IsActive() || !instance.GetAsset()) return;
	UpdateWorld();		// the actor may have moved after Tick (and the editor does not tick)
	instance.BuildVertices(vertices, batches, [this](const std::string& _texture)
	{
		const sf::Texture* _t = TextureOf(_texture);
		return _t ? FVector2(static_cast<float>(_t->getSize().x), static_cast<float>(_t->getSize().y)) : FVector2(0.f, 0.f);
	});
	DrawSkeletonBatches(_window.GetRenderWindow(), vertices, batches, [this](const std::string& _name) { return TextureOf(_name); });
}

void SkeletalComponent::DrawDebug()
{
#ifdef DEBUG
	const SkeletonAsset* _asset = instance.GetAsset();
	if (!_asset) return;
	const std::vector<Affine2D>& _world = instance.GetWorld();
	for (size_t _i = 0; _i < _asset->bones.size() && _i < _world.size(); ++_i)
	{
		const BoneData& _bone = _asset->bones[_i];
		const FVector2 _origin = _world[_i].Origin();
		const Color _color(_bone.color);
		if (_bone.length > 0.f) Debug::DrawDebugSegment(GetLevel(), _origin, _world[_i].Apply(FVector2(_bone.length, 0.f)), _color);
		if (_bone.parent >= 0) Debug::DrawDebugSegment(GetLevel(), _world[_bone.parent].Origin(), _origin, Color(90, 90, 90));
		Debug::DrawDebugCircle(GetLevel(), _origin, 3.f, 8, _color);
	}
	for (size_t _i = 0; _i < _asset->sockets.size(); ++_i)
		Debug::DrawDebugCircle(GetLevel(), GetSocketWorldMatrix(static_cast<int>(_i)).Origin(), 4.f, 4, Color::Yellow());
#endif
}

int SkeletalComponent::FindBone(const std::string& _name) const
{
	const int _i = GetAsset() ? GetAsset()->FindBone(_name) : -1;
	if (_i < 0) LOG_WARNING(std::format("SkeletalComponent: no bone \"{}\" in \"{}\"", _name, skeleton));
	return _i;
}

int SkeletalComponent::FindSlot(const std::string& _name) const
{
	const int _i = GetAsset() ? GetAsset()->FindSlot(_name) : -1;
	if (_i < 0) LOG_WARNING(std::format("SkeletalComponent: no slot \"{}\" in \"{}\"", _name, skeleton));
	return _i;
}

int SkeletalComponent::FindSocket(const std::string& _name) const
{
	const int _i = GetAsset() ? GetAsset()->FindSocket(_name) : -1;
	if (_i < 0) LOG_WARNING(std::format("SkeletalComponent: no socket \"{}\" in \"{}\"", _name, skeleton));
	return _i;
}

int SkeletalComponent::FindIk(const std::string& _name) const
{
	const int _i = GetAsset() ? GetAsset()->FindIk(_name) : -1;
	if (_i < 0) LOG_WARNING(std::format("SkeletalComponent: no IK constraint \"{}\" in \"{}\"", _name, skeleton));
	return _i;
}

Affine2D SkeletalComponent::GetBoneWorldMatrix(int _bone) const
{
	const std::vector<Affine2D>& _world = instance.GetWorld();
	return _bone >= 0 && _bone < static_cast<int>(_world.size()) ? _world[_bone] : Affine2D();
}

Affine2D SkeletalComponent::GetSocketWorldMatrix(int _socket) const
{
	return GetAsset() ? SocketWorld(*GetAsset(), _socket, instance.GetWorld()) : Affine2D();
}

Transform SkeletalComponent::GetSocketWorldTransform(int _socket) const
{
	const BoneTransform _t = GetSocketWorldMatrix(_socket).Decompose();
	return Transform(_t.position, Angle::FromDegrees(_t.rotation), _t.scale);
}

bool SkeletalComponent::SetSlotColor(int _slot, const Color& _color)
{
	return instance.SetSlotColor(_slot, _color.ToInteger());
}

std::string SkeletalComponent::ToString() const
{
	return std::format("SkeletalComponent ({}, {} bones)", skeleton, GetAsset() ? GetAsset()->bones.size() : 0);
}
