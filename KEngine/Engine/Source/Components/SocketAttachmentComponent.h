#pragma once
#include "Component.h"
#include "Utilities/System/Event.h"

namespace Krampus
{
	class SkeletalComponent;
	struct SkeletonAsset;

	/// <summary>
	/// Holds its actor on a socket of another actor's skeleton (a weapon in a hand): every frame, right after that skeleton's pose
	/// is updated (SkeletalComponent::onPoseUpdated, so in the same frame whatever the order of the actors), the actor takes the
	/// socket's world position and rotation (and its scale when followScale).
	///
	///     SocketAttachmentComponent* _hold = sword->AddComponent<SocketAttachmentComponent>();
	///     _hold->Attach(hero, "HandSocket");
	/// </summary>
	class SocketAttachmentComponent : public Component
	{
	public:
		Actor*			character		= nullptr;	// the actor with the SkeletalComponent
		std::string		socket;						// name of one of its sockets
		bool			followScale		= false;	// also take the socket's scale (a mirrored character mirrors the weapon)

		explicit SocketAttachmentComponent(Actor* _owner);
		void BeginPlay() override;
		void Tick(const Float& _deltaTime) override;
		void Deconstruct() override;

		/// <summary>Attaches to that actor's socket now (empty socket or null actor: detaches).</summary>
		void Attach(Actor* _character, const std::string& _socket);
		void Detach() { Attach(nullptr, {}); }

		/// <summary>Moves the actor onto the socket now. False when the character, its skeleton or the socket is missing.</summary>
		bool Snap();

	private:
		ListenerHandle			listener;
		SkeletalComponent*		listened		= nullptr;
		Actor*					listenedActor	= nullptr;
		std::string				resolvedSocket;
		const SkeletonAsset*	resolvedAsset	= nullptr;
		int						socketIndex		= -1;

		/// <returns>The character's SkeletalComponent, listened to (again when the character changed).</returns>
		SkeletalComponent* Listen();
	};
}
