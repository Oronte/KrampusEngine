#pragma once
#include "McpProtocol.h"
#include "Utilities/Debug/Logger.h"
#include <functional>

namespace sf { class Texture; }

// What McpBridge.cpp (life, pump, permissions, frame waits), McpOps.cpp (reads) and McpOpsWrite.cpp (writes, Play) share.
namespace Krampus
{
	struct EditorContext;
	class Level;
	class Actor;
	class Component;
}

KDECLARE_LOG_CATEGORY(LogMcp);

namespace Krampus::Mcp
{
	/// <summary>What an operation needs from the permission mode: ReadOnly allows Read, SafeEditing also SceneWrite, Developer all.</summary>
	enum class Permission { Read, SceneWrite, RuntimeControl };

	struct OpResult;

	/// <summary>An answer given later: poll() is called once per frame, from `frames` frames on, until it gives the answer (or the deadline: TIMEOUT).</summary>
	struct Wait
	{
		int											frames	= 1;
		std::function<std::optional<OpResult>()>	poll;
	};

	/// <summary>The answer of an operation: its result, or an error (Error()), or a wait.</summary>
	struct OpResult
	{
		nlohmann::json				result;
		nlohmann::json				error;		// null: success
		nlohmann::json				warnings	= nlohmann::json::array();
		std::optional<Wait>			wait;
	};

	struct OpCall
	{
		EditorContext&				context;
		const nlohmann::json&		args;		// always an object
		const sf::Texture&			viewport;	// the game picture of the last frame (EditorLayer::viewportTexture)
		const std::uint64_t&		viewportFrame;	// Logger::currentFrame when viewport was updated (EditorLayer::viewportFrame)
		bool						endFrame	= false;	// the level is swapped at the next frame: no other request this frame
	};

	struct Op
	{
		std::string							name;
		Permission							permission	= Permission::Read;
		std::function<OpResult(OpCall&)>	run;
	};

	/// <summary>The operations of the bridge (McpOps.cpp).</summary>
	const std::vector<Op>& Operations();

	/// <summary>What the <name>.kproject of the project root says (name: the folder name when there is none).</summary>
	struct ProjectInfo
	{
		std::string					name;
		std::vector<std::string>	enabledPlugins;
	};
	ProjectInfo ReadProject(const std::filesystem::path& _root);

	/// <summary>A path as UTF-8 text with '/' (JSON strings are UTF-8).</summary>
	inline std::string Utf8(const std::filesystem::path& _path)
	{
		const std::u8string _text = _path.generic_u8string();
		return std::string(_text.begin(), _text.end());
	}

	/// <summary>Names of EditorSettings::mcpPermissionMode, by value.</summary>
	constexpr const char* PERMISSION_MODES[] = { "ReadOnly", "SafeEditing", "Developer" };

	// ---- Helpers of the operations (McpOps.cpp)

	constexpr const char* UNDO_LABEL = "MCP \xE2\x80\x94 ";	// "MCP <em dash> ": the Undo steps of the agent

	OpResult Ok(nlohmann::json _result);
	OpResult Fail(std::string_view _code, std::string _message, nlohmann::json _details = nlohmann::json::object());
	OpResult BadArg(const char* _name, const char* _expected);
	/// <returns>The argument, or nullptr when it is missing or null.</returns>
	const nlohmann::json* Arg(const OpCall& _call, const char* _name);
	/// <returns>False when the argument is missing or not a string.</returns>
	bool GetString(const OpCall& _call, const char* _name, std::string& _out);
	std::optional<FVector2> ToVector(const nlohmann::json& _value);
	nlohmann::json FromVector(const FVector2& _vector);
	std::string IdText(std::uint64_t _id);
	/// <returns>The level, or nullptr and INVALID_EDITOR_STATE in _fail.</returns>
	Level* GetLevel(const OpCall& _call, OpResult& _fail);
	/// <summary>Writes are refused during Play, like the Outliner and the Inspector do.</summary>
	Level* GetWritableLevel(const OpCall& _call, OpResult& _fail);
	/// <returns>The actor whose id (decimal string) is the argument _name, or nullptr and the error in _fail.</returns>
	Actor* GetActor(const OpCall& _call, Level& _level, const char* _name, OpResult& _fail);
	Component* FindComponent(const Actor& _actor, const std::string& _className);

	// ---- Scene writes and Play (McpOpsWrite.cpp)

	OpResult ActorCreate(OpCall& _call);
	OpResult ComponentAdd(OpCall& _call);
	OpResult PropertySet(OpCall& _call);
	OpResult ActorSetTransform(OpCall& _call);
	OpResult HistoryUndo(OpCall& _call);
	OpResult PlayStart(OpCall& _call);
	OpResult PlayStop(OpCall& _call);
}
