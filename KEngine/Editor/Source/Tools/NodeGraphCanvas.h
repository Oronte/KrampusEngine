#pragma once
#include "Graph/NodeGraph.h"
#include <imgui.h>
#include <functional>
#include <string>
#include <vector>

// A canvas that edits a NodeGraph (Engine/Source/Graph): nodes with typed pins, links, comments, constants of unlinked inputs.
// Used by the Control Rig Editor; any graph asset can use it with its own NodeLibrary and hooks.
//   Right click on the background: add a node (searchable) or a comment.   Drag from a pin to another: link (one link per input).
//   Right click on a pin: remove its links.   Click / Ctrl+click: select; drag: move.   Delete: remove the selection.
//   Wheel: zoom.   Middle or right drag: move the view.
namespace Krampus::NodeCanvas
{
	struct State
	{
		ImVec2						pan			= ImVec2(40.f, 40.f);
		float						zoom		= 1.f;
		std::vector<std::uint32_t>	selected;
		int							comment		= -1;		// selected comment

		enum class Drag { None, View, Nodes, Link, Comment, CommentSize } drag = Drag::None;
		std::uint32_t				linkNode	= 0;
		int							linkPin		= -1;
		ImVec2						menuAt;					// graph point of the add menu
		char						search[64]	= "";
		bool						focusSearch	= false;
		char						commentText[256] = "";
		int							editComment	= -1;
		bool						openCommentEdit	= false;
	};

	struct Hooks
	{
		/// <summary>Called before each change of the graph (an undo step; the same key in a row is one step: a drag).</summary>
		std::function<void(const std::string& _key)>	beforeChange;
		/// <summary>Draws the choice of an Element / Name constant (a combo); true when _value was changed.</summary>
		std::function<bool(const PinDef& _pin, std::string& _value)>	editChoice;
		/// <summary>The problem of a node ("" when none): its frame is drawn red, the text is its tooltip.</summary>
		std::function<std::string(std::uint32_t _node)>	nodeProblem;
	};

	ImU32 PinColor(PinType _type);

	/// <summary>Draws the canvas in the space left in the current window.</summary>
	void Draw(const char* _id, State& _state, NodeGraph& _graph, const NodeLibrary& _library, const Hooks& _hooks);
}
