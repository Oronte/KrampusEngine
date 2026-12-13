#include "SocketAttachmentComponent.h"
#include "SkeletalComponent.h"
#include "Actors/Actor.h"
#include "Utilities/Debug/Debug.h"

using namespace Krampus;

SocketAttachmentComponent::SocketAttachmentComponent(Actor* _owner) : Component(_owner)
{
	name = NAME_OF(SocketAttachmentComponent);
}

void SocketAttachmentComponent::BeginPlay()
{
	Component::BeginPlay();
	Snap();
}

void SocketAttachmentComponent::Tick(const Float& _deltaTime)
{
	Component::Tick(_deltaTime);
	// Placing happens in onPoseUpdated; this only notices a character changed or gone (its reference is cleared on destroy).
	if (character != listenedActor || !listener.IsConnected()) Listen();
}

void SocketAttachmentComponent::Deconstruct()
{
	listener = ListenerHandle();
	listened = nullptr;
	listenedActor = nullptr;
	Component::Deconstruct();
}

void SocketAttachmentComponent::Attach(Actor* _character, const std::string& _socket)
{
	character = _character;
	socket = _socket;
	Snap();
}

SkeletalComponent* SocketAttachmentComponent::Listen()
{
	SkeletalComponent* _skeletal = character && character != GetOwner() ? character->GetComponent<SkeletalComponent>() : nullptr;
	if (_skeletal != listened || character != listenedActor || !listener.IsConnected())
	{
		listener = ListenerHandle();
		listened = _skeletal;
		listenedActor = character;
		if (_skeletal) listener = _skeletal->onPoseUpdated.AddListener([this]() { Snap(); });
	}
	return _skeletal;
}

bool SocketAttachmentComponent::Snap()
{
	SkeletalComponent* _skeletal = Listen();
	if (!_skeletal || socket.empty() || !_skeletal->GetAsset()) return false;
	// The index is looked up once per socket name and skeleton (FindSocket warns when it is missing: once, not every frame).
	if (socket != resolvedSocket || _skeletal->GetAsset() != resolvedAsset)
	{
		resolvedSocket = socket;
		resolvedAsset = _skeletal->GetAsset();
		socketIndex = _skeletal->FindSocket(socket);
	}
	if (socketIndex < 0) return false;
	const Transform _t = _skeletal->GetSocketWorldTransform(socketIndex);
	Actor* _owner = GetOwner();
	_owner->SetPosition(_t.position);
	_owner->SetRotation(_t.rotation);
	if (followScale) _owner->SetScale(_t.scale);
	return true;
}
