#include "InputMappingEditorInternal.h"
#include "EditorTools.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "Shortcuts.h"
#include "Input/InputAssets.h"
#include "Input/InputGlyphs.h"
#include "Managers/InputManager.h"

using namespace Krampus;
using namespace Krampus::InputMapping;

// The panels of the Input Mapping Editor (InputMappingEditor.cpp has the window): the open context and its bindings, the
// Inspector of the open action or the selected binding, the capture of an input, the test with the real devices.

namespace
{
	using Kind = InputSource::Kind;

	constexpr const char*	PREVIEW_PREFIX	= "__Preview/";	// the test player's copies, never saved
	constexpr double		CAPTURE_TIMEOUT	= 10.0;
	constexpr size_t		PREVIEW_LOG		= 40;

	const char* const VALUE_TYPE_HELP[] =
	{
		"Bool: a button, pressed or not (Jump, Fire). An analog input counts as pressed past its dead zone.",
		"Axis1D: one value from -1 to 1 (Throttle, Zoom); a trigger gives 0 to 1. Two keys make an axis with Scale -1 and 1.",
		"Axis2D: X and Y (Move, Look): a stick, or four keys with Scale (0,-1) (0,1) (-1,0) (1,0).",
	};
	const char* const AGGREGATION_HELP[] =
	{
		"Sum Clamped: the bindings add up, each axis (or the length) stays within 1: opposite keys cancel, a diagonal is not faster.",
		"Sum: the bindings add up, not clamped.",
		"Max Magnitude: the binding pushed the most wins.",
		"First Active: the first binding that is pushed, in context priority then binding order.",
		"Last Active: the binding pushed most recently wins.",
	};
	const InputTriggerEvent BUFFER_EVENTS[] = { InputTriggerEvent::Started, InputTriggerEvent::Triggered, InputTriggerEvent::Completed };

	InputContext& Context() { return Get().doc.context; }

	bool HasBinding(const int _index) { return _index >= 0 && _index < static_cast<int>(Context().bindings.size()); }

	// The action as the editor sees it: the open one as edited, else its file (nullptr: missing).
	const InputAction* FindAction(const std::string& _name)
	{
		const State& _state = Get();
		if (!_name.empty() && _name == _state.doc.actionName) return &_state.doc.action;
		const std::shared_ptr<const InputAction> _asset = _name.empty() ? nullptr : InputAssets::GetAction(_name);
		return _asset.get();	// the cache keeps it alive
	}

	InputManager* Manager(EditorContext& _context) { return GetInputManager(_context); }

	InputDeviceFilter AllDevices() { return InputDeviceFilter{ }; }

	// What is wrong or doubtful with a binding (empty: nothing).
	std::string BindingIssues(const int _index)
	{
		const std::vector<InputBinding>& _bindings = Context().bindings;
		const InputBinding& _binding = _bindings[static_cast<size_t>(_index)];
		std::string _issues;
		const auto _add = [&](const std::string& _text) { _issues += (_issues.empty() ? "" : "\n") + _text; };

		const InputAction* _action = FindAction(_binding.action);
		if (_binding.action.empty()) _add("No action: pick one in the Inspector.");
		else if (!_action) _add("The action \"" + _binding.action + "\" does not exist (deleted or renamed?): this binding does nothing.");
		if (!_binding.source.IsValid()) _add("No input: Capture one, or pick it in the Inspector.");
		if (_action && _binding.source.Is2D() && _action->valueType != InputValueType::Axis2D)
			_add("A stick gives X and Y, but this action is " + std::string(ToString(_action->valueType)) + ": only X is read.");
		if (_binding.source.IsValid())
			for (size_t _j = 0; _j < _bindings.size(); ++_j)
			{
				if (static_cast<int>(_j) == _index || !(_bindings[_j].source == _binding.source)) continue;
				if (_bindings[_j].action == _binding.action) _add("The same input is bound twice to this action (binding " + std::to_string(_j + 1) + ").");
				else _add("Conflict: " + _binding.source.ToString() + " also drives \"" + _bindings[_j].action + "\" (binding " + std::to_string(_j + 1) + "): both get it.");
			}
		return _issues;
	}

	void MoveBinding(const int _from, const int _to)
	{
		std::vector<InputBinding>& _bindings = Context().bindings;
		if (!HasBinding(_from) || _to < 0 || _to >= static_cast<int>(_bindings.size()) || _from == _to) return;
		PushUndo();
		InputBinding _moved = std::move(_bindings[static_cast<size_t>(_from)]);
		_bindings.erase(_bindings.begin() + _from);
		_bindings.insert(_bindings.begin() + _to, std::move(_moved));
		Get().doc.binding = _to;
		Changed();
	}

	// A list of triggers or modifiers: kind, parameters, move, remove, add. _key: the undo key prefix.
	template<typename T>
	void DrawExtensionList(std::vector<std::shared_ptr<const T>>& _list, const char* _what, const std::string& _key)
	{
		ImGui::PushID(_key.c_str());
		int _remove = -1, _up = -1;
		for (size_t _i = 0; _i < _list.size(); ++_i)
		{
			ImGui::PushID(static_cast<int>(_i));
			const T& _item = *_list[_i];
			std::string _tooltip;
			for (const auto& _entry : T::Registry::All())
				if (_entry.name == _item.GetKindName()) _tooltip = _entry.tooltip;
			const bool _known = !_tooltip.empty() || T::Registry::Create(_item.GetKindName()) != nullptr;
			ImGui::AlignTextToFramePadding();
			if (_known) ImGui::TextUnformatted(_item.GetKindName().c_str());
			else ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleError), "%s (unknown)", _item.GetKindName().c_str());
			EditorUI::Tooltip(_known ? _tooltip.c_str() : "No such kind: a script or plugin that defined it is missing.");
			ImGui::SameLine(ImGui::GetContentRegionMax().x - 70.f);
			ImGui::BeginDisabled(_i == 0);
			if (ImGui::SmallButton("^")) _up = static_cast<int>(_i);
			EditorUI::Tooltip("Moves it up: they apply in order.");
			ImGui::EndDisabled();
			ImGui::SameLine();
			ImGui::BeginDisabled(_i + 1 == _list.size());
			if (ImGui::SmallButton("v")) _up = static_cast<int>(_i) + 1;
			EditorUI::Tooltip("Moves it down.");
			ImGui::EndDisabled();
			ImGui::SameLine();
			if (ImGui::SmallButton("x")) _remove = static_cast<int>(_i);
			EditorUI::Tooltip("Removes it.");

			if (std::unique_ptr<T> _copy = InputEditor::Clone(_item))
			{
				ImGui::Indent();
				if (InputEditor::DrawParams(*_copy, "params"))
				{
					PushUndo(_key + std::to_string(_i));
					_list[_i] = std::shared_ptr<const T>(std::move(_copy));
					Changed();
				}
				ImGui::Unindent();
			}
			ImGui::PopID();
		}
		if (_remove >= 0)
		{
			PushUndo();
			_list.erase(_list.begin() + _remove);
			Changed();
		}
		else if (_up > 0)
		{
			PushUndo();
			std::swap(_list[static_cast<size_t>(_up)], _list[static_cast<size_t>(_up - 1)]);
			Changed();
		}

		const std::string _add = std::string("+ Add ") + _what;
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::BeginCombo("##add", _add.c_str(), ImGuiComboFlags_HeightLarge))
		{
			for (const auto& _entry : T::Registry::All())
			{
				if (ImGui::Selectable(_entry.name.c_str()))
					if (std::unique_ptr<T> _new = T::Registry::Create(_entry.name))
					{
						PushUndo();
						_list.push_back(std::shared_ptr<const T>(std::move(_new)));
						Changed();
					}
				EditorUI::Tooltip(_entry.tooltip.c_str());
			}
			ImGui::EndCombo();
		}
		EditorUI::Tooltip((std::string("Adds a ") + _what + " (the kinds of the engine, of the scripts and of the plugins).").c_str());
		ImGui::PopID();
	}

	// ---- Action

	void DrawActionInspector(EditorContext& _context)
	{
		State& _state = Get();
		InputAction& _action = _state.doc.action;
		ImGui::Text("Action: %s%s", _state.doc.actionName.c_str(), _state.actionDirty ? " *" : "");
		if (IsEngineAsset(_state.doc.actionName))
		{
			ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "Engine asset: read only.");
			ImGui::SameLine();
			if (ImGui::SmallButton("Make a copy##action")) DuplicateOpen(true);
			EditorUI::Tooltip("Saves a copy in the game's Content/Input, which can be changed, and opens it.");
		}
		if (!_state.actionError.empty()) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleError), "%s", _state.actionError.c_str());

		char _buffer[512];
		std::snprintf(_buffer, sizeof(_buffer), "%s", _action.description.c_str());
		if (ImGui::InputTextMultiline("Description", _buffer, sizeof(_buffer), ImVec2(0.f, ImGui::GetTextLineHeight() * 3.f)))
		{
			PushUndo("a.description");
			_action.description = _buffer;
			Changed();
		}
		EditorUI::Tooltip("What the action does, for the team and a game's key settings menu.");

		std::snprintf(_buffer, sizeof(_buffer), "%s", _action.category.c_str());
		ImGui::SetNextItemWidth(ImGui::CalcItemWidth() - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemInnerSpacing.x);
		if (ImGui::InputText("##category", _buffer, sizeof(_buffer)))
		{
			PushUndo("a.category");
			_action.category = _buffer;
			Changed();
		}
		EditorUI::Tooltip("Sorts the actions in the list and in a game's key settings (Movement, Combat...). Empty: none.");
		ImGui::SameLine(0.f, ImGui::GetStyle().ItemInnerSpacing.x);
		if (ImGui::BeginCombo("Category", nullptr, ImGuiComboFlags_NoPreview))
		{
			std::set<std::string> _categories;
			for (const std::string& _name : InputAssets::ListActions())
				if (const auto _asset = InputAssets::GetAction(_name); _asset && !_asset->category.empty()) _categories.insert(_asset->category);
			for (const std::string& _category : _categories)
				if (ImGui::Selectable(_category.c_str(), _category == _action.category))
				{
					PushUndo();
					_action.category = _category;
					Changed();
				}
			if (_categories.empty()) ImGui::TextDisabled("No category yet: type one on the left.");
			ImGui::EndCombo();
		}
		EditorUI::Tooltip("Picks a category other actions already use.");

		int _type = static_cast<int>(_action.valueType);
		if (ImGui::BeginCombo("Value Type", ToString(_action.valueType)))
		{
			for (int _i = 0; _i < 3; ++_i)
			{
				if (ImGui::Selectable(ToString(static_cast<InputValueType>(_i)), _i == _type) && _i != _type)
				{
					PushUndo();
					_action.valueType = static_cast<InputValueType>(_i);
					Changed();
				}
				EditorUI::Tooltip(VALUE_TYPE_HELP[_i]);
			}
			ImGui::EndCombo();
		}
		EditorUI::Tooltip(VALUE_TYPE_HELP[_type]);

		const int _aggregation = static_cast<int>(_action.aggregation);
		if (ImGui::BeginCombo("Aggregation", ToString(_action.aggregation)))
		{
			for (int _i = 0; _i < static_cast<int>(std::size(AGGREGATION_HELP)); ++_i)
			{
				if (ImGui::Selectable(ToString(static_cast<InputAggregation>(_i)), _i == _aggregation) && _i != _aggregation)
				{
					PushUndo();
					_action.aggregation = static_cast<InputAggregation>(_i);
					Changed();
				}
				EditorUI::Tooltip(AGGREGATION_HELP[_i]);
			}
			ImGui::EndCombo();
		}
		EditorUI::Tooltip((std::string("How the values of several bindings become one. ") + AGGREGATION_HELP[_aggregation]).c_str());

		bool _consume = _action.consumeInput;
		if (ImGui::Checkbox("Consume Input", &_consume))
		{
			PushUndo();
			_action.consumeInput = _consume;
			Changed();
		}
		EditorUI::Tooltip("Its inputs are hidden from the contexts of lower priority (a menu's Confirm on Space hides the game's Jump on Space).");

		float _bufferTime = _action.bufferTime;
		if (ImGui::DragFloat("Buffer Time", &_bufferTime, 0.01f, 0.f, 2.f, "%.2f s", ImGuiSliderFlags_AlwaysClamp))
		{
			PushUndo("a.bufferTime");
			_action.bufferTime = _bufferTime;
			Changed();
		}
		EditorUI::Tooltip("Above 0: the player's Input Buffer keeps this action that long, so the game can use it a bit later (a jump pressed just before landing).");
		ImGui::BeginDisabled(_action.bufferTime <= 0.f);
		if (ImGui::BeginCombo("Buffer Event", ToString(_action.bufferEvent)))
		{
			for (const InputTriggerEvent _event : BUFFER_EVENTS)
				if (ImGui::Selectable(ToString(_event), _event == _action.bufferEvent))
				{
					PushUndo();
					_action.bufferEvent = _event;
					Changed();
				}
			ImGui::EndCombo();
		}
		EditorUI::Tooltip("The event the buffer records (Started: the press; Triggered: when the triggers are met; Completed: the release).");
		ImGui::EndDisabled();

		ImGui::SeparatorText("Triggers");
		EditorUI::Tooltip("When the action fires: Pressed, Hold, Tap, Double Tap, Chord... None: it is Triggered while its value is not 0. All explicit triggers must be met (any for implicit ones).");
		DrawExtensionList(_action.triggers, "trigger", "a.trigger");
		ImGui::SeparatorText("Modifiers");
		EditorUI::Tooltip("Change the value of the action after the bindings are added up: dead zone, response curve, invert, scale...");
		DrawExtensionList(_action.modifiers, "modifier", "a.modifier");
		if (!_action.modifiers.empty())
		{
			float _marker = -1.f;
			if (_state.preview)
				if (const InputActionInstance* _instance = _state.preview->FindAction(PREVIEW_PREFIX + _state.doc.actionName)) _marker = std::min(_instance->GetValue().Magnitude(), 1.f);
			InputEditor::DrawResponse(_action.modifiers, _action.valueType, ImVec2(ImGui::GetContentRegionAvail().x, 90.f), _marker);
		}

		// References: the contexts that bind it.
		ImGui::SeparatorText("Used by");
		EditorUI::Tooltip("The contexts with a binding of this action (scenes and scripts are not searched).");
		int _uses = 0;
		for (const std::string& _name : InputAssets::ListContexts())
		{
			const std::shared_ptr<const InputContext> _asset = _name == _state.doc.contextName ? nullptr : InputAssets::GetContext(_name);
			const InputContext* _ctx = _name == _state.doc.contextName ? &_state.doc.context : _asset.get();
			if (!_ctx) continue;
			const int _count = static_cast<int>(std::count_if(_ctx->bindings.begin(), _ctx->bindings.end(), [&](const InputBinding& _b) { return _b.action == _state.doc.actionName; }));
			if (_count == 0) continue;
			++_uses;
			if (ImGui::SmallButton((_name + " (" + std::to_string(_count) + ")").c_str())) RequestOpenContext(_name);
			EditorUI::Tooltip("Opens this context.");
		}
		if (_uses == 0) ImGui::TextDisabled("No context binds it yet: drag it onto the bindings of a context.");
		(void)_context;
	}

	// ---- Binding

	void DrawSourcePicker(InputBinding& _binding, const int _index)
	{
		static char _filter[32] = "";
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::BeginCombo("##pick", "Pick from the list...", ImGuiComboFlags_HeightLarge))
		{
			if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
			EditorUI::SearchField("##filter", "Filter (Space, Pad.A...)", _filter, sizeof(_filter), "Shows only the inputs whose name has this text.");
			std::string _lower = _filter;
			for (char& _c : _lower) _c = static_cast<char>(std::tolower(static_cast<unsigned char>(_c)));
			for (const std::string& _name : InputSource::AllNames())
			{
				std::string _text = _name;
				for (char& _c : _text) _c = static_cast<char>(std::tolower(static_cast<unsigned char>(_c)));
				if (!_lower.empty() && _text.find(_lower) == std::string::npos) continue;
				if (ImGui::Selectable(_name.c_str(), _binding.source.ToString() == _name))
				{
					PushUndo();
					Context().bindings[static_cast<size_t>(_index)].source = InputSource::Parse(_name);
					Changed();
				}
			}
			ImGui::EndCombo();
		}
		EditorUI::Tooltip("Picks the input by name. Key.X follows the keyboard layout (Z on AZERTY), Scan.X is the physical place.");
	}

	void DrawBindingInspector(EditorContext& _context)
	{
		State& _state = Get();
		const int _index = _state.doc.binding;
		InputBinding& _binding = Context().bindings[static_cast<size_t>(_index)];
		ImGui::Text("Binding %d of %s%s", _index + 1, _state.doc.contextName.c_str(), _state.contextDirty ? " *" : "");

		if (ImGui::BeginCombo("Action", _binding.action.empty() ? "(none)" : _binding.action.c_str(), ImGuiComboFlags_HeightLarge))
		{
			for (const std::string& _name : InputAssets::ListActions())
				if (ImGui::Selectable(_name.c_str(), _name == _binding.action))
				{
					PushUndo();
					_binding.action = _name;
					Changed();
				}
			ImGui::EndCombo();
		}
		EditorUI::Tooltip("The action this input drives.");
		if (FindAction(_binding.action))
		{
			ImGui::SameLine();
			if (ImGui::SmallButton("Open")) RequestOpenAction(_binding.action);
			EditorUI::Tooltip("Opens the action in the Inspector (the binding stays selected in the middle).");
		}

		ImGui::SeparatorText("Input");
		InputEditor::SourceLabel(_binding.source);
		if (_binding.source.IsValid())
		{
			const std::string _labels = "Shown to players as: " + InputGlyphs::GetLabel(_binding.source, GamepadType::Xbox)
				+ (InputEditor::DeviceTag(_binding.source)[0] == 'P' ? " (Xbox), " + InputGlyphs::GetLabel(_binding.source, GamepadType::PlayStation) + " (PlayStation), "
					+ InputGlyphs::GetLabel(_binding.source, GamepadType::Switch) + " (Switch)" : "");
			ImGui::TextDisabled("%s", _labels.c_str());
			EditorUI::Tooltip("What InputGlyphs::GetLabel gives for this input (\"Press [label] to jump\").");
		}
		if (ImGui::Button("Capture", ImVec2(-FLT_MIN, 0.f))) StartCapture(_index);
		EditorUI::Tooltip(("Then press the key, the button, the stick or the trigger to use" + (Shortcuts::Text("Input: Capture").empty() ? std::string() : " (" + Shortcuts::Text("Input: Capture") + ")")).c_str());
		DrawSourcePicker(_binding, _index);

		float _scale[2] = { _binding.scale.x, _binding.scale.y };
		if (ImGui::DragFloat2("Scale", _scale, 0.01f, -10.f, 10.f))
		{
			PushUndo("b.scale");
			_binding.scale = FVector2(_scale[0], _scale[1]);
			Changed();
		}
		EditorUI::Tooltip("The input times this, per axis. A key of a 2D Move: (0,-1) up, (0,1) down, (-1,0) left, (1,0) right. (-1,-1): inverted.");

		const bool _analog = _binding.source.IsAnalog();
		ImGui::BeginDisabled(!_analog);
		float _deadZone = _binding.deadZone;
		if (EditorUI::SliderFloat("Dead Zone", &_deadZone, 0.f, 0.95f, "%.2f"))
		{
			PushUndo("b.deadZone");
			_binding.deadZone = _deadZone;
			Changed();
		}
		EditorUI::Tooltip("Sticks and triggers: below this the value is 0 (a worn stick does not drift), above it is rescaled to 0..1. Keys and buttons ignore it.");
		ImGui::EndDisabled();
		if (_analog)
		{
			// The real input now, with the dead zone shaded.
			FVector2 _value;
			if (InputManager* _manager = Manager(_context))
			{
				_manager->RequestToolState();
				_value = ReadSource(_manager->GetToolState(), _binding.source, AllDevices());
			}
			ImGui::TextDisabled("Now (raw):");
			ImGui::SameLine();
			if (_binding.source.Is2D()) InputEditor::DrawStick(_value, _binding.deadZone, 90.f);
			else
			{
				const auto _axis = static_cast<GamepadAxis>(_binding.source.code);
				const bool _trigger = _binding.source.kind == Kind::GamepadAxis && (_axis == GamepadAxis::LT || _axis == GamepadAxis::RT);
				InputEditor::DrawAxisBar(_value.x, _trigger ? 0.f : -1.f, 1.f, _binding.deadZone, ImGui::GetContentRegionAvail().x);
			}
			EditorUI::Tooltip("The input as the device gives it now (any connected pad). The shaded part is the dead zone.");
		}

		bool _mappable = _binding.mappable;
		if (ImGui::Checkbox("Player can rebind", &_mappable))
		{
			PushUndo();
			_binding.mappable = _mappable;
			Changed();
		}
		EditorUI::Tooltip("Off (\"fixed\" in the file): a key settings menu lists it but cannot change it (Escape of a pause menu).");

		ImGui::SeparatorText("Modifiers");
		EditorUI::Tooltip("Change this binding's value only, after Scale and before the bindings are added up (invert one stick, a sensitivity...).");
		DrawExtensionList(_binding.modifiers, "modifier", "b.modifier" + std::to_string(_index));
		if (!_binding.modifiers.empty())
		{
			const InputAction* _action = FindAction(_binding.action);
			InputEditor::DrawResponse(_binding.modifiers, _action ? _action->valueType : InputValueType::Axis1D, ImVec2(ImGui::GetContentRegionAvail().x, 90.f));
		}

		const std::string _issues = BindingIssues(_index);
		if (!_issues.empty())
		{
			ImGui::SeparatorText("Problems");
			ImGui::PushTextWrapPos();
			ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "%s", _issues.c_str());
			ImGui::PopTextWrapPos();
		}
	}

	// ---- Test

	void RebuildPreview()
	{
		State& _state = Get();
		_state.preview = std::make_unique<InputPlayer>(0);
		_state.previewDirty = false;
		_state.previewLog.clear();
		if (_state.doc.contextName.empty()) return;

		// Copies under other names: the game's players never see the unsaved changes.
		// shortcut: a trigger naming another action (Chord, Combo) reads the real one, not its copy; fine for a test of one context.
		InputContext _copy = _state.doc.context;
		_copy.name = PREVIEW_PREFIX + _state.doc.contextName;
		std::set<std::string> _actions;
		for (InputBinding& _binding : _copy.bindings)
		{
			if (_binding.action.empty()) continue;
			_actions.insert(_binding.action);
			_binding.action = PREVIEW_PREFIX + _binding.action;
		}
		for (const std::string& _name : _actions)
			if (const InputAction* _action = FindAction(_name))
			{
				InputAction _actionCopy = *_action;
				_actionCopy.name = PREVIEW_PREFIX + _name;
				InputAssets::SetAction(_actionCopy);
			}
		_state.preview->AddContext(std::make_shared<const InputContext>(std::move(_copy)), 0);
	}

	const char* StateName(const InputTriggerState _state)
	{
		switch (_state)
		{
		case InputTriggerState::Ongoing:	return "Ongoing";
		case InputTriggerState::Triggered:	return "Triggered";
		default:							return "-";
		}
	}
}

namespace Krampus::InputMapping
{
	int AddBinding(const std::string& _action)
	{
		State& _state = Get();
		if (_state.doc.contextName.empty()) return -1;
		PushUndo();
		InputBinding _binding;
		_binding.action = !_action.empty() ? _action : _state.doc.actionName;
		if (_binding.action.empty() && !InputAssets::ListActions().empty()) _binding.action = InputAssets::ListActions().front();
		Context().bindings.push_back(std::move(_binding));
		_state.doc.binding = static_cast<int>(Context().bindings.size()) - 1;
		_state.doc.focus = Focus::Binding;
		Changed();
		return _state.doc.binding;
	}

	void DeleteBinding(const int _binding)
	{
		if (!HasBinding(_binding)) return;
		PushUndo();
		Context().bindings.erase(Context().bindings.begin() + _binding);
		State& _state = Get();
		_state.doc.binding = std::min(_binding, static_cast<int>(Context().bindings.size()) - 1);
		if (_state.doc.binding < 0 && _state.doc.focus == Focus::Binding) _state.doc.focus = _state.doc.actionName.empty() ? Focus::None : Focus::Action;
		Changed();
	}

	void DuplicateBinding(const int _binding)
	{
		if (!HasBinding(_binding)) return;
		PushUndo();
		const InputBinding _copy = Context().bindings[static_cast<size_t>(_binding)];
		Context().bindings.insert(Context().bindings.begin() + _binding + 1, _copy);
		Get().doc.binding = _binding + 1;
		Changed();
	}

	void StartCapture(const int _binding)
	{
		State& _state = Get();
		if (!HasBinding(_binding)) return;
		_state.doc.binding = _binding;
		_state.doc.focus = Focus::Binding;
		_state.capturing = true;
		_state.captureOpenPopup = true;
		_state.captureFrames = 0;
		_state.captureStart = ImGui::GetTime();
	}

	void DrawContextPanel(EditorContext& _context)
	{
		State& _state = Get();
		if (_state.doc.contextName.empty())
		{
			ImGui::TextDisabled("Open a context on the left (or create one) to see its bindings.");
			ImGui::TextDisabled("A context is a set of bindings (input -> action) a player has or not:");
			ImGui::TextDisabled("  in C++:  GetInputManager()->GetPlayer().AddContext(\"Gameplay\");");
			ImGui::TextDisabled("  in a scene: InputComponent > contexts, or Settings > Input > defaultContexts.");
			return;
		}
		InputContext& _ctx = Context();
		ImGui::Text("Context: %s%s", _state.doc.contextName.c_str(), _state.contextDirty ? " *" : "");
		if (IsEngineAsset(_state.doc.contextName))
		{
			ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "Engine asset: read only, changes are never saved.");
			ImGui::SameLine();
			if (ImGui::SmallButton("Make a copy##context")) DuplicateOpen(false);
			EditorUI::Tooltip("Saves a copy in the game's Content/Input, which can be changed, and opens it.");
		}
		if (!_state.contextError.empty()) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleError), "%s", _state.contextError.c_str());

		char _buffer[512];
		std::snprintf(_buffer, sizeof(_buffer), "%s", _ctx.description.c_str());
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::InputTextWithHint("##description", "Description", _buffer, sizeof(_buffer)))
		{
			PushUndo("c.description");
			_ctx.description = _buffer;
			Changed();
		}
		EditorUI::Tooltip("What the context is for (Gameplay, Menu, Vehicle...).");
		ImGui::SetNextItemWidth(120.f);
		int _priority = _ctx.priority;
		if (ImGui::DragInt("Priority", &_priority, 0.2f, -1000, 1000))
		{
			PushUndo("c.priority");
			_ctx.priority = _priority;
			Changed();
		}
		EditorUI::Tooltip("Its priority when added without one: the higher contexts are read first and can hide inputs from the lower ones (Consume Input, Exclusive).");
		ImGui::SameLine();
		bool _exclusive = _ctx.exclusive;
		if (ImGui::Checkbox("Exclusive", &_exclusive))
		{
			PushUndo();
			_ctx.exclusive = _exclusive;
			Changed();
		}
		EditorUI::Tooltip("While it is active, the contexts below it are not read at all (a pause menu over the game).");
		ImGui::SameLine();
		bool _release = _ctx.requireReleaseOnActivate;
		if (ImGui::Checkbox("Wait for release", &_release))
		{
			PushUndo();
			_ctx.requireReleaseOnActivate = _release;
			Changed();
		}
		EditorUI::Tooltip("Inputs held when the context becomes active do nothing until released (the key that opened a menu does not also press its first button).");

		if (ImGui::Button("+ Binding")) AddBinding(_state.doc.actionName);
		EditorUI::Tooltip(("Adds a binding of the open action (or of the first one) to this context; Capture its input then"
			+ (Shortcuts::Text("Input: Add Binding").empty() ? std::string() : " (" + Shortcuts::Text("Input: Add Binding") + ")")).c_str());
		ImGui::SameLine();
		int _problems = 0;
		for (int _i = 0; _i < static_cast<int>(_ctx.bindings.size()); ++_i) _problems += BindingIssues(_i).empty() ? 0 : 1;
		if (_problems > 0) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "%d binding(s) with a problem (!)", _problems);
		else ImGui::TextDisabled("%d binding(s)", static_cast<int>(_ctx.bindings.size()));

		int _moveFrom = -1, _moveTo = -1, _capture = -1, _remove = -1;
		std::string _dropped;
		const ImGuiTableFlags _flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable;
		if (ImGui::BeginTable("Bindings", 7, _flags, ImVec2(0.f, 0.f)))
		{
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 18.f);
			ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 1.f);
			ImGui::TableSetupColumn("Input", ImGuiTableColumnFlags_WidthStretch, 1.2f);
			ImGui::TableSetupColumn("Scale", ImGuiTableColumnFlags_WidthFixed, 70.f);
			ImGui::TableSetupColumn("Dead zone", ImGuiTableColumnFlags_WidthFixed, 66.f);
			ImGui::TableSetupColumn("Rebind", ImGuiTableColumnFlags_WidthFixed, 48.f);
			ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 150.f);
			ImGui::TableHeadersRow();

			for (int _i = 0; _i < static_cast<int>(_ctx.bindings.size()); ++_i)
			{
				const InputBinding& _binding = _ctx.bindings[static_cast<size_t>(_i)];
				ImGui::PushID(_i);
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				const std::string _issues = BindingIssues(_i);
				const bool _selected = _state.doc.binding == _i;
				if (ImGui::Selectable("##row", _selected && _state.doc.focus == Focus::Binding, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap))
				{
					_state.doc.binding = _i;
					_state.doc.focus = Focus::Binding;
				}
				if (ImGui::BeginDragDropSource())
				{
					ImGui::SetDragDropPayload(DRAG_BINDING, &_i, sizeof(_i));
					ImGui::Text("Move binding %d", _i + 1);
					ImGui::EndDragDropSource();
				}
				if (ImGui::BeginDragDropTarget())
				{
					if (const ImGuiPayload* _payload = ImGui::AcceptDragDropPayload(DRAG_BINDING))
					{
						_moveFrom = *static_cast<const int*>(_payload->Data);
						_moveTo = _i;
					}
					if (const ImGuiPayload* _payload = ImGui::AcceptDragDropPayload(DRAG_ACTION)) _dropped = static_cast<const char*>(_payload->Data);
					ImGui::EndDragDropTarget();
				}
				ImGui::SameLine(0.f, 0.f);
				if (!_issues.empty())
				{
					ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "!");
					EditorUI::Tooltip(_issues.c_str());
				}

				ImGui::TableNextColumn();
				if (!FindAction(_binding.action)) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleError), "%s", _binding.action.empty() ? "(none)" : _binding.action.c_str());
				else ImGui::TextUnformatted(_binding.action.c_str());
				ImGui::TableNextColumn();
				InputEditor::SourceLabel(_binding.source);
				ImGui::TableNextColumn();
				if (_binding.scale.x == 1.f && _binding.scale.y == 1.f) ImGui::TextDisabled("1");
				else ImGui::Text("%g, %g", _binding.scale.x, _binding.scale.y);
				ImGui::TableNextColumn();
				if (_binding.source.IsAnalog()) ImGui::Text("%.2f", _binding.deadZone);
				else ImGui::TextDisabled("-");
				ImGui::TableNextColumn();
				if (_binding.mappable) ImGui::TextDisabled("yes");
				else ImGui::TextUnformatted("fixed");
				ImGui::TableNextColumn();
				if (ImGui::SmallButton("Capture")) _capture = _i;
				EditorUI::Tooltip("Press the input to use for this binding.");
				ImGui::SameLine();
				ImGui::BeginDisabled(_i == 0);
				if (ImGui::SmallButton("^")) { _moveFrom = _i; _moveTo = _i - 1; }
				ImGui::EndDisabled();
				EditorUI::Tooltip("Moves it up (or drag the row). The order changes the slots a player's saved keys refer to.");
				ImGui::SameLine();
				ImGui::BeginDisabled(_i + 1 == static_cast<int>(_ctx.bindings.size()));
				if (ImGui::SmallButton("v")) { _moveFrom = _i; _moveTo = _i + 1; }
				ImGui::EndDisabled();
				EditorUI::Tooltip("Moves it down.");
				ImGui::SameLine();
				if (ImGui::SmallButton("x")) _remove = _i;
				EditorUI::Tooltip(("Removes the binding" + (Shortcuts::Text("Delete Selection").empty() ? std::string() : " (" + Shortcuts::Text("Delete Selection") + ")")).c_str());
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		// An action dropped anywhere on the table (or under it) gets a new binding.
		if (ImGui::BeginDragDropTarget())
		{
			if (const ImGuiPayload* _payload = ImGui::AcceptDragDropPayload(DRAG_ACTION)) _dropped = static_cast<const char*>(_payload->Data);
			ImGui::EndDragDropTarget();
		}
		if (_ctx.bindings.empty()) ImGui::TextDisabled("No binding: + Binding, or drag an action from the list here.");

		if (_moveFrom >= 0) MoveBinding(_moveFrom, _moveTo);
		if (_remove >= 0) DeleteBinding(_remove);
		if (_capture >= 0) StartCapture(_capture);
		if (!_dropped.empty() && AddBinding(_dropped) >= 0) StartCapture(Get().doc.binding);
		(void)_context;
	}

	void DrawInspector(EditorContext& _context)
	{
		State& _state = Get();
		if (_state.doc.focus == Focus::Binding && HasBinding(_state.doc.binding)) DrawBindingInspector(_context);
		else if (!_state.doc.actionName.empty()) DrawActionInspector(_context);
		else
		{
			ImGui::TextDisabled("Open an action on the left, or select a binding.");
			ImGui::TextDisabled("A script listens to an action, not to keys:");
			ImGui::TextDisabled("  input->BindAction(\"Jump\", InputTriggerEvent::Started,");
			ImGui::TextDisabled("      this, &Player::Jump);");
		}
	}

	void DrawCapturePopup(EditorContext& _context)
	{
		State& _state = Get();
		if (_state.captureOpenPopup)
		{
			ImGui::OpenPopup("Capture input");
			_state.captureOpenPopup = false;
		}
		if (!ImGui::BeginPopupModal("Capture input", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			_state.capturing = false;
			return;
		}
		InputManager* _manager = Manager(_context);
		const auto _close = [&]()
		{
			_state.capturing = false;
			ImGui::CloseCurrentPopup();
		};
		if (!_manager || !HasBinding(_state.doc.binding))
		{
			ImGui::TextUnformatted("No input to read (no engine, or the binding is gone).");
			if (ImGui::Button("Close")) _close();
			ImGui::EndPopup();
			return;
		}
		_manager->RequestToolState();

		ImGui::TextUnformatted("Press a key or a gamepad button, or push a stick or a trigger past half.");
		ImGui::TextDisabled("Escape cancels (pick Key.Escape from the list instead).");
		ImGui::Checkbox("Physical key place (scancode)", &_state.captureFilter.scancodes);
		EditorUI::Tooltip("On: a key is taken by its place (Scan.W is Z on an AZERTY keyboard, W on QWERTY): WASD works on every layout. Off: by its letter (Key.Z).");
		ImGui::Checkbox("Whole stick", &_state.captureFilter.sticks);
		EditorUI::Tooltip("On: pushing a stick takes the whole stick (Pad.LeftStick, X and Y, for a 2D action). Off: only the axis pushed (Pad.LeftX).");

		// The mouse only counts inside this box: a click on the buttons of the popup is not captured.
		const ImVec2 _boxAt = ImGui::GetCursorScreenPos();
		const ImVec2 _boxSize(360.f, 56.f);
		ImGui::InvisibleButton("##mouseBox", _boxSize, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
		const bool _inBox = ImGui::IsItemHovered();
		ImDrawList* _draw = ImGui::GetWindowDrawList();
		_draw->AddRect(_boxAt, ImVec2(_boxAt.x + _boxSize.x, _boxAt.y + _boxSize.y), _inBox ? EditorTheme::GetU32(EditorTheme::Custom::Selection) : EditorTheme::GetU32(EditorTheme::Custom::Grid), 4.f);
		_draw->AddText(ImVec2(_boxAt.x + 10.f, _boxAt.y + 18.f), ImGui::GetColorU32(ImGuiCol_TextDisabled), "Mouse: click or scroll here");
		EditorUI::Tooltip("A mouse button or the wheel is only taken inside this box.");

		const double _left = CAPTURE_TIMEOUT - (ImGui::GetTime() - _state.captureStart);
		ImGui::TextDisabled("Cancels by itself in %.0f s", std::max(0.0, _left));
		if (ImGui::Button("Cancel")) _close();
		EditorUI::Tooltip("Keeps the input the binding had.");

		// Two frames first: the click or key that opened the popup is not taken.
		if (_state.capturing && ++_state.captureFrames > 2 && _manager->IsToolStateOn())
		{
			const InputState& _raw = _manager->GetToolState();
			InputCaptureFilter _filter = _state.captureFilter;
			_filter.mouse = false;
			InputSource _source = FindPressedSource(_raw, AllDevices(), _filter);
			if (!_source.IsValid() && _inBox)
			{
				for (unsigned int _b = 0; _b < sf::Mouse::ButtonCount && !_source.IsValid(); ++_b)
					if (_raw.GetMouseButton(static_cast<sf::Mouse::Button>(_b)).JustPressed()) _source = InputSource{ Kind::MouseButton, static_cast<std::uint16_t>(_b) };
				if (!_source.IsValid() && _raw.GetScroll().y != 0.f) _source = InputSource{ Kind::MouseWheel, 0 };
				if (!_source.IsValid() && _raw.GetScroll().x != 0.f) _source = InputSource{ Kind::MouseWheel, 1 };
			}
			if (_source == InputSource{ Kind::Key, static_cast<std::uint16_t>(sf::Keyboard::Key::Escape) }) _close();
			else if (_source.IsValid())
			{
				PushUndo();
				Context().bindings[static_cast<size_t>(_state.doc.binding)].source = _source;
				Changed();
				_close();
			}
		}
		if (_state.capturing && _left <= 0.0) _close();
		ImGui::EndPopup();
	}

	void DrawPreview(EditorContext& _context)
	{
		State& _state = Get();
		InputManager* _manager = Manager(_context);
		if (!_manager)
		{
			ImGui::TextDisabled("No engine: nothing to read.");
			return;
		}
		_manager->RequestToolState();
		if (_state.doc.contextName.empty())
		{
			ImGui::TextDisabled("Open a context to test it.");
			return;
		}
		if (_state.previewDirty || !_state.preview) RebuildPreview();

		InputPlayer& _player = *_state.preview;
		if (_manager->IsToolStateOn())
		{
			_player.Evaluate(_manager->GetToolState(), ImGui::GetIO().DeltaTime);
			_player.DispatchEvents();
		}

		ImGui::Text("Test of %s (as edited, saved or not)", _state.doc.contextName.c_str());
		ImGui::SameLine();
		ImGui::TextDisabled("- keys pressed here also reach the editor (its shortcuts)");

		ImGui::BeginChild("PreviewActions", ImVec2(-260.f, 0.f));
		if (ImGui::BeginTable("PreviewTable", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY))
		{
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableSetupColumn("Action");
			ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, 150.f);
			ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 70.f);
			ImGui::TableSetupColumn("Held", ImGuiTableColumnFlags_WidthFixed, 50.f);
			ImGui::TableSetupColumn("Input");
			ImGui::TableSetupColumn("Buffered", ImGuiTableColumnFlags_WidthFixed, 60.f);
			ImGui::TableHeadersRow();
			const double _now = _player.GetTime();
			for (const std::unique_ptr<InputActionInstance>& _instance : _player.GetActions())
			{
				const std::string _name = _instance->GetName().substr(std::min(_instance->GetName().size(), std::strlen(PREVIEW_PREFIX)));
				for (const InputTriggerEvent _event : { InputTriggerEvent::Started, InputTriggerEvent::Completed, InputTriggerEvent::Canceled })
					if (_instance->Happened(_event)) _state.previewLog.push_back(_name + " " + ToString(_event));
				if (_instance->JustTriggered()) _state.previewLog.push_back(_name + " Triggered");

				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				if (_instance->IsTriggered()) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::PlayButton), "%s", _name.c_str());
				else ImGui::TextUnformatted(_name.c_str());
				ImGui::TableNextColumn();
				const InputActionValue& _value = _instance->GetValue();
				if (_value.type == InputValueType::Axis2D) ImGui::Text("%.2f, %.2f", _value.value.x, _value.value.y);
				else InputEditor::DrawAxisBar(_value.value.x, _value.type == InputValueType::Bool ? 0.f : -1.f, 1.f, 0.f, 140.f);
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(StateName(_instance->GetTriggerState()));
				ImGui::TableNextColumn();
				if (_instance->GetTriggerState() != InputTriggerState::None) ImGui::Text("%.2f", _instance->GetElapsedTime());
				ImGui::TableNextColumn();
				if (_instance->GetSource().IsValid()) InputEditor::SourceLabel(_instance->GetSource());
				ImGui::TableNextColumn();
				if (const InputBuffer::Entry* _entry = _player.GetBuffer().Peek(_instance.get(), _now)) ImGui::Text("%.2f s", _entry->lifetime - (_now - _entry->timestamp));
			}
			ImGui::EndTable();
		}
		ImGui::EndChild();
		while (_state.previewLog.size() > PREVIEW_LOG) _state.previewLog.erase(_state.previewLog.begin());

		ImGui::SameLine();
		ImGui::BeginChild("PreviewLog", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders);
		ImGui::TextDisabled("Events (newest first)");
		for (auto _it = _state.previewLog.rbegin(); _it != _state.previewLog.rend(); ++_it) ImGui::TextUnformatted(_it->c_str());
		ImGui::EndChild();
	}
}
