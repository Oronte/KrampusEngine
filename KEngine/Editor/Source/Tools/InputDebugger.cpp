#include "InputEditorInternal.h"
#include "EditorTools.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "Input/InputAssets.h"
#include "Input/InputPlayer.h"
#include "Managers/InputManager.h"

using namespace Krampus;

// Tools > Input Debugger: what the input system sees, live. Devices (keys held, pads, sticks, triggers), each player
// (active device, contexts and what blocks them, actions and their state, input buffer) and a history of what happened.
// Nothing is recorded while the window is closed, and the editor is not in a Ship build: no cost for the game.

namespace
{
	using Kind = InputSource::Kind;

	enum class RecordKind : std::uint8_t { Press, Release, Action, Cancel, Device, Context, Buffer, Count };
	const char* const RECORD_NAMES[] = { "Press", "Release", "Action", "Cancel", "Device", "Context", "Buffer" };
	const char* const RECORD_HELP[] =
	{
		"Inputs pressed (keys, mouse and pad buttons).",
		"Inputs released.",
		"Action events: Started, Triggered (the first frame), Completed.",
		"Actions Canceled (their triggers stopped before firing: a Hold released too early).",
		"Gamepads plugged or unplugged, and a player's active device changing.",
		"Contexts added to a player, removed, enabled or disabled, or their priority changed.",
		"Actions put in a player's Input Buffer.",
	};
	static_assert(std::size(RECORD_NAMES) == static_cast<size_t>(RecordKind::Count) && std::size(RECORD_HELP) == static_cast<size_t>(RecordKind::Count));

	struct Record
	{
		double			time	= 0.0;
		RecordKind		kind	= RecordKind::Press;
		int				player	= -1;	// -1: a device
		std::string		text;
	};

	struct PlayerMemory
	{
		std::vector<std::tuple<std::string, int, Bool>>	contexts;
		InputDeviceKind									device	= InputDeviceKind::None;
		double											lastBuffered	= -1.0;
	};

	struct DebuggerState
	{
		bool						open		= false;
		bool						rawDevices	= true;		// read every device (the tools' state), not only what the game gets
		bool						paused		= false;	// the history stops growing
		int							player		= 0;
		int							historySize	= 500;
		std::array<bool, static_cast<size_t>(RecordKind::Count)>	show;
		char						search[64]	= "";
		std::deque<Record>			history;
		std::array<PlayerMemory, InputManager::MaxPlayers>	players;
		std::array<Bool, InputState::MaxGamepads>			padsConnected{};
		std::unordered_map<const InputActionInstance*, double>	lastTriggered;
		Bool						started		= false;	// the first frame only takes the state (no record of what was already there)

		DebuggerState() { show.fill(true); }
	} state;

	const char* DeviceName(const InputDeviceKind _kind)
	{
		switch (_kind)
		{
		case InputDeviceKind::KeyboardMouse:	return "Keyboard and mouse";
		case InputDeviceKind::Gamepad:			return "Gamepad";
		default:								return "None yet";
		}
	}

	const char* TypeName(const GamepadType _type)
	{
		switch (_type)
		{
		case GamepadType::Xbox:			return "Xbox";
		case GamepadType::PlayStation:	return "PlayStation";
		case GamepadType::Switch:		return "Switch";
		default:						return "Generic";
		}
	}

	void Add(const RecordKind _kind, const int _player, std::string _text)
	{
		if (state.paused) return;
		state.history.push_back(Record{ ImGui::GetTime(), _kind, _player, std::move(_text) });
		while (state.history.size() > static_cast<size_t>(state.historySize)) state.history.pop_front();
	}

	const InputState& ReadState(InputManager& _manager)
	{
		if (state.rawDevices) _manager.RequestToolState();
		return state.rawDevices && _manager.IsToolStateOn() ? _manager.GetToolState() : _manager.GetState();
	}

	// ---- Recording (every frame while open)

	void RecordButtons(const InputState& _state)
	{
		const auto _button = [](const ButtonState& _b, const InputSource& _source)
		{
			if (_b.JustPressed()) Add(RecordKind::Press, -1, _source.ToString());
			if (_b.JustReleased()) Add(RecordKind::Release, -1, _source.ToString());
		};
		for (int _k = 0; _k < sf::Keyboard::KeyCount; ++_k)
			_button(_state.GetKey(static_cast<sf::Keyboard::Key>(_k)), InputSource{ Kind::Key, static_cast<std::uint16_t>(_k) });
		for (unsigned int _b = 0; _b < sf::Mouse::ButtonCount; ++_b)
			_button(_state.GetMouseButton(static_cast<sf::Mouse::Button>(_b)), InputSource{ Kind::MouseButton, static_cast<std::uint16_t>(_b) });
		for (unsigned int _pad = 0; _pad < InputState::MaxGamepads; ++_pad)
		{
			const GamepadState& _gamepad = _state.GetGamepad(_pad);
			if (_gamepad.connected != state.padsConnected[_pad])
			{
				state.padsConnected[_pad] = _gamepad.connected;
				if (state.started) Add(RecordKind::Device, -1, "Pad " + std::to_string(_pad) + (_gamepad.connected ? " connected: " + _gamepad.name : " disconnected"));
			}
			if (!_gamepad.connected) continue;
			for (size_t _b = 0; _b < GamepadState::ButtonCount; ++_b)
				_button(_gamepad.buttons[_b], InputSource{ Kind::GamepadButton, static_cast<std::uint16_t>(_b) });
		}
	}

	void RecordPlayer(InputPlayer& _player)
	{
		const int _index = _player.GetIndex();
		PlayerMemory& _memory = state.players[static_cast<size_t>(_index)];

		for (const std::unique_ptr<InputActionInstance>& _instance : _player.GetActions())
		{
			const std::string& _name = _instance->GetName();
			if (_instance->Happened(InputTriggerEvent::Started)) Add(RecordKind::Action, _index, _name + " Started");
			if (_instance->JustTriggered())
			{
				Add(RecordKind::Action, _index, _name + " Triggered (" + _instance->GetSource().ToString() + ")");
				state.lastTriggered[_instance.get()] = ImGui::GetTime();
			}
			if (_instance->Happened(InputTriggerEvent::Completed)) Add(RecordKind::Action, _index, _name + " Completed");
			if (_instance->Happened(InputTriggerEvent::Canceled)) Add(RecordKind::Cancel, _index, _name + " Canceled");
		}

		if (_player.GetActiveDevice() != _memory.device)
		{
			if (state.started) Add(RecordKind::Device, _index, std::string("Active device: ") + DeviceName(_player.GetActiveDevice()));
			_memory.device = _player.GetActiveDevice();
		}

		const std::vector<std::tuple<std::string, int, Bool>> _contexts = _player.GetContexts();
		if (_contexts != _memory.contexts)
		{
			if (state.started)
			{
				for (const auto& [_name, _priority, _enabled] : _contexts)
				{
					const auto _old = std::find_if(_memory.contexts.begin(), _memory.contexts.end(), [&](const auto& _c) { return std::get<0>(_c) == _name; });
					if (_old == _memory.contexts.end()) Add(RecordKind::Context, _index, "+ " + _name + " (priority " + std::to_string(_priority) + ")");
					else if (std::get<1>(*_old) != _priority) Add(RecordKind::Context, _index, _name + ": priority " + std::to_string(_priority));
					else if (std::get<2>(*_old) != _enabled) Add(RecordKind::Context, _index, _name + (_enabled ? " enabled" : " disabled"));
				}
				for (const auto& _old : _memory.contexts)
					if (std::find_if(_contexts.begin(), _contexts.end(), [&](const auto& _c) { return std::get<0>(_c) == std::get<0>(_old); }) == _contexts.end())
						Add(RecordKind::Context, _index, "- " + std::get<0>(_old));
			}
			_memory.contexts = _contexts;
		}

		for (const InputBuffer::Entry& _entry : _player.GetBuffer().GetEntries(_player.GetTime()))
			if (_entry.timestamp > _memory.lastBuffered)
			{
				if (state.started && _entry.action) Add(RecordKind::Buffer, _index, _entry.action->GetName() + " " + ToString(_entry.event) + " buffered");
				_memory.lastBuffered = _entry.timestamp;
			}
	}

	// ---- Tabs

	void DrawDevices(InputManager& _manager, const InputState& _state)
	{
		ImGui::SeparatorText("Keyboard and mouse");
		std::string _held;
		for (int _k = 0; _k < sf::Keyboard::KeyCount; ++_k)
			if (_state.GetKey(static_cast<sf::Keyboard::Key>(_k)).down) _held += InputSource{ Kind::Key, static_cast<std::uint16_t>(_k) }.ToString() + "  ";
		for (unsigned int _b = 0; _b < sf::Mouse::ButtonCount; ++_b)
			if (_state.GetMouseButton(static_cast<sf::Mouse::Button>(_b)).down) _held += InputSource{ Kind::MouseButton, static_cast<std::uint16_t>(_b) }.ToString() + "  ";
		ImGui::Text("Held: %s", _held.empty() ? "-" : _held.c_str());
		ImGui::Text("Wheel this frame: %.1f, %.1f", _state.GetScroll().y, _state.GetScroll().x);

		bool _any = false;
		for (unsigned int _pad = 0; _pad < InputState::MaxGamepads; ++_pad)
		{
			const GamepadState& _gamepad = _state.GetGamepad(_pad);
			if (!_gamepad.connected) continue;
			_any = true;
			ImGui::PushID(static_cast<int>(_pad));
			const int _owner = _manager.GetGamepadPlayer(_pad);
			ImGui::SeparatorText(("Pad " + std::to_string(_pad) + ": " + _gamepad.name).c_str());
			ImGui::Text("%s layout, read by %s, player %s", TypeName(_gamepad.type), _manager.GetGamepadBackend(_pad), _owner < 0 ? "none" : std::to_string(_owner).c_str());
			const FVector2 _rumble = _manager.GetGamepadVibration(_pad);
			if (_rumble.x > 0.f || _rumble.y > 0.f) ImGui::Text("Vibration asked: %.2f low, %.2f high", _rumble.x, _rumble.y);

			std::string _buttons;
			for (size_t _b = 0; _b < GamepadState::ButtonCount; ++_b)
				if (_gamepad.buttons[_b].down) _buttons += InputSource{ Kind::GamepadButton, static_cast<std::uint16_t>(_b) }.ToString() + "  ";
			ImGui::Text("Buttons: %s", _buttons.empty() ? "-" : _buttons.c_str());

			const Float _deadZone = InputBinding{ }.deadZone;
			InputEditor::DrawStick(FVector2(_gamepad.GetAxis(GamepadAxis::LeftX), _gamepad.GetAxis(GamepadAxis::LeftY)), _deadZone, 80.f);
			EditorUI::Tooltip("Left stick (raw). The shaded circle is the default dead zone of a binding (0.15).");
			ImGui::SameLine();
			InputEditor::DrawStick(FVector2(_gamepad.GetAxis(GamepadAxis::RightX), _gamepad.GetAxis(GamepadAxis::RightY)), _deadZone, 80.f);
			EditorUI::Tooltip("Right stick (raw).");
			ImGui::SameLine();
			ImGui::BeginGroup();
			ImGui::Text("LT %.2f", _gamepad.GetAxis(GamepadAxis::LT));
			InputEditor::DrawAxisBar(_gamepad.GetAxis(GamepadAxis::LT), 0.f, 1.f, _deadZone, 120.f);
			ImGui::Text("RT %.2f", _gamepad.GetAxis(GamepadAxis::RT));
			InputEditor::DrawAxisBar(_gamepad.GetAxis(GamepadAxis::RT), 0.f, 1.f, _deadZone, 120.f);
			ImGui::Text("Left %.2f, %.2f  Right %.2f, %.2f", _gamepad.GetAxis(GamepadAxis::LeftX), _gamepad.GetAxis(GamepadAxis::LeftY),
				_gamepad.GetAxis(GamepadAxis::RightX), _gamepad.GetAxis(GamepadAxis::RightY));
			ImGui::EndGroup();
			ImGui::PopID();
		}
		if (!_any) ImGui::TextDisabled("No gamepad connected.");
	}

	void DrawPlayer(InputManager& _manager)
	{
		InputPlayer& _player = _manager.GetPlayer(state.player);
		ImGui::Text("Player %d %s", state.player, state.player < _manager.GetPlayerCount() ? "(plays)" : "(not playing: Settings > Input > localPlayers)");
		ImGui::Text("Active device: %s", DeviceName(_player.GetActiveDevice()));
		if (_player.GetActiveGamepad() >= 0)
		{
			ImGui::SameLine();
			ImGui::Text(", pad %d", _player.GetActiveGamepad());
		}
		std::string _pads;
		for (unsigned int _pad = 0; _pad < InputState::MaxGamepads; ++_pad)
			if (_player.devices.HasGamepad(_pad) && _manager.GetState().GetGamepad(_pad).connected) _pads += std::to_string(_pad) + " ";
		ImGui::Text("Reads: %s%s", _player.devices.keyboardMouse ? "keyboard and mouse, " : "", _pads.empty() ? "no pad" : ("pads " + _pads).c_str());
		if (_player.IsRebinding()) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "Waiting for an input to rebind: its actions read nothing.");

		// Contexts: highest priority first; below an enabled exclusive one, nothing is read.
		ImGui::SeparatorText("Contexts");
		EditorUI::Tooltip("Read from the top: a context hides from the ones below it the inputs of its actions that Consume Input, or everything if Exclusive.");
		if (ImGui::BeginTable("Contexts", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV))
		{
			ImGui::TableSetupColumn("Context");
			ImGui::TableSetupColumn("Priority", ImGuiTableColumnFlags_WidthFixed, 60.f);
			ImGui::TableSetupColumn("Exclusive", ImGuiTableColumnFlags_WidthFixed, 70.f);
			ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 150.f);
			ImGui::TableHeadersRow();
			std::string _blockedBy;
			for (const auto& [_name, _priority, _enabled] : _player.GetContexts())
			{
				const std::shared_ptr<const InputContext> _asset = InputAssets::GetContext(_name);
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				if (ImGui::Selectable(_name.c_str(), false, ImGuiSelectableFlags_SpanAllColumns)) OpenInputMappingEditor("", _name);
				EditorUI::Tooltip("Opens it in the Input Mapping Editor.");
				ImGui::TableNextColumn();
				ImGui::Text("%d", _priority);
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(_asset && _asset->exclusive ? "yes" : "-");
				ImGui::TableNextColumn();
				if (!_asset) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleError), "file missing");
				else if (!_enabled) ImGui::TextDisabled("disabled");
				else if (!_blockedBy.empty()) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "blocked by %s", _blockedBy.c_str());
				else ImGui::TextUnformatted("read");
				if (_enabled && _asset && _asset->exclusive && _blockedBy.empty()) _blockedBy = _name;
			}
			ImGui::EndTable();
		}
		if (_player.GetContexts().empty()) ImGui::TextDisabled("No context: the player's actions read nothing.");

		// Inputs bound in several read contexts: the first (highest) one takes them when its action consumes input.
		std::map<std::string, std::vector<std::string>> _shared;
		for (const auto& [_name, _priority, _enabled] : _player.GetContexts())
			if (const auto _asset = InputAssets::GetContext(_name); _asset && _enabled)
			{
				std::set<std::string> _seen;
				for (const InputBinding& _binding : _asset->bindings)
					if (_binding.source.IsValid() && _seen.insert(_binding.source.ToString()).second)
						_shared[_binding.source.ToString()].push_back(_name + " (" + _binding.action + ")");
			}
		std::string _conflicts;
		for (const auto& [_source, _users] : _shared)
		{
			if (_users.size() < 2) continue;
			_conflicts += _source + ": ";
			for (size_t _i = 0; _i < _users.size(); ++_i) _conflicts += (_i ? " > " : "") + _users[_i];
			_conflicts += "\n";
		}
		if (!_conflicts.empty())
		{
			ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "Inputs bound in several contexts (first = highest):");
			EditorUI::Tooltip("The highest context reads the input first; if its action has Consume Input the lower ones do not get it (from the context files: a player's own keys are not shown).");
			ImGui::TextUnformatted(_conflicts.c_str());
		}
		std::string _consumed;
		for (const InputSource& _source : _player.GetConsumedSources()) _consumed += _source.ToString() + "  ";
		ImGui::Text("Consumed last frame: %s", _consumed.empty() ? "-" : _consumed.c_str());
		EditorUI::Tooltip("Inputs hidden from the lower contexts by actions with Consume Input.");

		ImGui::SeparatorText("Actions");
		const std::string _search = state.search;
		const double _now = ImGui::GetTime();
		if (ImGui::BeginTable("Actions", 7, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable))
		{
			ImGui::TableSetupColumn("Action");
			ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, 110.f);
			ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 70.f);
			ImGui::TableSetupColumn("Held", ImGuiTableColumnFlags_WidthFixed, 50.f);
			ImGui::TableSetupColumn("Triggered for", ImGuiTableColumnFlags_WidthFixed, 80.f);
			ImGui::TableSetupColumn("Input");
			ImGui::TableSetupColumn("Last fired", ImGuiTableColumnFlags_WidthFixed, 70.f);
			ImGui::TableHeadersRow();
			for (const std::unique_ptr<InputActionInstance>& _instance : _player.GetActions())
			{
				if (!_search.empty() && _instance->GetName().find(_search) == std::string::npos) continue;
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				if (!_instance->GetAction()) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleError), "%s (missing)", _instance->GetName().c_str());
				else if (_instance->IsTriggered()) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::PlayButton), "%s", _instance->GetName().c_str());
				else ImGui::TextUnformatted(_instance->GetName().c_str());
				ImGui::TableNextColumn();
				const InputActionValue& _value = _instance->GetValue();
				if (_value.type == InputValueType::Axis2D) ImGui::Text("%.2f, %.2f", _value.value.x, _value.value.y);
				else ImGui::Text("%.2f", _value.value.x);
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(_instance->GetTriggerState() == InputTriggerState::Triggered ? "Triggered" : _instance->GetTriggerState() == InputTriggerState::Ongoing ? "Ongoing" : "-");
				ImGui::TableNextColumn();
				if (_instance->GetTriggerState() != InputTriggerState::None) ImGui::Text("%.2f", _instance->GetElapsedTime());
				ImGui::TableNextColumn();
				if (_instance->GetTriggeredTime() > 0.f) ImGui::Text("%.2f", _instance->GetTriggeredTime());
				ImGui::TableNextColumn();
				if (_instance->GetSource().IsValid()) InputEditor::SourceLabel(_instance->GetSource());
				ImGui::TableNextColumn();
				if (const auto _last = state.lastTriggered.find(_instance.get()); _last != state.lastTriggered.end()) ImGui::Text("%.1f s ago", _now - _last->second);
			}
			ImGui::EndTable();
		}
		if (_player.GetActions().empty()) ImGui::TextDisabled("No action yet (an action appears once a context binds it or the game asks for it).");

		ImGui::SeparatorText("Input buffer");
		EditorUI::Tooltip("Actions with a Buffer Time kept for the game to use a bit later (InputPlayer::ConsumeBuffered).");
		const std::vector<InputBuffer::Entry> _entries = _player.GetBuffer().GetEntries(_player.GetTime());
		for (const InputBuffer::Entry& _entry : _entries)
			ImGui::Text("%s %s, %.2f s left", _entry.action ? _entry.action->GetName().c_str() : "?", ToString(_entry.event), _entry.lifetime - (_player.GetTime() - _entry.timestamp));
		if (_entries.empty()) ImGui::TextDisabled("Empty.");
	}

	void DrawHistory()
	{
		for (size_t _k = 0; _k < static_cast<size_t>(RecordKind::Count); ++_k)
		{
			if (_k > 0) ImGui::SameLine();
			ImGui::Checkbox(RECORD_NAMES[_k], &state.show[_k]);
			EditorUI::Tooltip(RECORD_HELP[_k]);
		}
		ImGui::SameLine();
		ImGui::Checkbox("Pause", &state.paused);
		EditorUI::Tooltip("Stops adding to the history (what is in it can be read at ease).");
		ImGui::SameLine();
		if (ImGui::Button("Clear")) state.history.clear();
		EditorUI::Tooltip("Empties the history.");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(120.f);
		if (EditorUI::SliderInt("Size", &state.historySize, 50, 5000))
			while (state.history.size() > static_cast<size_t>(state.historySize)) state.history.pop_front();
		EditorUI::Tooltip("Most lines kept: the oldest go first.");

		const std::string _search = state.search;
		ImGui::BeginChild("History", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders);
		for (auto _it = state.history.rbegin(); _it != state.history.rend(); ++_it)
		{
			if (!state.show[static_cast<size_t>(_it->kind)]) continue;
			if (!_search.empty() && _it->text.find(_search) == std::string::npos) continue;
			const ImVec4 _color = _it->kind == RecordKind::Cancel ? EditorTheme::Get(EditorTheme::Custom::ConsoleWarning)
				: _it->kind == RecordKind::Action ? EditorTheme::Get(EditorTheme::Custom::PlayButton) : ImGui::GetStyleColorVec4(ImGuiCol_Text);
			ImGui::TextDisabled("%8.2f", _it->time);
			ImGui::SameLine();
			ImGui::TextDisabled("%-7s", RECORD_NAMES[static_cast<size_t>(_it->kind)]);
			ImGui::SameLine();
			if (_it->player >= 0)
			{
				ImGui::TextDisabled("P%d", _it->player);
				ImGui::SameLine();
			}
			ImGui::TextColored(_color, "%s", _it->text.c_str());
		}
		if (state.history.empty()) ImGui::TextDisabled("Nothing yet: press keys, or play the game.");
		ImGui::EndChild();
	}
}

namespace Krampus
{
	void OpenInputDebugger()
	{
		state.open = true;
		ImGui::SetWindowFocus("Input Debugger");
	}

	void DrawInputDebugger(EditorContext& _context)
	{
		if (!state.open)
		{
			state.started = false;
			return;
		}
		InputManager* _manager = _context.engine ? _context.engine->GetInputManager() : nullptr;
		ImGui::SetNextWindowSize(ImVec2(900.f, 620.f), ImGuiCond_FirstUseEver);
		if (!ImGui::Begin("Input Debugger", &state.open) || !_manager)
		{
			if (!_manager) ImGui::TextDisabled("No engine.");
			ImGui::End();
			return;
		}

		const InputState& _state = ReadState(*_manager);
		RecordButtons(_state);
		for (int _i = 0; _i < InputManager::MaxPlayers; ++_i) RecordPlayer(_manager->GetPlayer(_i));
		state.started = true;

		ImGui::Checkbox("All devices", &state.rawDevices);
		EditorUI::Tooltip("On: shows the devices as they are, even while the game has no input (editing, another window). Off: what the game gets (nothing until Play and a click in the Viewport).");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(90.f);
		ImGui::SliderInt("Player", &state.player, 0, InputManager::MaxPlayers - 1);
		EditorUI::Tooltip("The local player shown in the Player tab.");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(180.f);
		ImGui::InputTextWithHint("##search", "Search actions, history", state.search, sizeof(state.search));
		EditorUI::Tooltip("Shows only the actions and history lines that have this text.");
		ImGui::SameLine();
		ImGui::TextDisabled("%d player(s) playing", _manager->GetPlayerCount());

		if (ImGui::BeginTabBar("InputDebuggerTabs"))
		{
			if (ImGui::BeginTabItem("Devices"))
			{
				ImGui::BeginChild("DevicesTab");
				DrawDevices(*_manager, _state);
				ImGui::EndChild();
				ImGui::EndTabItem();
			}
			if (ImGui::BeginTabItem("Player"))
			{
				ImGui::BeginChild("PlayerTab");
				DrawPlayer(*_manager);
				ImGui::EndChild();
				ImGui::EndTabItem();
			}
			if (ImGui::BeginTabItem("History"))
			{
				DrawHistory();
				ImGui::EndTabItem();
			}
			ImGui::EndTabBar();
		}
		ImGui::End();
	}
}
