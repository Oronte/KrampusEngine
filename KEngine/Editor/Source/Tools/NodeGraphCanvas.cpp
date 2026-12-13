#include "NodeGraphCanvas.h"
#include <algorithm>
#include <cmath>
#include <cstring>

using namespace Krampus;

// The canvas works in graph units (a node's position); screen = origin + pan + point * zoom. Inline constants are real ImGui
// widgets placed over the nodes (submitted before the background button, so they win the mouse); everything else (picking,
// dragging, linking) is decided from the mouse position over the background button.

namespace
{
	constexpr float NODE_WIDTH = 210.f, HEADER = 24.f, ROW = 22.f, PIN_RADIUS = 5.f, PIN_PICK = 9.f, CORNER = 12.f;

	struct PinPlace { int pin; ImVec2 at; };
	struct NodePlace
	{
		const NodeType*			type	= nullptr;
		ImVec2					min, max;
		std::vector<PinPlace>	pins;
	};

	ImVec2 Add(ImVec2 _a, ImVec2 _b) { return ImVec2(_a.x + _b.x, _a.y + _b.y); }
	float Distance2(ImVec2 _a, ImVec2 _b) { return (_a.x - _b.x) * (_a.x - _b.x) + (_a.y - _b.y) * (_a.y - _b.y); }
	bool Inside(ImVec2 _p, ImVec2 _min, ImVec2 _max) { return _p.x >= _min.x && _p.y >= _min.y && _p.x <= _max.x && _p.y <= _max.y; }

	bool Linked(const NodeGraph& _graph, std::uint32_t _node, const std::string& _pin, bool _output)
	{
		for (const GraphLink& _l : _graph.links)
			if (_output ? (_l.fromNode == _node && _l.fromPin == _pin) : (_l.toNode == _node && _l.toPin == _pin)) return true;
		return false;
	}

	// Rows: the outputs first (on the right), then the inputs (on the left, with their constant when unlinked).
	NodePlace Place(const GraphNode& _node, const NodeType* _type, ImVec2 _origin, float _zoom)
	{
		NodePlace _p;
		_p.type = _type;
		_p.min = Add(_origin, ImVec2(_node.position.x * _zoom, _node.position.y * _zoom));
		int _rows = 0;
		if (_type)
		{
			for (int _pass = 0; _pass < 2; ++_pass)
				for (int _i = 0; _i < static_cast<int>(_type->pins.size()); ++_i)
				{
					const PinDef& _pin = _type->pins[_i];
					if (_pin.output != (_pass == 0)) continue;
					const float _y = _p.min.y + (HEADER + ROW * (_rows + 0.5f)) * _zoom;
					_p.pins.push_back({ _i, ImVec2(_pin.output ? _p.min.x + NODE_WIDTH * _zoom : _p.min.x, _y) });
					++_rows;
				}
		}
		_p.max = Add(_p.min, ImVec2(NODE_WIDTH * _zoom, (HEADER + ROW * std::max(_rows, 1) + 6.f) * _zoom));
		return _p;
	}

	void DrawPin(ImDrawList* _draw, ImVec2 _at, PinType _type, bool _linked, float _zoom)
	{
		const ImU32 _color = NodeCanvas::PinColor(_type);
		const float _r = PIN_RADIUS * _zoom;
		if (_type == PinType::Exec)
		{
			const ImVec2 _a(_at.x - _r, _at.y - _r), _b(_at.x - _r, _at.y + _r), _c(_at.x + _r, _at.y);
			if (_linked) _draw->AddTriangleFilled(_a, _b, _c, _color);
			else _draw->AddTriangle(_a, _b, _c, _color, 1.5f);
		}
		else if (_linked) _draw->AddCircleFilled(_at, _r, _color);
		else _draw->AddCircle(_at, _r, _color, 0, 1.5f);
	}

	void DrawLink(ImDrawList* _draw, ImVec2 _from, ImVec2 _to, ImU32 _color, float _thickness)
	{
		const float _bend = std::max(40.f, std::abs(_to.x - _from.x) * 0.5f);
		_draw->AddBezierCubic(_from, ImVec2(_from.x + _bend, _from.y), ImVec2(_to.x - _bend, _to.y), _to, _color, _thickness);
	}

	// The constant of an unlinked input, as a widget. True when changed (the text in _value).
	bool EditConstant(const PinDef& _pin, std::string& _value, const NodeCanvas::Hooks& _hooks)
	{
		GraphValue _v;
		ParseValue(_pin.type, _value, _v);
		switch (_pin.type)
		{
		case PinType::Bool:
			if (!ImGui::Checkbox("##v", &_v.b)) return false;
			break;
		case PinType::Int:
			if (!ImGui::DragInt("##v", &_v.i, 0.1f)) return false;
			break;
		case PinType::Float:
			if (!ImGui::DragFloat("##v", &_v.f, 0.1f, 0.f, 0.f, "%.3g")) return false;
			break;
		case PinType::Vector:
			if (!ImGui::DragFloat2("##v", &_v.v.x, 0.5f, 0.f, 0.f, "%.3g")) return false;
			break;
		case PinType::Element:
		case PinType::Name:
			return _hooks.editChoice ? _hooks.editChoice(_pin, _value) : false;
		case PinType::Transform:
		{
			// Position and rotation only: scale and shear are kept (rarely a constant; Make Transform gives them all).
			BoneTransform _t = _v.t.Decompose();
			float _xyr[3] = { _t.position.x, _t.position.y, _t.rotation };
			if (!ImGui::DragFloat3("##v", _xyr, 0.5f, 0.f, 0.f, "%.3g")) return false;
			_t.position = FVector2(_xyr[0], _xyr[1]);
			_t.rotation = _xyr[2];
			_v.t = Affine2D::FromBone(_t);
			break;
		}
		default:
			return false;
		}
		_value = FormatValue(_pin.type, _v);
		return true;
	}

	void Change(const NodeCanvas::Hooks& _hooks, const std::string& _key)
	{
		if (_hooks.beforeChange) _hooks.beforeChange(_key);
	}

	void AddMenu(NodeCanvas::State& _state, NodeGraph& _graph, const NodeLibrary& _library, const NodeCanvas::Hooks& _hooks)
	{
		if (!ImGui::BeginPopup("AddNode")) return;
		if (_state.focusSearch) { ImGui::SetKeyboardFocusHere(); _state.focusSearch = false; }
		ImGui::SetNextItemWidth(240.f);
		ImGui::InputTextWithHint("##search", "Search nodes", _state.search, sizeof(_state.search));
		std::string _filter = _state.search;
		std::transform(_filter.begin(), _filter.end(), _filter.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		const auto _hasEvent = [&](const std::string& _type)
		{
			return std::any_of(_graph.nodes.begin(), _graph.nodes.end(), [&](const GraphNode& _n) { return _n.type == _type; });
		};
		const auto _item = [&](const NodeType& _type)
		{
			const bool _taken = _type.event && _hasEvent(_type.name);		// one node per event
			ImGui::BeginDisabled(_taken);
			if (ImGui::Selectable(_type.name.c_str()))
			{
				Change(_hooks, "");
				const std::uint32_t _id = _graph.AddNode(_type.name, FVector2(_state.menuAt.x, _state.menuAt.y)).id;
				_state.selected = { _id };
				_state.comment = -1;
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndDisabled();
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
				ImGui::SetTooltip("%s", _taken ? "The graph has this event already." : _type.tooltip.c_str());
		};
		ImGui::BeginChild("##types", ImVec2(260.f, 320.f));
		if (_filter.empty())
		{
			if (ImGui::Selectable("Comment"))
			{
				Change(_hooks, "");
				_graph.comments.push_back({ FVector2(_state.menuAt.x, _state.menuAt.y), FVector2(300.f, 160.f), "Comment" });
				_state.comment = static_cast<int>(_graph.comments.size()) - 1;
				_state.selected.clear();
				ImGui::CloseCurrentPopup();
			}
			std::vector<std::string> _categories;
			for (const NodeType& _type : _library.types)
				if (std::find(_categories.begin(), _categories.end(), _type.category) == _categories.end()) _categories.push_back(_type.category);
			for (const std::string& _category : _categories)
				if (ImGui::TreeNode(_category.c_str()))
				{
					for (const NodeType& _type : _library.types) if (_type.category == _category) _item(_type);
					ImGui::TreePop();
				}
		}
		else
		{
			for (const NodeType& _type : _library.types)
			{
				std::string _name = _type.name + " " + _type.category;
				std::transform(_name.begin(), _name.end(), _name.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
				if (_name.find(_filter) != std::string::npos) _item(_type);
			}
		}
		ImGui::EndChild();
		ImGui::EndPopup();
	}
}

ImU32 NodeCanvas::PinColor(PinType _type)
{
	switch (_type)
	{
	case PinType::Exec:			return IM_COL32(235, 235, 235, 255);
	case PinType::Bool:			return IM_COL32(200, 60, 60, 255);
	case PinType::Int:			return IM_COL32(60, 200, 170, 255);
	case PinType::Float:		return IM_COL32(140, 210, 80, 255);
	case PinType::Vector:		return IM_COL32(240, 200, 50, 255);
	case PinType::Transform:	return IM_COL32(240, 140, 50, 255);
	case PinType::Element:		return IM_COL32(90, 150, 240, 255);
	case PinType::Name:			return IM_COL32(170, 110, 230, 255);
	}
	return IM_COL32_WHITE;
}

void NodeCanvas::Draw(const char* _id, State& _state, NodeGraph& _graph, const NodeLibrary& _library, const Hooks& _hooks)
{
	ImGui::BeginChild(_id, ImVec2(0.f, 0.f), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoMove);
	const ImVec2 _min = ImGui::GetCursorScreenPos(), _size = ImGui::GetContentRegionAvail();
	if (_size.x < 8.f || _size.y < 8.f) { ImGui::EndChild(); return; }
	const float _zoom = _state.zoom;
	const ImVec2 _origin = Add(_min, _state.pan);
	ImGuiIO& _io = ImGui::GetIO();
	ImDrawList* _draw = ImGui::GetWindowDrawList();
	const auto _toGraph = [&](ImVec2 _p) { return ImVec2((_p.x - _origin.x) / _zoom, (_p.y - _origin.y) / _zoom); };
	const auto _toScreen = [&](FVector2 _p) { return Add(_origin, ImVec2(_p.x * _zoom, _p.y * _zoom)); };

	// Grid.
	_draw->AddRectFilled(_min, Add(_min, _size), IM_COL32(28, 28, 32, 255));
	const float _step = 32.f * _zoom;
	for (float _x = std::fmod(_state.pan.x, _step); _x < _size.x; _x += _step)
		_draw->AddLine(ImVec2(_min.x + _x, _min.y), ImVec2(_min.x + _x, _min.y + _size.y), IM_COL32(255, 255, 255, 12));
	for (float _y = std::fmod(_state.pan.y, _step); _y < _size.y; _y += _step)
		_draw->AddLine(ImVec2(_min.x, _min.y + _y), ImVec2(_min.x + _size.x, _min.y + _y), IM_COL32(255, 255, 255, 12));

	// Comments (under everything).
	for (int _i = 0; _i < static_cast<int>(_graph.comments.size()); ++_i)
	{
		const GraphComment& _c = _graph.comments[_i];
		const ImVec2 _a = _toScreen(_c.position), _b = _toScreen(FVector2(_c.position.x + _c.size.x, _c.position.y + _c.size.y));
		_draw->AddRectFilled(_a, _b, IM_COL32(80, 90, 110, 60), 4.f);
		_draw->AddRectFilled(_a, ImVec2(_b.x, _a.y + HEADER * _zoom), IM_COL32(80, 90, 110, 140), 4.f, ImDrawFlags_RoundCornersTop);
		_draw->AddRect(_a, _b, _state.comment == _i ? IM_COL32(255, 200, 80, 255) : IM_COL32(120, 130, 150, 160), 4.f);
		_draw->AddTriangleFilled(ImVec2(_b.x - CORNER * _zoom, _b.y), _b, ImVec2(_b.x, _b.y - CORNER * _zoom), IM_COL32(160, 170, 190, 160));
		_draw->PushClipRect(_a, _b, true);
		_draw->AddText(ImVec2(_a.x + 6.f * _zoom, _a.y + 4.f * _zoom), IM_COL32(230, 230, 240, 255), _c.text.c_str());
		_draw->PopClipRect();
	}

	// Places of the nodes and pins.
	std::vector<NodePlace> _places;
	_places.reserve(_graph.nodes.size());
	for (const GraphNode& _node : _graph.nodes) _places.push_back(Place(_node, _library.Find(_node.type), _origin, _zoom));
	const auto _pinAt = [&](std::uint32_t _node, const std::string& _pin, ImVec2& _out)
	{
		const int _n = _graph.FindNode(_node);
		if (_n < 0 || !_places[_n].type) return false;
		for (const PinPlace& _p : _places[_n].pins)
			if (_places[_n].type->pins[_p.pin].name == _pin) { _out = _p.at; return true; }
		return false;
	};

	// Links.
	for (const GraphLink& _l : _graph.links)
	{
		ImVec2 _a, _b;
		if (!_pinAt(_l.fromNode, _l.fromPin, _a) || !_pinAt(_l.toNode, _l.toPin, _b)) continue;
		const int _n = _graph.FindNode(_l.fromNode);
		const PinType _type = _places[_n].type->pins[_places[_n].type->FindPin(_l.fromPin)].type;
		DrawLink(_draw, _a, _b, PinColor(_type), (_type == PinType::Exec ? 3.f : 2.f) * _zoom);
	}

	// Nodes.
	ImGui::SetWindowFontScale(_zoom);
	const float _text = ImGui::GetFontSize();
	for (size_t _i = 0; _i < _graph.nodes.size(); ++_i)
	{
		const GraphNode& _node = _graph.nodes[_i];
		const NodePlace& _p = _places[_i];
		const bool _selected = std::find(_state.selected.begin(), _state.selected.end(), _node.id) != _state.selected.end();
		const std::string _problem = !_p.type ? "Unknown node type \"" + _node.type + "\"" : _hooks.nodeProblem ? _hooks.nodeProblem(_node.id) : "";
		const ImU32 _header = !_p.type ? IM_COL32(120, 40, 40, 255) : _p.type->event ? IM_COL32(150, 40, 40, 255)
			: _p.type->IsPure() ? IM_COL32(50, 110, 70, 255) : IM_COL32(50, 80, 140, 255);
		_draw->AddRectFilled(_p.min, _p.max, IM_COL32(40, 40, 46, 235), 6.f * _zoom);
		_draw->AddRectFilled(_p.min, ImVec2(_p.max.x, _p.min.y + HEADER * _zoom), _header, 6.f * _zoom, ImDrawFlags_RoundCornersTop);
		_draw->AddText(ImVec2(_p.min.x + 8.f * _zoom, _p.min.y + (HEADER * _zoom - _text) * 0.5f), IM_COL32_WHITE, _node.type.c_str());
		_draw->AddRect(_p.min, _p.max, !_problem.empty() ? IM_COL32(240, 70, 70, 255) : _selected ? IM_COL32(255, 200, 80, 255) : IM_COL32(20, 20, 24, 255),
			6.f * _zoom, 0, _selected || !_problem.empty() ? 2.f : 1.f);
		if (!_p.type) continue;
		for (const PinPlace& _pp : _p.pins)
		{
			const PinDef& _pin = _p.type->pins[_pp.pin];
			if (_pin.type != PinType::Name) DrawPin(_draw, _pp.at, _pin.type, Linked(_graph, _node.id, _pin.name, _pin.output), _zoom);
			const float _y = _pp.at.y - _text * 0.5f;
			if (_pin.output)
				_draw->AddText(ImVec2(_pp.at.x - 10.f * _zoom - ImGui::CalcTextSize(_pin.name.c_str()).x, _y), IM_COL32(220, 220, 220, 255), _pin.name.c_str());
			else
				_draw->AddText(ImVec2(_pp.at.x + 10.f * _zoom, _y), IM_COL32(220, 220, 220, 255), _pin.name.c_str());
		}
	}

	// Constants of the unlinked inputs (widgets: they take the mouse before the background below). Framed: an unchecked box would
	// otherwise vanish on the node's body.
	ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
	for (size_t _i = 0; _i < _graph.nodes.size(); ++_i)
	{
		GraphNode& _node = _graph.nodes[_i];
		const NodePlace& _p = _places[_i];
		if (!_p.type || _p.max.x < _min.x || _p.min.x > _min.x + _size.x || _p.max.y < _min.y || _p.min.y > _min.y + _size.y) continue;
		ImGui::PushID(static_cast<int>(_node.id));
		for (const PinPlace& _pp : _p.pins)
		{
			const PinDef& _pin = _p.type->pins[_pp.pin];
			if (_pin.output || _pin.type == PinType::Exec || Linked(_graph, _node.id, _pin.name, false)) continue;
			const float _x = _pp.at.x + 14.f * _zoom + ImGui::CalcTextSize(_pin.name.c_str()).x;
			const float _width = _p.max.x - 8.f * _zoom - _x;
			if (_width < 20.f) continue;
			ImGui::SetCursorScreenPos(ImVec2(_x, _pp.at.y - ImGui::GetFrameHeight() * 0.5f));
			ImGui::SetNextItemWidth(_width);
			ImGui::PushID(_pp.pin);
			const std::string* _saved = _node.Value(_pin.name);
			std::string _value = _saved ? *_saved : _pin.value;
			if (EditConstant(_pin, _value, _hooks))
			{
				Change(_hooks, "value:" + std::to_string(_node.id) + ":" + _pin.name);
				_node.SetValue(_pin.name, _value);
			}
			if (ImGui::IsItemHovered() && !_pin.tooltip.empty()) ImGui::SetTooltip("%s", _pin.tooltip.c_str());
			ImGui::PopID();
		}
		ImGui::PopID();
	}
	ImGui::PopStyleVar();
	ImGui::SetWindowFontScale(1.f);

	// The background: picking, dragging, linking, menus.
	ImGui::SetCursorScreenPos(_min);
	ImGui::InvisibleButton("##canvas", _size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_MouseButtonRight);
	const bool _hovered = ImGui::IsItemHovered(), _active = ImGui::IsItemActive();
	const ImVec2 _mouse = _io.MousePos;

	int _overNode = -1, _overPin = -1;		// _overPin: index in the node type's pins
	for (int _i = static_cast<int>(_places.size()) - 1; _i >= 0 && _overNode < 0; --_i)
	{
		const NodePlace& _p = _places[_i];
		if (_p.type)
			for (const PinPlace& _pp : _p.pins)
				if (_p.type->pins[_pp.pin].type != PinType::Name && Distance2(_mouse, _pp.at) < PIN_PICK * PIN_PICK * _zoom * _zoom)
				{
					_overNode = _i;
					_overPin = _pp.pin;
				}
		if (_overNode < 0 && Inside(_mouse, _p.min, _p.max)) _overNode = _i;
	}
	int _overComment = -1;
	bool _overCorner = false;
	if (_overNode < 0)
		for (int _i = static_cast<int>(_graph.comments.size()) - 1; _i >= 0; --_i)
		{
			const GraphComment& _c = _graph.comments[_i];
			const ImVec2 _a = _toScreen(_c.position), _b = _toScreen(FVector2(_c.position.x + _c.size.x, _c.position.y + _c.size.y));
			const bool _corner = Inside(_mouse, ImVec2(_b.x - CORNER * _zoom, _b.y - CORNER * _zoom), _b);
			if (_corner || Inside(_mouse, _a, ImVec2(_b.x, _a.y + HEADER * _zoom))) { _overComment = _i; _overCorner = _corner; break; }
		}

	if (_hovered)
	{
		if (_overNode >= 0 && _overPin >= 0)
		{
			const PinDef& _pin = _places[_overNode].type->pins[_overPin];
			ImGui::SetTooltip("%s (%s)%s%s", _pin.name.c_str(), PinTypeName(_pin.type), _pin.tooltip.empty() ? "" : "\n", _pin.tooltip.c_str());
		}
		else if (_overNode >= 0 && _state.drag == State::Drag::None)
		{
			const std::string _problem = !_places[_overNode].type ? "Unknown node type" : _hooks.nodeProblem ? _hooks.nodeProblem(_graph.nodes[_overNode].id) : "";
			if (_mouse.y < _places[_overNode].min.y + HEADER * _zoom || !_problem.empty())
				ImGui::SetTooltip("%s%s%s", _places[_overNode].type ? _places[_overNode].type->tooltip.c_str() : "", _problem.empty() ? "" : "\n\nProblem: ", _problem.c_str());
		}

		// Wheel: zoom around the mouse.
		if (_io.MouseWheel != 0.f)
		{
			const ImVec2 _before = _toGraph(_mouse);
			_state.zoom = std::clamp(_state.zoom * (_io.MouseWheel > 0.f ? 1.1f : 1.f / 1.1f), 0.3f, 2.f);
			_state.pan = ImVec2(_mouse.x - _min.x - _before.x * _state.zoom, _mouse.y - _min.y - _before.y * _state.zoom);
		}

		if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		{
			if (_overNode >= 0 && _overPin >= 0)
			{
				_state.drag = State::Drag::Link;
				_state.linkNode = _graph.nodes[_overNode].id;
				_state.linkPin = _overPin;
			}
			else if (_overNode >= 0)
			{
				const std::uint32_t _id = _graph.nodes[_overNode].id;
				auto _it = std::find(_state.selected.begin(), _state.selected.end(), _id);
				if (_io.KeyCtrl) { if (_it != _state.selected.end()) _state.selected.erase(_it); else _state.selected.push_back(_id); }
				else if (_it == _state.selected.end()) _state.selected = { _id };
				_state.comment = -1;
				_state.drag = State::Drag::Nodes;
			}
			else if (_overComment >= 0)
			{
				_state.comment = _overComment;
				_state.selected.clear();
				_state.drag = _overCorner ? State::Drag::CommentSize : State::Drag::Comment;
			}
			else
			{
				_state.selected.clear();
				_state.comment = -1;
			}
		}
		if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && _overComment >= 0 && !_overCorner)
		{
			_state.editComment = _overComment;
			std::snprintf(_state.commentText, sizeof(_state.commentText), "%s", _graph.comments[_overComment].text.c_str());
			ImGui::OpenPopup("CommentText");
		}
		if (ImGui::IsMouseReleased(ImGuiMouseButton_Right) && Distance2(_io.MouseClickedPos[ImGuiMouseButton_Right], _mouse) < 16.f)
		{
			if (_overNode >= 0 && _overPin >= 0)
			{
				const PinDef& _pin = _places[_overNode].type->pins[_overPin];
				if (Linked(_graph, _graph.nodes[_overNode].id, _pin.name, _pin.output))
				{
					Change(_hooks, "");
					_graph.Unlink(_graph.nodes[_overNode].id, _pin.name, _pin.output);
				}
			}
			else if (_overNode >= 0)
			{
				const std::uint32_t _id = _graph.nodes[_overNode].id;
				if (std::find(_state.selected.begin(), _state.selected.end(), _id) == _state.selected.end()) _state.selected = { _id };
				ImGui::OpenPopup("NodeMenu");
			}
			else if (_overComment >= 0)
			{
				_state.comment = _overComment;
				ImGui::OpenPopup("CommentMenu");
			}
			else
			{
				const ImVec2 _at = _toGraph(_mouse);
				_state.menuAt = _at;
				_state.search[0] = 0;
				_state.focusSearch = true;
				ImGui::OpenPopup("AddNode");
			}
		}
	}

	// Dragging.
	if (_active && (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.f) || ImGui::IsMouseDragging(ImGuiMouseButton_Right, 4.f)))
		_state.pan = Add(_state.pan, _io.MouseDelta);
	if (_state.drag == State::Drag::Nodes && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.f) && (_io.MouseDelta.x != 0.f || _io.MouseDelta.y != 0.f))
	{
		Change(_hooks, "move");
		for (GraphNode& _node : _graph.nodes)
			if (std::find(_state.selected.begin(), _state.selected.end(), _node.id) != _state.selected.end())
				_node.position = FVector2(_node.position.x + _io.MouseDelta.x / _zoom, _node.position.y + _io.MouseDelta.y / _zoom);
	}
	if ((_state.drag == State::Drag::Comment || _state.drag == State::Drag::CommentSize) && _state.comment >= 0 && _state.comment < static_cast<int>(_graph.comments.size())
		&& ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.f) && (_io.MouseDelta.x != 0.f || _io.MouseDelta.y != 0.f))
	{
		Change(_hooks, "comment");
		GraphComment& _c = _graph.comments[_state.comment];
		const FVector2 _d(_io.MouseDelta.x / _zoom, _io.MouseDelta.y / _zoom);
		if (_state.drag == State::Drag::Comment) _c.position = FVector2(_c.position.x + _d.x, _c.position.y + _d.y);
		else _c.size = FVector2(std::max(60.f, _c.size.x + _d.x), std::max(40.f, _c.size.y + _d.y));
	}
	if (_state.drag == State::Drag::Link)
	{
		const int _from = _graph.FindNode(_state.linkNode);
		const NodeType* _type = _from >= 0 ? _library.Find(_graph.nodes[_from].type) : nullptr;
		if (!_type || _state.linkPin < 0 || _state.linkPin >= static_cast<int>(_type->pins.size())) _state.drag = State::Drag::None;
		else
		{
			const PinDef& _pin = _type->pins[_state.linkPin];
			ImVec2 _at;
			_pinAt(_state.linkNode, _pin.name, _at);
			if (_pin.output) DrawLink(_draw, _at, _mouse, PinColor(_pin.type), 2.f * _zoom);
			else DrawLink(_draw, _mouse, _at, PinColor(_pin.type), 2.f * _zoom);
			if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
			{
				if (_overNode >= 0 && _overPin >= 0 && _graph.nodes[_overNode].id != _state.linkNode)
				{
					const PinDef& _other = _places[_overNode].type->pins[_overPin];
					if (_other.output != _pin.output && _other.type == _pin.type)
					{
						GraphLink _link = _pin.output
							? GraphLink{ _state.linkNode, _pin.name, _graph.nodes[_overNode].id, _other.name }
							: GraphLink{ _graph.nodes[_overNode].id, _other.name, _state.linkNode, _pin.name };
						Change(_hooks, "");
						// One link into a data input, one link out of an exec output: the new one replaces it.
						if (_pin.type != PinType::Exec) _graph.Unlink(_link.toNode, _link.toPin, false);
						if (_pin.type == PinType::Exec) _graph.Unlink(_link.fromNode, _link.fromPin, true);
						_graph.links.push_back(_link);
					}
				}
			}
		}
	}
	if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) _state.drag = State::Drag::None;

	// Delete key: the selection.
	if (ImGui::IsWindowFocused() && !_io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Delete, false) && (!_state.selected.empty() || _state.comment >= 0))
	{
		Change(_hooks, "");
		for (const std::uint32_t _id : _state.selected) _graph.RemoveNode(_id);
		if (_state.comment >= 0 && _state.comment < static_cast<int>(_graph.comments.size())) _graph.comments.erase(_graph.comments.begin() + _state.comment);
		_state.selected.clear();
		_state.comment = -1;
	}

	// Menus.
	AddMenu(_state, _graph, _library, _hooks);
	if (ImGui::BeginPopup("NodeMenu"))
	{
		if (ImGui::MenuItem("Delete", "Del"))
		{
			Change(_hooks, "");
			for (const std::uint32_t _id : _state.selected) _graph.RemoveNode(_id);
			_state.selected.clear();
		}
		if (ImGui::MenuItem("Remove links"))
		{
			Change(_hooks, "");
			for (const std::uint32_t _id : _state.selected)
				std::erase_if(_graph.links, [&](const GraphLink& _l) { return _l.fromNode == _id || _l.toNode == _id; });
		}
		ImGui::EndPopup();
	}
	if (ImGui::BeginPopup("CommentMenu"))
	{
		if (ImGui::MenuItem("Edit text") && _state.comment >= 0 && _state.comment < static_cast<int>(_graph.comments.size()))
		{
			_state.editComment = _state.comment;
			std::snprintf(_state.commentText, sizeof(_state.commentText), "%s", _graph.comments[_state.comment].text.c_str());
			_state.openCommentEdit = true;
		}
		if (ImGui::MenuItem("Delete") && _state.comment >= 0 && _state.comment < static_cast<int>(_graph.comments.size()))
		{
			Change(_hooks, "");
			_graph.comments.erase(_graph.comments.begin() + _state.comment);
			_state.comment = -1;
		}
		ImGui::EndPopup();
	}
	if (_state.openCommentEdit) { ImGui::OpenPopup("CommentText"); _state.openCommentEdit = false; }
	if (ImGui::BeginPopup("CommentText"))
	{
		ImGui::InputTextMultiline("##text", _state.commentText, sizeof(_state.commentText), ImVec2(300.f, 80.f));
		if (ImGui::Button("OK") && _state.editComment >= 0 && _state.editComment < static_cast<int>(_graph.comments.size()))
		{
			Change(_hooks, "");
			_graph.comments[_state.editComment].text = _state.commentText;
			_state.editComment = -1;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	ImGui::EndChild();
}
