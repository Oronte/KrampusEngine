#pragma once
#include "Skeletal/Affine2D.h"
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// A typed dataflow graph shared by the graph assets (Control Rig now, Animation Graph blend trees later): the data saved in the
// asset (NodeGraph), the node catalog of one kind of graph (NodeLibrary), and the compiled form that runs (CompiledGraph).
//
// Execution model:
//   * Event nodes (Setup, Forward Solve, ...) start a chain of exec links. Exec nodes run in the order of those links; a node with
//     several exec outputs runs them in order (Sequence), a Branch node follows one of its two by a Bool.
//   * Pure nodes (no exec pin) are evaluated right before the exec node that reads them, again each time, so they see the latest
//     state (a Get Transform after a Set Transform reads the new value).
//   * Compile turns that into one flat list of steps per event, once per edit. Jumps only go forward and exec cycles are refused,
//     so every run ends after at most the list's length: no infinite loop is possible.
namespace Krampus
{

	/// <summary>Pin types. Saved as names: never rename.</summary>
	enum class PinType : std::uint8_t
	{
		Exec,		// order of execution, no value
		Bool,
		Int,
		Float,
		Vector,		// FVector2
		Transform,	// Affine2D
		Element,	// a thing of the graph's owner (a rig bone, control...), resolved from text at compile time: int
		Name		// a name chosen from a list (a variable): a constant only, never linked; resolved at compile time: int
	};
	const char* PinTypeName(PinType _type);

	/// <summary>The value on a pin: only the member of its type is used.</summary>
	struct GraphValue
	{
		bool		b	= false;
		int			i	= -1;
		float		f	= 0.f;
		FVector2	v	= FVector2(0.f, 0.f);
		Affine2D	t;
	};

	// ---- Saved data

	struct GraphNode
	{
		std::uint32_t	id			= 0;
		std::string		type;					// NodeType::name
		FVector2		position	= FVector2(0.f, 0.f);
		/// Constants of unlinked inputs, as text (pin name, value). A missing one uses the pin's default.
		std::vector<std::pair<std::string, std::string>>	values;

		const std::string* Value(std::string_view _pin) const;
		void SetValue(std::string_view _pin, std::string _value);
	};

	struct GraphLink
	{
		std::uint32_t	fromNode	= 0;
		std::string		fromPin;
		std::uint32_t	toNode		= 0;
		std::string		toPin;
		bool operator==(const GraphLink&) const = default;
	};

	/// <summary>A note on the canvas (a box with text), for people only.</summary>
	struct GraphComment
	{
		FVector2		position	= FVector2(0.f, 0.f);
		FVector2		size		= FVector2(200.f, 100.f);
		std::string		text;
	};

	/// <summary>
	/// The graph as saved. Text lines (in the owning asset's file):
	///   node = id | type | x y | pin=value ; pin=value
	///   link = fromNodeId | fromPin | toNodeId | toPin
	///   comment = x y w h | text
	/// </summary>
	struct NodeGraph
	{
		std::vector<GraphNode>		nodes;
		std::vector<GraphLink>		links;
		std::vector<GraphComment>	comments;
		std::uint32_t				nextId	= 1;

		int FindNode(std::uint32_t _id) const;
		GraphNode& AddNode(std::string _type, FVector2 _position);
		/// <summary>Removes the node and its links.</summary>
		void RemoveNode(std::uint32_t _id);
		/// <summary>Removes the links into (or out of, _output) that pin.</summary>
		void Unlink(std::uint32_t _node, std::string_view _pin, bool _output);

		/// <summary>Appends this graph's lines to _text.</summary>
		void Encode(std::string& _text) const;
		/// <summary>Reads one line of this graph (key "node", "link" or "comment"); false and a problem when it is broken.</summary>
		bool DecodeLine(std::string_view _key, std::string_view _value, std::string& _problem);
		/// <summary>After the last DecodeLine: nextId past the ids, links to missing nodes reported.</summary>
		bool FinishDecode(std::vector<std::string>& _problems);
	};

	/// <summary>Text of a value of that type ("1", "2.5", "x y", "x y rotation sx sy shear").</summary>
	std::string FormatValue(PinType _type, const GraphValue& _value);
	/// <summary>Parses a Bool, Int, Float, Vector or Transform constant. False when the text does not fit the type.</summary>
	bool ParseValue(PinType _type, std::string_view _text, GraphValue& _out);

	// ---- Catalog

	struct PinDef
	{
		std::string		name;
		PinType			type		= PinType::Float;
		bool			output		= false;
		std::string		value;					// default constant, as text
		std::string		tooltip;
		std::string		filter;					// Element / Name pins: what may be chosen, read by the library's resolve ("bone", "control:Float"...)
	};

	struct NodeArgs;
	using NodeFunction = void (*)(NodeArgs& _args);

	enum class NodeFlow : std::uint8_t
	{
		Normal,		// runs, then follows its exec outputs in order (none for a pure node)
		Branch		// follows its first exec output when its first data input is true, else its second (it runs nothing itself)
	};

	struct NodeType
	{
		std::string		name;
		std::string		category;
		std::string		tooltip;
		std::vector<PinDef>	pins;
		NodeFunction	run			= nullptr;
		NodeFlow		flow		= NodeFlow::Normal;
		bool			event		= false;		// a start of execution (one exec output, no exec input)

		bool IsPure() const;
		int FindPin(std::string_view _name) const;
	};

	/// <summary>
	/// How a kind of graph turns its Element / Name constants into ints (a rig turns "control:Hand" into the control's handle) for one
	/// graph: false with a message when the text names nothing that fits the pin's filter.
	/// </summary>
	using GraphResolver = std::function<bool(const PinDef& _pin, std::string_view _text, int& _out, std::string& _error)>;

	/// <summary>The node types of one kind of graph.</summary>
	struct NodeLibrary
	{
		std::vector<NodeType>	types;
		GraphResolver			resolve;		// default resolver (CompileGraph can be given another, for one asset)

		const NodeType* Find(std::string_view _name) const;
		NodeType& Add(std::string _name, std::string _category, std::string _tooltip, std::vector<PinDef> _pins, NodeFunction _run);
	};

	// ---- Compiled form

	struct GraphError
	{
		std::uint32_t	node	= 0;		// 0: the whole graph
		std::string		message;
	};

	/// <summary>
	/// What a node's function gets: its data inputs and outputs (in the order of its pins, exec pins left out) and the owner's
	/// context (a rig instance).
	/// </summary>
	struct NodeArgs
	{
		GraphValue*			slots		= nullptr;
		const int*			inputs		= nullptr;
		const int*			outputs		= nullptr;
		void*				context		= nullptr;
		std::uint32_t		node		= 0;		// the graph node's id (for messages)

		const GraphValue& In(int _i) const { return slots[inputs[_i]]; }
		GraphValue& Out(int _i) { return slots[outputs[_i]]; }
	};

	struct CompiledGraph
	{
		enum class Op : std::uint8_t { Run, JumpIfFalse, Jump };
		struct Step
		{
			Op		op		= Op::Run;
			int		node	= -1;		// Run: index in nodes
			int		slot	= -1;		// JumpIfFalse: the Bool slot
			int		target	= -1;		// jumps: index of the next step
		};
		struct Node
		{
			const NodeType*	type		= nullptr;
			std::uint32_t	id			= 0;
			int				inputs		= 0;	// offset in pinSlots
			int				outputs		= 0;
		};

		bool						valid		= false;
		std::vector<GraphError>		errors;
		std::vector<Node>			nodes;			// one per graph node, same order
		std::vector<int>			pinSlots;
		std::vector<GraphValue>		initialSlots;	// constants and starting outputs
		std::vector<std::pair<std::string, std::vector<Step>>>	events;		// event node type name, steps

		const std::vector<Step>* FindEvent(std::string_view _type) const;
		/// <returns>The slot of a node's data pin (index in the node's pins), -1 when none.</returns>
		int SlotOf(int _node, int _pin) const;
	};

	/// <summary>
	/// Checks and compiles the graph: unknown node types or pins, links between different types, data or exec cycles, two links into
	/// one input, two events of a type, constants that do not parse or resolve. With any error, valid is false and the graph must
	/// not run.
	/// </summary>
	/// _library must outlive the result (the result points at its node types).
	CompiledGraph CompileGraph(const NodeGraph& _graph, const NodeLibrary& _library, const GraphResolver* _resolve = nullptr);

	/// <summary>Runs one event's steps (nothing when the graph is invalid or has no such event). _slots starts as initialSlots.</summary>
	void RunGraphEvent(const CompiledGraph& _graph, std::string_view _event, std::vector<GraphValue>& _slots, void* _context);

}
