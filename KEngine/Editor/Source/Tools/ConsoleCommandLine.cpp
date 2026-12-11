#include "ConsoleInternal.h"
#include "EditorCommands.h"
#include "EditorPanels.h"
#include "EditorScene.h"
#include "EditorWidgets.h"
#include "Core/Engine.h"
#include "Actors/Actor.h"
#include "GameFramework/Level.h"
#include "Utilities/Debug/ConsoleCommands.h"
#include "Utilities/System/FuzzySearch.h"
#include <fstream>

using namespace Krampus;
using namespace Krampus::Console;

KDEFINE_LOG_CATEGORY(LogCommand, Log);

namespace
{
	const char* OWNER = "Editor";
	const std::filesystem::path HISTORY_FILE = "Saved/Editor/ConsoleHistory.txt";

	struct CommandLineState
	{
		char						buffer[1024]	= { };
		std::vector<std::string>	history;
		bool						historyLoaded	= false;
		int							historyPos		= -1;		// -1: the line being typed
		std::string					typed;						// kept while Up / Down go through the history
		CompletionResult			completion;
		std::string					completedFor	= "\x01";	// the text completion was made for
		int							selected		= 0;
		std::string					hiddenFor;					// Esc, a history line or Tab: no popup until the text changes
		bool						refocus			= false;
		char						cvarSearch[128]	= { };
		std::string					cvarError;
	} state;

	uint8_t CurrentContext(EditorContext& _context)
	{
		if (!_context.playing) return InEdit;
		return _context.engine && _context.engine->IsGamePaused() ? InPause : InPlay;
	}

	/// <summary>"Save Scene" -> "saveScene", "Play / Stop" -> "playStop".</summary>
	std::string CamelCase(const std::string& _text)
	{
		std::string _result;
		bool _upper = false;
		for (const char _c : _text)
		{
			if (!std::isalnum(static_cast<unsigned char>(_c))) { _upper = !_result.empty(); continue; }
			_result.push_back(static_cast<char>(_result.empty() ? std::tolower(static_cast<unsigned char>(_c)) : _upper ? std::toupper(static_cast<unsigned char>(_c)) : _c));
			_upper = false;
		}
		return _result;
	}

	bool SameText(const std::string& _a, const std::string& _b)
	{
		return _a.size() == _b.size() && std::equal(_a.begin(), _a.end(), _b.begin(), [](char _x, char _y) { return std::tolower(static_cast<unsigned char>(_x)) == std::tolower(static_cast<unsigned char>(_y)); });
	}

	std::vector<std::filesystem::path> SceneFiles()
	{
		std::vector<std::filesystem::path> _files;
		std::error_code _error;
		for (auto _it = std::filesystem::recursive_directory_iterator("Content/Scenes", _error); !_error && _it != std::filesystem::recursive_directory_iterator(); _it.increment(_error))
			if (_it->path().extension() == ".ka7") _files.push_back(_it->path());
		return _files;
	}

	void Print(const CommandOutput& _output)
	{
		for (const auto& [_error, _text] : _output.lines)
		{
			if (_error) KLOG(LogCommand, Warning, _text);
			else KLOG(LogCommand, Display, _text);
		}
	}

	void LoadHistory()
	{
		state.historyLoaded = true;
		if (!panel.settings->persistCommandHistory) return;
		std::ifstream _file(HISTORY_FILE);
		for (std::string _line; std::getline(_file, _line);)
			if (!_line.empty()) state.history.push_back(_line);
	}

	void SaveHistory()
	{
		if (!panel.settings->persistCommandHistory) return;
		std::error_code _error;
		std::filesystem::create_directories(HISTORY_FILE.parent_path(), _error);
		std::ofstream _file(HISTORY_FILE, std::ios::trunc);
		for (const std::string& _line : state.history) _file << _line << "\n";
	}

	void Remember(const std::string& _line)
	{
		const std::string _kept = ConsoleCommands::HistoryText(_line);
		if (state.history.empty() || state.history.back() != _kept) state.history.push_back(_kept);
		const size_t _max = static_cast<size_t>(std::max(0, static_cast<int>(panel.settings->commandHistorySize)));
		if (state.history.size() > _max) state.history.erase(state.history.begin(), state.history.end() - static_cast<std::ptrdiff_t>(_max));
		SaveHistory();
	}

	void Run(EditorContext& _context, const std::string& _line)
	{
		KLOG(LogCommand, Display, "> " + ConsoleCommands::HistoryText(_line));
		CommandOutput _output;
		CommandDone(ConsoleCommands::Execute(_line, CurrentContext(_context), _output) && !_output.failed);
		Print(_output);
	}

	void UpdateCompletion(EditorContext& _context)
	{
		if (state.completedFor == state.buffer) return;
		state.completedFor = state.buffer;
		state.completion = ConsoleCommands::Complete(state.buffer, CurrentContext(_context));
		state.selected = 0;
	}

	int TextCallback(ImGuiInputTextCallbackData* _data)
	{
		const bool _popup = state.hiddenFor != _data->Buf && !state.completion.items.empty() && panel.settings->autocomplete && _data->BufTextLen > 0;
		if (_data->EventFlag == ImGuiInputTextFlags_CallbackHistory)
		{
			const bool _up = _data->EventKey == ImGuiKey_UpArrow;
			if (_popup)
			{
				const int _count = static_cast<int>(std::min<size_t>(state.completion.items.size(), 10));
				state.selected = (state.selected + (_up ? -1 : 1) + _count) % _count;
				return 0;
			}
			if (state.history.empty()) return 0;
			if (state.historyPos == -1)
			{
				if (!_up) return 0;
				state.typed = _data->Buf;
				state.historyPos = static_cast<int>(state.history.size()) - 1;
			}
			else if (_up) state.historyPos = std::max(0, state.historyPos - 1);
			else if (++state.historyPos >= static_cast<int>(state.history.size())) state.historyPos = -1;
			const std::string& _text = state.historyPos == -1 ? state.typed : state.history[state.historyPos];
			_data->DeleteChars(0, _data->BufTextLen);
			_data->InsertChars(0, _text.c_str());
			state.hiddenFor = _text;
		}
		else if (_data->EventFlag == ImGuiInputTextFlags_CallbackCompletion && !state.completion.items.empty())
		{
			const Completion& _item = state.completion.items[std::clamp<size_t>(state.selected, 0, state.completion.items.size() - 1)];
			const int _from = static_cast<int>(std::min<size_t>(state.completion.from, _data->BufTextLen));
			_data->DeleteChars(_from, _data->BufTextLen - _from);
			_data->InsertChars(_from, (_item.text + " ").c_str());
		}
		return 0;
	}

	void DrawCompletionPopup(const ImVec2& _anchor)
	{
		const bool _items = !state.completion.items.empty() && state.hiddenFor != state.buffer;
		if (!_items && state.completion.signature.empty()) return;
		ImGui::SetNextWindowPos(_anchor, ImGuiCond_Always, ImVec2(0.f, 1.f));
		ImGui::BeginTooltip();
		if (!state.completion.signature.empty()) ImGui::TextDisabled("%s", state.completion.signature.c_str());
		if (_items)
		{
			const size_t _count = std::min<size_t>(state.completion.items.size(), 10);
			for (size_t _i = 0; _i < _count; ++_i)
			{
				const Completion& _item = state.completion.items[_i];
				ImGui::Selectable(_item.text.c_str(), static_cast<int>(_i) == state.selected);
				if (!_item.detail.empty())
				{
					ImGui::SameLine(0.f, 16.f);
					ImGui::TextDisabled("%.90s", _item.detail.c_str());
				}
			}
			if (state.completion.items.size() > _count) ImGui::TextDisabled("%zu more: keep typing", state.completion.items.size() - _count);
			ImGui::TextDisabled("Tab: take it   Up / Down: choose   Esc: hide");
		}
		ImGui::EndTooltip();
	}

	bool SetCVar(const CVar& _cvar, const std::string& _value)
	{
		CommandOutput _output;
		std::string _quoted = "\"";
		for (const char _c : _value) { if (_c == '"' || _c == '\\') _quoted.push_back('\\'); _quoted.push_back(_c); }
		const bool _ok = ConsoleCommands::Execute(_cvar.name + " " + _quoted + "\"", Anywhere, _output);
		state.cvarError = _ok || _output.lines.empty() ? std::string() : _output.lines.back().second;
		return _ok;
	}
}

// ---- Registering

void Krampus::RegisterConsoleCommands(EditorContext& _context)
{
	UnregisterConsoleCommands();
	if (_context.engine) ConsoleCommands::RegisterEngine(*_context.engine);
	EditorContext* _editor = &_context;

	// Every command of the menus and the palette, by the same code (Commands::Run): "file.saveScene".
	for (const EditorCommand& _command : Commands::All())
	{
		ConsoleCommand _console;
		_console.name = CamelCase(_command.category) + "." + CamelCase(_command.id);
		_console.category = _command.category;
		_console.description = _command.tooltip.empty() ? _command.id : _command.tooltip;
		if (_command.id == "Exit") _console.aliases = { "quit" };
		const std::string _id = _command.id;
		_console.run = [_editor, _id](const CommandValues&, CommandOutput& _output)
		{
			if (!Commands::CanRun(_id, *_editor)) { _output.Error(_id + " cannot run now."); return; }
			Commands::Run(_id, *_editor);
			_output.Print(_id + ": done.");
		};
		_console.owner = OWNER;
		ConsoleCommands::Register(std::move(_console));
	}

	ConsoleCommand _clear;
	_clear.name = "clear";
	_clear.category = "Console";
	_clear.description = "Empties the Console (the log file keeps every line).";
	_clear.run = [](const CommandValues&, CommandOutput&) { Console::Clear(); };
	_clear.owner = OWNER;
	ConsoleCommands::Register(std::move(_clear));

	ConsoleCommand _variables;
	_variables.name = "console.variables";
	_variables.category = "Console";
	_variables.description = "Opens the Console Variables window: every variable, its value, edit and reset.";
	_variables.run = [](const CommandValues&, CommandOutput&) { panel.cvarsOpen = true; };
	_variables.owner = OWNER;
	ConsoleCommands::Register(std::move(_variables));

	ConsoleCommand _open;
	_open.name = "scene.open";
	_open.category = "Scene";
	_open.description = "Opens a scene of Content/Scenes (asks first when the current one is not saved).";
	_open.contexts = InEdit;
	_open.args = { { .name = "scene", .description = "Its file name without .ka7.", .suggest = []
	{
		std::vector<std::string> _names;
		for (const std::filesystem::path& _file : SceneFiles()) _names.push_back(_file.stem().string());
		return _names;
	} } };
	_open.run = [_editor](const CommandValues& _values, CommandOutput& _output)
	{
		for (const std::filesystem::path& _file : SceneFiles())
			if (SameText(_file.stem().string(), _values.String("scene")))
			{
				RequestOpenScene(*_editor, _file);
				_output.Print("Opening " + _file.generic_string());
				return;
			}
		_output.Error("No scene \"" + _values.String("scene") + "\" in Content/Scenes.");
	};
	_open.owner = OWNER;
	ConsoleCommands::Register(std::move(_open));

	ConsoleCommand _select;
	_select.name = "actor.select";
	_select.category = "Scene";
	_select.description = "Selects an actor of the level by its name and frames it in the Viewport.";
	_select.args = { { .name = "name", .suggest = [_editor]
	{
		std::vector<std::string> _names;
		if (Level* _level = _editor->GetLevel())
			for (const std::unique_ptr<Actor>& _actor : _level->GetActorManager().GetActors()) _names.push_back(_actor->GetName());
		return _names;
	}, .rest = true } };
	_select.run = [_editor](const CommandValues& _values, CommandOutput& _output)
	{
		Level* _level = _editor->GetLevel();
		if (!_level) { _output.Error("No level is open."); return; }
		for (const std::unique_ptr<Actor>& _actor : _level->GetActorManager().GetActors())
			if (SameText(_actor->GetName(), _values.String("name")))
			{
				_editor->Select(_actor.get());
				_editor->focusRequested = true;
				_output.Print("Selected " + _actor->GetName());
				return;
			}
		_output.Error("No actor named \"" + _values.String("name") + "\" in the level.");
	};
	_select.owner = OWNER;
	ConsoleCommands::Register(std::move(_select));
}

void Krampus::UnregisterConsoleCommands()
{
	ConsoleCommands::Unregister(OWNER);
	ConsoleCommands::Unregister("Engine");
}

// ---- The command line

float Console::CommandLineHeight()
{
	return panel.settings && panel.settings->showCommandLine ? ImGui::GetFrameHeightWithSpacing() : 0.f;
}

void Console::DrawCommandLine(EditorContext& _context)
{
	if (!panel.settings->showCommandLine) return;
	if (!state.historyLoaded) LoadHistory();
	UpdateCompletion(_context);

	if (state.refocus) { ImGui::SetKeyboardFocusHere(); state.refocus = false; }
	ImGui::SetNextItemWidth(-FLT_MIN);
	const bool _entered = ImGui::InputTextWithHint("##consoleCommand", "Command  (help: the list, Tab: complete, Up / Down: history)", state.buffer, sizeof(state.buffer),
		ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory | ImGuiInputTextFlags_CallbackCompletion, TextCallback);
	EditorUI::Tooltip("Runs a command (help lists them; help <name> tells how to use one) or shows / sets a console variable: t.TimeScale 0.5. "
		"Variables changed here last for this session: the settings file keeps its values. Tab: complete; Up / Down: history or suggestions; Esc: hide them.");
	DrawCommandFeedback();
	const bool _active = ImGui::IsItemActive();
	const ImVec2 _anchor = ImGui::GetItemRectMin();

	if (_active && ImGui::IsKeyPressed(ImGuiKey_Escape)) state.hiddenFor = state.buffer;
	if (_entered)
	{
		const std::string _line = state.buffer;
		state.buffer[0] = '\0';
		state.historyPos = -1;
		state.hiddenFor.clear();
		state.refocus = true;	// Enter leaves the field: the next command is typed at once
		if (_line.find_first_not_of(" \t") != std::string::npos)
		{
			Remember(_line);
			Run(_context, _line);
			panel.jumpToLatest = true;
		}
	}
	else if (_active && panel.settings->autocomplete && state.buffer[0] != '\0')
		DrawCompletionPopup(_anchor);
}

// ---- Console Variables window

void Console::DrawCVarBrowser(EditorContext&)
{
	ImGui::SetNextWindowSize(ImVec2(720.f, 420.f), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Console Variables", &panel.cvarsOpen)) { ImGui::End(); return; }
	EditorUI::SearchField("##cvarSearch", "Search variables", state.cvarSearch, sizeof(state.cvarSearch), "Finds the variables by their name (letters in order) or by a word of their description.");
	if (!state.cvarError.empty()) EditorUI::Status(NotifyType::Error, "%s", state.cvarError.c_str());
	ImGui::TextDisabled("Changes last for this session: the settings file keeps its values (Settings window to keep one).");

	const ImGuiTableFlags _flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
	if (ImGui::BeginTable("##cvars", 4, _flags))
	{
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.2f);
		ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 1.2f);
		ImGui::TableSetupColumn("##reset", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight() * 2.5f);
		ImGui::TableSetupColumn("Description", ImGuiTableColumnFlags_WidthStretch, 2.f);
		ImGui::TableHeadersRow();

		std::vector<const CVar*> _shown;
		const std::string _search = state.cvarSearch;
		for (const CVar& _cvar : ConsoleCommands::AllCVars())
		{
			std::string _lowerDescription = _cvar.description, _lowerSearch = _search;
			for (char& _c : _lowerDescription) _c = static_cast<char>(std::tolower(static_cast<unsigned char>(_c)));
			for (char& _c : _lowerSearch) _c = static_cast<char>(std::tolower(static_cast<unsigned char>(_c)));
			if (_search.empty() || FuzzyScore(_search, _cvar.name) >= 0 || _lowerDescription.find(_lowerSearch) != std::string::npos) _shown.push_back(&_cvar);
		}
		std::sort(_shown.begin(), _shown.end(), [](const CVar* _a, const CVar* _b) { return _a->name < _b->name; });

		for (const CVar* _cvar : _shown)
		{
			ImGui::PushID(_cvar->name.c_str());
			ImGui::TableNextRow();
			const std::string _value = _cvar->get ? _cvar->get() : std::string("?");
			const bool _changed = _cvar->changed && _cvar->changed();

			ImGui::TableNextColumn();
			ImGui::Selectable(_cvar->name.c_str(), false);
			EditorUI::Tooltip((_cvar->name + " (" + ConsoleCommands::TypeName(_cvar->type) + ")" + (_cvar->note.empty() ? "" : "\n" + _cvar->note) + "\nRight click: copy").c_str());
			if (ImGui::BeginPopupContextItem("##copy"))
			{
				if (ImGui::MenuItem("Copy Command")) ImGui::SetClipboardText((_cvar->name + " " + _value).c_str());
				EditorUI::Tooltip("Copies the line that sets this value, to paste in the command line or a note.");
				if (ImGui::MenuItem("Copy Name")) ImGui::SetClipboardText(_cvar->name.c_str());
				ImGui::EndPopup();
			}

			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (_cvar->readOnly || !_cvar->set)
			{
				ImGui::TextDisabled("%s", _value.c_str());
				EditorUI::Tooltip(_cvar->note.empty() ? "Read only." : _cvar->note.c_str());
			}
			else if (_cvar->type == CVarType::Bool)
			{
				bool _on = _value == "true";
				if (ImGui::Checkbox("##value", &_on)) SetCVar(*_cvar, _on ? "true" : "false");
			}
			else if (_cvar->type == CVarType::Float && _cvar->min != _cvar->max)
			{
				float _number = static_cast<float>(std::atof(_value.c_str()));
				if (EditorUI::SliderFloat("##value", &_number, static_cast<float>(_cvar->min), static_cast<float>(_cvar->max))) SetCVar(*_cvar, std::format("{}", _number));
			}
			else if (_cvar->type == CVarType::Int && _cvar->min != _cvar->max)
			{
				int _number = std::atoi(_value.c_str());
				if (EditorUI::SliderInt("##value", &_number, static_cast<int>(_cvar->min), static_cast<int>(_cvar->max))) SetCVar(*_cvar, std::to_string(_number));
			}
			else
			{
				char _text[256];
				std::snprintf(_text, sizeof(_text), "%s", _value.c_str());
				if (ImGui::InputText("##value", _text, sizeof(_text), ImGuiInputTextFlags_EnterReturnsTrue)) SetCVar(*_cvar, _text);
				EditorUI::Tooltip("Type the value, then Enter.");
			}

			ImGui::TableNextColumn();
			if (_changed)
			{
				if (ImGui::SmallButton("Reset") && _cvar->reset) { _cvar->reset(); state.cvarError.clear(); }
				EditorUI::Tooltip(("Back to " + (_cvar->original ? _cvar->original() : std::string("the value before")) + ", the value before this session changed it.").c_str());
			}

			ImGui::TableNextColumn();
			ImGui::TextWrapped("%s", _cvar->description.c_str());
			ImGui::PopID();
		}
		ImGui::EndTable();
	}
	ImGui::End();
}
