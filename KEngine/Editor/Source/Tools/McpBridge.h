#pragma once
#include <cstdint>
#include <memory>

namespace sf { class Texture; }

namespace Krampus
{
	struct EditorContext;

	/// <summary>
	/// The local MCP bridge of the editor: a named pipe (McpTransport) that an AI agent (KEngine/MCP, Claude Code) connects to, and
	/// Saved/MCP/bridge.json that tells it the pipe and the token. Requests are run on the main thread by Pump, with the permission
	/// mode of the editor preferences. A plain member of EditorLayer: Stop() must run in OnDetach, never under the DLL loader lock.
	/// </summary>
	class McpBridge
	{
	public:
		McpBridge();
		~McpBridge();
		McpBridge(const McpBridge&) = delete;
		McpBridge& operator=(const McpBridge&) = delete;

		/// <summary>Opens the pipe and writes bridge.json, if EditorSettings::mcpEnabled. A failure is logged.</summary>
		void Start(EditorContext& _context);
		/// <summary>Answers EDITOR_RELOADING to every request not answered yet, joins the threads, deletes bridge.json.</summary>
		void Stop();
		/// <summary>Once per frame: follows mcpEnabled, finishes the waits, then runs new requests (8 ms at most).</summary>
		/// <param name="_viewportFrame">Logger::currentFrame when _viewport was last updated (read again by later polls: keep it alive).</param>
		void Pump(EditorContext& _context, const sf::Texture& _viewport, const std::uint64_t& _viewportFrame);

	private:
		struct State;
		std::unique_ptr<State>	state;
	};
}
