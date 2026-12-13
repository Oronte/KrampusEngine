#include "NodeGraph.h"
#include "Skeletal/TextParse.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <unordered_map>

using namespace Krampus;
using namespace Krampus::TextParse;

const char* Krampus::PinTypeName(PinType _type)
{
	switch (_type)
	{
	case PinType::Exec:			return "Exec";
	case PinType::Bool:			return "Bool";
	case PinType::Int:			return "Int";
	case PinType::Float:		return "Float";
	case PinType::Vector:		return "Vector";
	case PinType::Transform:	return "Transform";
	case PinType::Element:		return "Element";
	case PinType::Name:			return "Name";
	}
	return "?";
}

// ---- Saved data

const std::string* GraphNode::Value(std::string_view _pin) const
{
	for (const auto& [_name, _value] : values) if (_name == _pin) return &_value;
	return nullptr;
}

void GraphNode::SetValue(std::string_view _pin, std::string _value)
{
	for (auto& [_name, _old] : values) if (_name == _pin) { _old = std::move(_value); return; }
	values.emplace_back(std::string(_pin), std::move(_value));
}

int NodeGraph::FindNode(std::uint32_t _id) const
{
	for (size_t _i = 0; _i < nodes.size(); ++_i) if (nodes[_i].id == _id) return static_cast<int>(_i);
	return -1;
}

GraphNode& NodeGraph::AddNode(std::string _type, FVector2 _position)
{
	GraphNode& _node = nodes.emplace_back();
	_node.id = nextId++;
	_node.type = std::move(_type);
	_node.position = _position;
	return _node;
}

void NodeGraph::RemoveNode(std::uint32_t _id)
{
	std::erase_if(nodes, [&](const GraphNode& _n) { return _n.id == _id; });
	std::erase_if(links, [&](const GraphLink& _l) { return _l.fromNode == _id || _l.toNode == _id; });
}

void NodeGraph::Unlink(std::uint32_t _node, std::string_view _pin, bool _output)
{
	std::erase_if(links, [&](const GraphLink& _l) { return _output ? _l.fromNode == _node && _l.fromPin == _pin : _l.toNode == _node && _l.toPin == _pin; });
}

namespace
{
	// Values and names in a node line: no separator of the line may appear in them.
	std::string CleanValue(std::string_view _text)
	{
		std::string _clean = CleanName(_text);
		std::replace_if(_clean.begin(), _clean.end(), [](char _c) { return _c == ';' || _c == '='; }, '_');
		return _clean;
	}

	bool ParseFloats(std::string_view _text, float* _out, size_t _count)
	{
		std::vector<std::string_view> _parts;
		for (std::string_view _part : Split(_text, ' ')) if (!_part.empty()) _parts.push_back(_part);
		if (_parts.size() != _count) return false;
		for (size_t _i = 0; _i < _count; ++_i) if (!Parse(_parts[_i], _out[_i]) || !std::isfinite(_out[_i])) return false;
		return true;
	}
}

void NodeGraph::Encode(std::string& _text) const
{
	for (const GraphNode& _node : nodes)
	{
		std::string _values;
		for (const auto& [_pin, _value] : _node.values) _values += std::format("{}{}={}", _values.empty() ? "" : " ; ", CleanValue(_pin), CleanValue(_value));
		_text += std::format("node = {} | {} | {} {} | {}\n", _node.id, CleanValue(_node.type), _node.position.x, _node.position.y, _values);
	}
	for (const GraphLink& _link : links)
		_text += std::format("link = {} | {} | {} | {}\n", _link.fromNode, CleanValue(_link.fromPin), _link.toNode, CleanValue(_link.toPin));
	for (const GraphComment& _comment : comments)
		_text += std::format("comment = {} {} {} {} | {}\n", _comment.position.x, _comment.position.y, _comment.size.x, _comment.size.y, CleanName(_comment.text));
}

bool NodeGraph::DecodeLine(std::string_view _key, std::string_view _value, std::string& _problem)
{
	const std::vector<std::string_view> _f = Split(_value, '|');
	if (_key == "node")
	{
		GraphNode _node;
		float _xy[2];
		if (_f.size() != 4 || !Parse(_f[0], _node.id) || _node.id == 0 || _f[1].empty() || !ParseFloats(_f[2], _xy, 2)) { _problem = "broken node"; return false; }
		if (FindNode(_node.id) >= 0) { _problem = std::format("node id {} used twice", _node.id); return false; }
		_node.type = std::string(_f[1]);
		_node.position = FVector2(_xy[0], _xy[1]);
		if (!_f[3].empty())
			for (std::string_view _pair : Split(_f[3], ';'))
			{
				const size_t _equal = _pair.find('=');
				if (_equal == std::string_view::npos || _equal == 0) { _problem = "broken node value"; return false; }
				_node.SetValue(Trim(_pair.substr(0, _equal)), std::string(Trim(_pair.substr(_equal + 1))));
			}
		nodes.push_back(std::move(_node));
		return true;
	}
	if (_key == "link")
	{
		GraphLink _link;
		if (_f.size() != 4 || !Parse(_f[0], _link.fromNode) || _f[1].empty() || !Parse(_f[2], _link.toNode) || _f[3].empty()) { _problem = "broken link"; return false; }
		_link.fromPin = std::string(_f[1]);
		_link.toPin = std::string(_f[3]);
		links.push_back(std::move(_link));
		return true;
	}
	if (_key == "comment")
	{
		GraphComment _comment;
		float _box[4];
		if (_f.size() != 2 || !ParseFloats(_f[0], _box, 4)) { _problem = "broken comment"; return false; }
		_comment.position = FVector2(_box[0], _box[1]);
		_comment.size = FVector2(std::max(20.f, _box[2]), std::max(20.f, _box[3]));
		_comment.text = std::string(_f[1]);
		comments.push_back(std::move(_comment));
		return true;
	}
	_problem = "not a graph line";
	return false;
}

bool NodeGraph::FinishDecode(std::vector<std::string>& _problems)
{
	bool _ok = true;
	for (const GraphNode& _node : nodes) nextId = std::max(nextId, _node.id + 1);
	for (const GraphLink& _link : links)
		if (FindNode(_link.fromNode) < 0 || FindNode(_link.toNode) < 0)
		{
			_problems.push_back(std::format("link {} -> {}: missing node", _link.fromNode, _link.toNode));
			_ok = false;
		}
	return _ok;
}

std::string Krampus::FormatValue(PinType _type, const GraphValue& _value)
{
	switch (_type)
	{
	case PinType::Bool:		return _value.b ? "1" : "0";
	case PinType::Int:		return std::to_string(_value.i);
	case PinType::Float:	return std::format("{}", _value.f);
	case PinType::Vector:	return std::format("{} {}", _value.v.x, _value.v.y);
	case PinType::Transform:
	{
		const BoneTransform _t = _value.t.Decompose();
		return std::format("{} {} {} {} {} {}", _t.position.x, _t.position.y, _t.rotation, _t.scale.x, _t.scale.y, _t.shear);
	}
	default:				return {};
	}
}

bool Krampus::ParseValue(PinType _type, std::string_view _text, GraphValue& _out)
{
	_text = Trim(_text);
	switch (_type)
	{
	case PinType::Bool:
		if (_text != "0" && _text != "1") return false;
		_out.b = _text == "1";
		return true;
	case PinType::Int:		return Parse(_text, _out.i);
	case PinType::Float:	return Parse(_text, _out.f) && std::isfinite(_out.f);
	case PinType::Vector:	{ float _v[2]; if (!ParseFloats(_text, _v, 2)) return false; _out.v = FVector2(_v[0], _v[1]); return true; }
	case PinType::Transform:
	{
		float _v[6];
		if (!ParseFloats(_text, _v, 6)) return false;
		BoneTransform _t;
		_t.position = FVector2(_v[0], _v[1]);
		_t.rotation = _v[2];
		_t.scale = FVector2(_v[3], _v[4]);
		_t.shear = _v[5];
		_out.t = Affine2D::FromBone(_t);
		return true;
	}
	default:				return false;
	}
}

// ---- Catalog

bool NodeType::IsPure() const
{
	return !event && std::none_of(pins.begin(), pins.end(), [](const PinDef& _p) { return _p.type == PinType::Exec; });
}

int NodeType::FindPin(std::string_view _name) const
{
	for (size_t _i = 0; _i < pins.size(); ++_i) if (pins[_i].name == _name) return static_cast<int>(_i);
	return -1;
}

const NodeType* NodeLibrary::Find(std::string_view _name) const
{
	for (const NodeType& _type : types) if (_type.name == _name) return &_type;
	return nullptr;
}

NodeType& NodeLibrary::Add(std::string _name, std::string _category, std::string _tooltip, std::vector<PinDef> _pins, NodeFunction _run)
{
	NodeType& _type = types.emplace_back();
	_type.name = std::move(_name);
	_type.category = std::move(_category);
	_type.tooltip = std::move(_tooltip);
	_type.pins = std::move(_pins);
	_type.run = _run;
	return _type;
}

// ---- Compile

const std::vector<CompiledGraph::Step>* CompiledGraph::FindEvent(std::string_view _type) const
{
	for (const auto& [_name, _steps] : events) if (_name == _type) return &_steps;
	return nullptr;
}

int CompiledGraph::SlotOf(int _node, int _pin) const
{
	if (_node < 0 || _node >= static_cast<int>(nodes.size()) || !nodes[_node].type) return -1;
	const NodeType& _type = *nodes[_node].type;
	if (_pin < 0 || _pin >= static_cast<int>(_type.pins.size()) || _type.pins[_pin].type == PinType::Exec) return -1;
	int _in = 0, _out = 0;
	for (int _p = 0; _p < _pin; ++_p)
		if (_type.pins[_p].type != PinType::Exec) (_type.pins[_p].output ? _out : _in)++;
	return _type.pins[_pin].output ? pinSlots[nodes[_node].outputs + _out] : pinSlots[nodes[_node].inputs + _in];
}

namespace
{
	constexpr size_t MAX_STEPS = 100000;	// exec merges are copied per path: a graph past this is refused, not run

	struct Compiler
	{
		const NodeGraph&		graph;
		const NodeLibrary&		library;
		const GraphResolver*	resolve;
		CompiledGraph&			out;

		struct Source { int node = -1, pin = -1; };
		std::vector<std::vector<Source>>	inputSource;	// [node][pin] the linked output
		std::vector<std::vector<int>>		execTarget;		// [node][pin] the node an exec output leads to
		std::vector<int>					pureState;		// data cycle search: 0 new, 1 on the path, 2 done
		std::vector<bool>					onExecPath;

		void Error(std::uint32_t _node, std::string _message) { out.errors.push_back({ _node, std::move(_message) }); }

		void Links()
		{
			const size_t _count = graph.nodes.size();
			inputSource.assign(_count, {});
			execTarget.assign(_count, {});
			for (size_t _n = 0; _n < _count; ++_n)
				if (const NodeType* _type = out.nodes[_n].type)
				{
					inputSource[_n].assign(_type->pins.size(), {});
					execTarget[_n].assign(_type->pins.size(), -1);
				}
			for (const GraphLink& _link : graph.links)
			{
				const int _from = graph.FindNode(_link.fromNode), _to = graph.FindNode(_link.toNode);
				if (_from < 0 || _to < 0) { Error(0, "A link joins a missing node"); continue; }
				const NodeType* _a = out.nodes[_from].type;
				const NodeType* _b = out.nodes[_to].type;
				if (!_a || !_b) continue;		// already reported
				const int _pa = _a->FindPin(_link.fromPin), _pb = _b->FindPin(_link.toPin);
				if (_pa < 0 || !_a->pins[_pa].output) { Error(_link.fromNode, std::format("No output \"{}\"", _link.fromPin)); continue; }
				if (_pb < 0 || _b->pins[_pb].output) { Error(_link.toNode, std::format("No input \"{}\"", _link.toPin)); continue; }
				const PinType _ta = _a->pins[_pa].type, _tb = _b->pins[_pb].type;
				if (_ta != _tb) { Error(_link.toNode, std::format("\"{}\" takes {}, not {}", _link.toPin, PinTypeName(_tb), PinTypeName(_ta))); continue; }
				if (_ta == PinType::Name) { Error(_link.toNode, std::format("\"{}\" is chosen from a list, it cannot be linked", _link.toPin)); continue; }
				if (_ta == PinType::Exec)
				{
					if (execTarget[_from][_pa] >= 0) { Error(_link.fromNode, std::format("\"{}\" leads to two nodes: use a Sequence", _link.fromPin)); continue; }
					execTarget[_from][_pa] = _to;
				}
				else
				{
					if (inputSource[_to][_pb].node >= 0) { Error(_link.toNode, std::format("\"{}\" has two links", _link.toPin)); continue; }
					inputSource[_to][_pb] = { _from, _pa };
				}
			}
		}

		void Slots()
		{
			// Outputs first: inputs may read any of them.
			std::vector<std::vector<int>> _outputSlot(graph.nodes.size());
			for (size_t _n = 0; _n < graph.nodes.size(); ++_n)
			{
				const NodeType* _type = out.nodes[_n].type;
				if (!_type) continue;
				_outputSlot[_n].assign(_type->pins.size(), -1);
				for (size_t _p = 0; _p < _type->pins.size(); ++_p)
					if (_type->pins[_p].output && _type->pins[_p].type != PinType::Exec)
					{
						_outputSlot[_n][_p] = static_cast<int>(out.initialSlots.size());
						out.initialSlots.emplace_back();
					}
			}
			for (size_t _n = 0; _n < graph.nodes.size(); ++_n)
			{
				const NodeType* _type = out.nodes[_n].type;
				if (!_type) continue;
				const GraphNode& _node = graph.nodes[_n];
				out.nodes[_n].inputs = static_cast<int>(out.pinSlots.size());
				for (size_t _p = 0; _p < _type->pins.size(); ++_p)
				{
					const PinDef& _pin = _type->pins[_p];
					if (_pin.output || _pin.type == PinType::Exec) continue;
					const Source _source = inputSource[_n][_p];
					if (_source.node >= 0) { out.pinSlots.push_back(_outputSlot[_source.node][_source.pin]); continue; }
					GraphValue _value;
					const std::string* _text = _node.Value(_pin.name);
					const std::string& _constant = _text ? *_text : _pin.value;
					if (_pin.type == PinType::Element || _pin.type == PinType::Name)
					{
						std::string _error;
						if (!resolve || !*resolve || !(*resolve)(_pin, _constant, _value.i, _error))
							Error(_node.id, std::format("{}: {}", _pin.name, _error.empty() ? "nothing chosen" : _error));
					}
					else if (!ParseValue(_pin.type, _constant, _value))
						Error(_node.id, std::format("{}: \"{}\" is not a {}", _pin.name, _constant, PinTypeName(_pin.type)));
					out.pinSlots.push_back(static_cast<int>(out.initialSlots.size()));
					out.initialSlots.push_back(_value);
				}
				out.nodes[_n].outputs = static_cast<int>(out.pinSlots.size());
				for (size_t _p = 0; _p < _type->pins.size(); ++_p)
					if (_outputSlot[_n][_p] >= 0) out.pinSlots.push_back(_outputSlot[_n][_p]);
			}
		}

		/// <summary>Finds data cycles through pure nodes (reported once per cycle start).</summary>
		void CheckPure(int _n)
		{
			if (pureState[_n] == 2) return;
			if (pureState[_n] == 1) { Error(graph.nodes[_n].id, "Its value depends on itself (a cycle of links)"); return; }
			pureState[_n] = 1;
			for (const Source& _s : inputSource[_n])
				if (_s.node >= 0 && out.nodes[_s.node].type->IsPure()) CheckPure(_s.node);
			pureState[_n] = 2;
		}

		/// <summary>Emits the pure nodes _n reads, deepest first, each once.</summary>
		void EmitPure(int _n, std::vector<CompiledGraph::Step>& _steps, std::vector<int>& _done)
		{
			for (const Source& _s : inputSource[_n])
			{
				if (_s.node < 0 || !out.nodes[_s.node].type->IsPure() || pureState[_s.node] != 2) continue;
				if (std::find(_done.begin(), _done.end(), _s.node) != _done.end()) continue;
				_done.push_back(_s.node);
				EmitPure(_s.node, _steps, _done);
				if (out.nodes[_s.node].type->run) _steps.push_back({ CompiledGraph::Op::Run, _s.node });
			}
		}

		bool Exec(int _n, std::vector<CompiledGraph::Step>& _steps)
		{
			if (_steps.size() > MAX_STEPS) return false;
			if (onExecPath[_n]) { Error(graph.nodes[_n].id, "The execution comes back to this node (a loop)"); return false; }
			onExecPath[_n] = true;
			const NodeType& _type = *out.nodes[_n].type;
			std::vector<int> _done;
			EmitPure(_n, _steps, _done);
			bool _ok = true;
			std::vector<int> _outs;
			for (size_t _p = 0; _p < _type.pins.size(); ++_p)
				if (_type.pins[_p].output && _type.pins[_p].type == PinType::Exec) _outs.push_back(execTarget[_n][_p]);
			if (_type.flow == NodeFlow::Branch)
			{
				const size_t _jumpIf = _steps.size();
				_steps.push_back({ CompiledGraph::Op::JumpIfFalse, -1, out.SlotOf(_n, FirstDataInput(_type)) });
				if (_outs.size() > 0 && _outs[0] >= 0) _ok = Exec(_outs[0], _steps) && _ok;
				const size_t _jump = _steps.size();
				_steps.push_back({ CompiledGraph::Op::Jump });
				_steps[_jumpIf].target = static_cast<int>(_steps.size());
				if (_outs.size() > 1 && _outs[1] >= 0) _ok = Exec(_outs[1], _steps) && _ok;
				_steps[_jump].target = static_cast<int>(_steps.size());
			}
			else
			{
				if (_type.run) _steps.push_back({ CompiledGraph::Op::Run, _n });
				for (const int _next : _outs) if (_next >= 0 && _ok) _ok = Exec(_next, _steps);
			}
			onExecPath[_n] = false;
			return _ok;
		}

		static int FirstDataInput(const NodeType& _type)
		{
			for (size_t _p = 0; _p < _type.pins.size(); ++_p)
				if (!_type.pins[_p].output && _type.pins[_p].type != PinType::Exec) return static_cast<int>(_p);
			return -1;
		}

		void Run()
		{
			out.nodes.resize(graph.nodes.size());
			for (size_t _n = 0; _n < graph.nodes.size(); ++_n)
			{
				out.nodes[_n].id = graph.nodes[_n].id;
				out.nodes[_n].type = library.Find(graph.nodes[_n].type);
				if (!out.nodes[_n].type) Error(graph.nodes[_n].id, std::format("Unknown node \"{}\"", graph.nodes[_n].type));
				else if (out.nodes[_n].type->flow == NodeFlow::Branch && FirstDataInput(*out.nodes[_n].type) < 0)
					Error(graph.nodes[_n].id, "A branch needs a Bool input");
			}
			Links();
			Slots();
			pureState.assign(graph.nodes.size(), 0);
			for (size_t _n = 0; _n < graph.nodes.size(); ++_n)
				if (out.nodes[_n].type && out.nodes[_n].type->IsPure()) CheckPure(static_cast<int>(_n));
			onExecPath.assign(graph.nodes.size(), false);
			for (size_t _n = 0; _n < graph.nodes.size(); ++_n)
			{
				const NodeType* _type = out.nodes[_n].type;
				if (!_type || !_type->event) continue;
				if (out.FindEvent(_type->name)) { Error(graph.nodes[_n].id, std::format("A second \"{}\": only one runs", _type->name)); continue; }
				std::vector<CompiledGraph::Step> _steps;
				if (!Exec(static_cast<int>(_n), _steps) && _steps.size() > MAX_STEPS) Error(graph.nodes[_n].id, "The graph is too large once its paths are laid out");
				out.events.emplace_back(_type->name, std::move(_steps));
			}
			out.valid = out.errors.empty();
		}
	};
}

CompiledGraph Krampus::CompileGraph(const NodeGraph& _graph, const NodeLibrary& _library, const GraphResolver* _resolve)
{
	CompiledGraph _out;
	Compiler{ _graph, _library, _resolve ? _resolve : &_library.resolve, _out }.Run();
	return _out;
}

void Krampus::RunGraphEvent(const CompiledGraph& _graph, std::string_view _event, std::vector<GraphValue>& _slots, void* _context)
{
	if (!_graph.valid || _slots.size() != _graph.initialSlots.size()) return;
	const std::vector<CompiledGraph::Step>* _steps = _graph.FindEvent(_event);
	if (!_steps) return;
	NodeArgs _args;
	_args.slots = _slots.data();
	_args.context = _context;
	// Jumps only go forward: this loop runs at most _steps->size() times.
	for (size_t _pc = 0; _pc < _steps->size();)
	{
		const CompiledGraph::Step& _step = (*_steps)[_pc];
		switch (_step.op)
		{
		case CompiledGraph::Op::Run:
		{
			const CompiledGraph::Node& _node = _graph.nodes[_step.node];
			_args.inputs = _graph.pinSlots.data() + _node.inputs;
			_args.outputs = _graph.pinSlots.data() + _node.outputs;
			_args.node = _node.id;
			_node.type->run(_args);
			++_pc;
			break;
		}
		case CompiledGraph::Op::JumpIfFalse:
			_pc = _slots[_step.slot].b ? _pc + 1 : static_cast<size_t>(_step.target);
			break;
		case CompiledGraph::Op::Jump:
			_pc = static_cast<size_t>(_step.target);
			break;
		}
	}
}
