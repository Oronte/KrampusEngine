#include "EditorContext.h"
#include "EditorTools.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "Actors/Actor.h"
#include "Components/AnimationComponentSM.h"
#include "Graphics/Resources/AnimationAsset.h"
#include "Shortcuts.h"
#include "EditorAssets.h"
#include "Core/TextAssets.h"
#include <imgui.h>
#include <cmath>
#include <format>

using namespace Krampus;

// The Animation Graph: the state machine of an AnimationComponentSM drawn as boxes (its animations) and arrows (transitions).
//   - drag from the dot on the right of a box to another box: a transition;
//   - click an arrow: its conditions on the right (all must be true), on the parameters the game sets (SetBool, SetTrigger...);
//   - the Any box: transitions that leave whatever animation plays (hurt, die);
//   - drag a box to move it, the right or middle mouse button to move the view, the wheel to zoom.
// In Play the animation that plays is lit and the parameters can be changed live; the graph itself is edited while stopped.

namespace
{
	constexpr float		NODE_WIDTH		= 150.f;
	constexpr float		NODE_HEIGHT		= 46.f;
	constexpr float		HANDLE_RADIUS	= 6.f;
	constexpr float		PANEL_WIDTH		= 330.f;
	const std::string	ANY				= AnimationTransition::ANY;

	struct AnimationGraphState
	{
		bool				open			= false;
		const void*			component		= nullptr;	// the component the state below is about (compared only, never used)
		ImVec2				pan			= ImVec2(40.f, 40.f);
		float				zoom			= 1.f;
		std::string			selectedNode;
		int					selectedTransition = -1;
		std::string			dragNode;
		ImVec2				dragGrab;					// where in the box it was grabbed (graph units)
		bool				dragMoved		= false;
		std::string			linkFrom;					// a transition being drawn from this box
		std::string			menuNode;					// the box the right click menu is about
		char				renameBuffer[64]	= "";
		int					renaming		= -1;
	};

	AnimationGraphState*	state	= nullptr;	// the window being drawn
	std::function<void(const std::string&, const std::string&)>	record;	// the undo of the window being drawn

	const char* TYPE_NAMES[] = { "Bool", "Int", "Float", "Trigger" };
	const char* TEST_NAMES[] = { "is true", "is false", "==", "!=", ">", "<" };

	bool IsTruthType(const int _type)
	{
		return _type == static_cast<int>(AnimationParameterType::Bool) || _type == static_cast<int>(AnimationParameterType::Trigger);
	}

	ImVec2 operator+(const ImVec2& _a, const ImVec2& _b) { return ImVec2(_a.x + _b.x, _a.y + _b.y); }
	ImVec2 operator-(const ImVec2& _a, const ImVec2& _b) { return ImVec2(_a.x - _b.x, _a.y - _b.y); }
	ImVec2 operator*(const ImVec2& _a, const float _f) { return ImVec2(_a.x * _f, _a.y * _f); }

	float DistanceToSegment(const ImVec2& _p, const ImVec2& _a, const ImVec2& _b)
	{
		const ImVec2 _ab = _b - _a, _ap = _p - _a;
		const float _length = _ab.x * _ab.x + _ab.y * _ab.y;
		const float _t = _length > 0.f ? std::clamp((_ap.x * _ab.x + _ap.y * _ab.y) / _length, 0.f, 1.f) : 0.f;
		const ImVec2 _closest = _a + _ab * _t;
		return std::sqrt((_p.x - _closest.x) * (_p.x - _closest.x) + (_p.y - _closest.y) * (_p.y - _closest.y));
	}

	// Where a line leaving the center of a box along _direction crosses its edge.
	ImVec2 EdgeOfBox(const ImVec2& _center, const ImVec2& _half, const ImVec2& _direction)
	{
		const float _tx = std::abs(_direction.x) > 1e-5f ? _half.x / std::abs(_direction.x) : 1e9f;
		const float _ty = std::abs(_direction.y) > 1e-5f ? _half.y / std::abs(_direction.y) : 1e9f;
		return _center + _direction * std::min(_tx, _ty);
	}

	// Everything a window needs about its graph (the selected actor's component, or a file), found again every frame.
	struct Graph
	{
		AnimationComponentSM*				component	= nullptr;	// the selected actor's (live values in Play); null for a file
		AnimationGraph*						data		= nullptr;
		String*								start		= nullptr;	// the animation the level starts with
		const std::vector<AnimationClip>*	clips		= nullptr;	// the boxes
		std::function<void()>				changed;				// after a change of the parameters or of the start
		std::vector<std::string>			names;		// the animations (clips), then "*"
		std::string							owner;
		std::string							animationFile;	// the .kanim the clips come from (empty: the component's own)
	};

	void FillNames(Graph& _graph)
	{
		for (const AnimationClip& _clip : *_graph.clips)
		{
			const std::string _name = _clip.name;
			if (std::find(_graph.names.begin(), _graph.names.end(), _name) == _graph.names.end()) _graph.names.push_back(_name);
		}
		_graph.names.push_back(ANY);
	}

	bool FindGraph(EditorContext& _context, Graph& _graph, AnimationAsset& _clipsOfFile)
	{
		if (!_context.selected) return false;
		AnimationComponentSM* _component = _context.selected->GetComponent<AnimationComponentSM>();
		if (!_component) return false;
		_graph.component = _component;
		_graph.data = &_component->graph;
		_graph.start = &_component->startAnimation;
		_graph.clips = &_component->clips;
		_graph.animationFile = _component->animation;
		if (!_graph.animationFile.empty() && AnimationAsset::Load(_graph.animationFile, _clipsOfFile)) _graph.clips = &_clipsOfFile.clips;
		_graph.changed = [_component]() { _component->ResetParameters(); _component->ApplyClips(); };
		_graph.owner = _context.selected->GetName();
		FillNames(_graph);
		return true;
	}

	// Where a box is (graph units): the saved place, else a grid (the Any box on the left).
	ImVec2 PositionOf(const AnimationGraph& _graph, const std::vector<std::string>& _names, const std::string& _name)
	{
		const auto _saved = _graph.positions.find(_name);
		if (_saved != _graph.positions.end()) return ImVec2(_saved->second.x, _saved->second.y);
		if (_name == ANY) return ImVec2(0.f, 0.f);
		const int _index = static_cast<int>(std::find(_names.begin(), _names.end(), _name) - _names.begin());
		return ImVec2(220.f + (_index % 3) * 210.f, (_index / 3) * 110.f);
	}

	bool HasNode(const Graph& _graph, const std::string& _name)
	{
		return std::find(_graph.names.begin(), _graph.names.end(), _name) != _graph.names.end();
	}

	void Record(EditorContext&, const std::string& _label, const std::string& _key = "")
	{
		record(_label, _key.empty() ? std::string() : "graph." + _key);
	}

	// ---- Right panel: parameters

	void DrawParameters(EditorContext& _context, Graph& _graph, const bool _playing)
	{
		AnimationGraph& _data = (*_graph.data);
		ImGui::SeparatorText("Parameters");
		ImGui::TextDisabled(_playing ? "Live values: change them to test the transitions." : "Values the game sets: SetBool, SetInt, SetFloat, SetTrigger.");

		int _remove = -1;
		for (int _i = 0; _i < static_cast<int>(_data.parameters.size()); ++_i)
		{
			AnimationParameter& _parameter = _data.parameters[_i];
			ImGui::PushID(_i);

			// Name: applied when the field is left (one undo step, and the conditions follow the new name).
			ImGui::SetNextItemWidth(110.f);
			if (state->renaming != _i) std::snprintf(state->renameBuffer, sizeof(state->renameBuffer), "%s", _parameter.name.c_str());
			ImGui::BeginDisabled(_playing);
			char _buffer[64];
			std::snprintf(_buffer, sizeof(_buffer), "%s", state->renaming == _i ? state->renameBuffer : _parameter.name.c_str());
			if (ImGui::InputText("##name", _buffer, sizeof(_buffer))) { state->renaming = _i; std::snprintf(state->renameBuffer, sizeof(state->renameBuffer), "%s", _buffer); }
			EditorUI::Tooltip("Name of the parameter: what the game sets with SetBool / SetFloat / SetTrigger, and the conditions test. Applied when the field is left.");
			if (ImGui::IsItemDeactivatedAfterEdit() && state->renaming == _i)
			{
				const std::string _new = state->renameBuffer;
				const bool _taken = _data.FindParameter(_new) != nullptr;
				if (!_new.empty() && !_taken && _new != _parameter.name)
				{
					Record(_context, "Rename parameter");
					for (AnimationTransition& _transition : _data.transitions)
						for (AnimationCondition& _condition : _transition.conditions)
							if (_condition.parameter == _parameter.name) _condition.parameter = _new;
					_data.parameters[_i].name = _new;
					_graph.changed();
				}
				else if (_taken && _new != _parameter.name) LOG_WARNING("Animation Graph: a parameter is already named \"" + _new + "\"");
				state->renaming = -1;
			}

			ImGui::SameLine();
			ImGui::SetNextItemWidth(72.f);
			int _type = _parameter.type;
			if (ImGui::Combo("##type", &_type, TYPE_NAMES, 4) && _type != _parameter.type)
			{
				Record(_context, "Change parameter type");
				_data.parameters[_i].type = _type;
				if (IsTruthType(_type)) _data.parameters[_i].value = _data.parameters[_i].value != 0.f ? 1.f : 0.f;
				for (AnimationTransition& _transition : _data.transitions)	// the tests must suit the new type
					for (AnimationCondition& _condition : _transition.conditions)
						if (_condition.parameter == _data.parameters[_i].name)
						{
							if (IsTruthType(_type) && _condition.test > 1) _condition.test = 0;
							if (!IsTruthType(_type) && _condition.test < 2) _condition.test = 4;
						}
				_graph.changed();
			}
			EditorUI::Tooltip("Type of the parameter: Bool, Int, Float, or Trigger (true until a transition that tests it is taken).");
			ImGui::EndDisabled();

			// Value: the starting one while editing, the live one in Play.
			ImGui::SameLine();
			ImGui::SetNextItemWidth(70.f);
			AnimationParameter& _p = _data.parameters[_i];
			const float _shown = _playing ? _graph.component->GetParameter(_p.name) : _p.value;
			if (IsTruthType(_p.type))
			{
				bool _on = _shown != 0.f;
				if (ImGui::Checkbox("##value", &_on))
				{
					if (_playing) _graph.component->SetBool(_p.name, _on);
					else { Record(_context, "Change parameter value"); _p.value = _on ? 1.f : 0.f; _graph.changed(); }
				}
			}
			else if (_p.type == static_cast<int>(AnimationParameterType::Int))
			{
				int _value = static_cast<int>(std::round(_shown));
				if (ImGui::DragInt("##value", &_value))
				{
					if (_playing) _graph.component->SetInt(_p.name, _value);
					else { Record(_context, "Change parameter value", "value." + _p.name); _p.value = static_cast<float>(_value); _graph.changed(); }
				}
			}
			else
			{
				float _value = _shown;
				if (ImGui::DragFloat("##value", &_value, 0.05f))
				{
					if (_playing) _graph.component->SetFloat(_p.name, _value);
					else { Record(_context, "Change parameter value", "value." + _p.name); _p.value = _value; _graph.changed(); }
				}
			}
			EditorUI::Tooltip("The value it starts with. In Play: the live value (change it to test the transitions).");

			ImGui::SameLine();
			ImGui::BeginDisabled(_playing);
			if (ImGui::SmallButton("x")) _remove = _i;
			EditorUI::Tooltip("Deletes the parameter and the conditions that test it.");
			ImGui::EndDisabled();
			ImGui::PopID();
		}

		if (_remove >= 0)
		{
			Record(_context, "Delete parameter");
			const std::string _gone = _data.parameters[_remove].name;
			_data.parameters.erase(_data.parameters.begin() + _remove);
			for (AnimationTransition& _transition : _data.transitions)
				std::erase_if(_transition.conditions, [&](const AnimationCondition& _condition) { return _condition.parameter == _gone; });
			_graph.changed();
			state->renaming = -1;
		}

		ImGui::BeginDisabled(_playing);
		if (ImGui::Button("+ Parameter", ImVec2(-1.f, 0.f)))
		{
			Record(_context, "Add parameter");
			std::string _name = "param";
			for (int _n = 1; _data.FindParameter(_name); ++_n) _name = "param" + std::to_string(_n);
			_data.parameters.push_back({ _name, static_cast<int>(AnimationParameterType::Bool), 0.f });
			_graph.changed();
		}
		ImGui::EndDisabled();
	}

	// ---- Right panel: the selected transition

	void DrawTransition(EditorContext& _context, Graph& _graph, const bool _playing)
	{
		AnimationGraph& _data = (*_graph.data);
		AnimationTransition& _transition = _data.transitions[state->selectedTransition];
		ImGui::SeparatorText("Transition");
		ImGui::Text("%s  ->  %s", _transition.from == ANY ? "Any animation" : _transition.from.c_str(), _transition.to.c_str());

		ImGui::BeginDisabled(_playing);
		bool _wait = _transition.waitForEnd;
		if (ImGui::Checkbox("Wait for the end of the animation", &_wait))
		{
			Record(_context, "Edit transition");
			_data.transitions[state->selectedTransition].waitForEnd = _wait;
		}
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Only once the current animation reached its last frame (an attack plays to its end).");

		ImGui::TextDisabled(_transition.conditions.empty() ? "No condition: taken at once." : "All of these must be true:");
		int _remove = -1;
		for (int _c = 0; _c < static_cast<int>(_transition.conditions.size()); ++_c)
		{
			AnimationCondition& _condition = _data.transitions[state->selectedTransition].conditions[_c];
			ImGui::PushID(_c);
			const AnimationParameter* _parameter = _data.FindParameter(_condition.parameter);

			ImGui::SetNextItemWidth(110.f);
			if (ImGui::BeginCombo("##parameter", _condition.parameter.empty() ? "(parameter)" : _condition.parameter.c_str()))
			{
				for (const AnimationParameter& _choice : _data.parameters)
					if (ImGui::Selectable(_choice.name.c_str(), _choice.name == _condition.parameter))
					{
						Record(_context, "Edit condition");
						_condition.parameter = _choice.name;
						if (IsTruthType(_choice.type) && _condition.test > 1) _condition.test = 0;
						if (!IsTruthType(_choice.type) && _condition.test < 2) _condition.test = 4;
					}
				if (_data.parameters.empty()) ImGui::TextDisabled("Add a parameter first");
				ImGui::EndCombo();
			}
			EditorUI::Tooltip("The parameter this condition tests.");

			const bool _truth = !_parameter || IsTruthType(_parameter->type);
			ImGui::SameLine();
			ImGui::SetNextItemWidth(_truth ? 90.f : 50.f);
			if (ImGui::BeginCombo("##test", TEST_NAMES[std::clamp(_condition.test, 0, 5)]))
			{
				for (int _t = _truth ? 0 : 2; _t < (_truth ? 2 : 6); ++_t)
					if (ImGui::Selectable(TEST_NAMES[_t], _t == _condition.test))
					{
						Record(_context, "Edit condition");
						_condition.test = _t;
					}
				ImGui::EndCombo();
			}
			EditorUI::Tooltip("How the parameter is compared (true / false, or greater / less than the value).");

			if (!_truth)
			{
				ImGui::SameLine();
				ImGui::SetNextItemWidth(70.f);
				if (_parameter->type == static_cast<int>(AnimationParameterType::Int))
				{
					int _value = static_cast<int>(std::round(_condition.value));
					if (ImGui::DragInt("##value", &_value)) { Record(_context, "Edit condition", "condition"); _condition.value = static_cast<float>(_value); }
				}
				else if (ImGui::DragFloat("##value", &_condition.value, 0.05f)) Record(_context, "Edit condition", "condition");
				EditorUI::Tooltip("The value the parameter is compared with.");
			}
			if (!_condition.parameter.empty() && !_parameter)
				ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "No parameter \"%s\"", _condition.parameter.c_str());

			ImGui::SameLine();
			if (ImGui::SmallButton("x")) _remove = _c;
			EditorUI::Tooltip("Removes this condition.");
			ImGui::PopID();
		}
		if (_remove >= 0)
		{
			Record(_context, "Delete condition");
			auto& _conditions = _data.transitions[state->selectedTransition].conditions;
			_conditions.erase(_conditions.begin() + _remove);
		}

		if (ImGui::Button("+ Condition", ImVec2(-1.f, 0.f)))
		{
			Record(_context, "Add condition");
			AnimationCondition _condition;
			if (!_data.parameters.empty())
			{
				_condition.parameter = _data.parameters.front().name;
				_condition.test = IsTruthType(_data.parameters.front().type) ? 0 : 4;
			}
			_data.transitions[state->selectedTransition].conditions.push_back(_condition);
		}

		// Order: the first transition (of the same animation) whose conditions are true is taken.
		ImGui::Spacing();
		if (ImGui::Button("Higher priority") && state->selectedTransition > 0)
		{
			Record(_context, "Reorder transitions");
			std::swap(_data.transitions[state->selectedTransition], _data.transitions[state->selectedTransition - 1]);
			--state->selectedTransition;
		}
		ImGui::SameLine();
		if (ImGui::Button("Lower") && state->selectedTransition + 1 < static_cast<int>(_data.transitions.size()))
		{
			Record(_context, "Reorder transitions");
			std::swap(_data.transitions[state->selectedTransition], _data.transitions[state->selectedTransition + 1]);
			++state->selectedTransition;
		}
		ImGui::SameLine();
		if (ImGui::Button("Delete"))
		{
			Record(_context, "Delete transition");
			_data.transitions.erase(_data.transitions.begin() + state->selectedTransition);
			state->selectedTransition = -1;
		}
		ImGui::EndDisabled();
	}

	void DrawNodeDetails(EditorContext& _context, Graph& _graph, const bool _playing)
	{
		ImGui::SeparatorText(state->selectedNode == ANY ? "Any animation" : state->selectedNode.c_str());
		if (state->selectedNode == ANY)
		{
			ImGui::TextWrapped("Its transitions leave whatever animation plays, before the others are tested (hurt, die...).");
			return;
		}
		const bool _isStart = (*_graph.start) == state->selectedNode
			|| ((*_graph.start).empty() && !_graph.names.empty() && _graph.names.front() == state->selectedNode);
		ImGui::BeginDisabled(_playing || _isStart);
		if (ImGui::Button(_isStart ? "Starting animation" : "Set as starting animation", ImVec2(-1.f, 0.f)))
		{
			Record(_context, "Set starting animation");
			(*_graph.start) = String(state->selectedNode);
			_graph.changed();
		}
		ImGui::EndDisabled();
		if (ImGui::Button("Edit its frames (Animation Editor)", ImVec2(-1.f, 0.f))) OpenAnimationEditor();

		ImGui::TextDisabled("Leaves to (first true wins):");
		for (int _i = 0; _i < static_cast<int>((*_graph.data).transitions.size()); ++_i)
		{
			const AnimationTransition& _transition = (*_graph.data).transitions[_i];
			if (_transition.from != state->selectedNode) continue;
			ImGui::PushID(_i);
			if (ImGui::Selectable(("-> " + _transition.to + "  (" + std::to_string(_transition.conditions.size()) + " condition(s))").c_str(), false))
			{
				state->selectedTransition = _i;
				state->selectedNode.clear();
			}
			ImGui::PopID();
		}
	}

	// ---- The canvas

	void DrawCanvas(EditorContext& _context, Graph& _graph, const bool _playing)
	{
		AnimationGraph& _data = (*_graph.data);
		ImGuiIO& _io = ImGui::GetIO();

		const ImVec2 _origin = ImGui::GetCursorScreenPos();
		const ImVec2 _size(std::max(50.f, ImGui::GetContentRegionAvail().x), std::max(50.f, ImGui::GetContentRegionAvail().y));
		ImGui::InvisibleButton("##canvas", _size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
		const bool _hovered = ImGui::IsItemHovered();
		const bool _active = ImGui::IsItemActive();
		const ImVec2 _mouse = _io.MousePos;

		ImDrawList* _draw = ImGui::GetWindowDrawList();
		_draw->PushClipRect(_origin, _origin + _size, true);
		_draw->AddRectFilled(_origin, _origin + _size, ImGui::GetColorU32(ImGuiCol_FrameBg));

		// Grid
		const float _step = 32.f * state->zoom;
		const ImU32 _gridColor = IM_COL32(255, 255, 255, 12);
		for (float _x = std::fmod(state->pan.x, _step); _x < _size.x; _x += _step) _draw->AddLine(ImVec2(_origin.x + _x, _origin.y), ImVec2(_origin.x + _x, _origin.y + _size.y), _gridColor);
		for (float _y = std::fmod(state->pan.y, _step); _y < _size.y; _y += _step) _draw->AddLine(ImVec2(_origin.x, _origin.y + _y), ImVec2(_origin.x + _size.x, _origin.y + _y), _gridColor);

		const auto _toScreen = [&](const ImVec2& _p) { return _origin + state->pan + _p * state->zoom; };
		const auto _toGraph = [&](const ImVec2& _s) { return (_s - _origin - state->pan) * (1.f / state->zoom); };
		const ImVec2 _nodeSize = ImVec2(NODE_WIDTH, NODE_HEIGHT) * state->zoom;
		const auto _nodeMin = [&](const std::string& _name) { return _toScreen(PositionOf(_data, _graph.names, _name)); };
		const auto _nodeCenter = [&](const std::string& _name) { return _nodeMin(_name) + _nodeSize * 0.5f; };
		const auto _handleOf = [&](const std::string& _name) { return _nodeMin(_name) + ImVec2(_nodeSize.x, _nodeSize.y * 0.5f); };
		const auto _nodeAt = [&](const ImVec2& _p) -> std::string
		{
			for (auto _it = _graph.names.rbegin(); _it != _graph.names.rend(); ++_it)
			{
				const ImVec2 _min = _nodeMin(*_it);
				if (_p.x >= _min.x && _p.y >= _min.y && _p.x <= _min.x + _nodeSize.x && _p.y <= _min.y + _nodeSize.y) return *_it;
			}
			return "";
		};
		const auto _handleAt = [&](const ImVec2& _p) -> std::string
		{
			for (const std::string& _name : _graph.names)
			{
				const ImVec2 _h = _handleOf(_name);
				if ((_p.x - _h.x) * (_p.x - _h.x) + (_p.y - _h.y) * (_p.y - _h.y) <= std::pow((HANDLE_RADIUS + 3.f) * state->zoom, 2.f)) return _name;
			}
			return "";
		};

		// Arrows: the segment of each transition, moved to the side when the opposite one exists too.
		struct Arrow { ImVec2 a, b; };
		std::vector<Arrow> _arrows(_data.transitions.size());
		const ImU32 _accent = EditorTheme::GetU32(EditorTheme::Custom::Selection);
		for (size_t _i = 0; _i < _data.transitions.size(); ++_i)
		{
			const AnimationTransition& _t = _data.transitions[_i];
			if (!HasNode(_graph, _t.from) || !HasNode(_graph, _t.to) || _t.to == ANY) { _arrows[_i] = { ImVec2(-1e6f, -1e6f), ImVec2(-1e6f, -1e6f) }; continue; }
			const ImVec2 _from = _nodeCenter(_t.from), _to = _nodeCenter(_t.to);
			ImVec2 _direction = _to - _from;
			const float _length = std::sqrt(_direction.x * _direction.x + _direction.y * _direction.y);
			if (_length < 1.f) { _arrows[_i] = { _from, _to }; continue; }
			_direction = _direction * (1.f / _length);
			const ImVec2 _side(-_direction.y, _direction.x);
			const bool _opposite = std::any_of(_data.transitions.begin(), _data.transitions.end(), [&](const AnimationTransition& _o) { return _o.from == _t.to && _o.to == _t.from; });
			const ImVec2 _shift = _opposite ? _side * (7.f * state->zoom) : ImVec2(0.f, 0.f);
			const ImVec2 _half = _nodeSize * 0.5f;
			_arrows[_i] = { EdgeOfBox(_from, _half, _direction) + _shift, EdgeOfBox(_to, _half, _direction * -1.f) + _shift };
		}

		// ---- Mouse
		if (_hovered && _io.MouseWheel != 0.f)
		{
			const ImVec2 _before = _toGraph(_mouse);
			state->zoom = std::clamp(state->zoom * (_io.MouseWheel > 0.f ? 1.1f : 1.f / 1.1f), 0.35f, 2.5f);
			state->pan = _mouse - _origin - _before * state->zoom;	// the point under the mouse stays there
		}
		if (_active && (ImGui::IsMouseDragging(ImGuiMouseButton_Right) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle)))
			state->pan = state->pan + _io.MouseDelta;

		if (_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		{
			const std::string _handle = _playing ? std::string() : _handleAt(_mouse);
			const std::string _node = _nodeAt(_mouse);
			if (!_handle.empty()) state->linkFrom = _handle;
			else if (!_node.empty())
			{
				state->selectedNode = _node;
				state->selectedTransition = -1;
				if (!_playing)
				{
					state->dragNode = _node;
					state->dragGrab = _toGraph(_mouse) - PositionOf(_data, _graph.names, _node);
					state->dragMoved = false;
				}
			}
			else
			{
				int _hit = -1;
				for (size_t _i = 0; _i < _arrows.size() && _hit < 0; ++_i)
					if (DistanceToSegment(_mouse, _arrows[_i].a, _arrows[_i].b) < 6.f) _hit = static_cast<int>(_i);
				state->selectedTransition = _hit;
				state->selectedNode.clear();
			}
		}

		if (!state->dragNode.empty() && ImGui::IsMouseDown(ImGuiMouseButton_Left) && (_io.MouseDelta.x != 0.f || _io.MouseDelta.y != 0.f))
		{
			if (!state->dragMoved) Record(_context, "Move animation box", "move." + state->dragNode);
			state->dragMoved = true;
			const ImVec2 _at = _toGraph(_mouse) - state->dragGrab;
			_data.positions[state->dragNode] = FVector2(std::round(_at.x), std::round(_at.y));
		}

		if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
		{
			if (!state->linkFrom.empty())
			{
				const std::string _target = _nodeAt(_mouse);
				if (!_target.empty() && _target != ANY && _target != state->linkFrom)
				{
					Record(_context, "Add transition");
					AnimationTransition _transition;
					_transition.from = state->linkFrom;
					_transition.to = _target;
					_data.transitions.push_back(_transition);
					state->selectedTransition = static_cast<int>(_data.transitions.size()) - 1;
					state->selectedNode.clear();
				}
			}
			state->linkFrom.clear();
			state->dragNode.clear();
		}

		// Right click without moving the view: the menu of the box under the mouse, or of the canvas.
		if (_hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && ImGui::GetMouseDragDelta(ImGuiMouseButton_Right).x * ImGui::GetMouseDragDelta(ImGuiMouseButton_Right).x
			+ ImGui::GetMouseDragDelta(ImGuiMouseButton_Right).y * ImGui::GetMouseDragDelta(ImGuiMouseButton_Right).y < 16.f)
		{
			state->menuNode = _nodeAt(_mouse);
			ImGui::OpenPopup("##graphMenu");
		}

		if (ImGui::IsWindowFocused() && !_playing && state->selectedTransition >= 0 && ImGui::IsKeyPressed(ImGuiKey_Delete) && !_io.WantTextInput)
		{
			Record(_context, "Delete transition");
			_data.transitions.erase(_data.transitions.begin() + state->selectedTransition);
			state->selectedTransition = -1;
			_arrows.clear();
		}

		// ---- Draw arrows
		for (size_t _i = 0; _i < _arrows.size(); ++_i)
		{
			const Arrow& _arrow = _arrows[_i];
			if (_arrow.a.x < -1e5f) continue;
			const bool _selected = static_cast<int>(_i) == state->selectedTransition;
			const bool _hover = _hovered && state->dragNode.empty() && state->linkFrom.empty() && DistanceToSegment(_mouse, _arrow.a, _arrow.b) < 6.f;
			const ImU32 _color = _selected ? _accent : (_hover ? IM_COL32(230, 230, 235, 255) : IM_COL32(150, 155, 165, 255));
			_draw->AddLine(_arrow.a, _arrow.b, _color, (_selected ? 3.f : 2.f) * std::max(0.6f, state->zoom));

			ImVec2 _direction = _arrow.b - _arrow.a;
			const float _length = std::max(1e-3f, std::sqrt(_direction.x * _direction.x + _direction.y * _direction.y));
			_direction = _direction * (1.f / _length);
			const ImVec2 _side(-_direction.y, _direction.x);
			const ImVec2 _middle = (_arrow.a + _arrow.b) * 0.5f;
			const float _head = 7.f * state->zoom;
			_draw->AddTriangleFilled(_middle + _direction * _head, _middle - _direction * _head + _side * _head, _middle - _direction * _head - _side * _head, _color);

			if (_hover)
			{
				const AnimationTransition& _t = _data.transitions[_i];
				std::string _tip = (_t.from == ANY ? std::string("Any") : _t.from) + " -> " + _t.to;
				if (_t.waitForEnd) _tip += "\nafter its last frame";
				for (const AnimationCondition& _c : _t.conditions)
				{
					const AnimationParameter* _p = _data.FindParameter(_c.parameter);
					_tip += "\n" + _c.parameter + " " + TEST_NAMES[std::clamp(_c.test, 0, 5)];
					if (_p && !IsTruthType(_p->type)) _tip += " " + std::format("{:g}", _c.value);
				}
				if (_t.conditions.empty() && !_t.waitForEnd) _tip += "\n(no condition: at once)";
				ImGui::SetTooltip("%s", _tip.c_str());
			}
		}

		// The transition being drawn
		if (!state->linkFrom.empty())
			_draw->AddLine(_handleOf(state->linkFrom), _mouse, _accent, 2.f * std::max(0.6f, state->zoom));

		// ---- Draw boxes
		const std::string _current = _graph.component && _graph.component->GetCurrentAnimation() ? _graph.component->GetCurrentAnimation()->GetName() : std::string();
		const std::string _start = (*_graph.start).empty() && !_graph.names.empty() ? _graph.names.front() : (*_graph.start);
		const float _rounding = 6.f * state->zoom;
		const float _fontSize = ImGui::GetFontSize() * std::clamp(state->zoom, 0.6f, 1.6f);
		for (const std::string& _name : _graph.names)
		{
			const ImVec2 _min = _nodeMin(_name), _max = _min + _nodeSize;
			const bool _isAny = _name == ANY;
			const bool _isCurrent = _playing && _name == _current;
			const bool _selected = _name == state->selectedNode;
			const bool _hover = _hovered && _nodeAt(_mouse) == _name;

			ImU32 _fill = _isAny ? IM_COL32(92, 62, 30, 255) : IM_COL32(48, 51, 58, 255);
			if (_isCurrent) _fill = IM_COL32(40, 120, 70, 255);
			if (_hover) _fill = (EditorTheme::Lighten(_fill) & 0x00FFFFFFu) | (_fill & 0xFF000000u);
			_draw->AddRectFilled(_min, _max, _fill, _rounding);
			if (_name == _start && !_isAny) _draw->AddRectFilled(_min, ImVec2(_min.x + 5.f * state->zoom, _max.y), EditorTheme::GetU32(EditorTheme::Custom::PlayButton), _rounding, ImDrawFlags_RoundCornersLeft);
			_draw->AddRect(_min, _max, _selected ? _accent : IM_COL32(20, 21, 24, 255), _rounding, 0, _selected ? 2.5f : 1.f);

			const std::string _title = _isAny ? "Any animation" : _name;
			const ImVec2 _titleSize = ImGui::GetFont()->CalcTextSizeA(_fontSize, FLT_MAX, 0.f, _title.c_str());
			_draw->AddText(ImGui::GetFont(), _fontSize, ImVec2(_min.x + (_nodeSize.x - _titleSize.x) * 0.5f, _min.y + _nodeSize.y * 0.5f - _titleSize.y * (_isAny ? 0.5f : 0.95f)), IM_COL32(235, 237, 240, 255), _title.c_str());
			if (!_isAny)
			{
				// Frames and loop, small, under the name.
				for (const AnimationClip& _clip : (*_graph.clips))
					if (_clip.name == _name)
					{
						const std::string _info = std::to_string(static_cast<int>(_clip.frameCount)) + " frames" + (static_cast<bool>(_clip.loop) ? ", loop" : "") + (_name == _start ? ", start" : "");
						const float _small = _fontSize * 0.8f;
						const ImVec2 _infoSize = ImGui::GetFont()->CalcTextSizeA(_small, FLT_MAX, 0.f, _info.c_str());
						_draw->AddText(ImGui::GetFont(), _small, ImVec2(_min.x + (_nodeSize.x - _infoSize.x) * 0.5f, _min.y + _nodeSize.y * 0.55f), IM_COL32(170, 175, 185, 255), _info.c_str());
						break;
					}
			}

			// The dot to draw a transition from.
			if (!_playing)
			{
				const ImVec2 _handle = _handleOf(_name);
				const bool _overHandle = _hovered && _handleAt(_mouse) == _name;
				_draw->AddCircleFilled(_handle, HANDLE_RADIUS * state->zoom, _overHandle || state->linkFrom == _name ? _accent : IM_COL32(200, 205, 215, 255));
				if (_overHandle && state->linkFrom.empty()) ImGui::SetTooltip("Drag to another animation: a transition");
			}
		}

		if (_graph.names.size() <= 1)
			_draw->AddText(_origin + ImVec2(16.f, 16.f), IM_COL32(200, 200, 205, 255), "No animation yet: make them in the Animation Editor (Tools > Animation Editor).");
		_draw->AddText(ImVec2(_origin.x + 10.f, _origin.y + _size.y - ImGui::GetFontSize() - 8.f), IM_COL32(200, 200, 205, 120),
			"Drag the dot of a box to another: transition   Click an arrow: its conditions   Right mouse: move   Wheel: zoom");
		_draw->PopClipRect();

		// ---- Menu
		if (ImGui::BeginPopup("##graphMenu"))
		{
			if (!state->menuNode.empty() && state->menuNode != ANY)
			{
				ImGui::TextDisabled("%s", state->menuNode.c_str());
				ImGui::BeginDisabled(_playing);
				if (ImGui::MenuItem("Set as starting animation"))
				{
					Record(_context, "Set starting animation");
					(*_graph.start) = String(state->menuNode);
					_graph.changed();
				}
				if (ImGui::BeginMenu("Transition to"))
				{
					for (const std::string& _name : _graph.names)
						if (_name != ANY && _name != state->menuNode && ImGui::MenuItem(_name.c_str()))
						{
							Record(_context, "Add transition");
							_data.transitions.push_back({ state->menuNode, _name, {}, false });
							state->selectedTransition = static_cast<int>(_data.transitions.size()) - 1;
							state->selectedNode.clear();
						}
					ImGui::EndMenu();
				}
				ImGui::EndDisabled();
				if (ImGui::MenuItem("Edit its frames"))
				{
					if (_graph.animationFile.empty()) OpenAnimationEditor();
					else OpenAnimationFile(_graph.animationFile);
				}
				ImGui::Separator();
			}
			if (ImGui::MenuItem("Fit the view"))
			{
				state->zoom = 1.f;
				state->pan = ImVec2(40.f, 40.f);
			}
			ImGui::BeginDisabled(_playing || _data.positions.empty());
			if (ImGui::MenuItem("Arrange the boxes again"))
			{
				Record(_context, "Arrange animation boxes");
				_data.positions.clear();
			}
			ImGui::EndDisabled();
			ImGui::EndPopup();
		}
	}
}

namespace
{
	// One window: the selected actor's AnimationComponentSM (the Tools menu), or one graph file (.kanimgraph).
	struct Instance
	{
		AnimationGraphState			state;
		std::string					file;		// name of the .kanimgraph; empty: the selection
		AnimationGraphAsset			asset;
		bool						dirty	= false;
		bool						open	= true;
		bool						focus	= true;
		std::vector<std::string>	undo, redo;
		std::string					lastKey;
	};

	std::vector<std::unique_ptr<Instance>>	instances;

	// The canvas and the panel of one window.
	void DrawBody(EditorContext& _context, Graph& _graph, const bool _playing, const void* _identity)
	{
		// Another component: its own view and selection.
		if (state->component != _identity)
		{
			state->component = _identity;
			state->selectedNode.clear();
			state->selectedTransition = -1;
			state->dragNode.clear();
			state->linkFrom.clear();
			state->renaming = -1;
		}
		if (state->selectedTransition >= static_cast<int>(_graph.data->transitions.size())) state->selectedTransition = -1;
		if (!state->selectedNode.empty() && !HasNode(_graph, state->selectedNode)) state->selectedNode.clear();

		ImGui::TextDisabled("%s%s", _graph.owner.c_str(), _playing ? "  (Play: live view, stop to edit the graph)" : "");

		const float _panelWidth = PANEL_WIDTH * ImGui::GetFontSize() / 16.f;
		if (ImGui::BeginChild("##canvasArea", ImVec2(std::max(200.f, ImGui::GetContentRegionAvail().x - _panelWidth - ImGui::GetStyle().ItemSpacing.x), 0.f),
			ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoMove))
			DrawCanvas(_context, _graph, _playing);
		ImGui::EndChild();

		ImGui::SameLine();
		if (ImGui::BeginChild("##graphPanel", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders))
		{
			if (state->selectedTransition >= 0) DrawTransition(_context, _graph, _playing);
			else if (!state->selectedNode.empty()) DrawNodeDetails(_context, _graph, _playing);
			else ImGui::TextWrapped("Click a box or an arrow to see it here.");
			ImGui::Spacing();
			DrawParameters(_context, _graph, _playing);

			// Transitions about animations that are gone (renamed or deleted in the Animation Editor).
			AnimationGraph& _data = *_graph.data;
			const auto _lost = [&](const AnimationTransition& _t) { return !HasNode(_graph, _t.from) || !HasNode(_graph, _t.to); };
			const long long _lostCount = std::count_if(_data.transitions.begin(), _data.transitions.end(), _lost);
			if (_lostCount > 0)
			{
				ImGui::Spacing();
				ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "%lld transition(s) name an animation that is gone.", _lostCount);
				ImGui::BeginDisabled(_playing);
				if (ImGui::Button("Delete them", ImVec2(-1.f, 0.f)))
				{
					Record(_context, "Delete lost transitions");
					std::erase_if(_data.transitions, _lost);
					state->selectedTransition = -1;
				}
				ImGui::EndDisabled();
			}
		}
		ImGui::EndChild();
	}

	void DrawSelection(EditorContext& _context)
	{
		record = [&_context](const std::string& _label, const std::string& _key) { _context.history.Record(_context, _label, _key); };
		Graph _graph;
		AnimationAsset _clipsOfFile;
		if (!FindGraph(_context, _graph, _clipsOfFile))
		{
			ImGui::TextWrapped("Select an actor that has an AnimationComponentSM. Its animations (made in the Animation Editor) become boxes "
				"here; drag from the dot of one box to another to make a transition, then give it conditions. A graph file (.kanimgraph) "
				"opens in its own window: double-click it in the Content browser.");
			return;
		}
		if (!_graph.component->animationGraph.empty())
		{
			ImGui::TextWrapped("%s uses the graph file %s: its own graph is not used.", _graph.owner.c_str(), _graph.component->animationGraph.c_str());
			if (ImGui::Button("Open the graph file")) OpenAnimationGraphFile(_graph.component->animationGraph);
			EditorUI::Tooltip("Opens the .kanimgraph in its own Animation Graph window.");
			return;
		}
		DrawBody(_context, _graph, _context.playing, _graph.component);
	}

	void Restore(Instance& _instance, std::vector<std::string>& _from, std::vector<std::string>& _to)
	{
		if (_from.empty()) return;
		_to.push_back(_instance.asset.Encode());
		AnimationGraphAsset::Decode(_from.back(), _instance.asset);
		_from.pop_back();
		_instance.lastKey.clear();
		_instance.dirty = true;
	}

	void DrawFile(EditorContext& _context, Instance& _instance)
	{
		record = [&_instance](const std::string&, const std::string& _key)
		{
			if (!_key.empty() && _key == _instance.lastKey) return;	// one drag = one step
			_instance.lastKey = _key;
			_instance.undo.push_back(_instance.asset.Encode());
			_instance.redo.clear();
			_instance.dirty = true;
		};

		// The animation file whose clips are the boxes.
		std::vector<std::string> _animations = TextAssets::List(AnimationAsset::EXTENSION);
		ImGui::SetNextItemWidth(300.f);
		if (ImGui::BeginCombo("Animation", _instance.asset.animation.empty() ? "(none)" : _instance.asset.animation.c_str()))
		{
			for (const std::string& _name : _animations)
				if (ImGui::Selectable(_name.c_str(), _name == _instance.asset.animation))
				{
					record("Animation", "");
					_instance.asset.animation = _name;
				}
			ImGui::EndCombo();
		}
		EditorUI::Tooltip("The animation file (.kanim) whose clips are the boxes of the graph. Drop one from the Content browser here.");
		if (std::string _dropped; AcceptAssetDrop(_dropped, { AnimationAsset::EXTENSION }))
		{
			record("Animation", "");
			_instance.asset.animation = _dropped;
		}
		if (!_instance.asset.animation.empty())
		{
			ImGui::SameLine();
			if (ImGui::SmallButton("Edit frames")) OpenAnimationFile(_instance.asset.animation);
			EditorUI::Tooltip("Opens the animation file in the Animation Editor.");
		}

		if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))
		{
			if (Shortcuts::Pressed("Undo")) Restore(_instance, _instance.undo, _instance.redo);
			if (Shortcuts::Pressed("Redo")) Restore(_instance, _instance.redo, _instance.undo);
		}

		AnimationAsset _clips;
		if (!_instance.asset.animation.empty()) AnimationAsset::Load(_instance.asset.animation, _clips);
		String _start = _clips.startAnimation;	// the start belongs to the animation file: changed there
		Graph _graph;
		_graph.data = &_instance.asset.graph;
		_graph.start = &_start;
		_graph.clips = &_clips.clips;
		_graph.changed = [&_instance]() { _instance.dirty = true; };
		_graph.owner = _instance.file + AnimationGraphAsset::EXTENSION;
		_graph.animationFile = _instance.asset.animation;
		FillNames(_graph);
		DrawBody(_context, _graph, false, &_instance);

		// "Set as starting animation" in the graph of a file changes the animation file.
		if (_start != _clips.startAnimation && !_instance.asset.animation.empty())
		{
			_clips.startAnimation = _start;
			AnimationAsset::Save(_instance.asset.animation, _clips);
		}
	}

	void Save(Instance& _instance)
	{
		if (!_instance.dirty || _instance.file.empty()) return;
		_instance.dirty = false;
		if (AnimationGraphAsset::Save(_instance.file, _instance.asset))
			LOG(VerbosityType::Log, "Animation Graph: saved " + _instance.file + AnimationGraphAsset::EXTENSION);
	}

	void Find(const std::string& _file)
	{
		for (const std::unique_ptr<Instance>& _instance : instances)
			if (_instance->file == _file)
			{
				_instance->open = true;
				_instance->focus = true;
				return;
			}
		Instance& _new = *instances.emplace_back(std::make_unique<Instance>());
		_new.file = _file;
		if (!_file.empty()) AnimationGraphAsset::Load(_file, _new.asset);
	}
}

namespace Krampus
{
	void OpenAnimationGraph()
	{
		Find("");
	}

	void OpenAnimationGraphFile(const std::string& _name)
	{
		Find(_name);
	}

	void SaveAnimationGraphChanges()
	{
		for (const std::unique_ptr<Instance>& _instance : instances) Save(*_instance);
	}

	void DrawAnimationGraph(EditorContext& _context)
	{
		for (const std::unique_ptr<Instance>& _instance : instances)
		{
			if (!_instance->open) continue;
			state = &_instance->state;
			const std::string _title = _instance->file.empty() ? std::string("Animation Graph")
				: std::filesystem::path(_instance->file).filename().string() + (_instance->dirty ? " *" : "") + " - Animation Graph###AnimationGraph:" + _instance->file;
			ImGui::SetNextWindowSize(ImVec2(1100.f, 620.f), ImGuiCond_FirstUseEver);
			if (_instance->focus)
			{
				ImGui::SetNextWindowFocus();
				_instance->focus = false;
			}
			if (ImGui::Begin(_title.c_str(), &_instance->open))
			{
				if (_instance->file.empty()) DrawSelection(_context);
				else DrawFile(_context, *_instance);
			}
			ImGui::End();

			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
			{
				_instance->lastKey.clear();
				Save(*_instance);
			}
		}
		state = nullptr;

		std::erase_if(instances, [](const std::unique_ptr<Instance>& _instance)
		{
			if (_instance->open || _instance->file.empty()) return false;
			Save(*_instance);
			return true;
		});
	}
}
