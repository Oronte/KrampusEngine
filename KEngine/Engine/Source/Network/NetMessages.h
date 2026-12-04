#pragma once
#include "NetworkManager.h"

// The messages of the engine itself (NetworkReplication.cpp, NetworkSyncComponent). Their names start with "__": they never reach the
// game's subscribers. Each one is written here once: name, values, order.
namespace Krampus::NetMessages
{
	/// <summary>Owner -> others: the state of a synced actor, then the values of its synced properties.</summary>
	struct Sync
	{
		static constexpr const char* Name = "__sync";
		int							id			= 0;
		FVector2					position;
		float						rotation	= 0.f;	// degrees
		FVector2					scale;
		std::vector<PropertyValue>	properties;
		auto Fields() { return std::tie(id, position, rotation, scale, properties); }
	};

	/// <summary>Host -> clients: an actor made by Spawn.</summary>
	struct Spawn
	{
		static constexpr const char* Name = "__spawn";
		int				id		= 0;
		std::string		className;
		int				owner	= 0;
		FVector2		position;
		auto Fields() { return std::tie(id, className, owner, position); }
	};

	/// <summary>Client -> host: please spawn this (the client will own it).</summary>
	struct SpawnRequest
	{
		static constexpr const char* Name = "__spawnreq";
		std::string		className;
		FVector2		position;
		auto Fields() { return std::tie(className, position); }
	};

	/// <summary>Host -> clients: this spawned actor is gone.</summary>
	struct Despawn
	{
		static constexpr const char* Name = "__despawn";
		int		id	= 0;
		auto Fields() { return std::tie(id); }
	};

	/// <summary>Client -> host: despawn this actor (only its own).</summary>
	struct DespawnRequest
	{
		static constexpr const char* Name = "__despawnreq";
		int		id	= 0;
		auto Fields() { return std::tie(id); }
	};

	/// <summary>Anybody: call this KFUNCTION on a synced actor (its first argument, if any, in args).</summary>
	struct Rpc
	{
		static constexpr const char* Name = "__rpc";
		int							id			= 0;
		std::string					function;
		std::vector<PropertyValue>	args;
		auto Fields() { return std::tie(id, function, args); }
	};

	/// <summary>Host -> clients: a shared value changed.</summary>
	struct Shared
	{
		static constexpr const char* Name = "__shared";
		std::string		key;
		PropertyValue	value;
		auto Fields() { return std::tie(key, value); }
	};

	/// <summary>Client -> host: set a shared value.</summary>
	struct SetSharedRequest
	{
		static constexpr const char* Name = "__setreq";
		std::string		key;
		PropertyValue	value;
		auto Fields() { return std::tie(key, value); }
	};

	/// <summary>Client -> host: add to a shared number.</summary>
	struct AddSharedRequest
	{
		static constexpr const char* Name = "__addreq";
		std::string		key;
		float			amount	= 0.f;
		auto Fields() { return std::tie(key, amount); }
	};
}
