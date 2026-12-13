#include "HeroController.h"
#include "Actors/Actor.h"
#include "Components/CameraComponent.h"
#include "Components/SkeletalComponent.h"
#include "Core/Engine.h"
#include "Graphics/Mouse.h"
#include "Utilities/Debug/Debug.h"
#include <SFML/Window/Keyboard.hpp>
#include <SFML/Window/Mouse.hpp>

namespace Krampus
{

HeroController::HeroController(Actor* _owner)
	: Component(_owner)
{
	name = NAME_OF(HeroController);
}

void HeroController::BeginPlay()
{
	Component::BeginPlay();
	skeletal = GetOwner()->GetComponent<SkeletalComponent>();
	if (!skeletal) { LOG_WARNING("HeroController: the actor has no SkeletalComponent"); return; }
	targetBone = ikTarget.empty() ? -1 : skeletal->FindBone(ikTarget);
	skeletal->PlayAnimation(idleAnimation);
}

void HeroController::Tick(const Float& _deltaTime)
{
	Component::Tick(_deltaTime);
	if (!skeletal) return;

	using Key = sf::Keyboard::Key;
	const float _direction = (sf::Keyboard::isKeyPressed(Key::Right) || sf::Keyboard::isKeyPressed(Key::D) ? 1.f : 0.f)
		- (sf::Keyboard::isKeyPressed(Key::Left) || sf::Keyboard::isKeyPressed(Key::A) ? 1.f : 0.f);
	Actor* _owner = GetOwner();
	if (_direction != 0.f)
	{
		_owner->SetPosition(_owner->GetPosition() + FVector2(_direction * speed * _deltaTime, 0.f));
		const FVector2 _scale = _owner->GetScale();
		_owner->SetScale(FVector2(std::fabs(_scale.x) * _direction, _scale.y));		// faces where it walks
	}
	if ((_direction != 0.f) != walking)
	{
		walking = _direction != 0.f;
		skeletal->PlayAnimation(walking ? walkAnimation : idleAnimation, crossfade);
	}

	// The pose is rebuilt from the animation in the SkeletalComponent's Tick: the target is set after it, then the world (IK) and
	// what hangs on sockets are updated again, so the hand and the weapon follow the mouse in this frame.
	if (targetBone >= 0 && sf::Mouse::isButtonPressed(sf::Mouse::Button::Left))
	{
		const SkeletonAsset* _asset = skeletal->GetAsset();
		const int _parent = _asset && targetBone < static_cast<int>(_asset->bones.size()) ? _asset->bones[targetBone].parent : -1;
		Affine2D _parentWorld;
		if (_parent >= 0) _parentWorld = skeletal->GetBoneWorldMatrix(_parent);
		else
		{
			BoneTransform _root;
			_root.position = _owner->GetPosition();
			_root.rotation = _owner->GetRotation().ToDegrees();
			_root.scale = _owner->GetScale();
			_parentWorld = Affine2D::FromBone(_root);
		}
		skeletal->GetPose()[targetBone].position = LocalFromWorld(_parentWorld, BoneInherit::Full, Affine2D::Translation(MouseWorld())).position;
		skeletal->UpdateWorld();
		skeletal->onPoseUpdated.Broadcast();
	}
}

FVector2 HeroController::MouseWorld() const
{
	// shortcut: through the level's current camera, like GrabComponent; the editor's free camera is not taken into account.
	const IVector2 _pixel = GetWorld()->GetMouse()->GetScreenPosition();
	const Window& _window = GetWorld()->GetWindowRef();
	const CameraComponent* _camera = GetLevel()->GetCameraManager().GetCurrent();
	return _camera && _camera->GetView() ? _window.MapPixelToCoords(_pixel, *_camera->GetView()) : _window.MapPixelToCoords(_pixel);
}

}
