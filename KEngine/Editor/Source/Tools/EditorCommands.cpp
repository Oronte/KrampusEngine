#include "EditorCommands.h"
#include "InspectorSettings.h"
#include "EditorScene.h"
#include "EditorBuild.h"
#include "EditorTools.h"
#include "EditorPanels.h"
#include "EditorPlugin.h"
#include "EditorWidgets.h"
#include "GameplayTagWidgets.h"
#include "Shortcuts.h"
#include "Navigation/NavigationSystem.h"
#include <imgui.h>

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

using namespace Krampus;

namespace
{
	struct CommandsState
	{
		std::vector<EditorCommand>	commands;
	} state;

	// The Curve Editor and the Input Mapping Editor answer Undo, Copy, Save... themselves while they have the focus.
	bool SceneKeys()
	{
		return !CurveEditorFocused() && !InputMappingEditorFocused() && !ConsoleFocused();
	}

	void Add(const char* _category, const char* _id, std::function<void(EditorContext&)> _run, const char* _tooltip = "",
		std::function<bool(EditorContext&)> _canRun = { })
	{
		EditorCommand _command;
		_command.id = _id;
		_command.category = _category;
		_command.tooltip = _tooltip;
		_command.run = std::move(_run);
		_command.canRun = std::move(_canRun);
		state.commands.push_back(std::move(_command));
	}

	EditorCommand& Last() { return state.commands.back(); }

	void Tool(const char* _id, void (*_open)(), const char* _tooltip)
	{
		Add("Tools", _id, [_open](EditorContext&) { _open(); }, _tooltip);
	}
}

void Commands::Initialize()
{
	if (!state.commands.empty()) return;

	// ---- Scene
	Add("Scene", "New Scene", [](EditorContext& _c) { RequestOpenScene(_c, std::filesystem::path()); },
		"An empty scene (or a copy of the template of Settings > Editor). Asks first when the open one has unsaved changes.");
	Add("Scene", "Save Scene", [](EditorContext& _c)
		{
			if (_c.scenePath.empty()) _c.saveAsRequested = true;
			else SaveScene(_c, _c.scenePath);
		},
		"Writes the scene to its file (asks for a name the first time).",
		[](EditorContext& _c) { return !_c.playing && SceneKeys(); });
	Last().label = [](EditorContext& _c) { return std::string(_c.SceneDirty() ? "Save Scene *" : "Save Scene"); };
	Add("Scene", "Save Scene As", [](EditorContext& _c) { _c.saveAsRequested = true; },
		"Writes the scene to a new file of Content/Scenes.", [](EditorContext& _c) { return !_c.playing; });
	Last().label = [](EditorContext&) { return std::string("Save Scene As..."); };
	Add("Scene", "Exit", [](EditorContext& _c)
		{
			// Same path as the window's X: unsaved changes ask first (EditorMenu.cpp, "Quit the editor").
			if (_c.SceneDirty()) { _c.askQuit = true; _c.quitAsked = true; }
			else _c.engine->QuitGame();
		},
		"Closes the editor. Asks first when the scene has unsaved changes.");

	// ---- Edit
	Add("Edit", "Undo", [](EditorContext& _c) { _c.history.Undo(_c); }, "Takes back the last change of the scene.",
		[](EditorContext& _c) { return _c.history.CanUndo() && !_c.playing && SceneKeys() && !ContentBrowserFocused(); });
	Last().label = [](EditorContext& _c) { return _c.history.CanUndo() ? "Undo " + _c.history.UndoLabel() : std::string("Undo"); };
	Add("Edit", "Redo", [](EditorContext& _c) { _c.history.Redo(_c); }, "Does again the last change taken back.",
		[](EditorContext& _c) { return _c.history.CanRedo() && !_c.playing && SceneKeys() && !ContentBrowserFocused(); });
	Last().label = [](EditorContext& _c) { return _c.history.CanRedo() ? "Redo " + _c.history.RedoLabel() : std::string("Redo"); };
	Add("Edit", "Redo (second key)", [](EditorContext& _c) { _c.history.Redo(_c); }, "",
		[](EditorContext& _c) { return _c.history.CanRedo() && !_c.playing && SceneKeys() && !ContentBrowserFocused(); });
	Last().inPalette = false;
	Add("Edit", "History", [](EditorContext&) { OpenHistoryWindow(); },
		"Every change of the scene, oldest first: a click goes back (or forward) to just after one.");
	Last().label = [](EditorContext&) { return std::string("History..."); };
	Add("Edit", "Copy", [](EditorContext& _c) { CopySelection(_c); }, "Copies the selected actors, with their children and components.",
		[](EditorContext& _c) { return _c.selected && !_c.playing && SceneKeys(); });
	Add("Edit", "Paste", [](EditorContext& _c) { PasteActors(_c); }, "Adds the copied actors to the scene.",
		[](EditorContext& _c) { return !_c.playing && CanPaste() && SceneKeys(); });
	Add("Edit", "Duplicate", [](EditorContext& _c) { DuplicateSelection(_c); }, "Copies the selected actors next to them.",
		[](EditorContext& _c) { return _c.selected && !_c.playing && SceneKeys(); });
	Add("Edit", "Delete Selection", [](EditorContext& _c) { DeleteSelection(_c); }, "Deletes the selected actors or HUD widget.",
		[](EditorContext& _c) { return (_c.selected || _c.selectedWidget) && !_c.playing; });
	Last().globalShortcut = false;	// the Viewport and the Hierarchy check it where the mouse or the focus is

	// ---- Play
	Add("Game", "Play / Stop", [](EditorContext& _c) { if (_c.playing) Stop(_c); else Play(_c); },
		"Runs the scene; Stop brings it back as it was before Play.");
	Last().label = [](EditorContext& _c) { return std::string(_c.playing ? "Stop" : "Play"); };
	Add("Game", "Pause / Resume", [](EditorContext& _c) { TogglePause(_c); },
		"Freezes the game where it is (nothing moves, no timers), or runs it again.", [](EditorContext& _c) { return _c.playing; });
	Last().label = [](EditorContext& _c) { return std::string(_c.engine->IsGamePaused() ? "Resume" : "Pause"); };
	Add("Game", "Next Frame", [](EditorContext& _c) { StepFrame(_c); }, "Pauses the game and runs exactly one frame of it.",
		[](EditorContext& _c) { return _c.playing; });

	// ---- Build
	Add("Build", "Compile", [](EditorContext&) { StartCompile(); },
		"Builds the game (EditorModule). When it is done the editor reloads it by itself, with your scene.",
		[](EditorContext&) { return !IsCompiling(); });
	Last().label = [](EditorContext&)
		{
			if (IsCompiling()) return std::string(IsShipping() ? "Packaging..." : "Compiling...");
			const int _errors = FailedBuildErrors();
			if (_errors > 0) return "Compile (" + std::to_string(_errors) + (_errors == 1 ? " error)" : " errors)");
			return std::string(_errors == 0 ? "Compile (failed)" : "Compile");
		};
	Add("Help", "Bug Report", [](EditorContext&) { OpenBugReport(); },
		"A local Markdown report to attach to an issue: environment, scene, plugins, Console lines, last build, last crash. You choose what goes in; nothing is sent.");
	Last().keywords = "issue crash report logs diagnostics";
	Add("Build", "Error List", [](EditorContext&) { OpenBuildWindow(false); },
		"The errors and warnings of the last builds (Compile, Package): double click one to open its file at its line. Output: what the compiler wrote.");
	Last().keywords = "build output diagnostics compiler warnings";
	Add("Build", "Next Build Error", [](EditorContext&) { BuildErrorStep(1); },
		"Opens the file of the next error of the last build, at its line (and shows it in the Error List).", [](EditorContext&) { return BuildErrorCount() > 0; });
	Add("Build", "Previous Build Error", [](EditorContext&) { BuildErrorStep(-1); },
		"Opens the file of the previous error of the last build, at its line.", [](EditorContext&) { return BuildErrorCount() > 0; });
	Add("Build", "Open Solution", [](EditorContext&) { OpenSolution(); },
		"Opens the Visual Studio solution. Build EditorModule there (Ctrl+B): the editor reloads the game by itself.");
	Add("Build", "Package Game", [](EditorContext& _c) { StartShip(_c); },
		"Asks for a folder, then builds the engine and the game in Ship mode (no editor, optimized) and writes there a folder named after the game that runs on any Windows PC, nothing to install. Icon: Settings > Ship > icon.",
		[](EditorContext&) { return !IsCompiling(); });
	Last().label = [](EditorContext&) { return std::string("Package Game..."); };
	Add("Build", "Open Package Folder", [](EditorContext& _c)
		{
			ShellExecuteW(nullptr, L"open", std::filesystem::absolute(GetPackageDirectory(_c)).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		},
		"Opens the folder of the last packaged game in the Explorer.",
		[](EditorContext& _c) { std::error_code _error; return std::filesystem::exists(GetPackageDirectory(_c), _error); });

	// ---- Tools
	Add("Tools", "Command Palette", [](EditorContext&) { OpenCommandPalette(); },
		"A search box for every command, tool, actor to add or select.", [](EditorContext& _c) { return !_c.playing; });
	Last().inPalette = false;
	Tool("Animation Editor", &OpenAnimationEditor, "Edits the animation of the selected actor or widget (frames, timing, events).");
	Tool("Animation Graph", &OpenAnimationGraph, "The state machine of the selected AnimationComponentSM: states, transitions and their conditions.");
	Tool("Sprite Editor", &OpenSpriteEditor, "Transparent pixels, trim, pivot and collider of the selected actor's sprite.");
	Add("Tools", "Content Drawer", [](EditorContext&) { ToggleContentDrawer(); }, "Opens or hides the Content Drawer: the Content browser, sliding up from the bottom of the editor.");
	Add("Tools", "Shape Editor", [](EditorContext&) { OpenShapeEditor(); }, "The polygons of Content/Shapes, used by the \"polygon\" properties.");
	Add("Tools", "Curve Editor", [](EditorContext&) { OpenCurveEditor(); }, "Float curves of Content/Curves (like Unreal's UCurveFloat): read by scripts through a CurveFloat property.");
	Add("Tools", "Shader Editor", [](EditorContext&) { OpenShaderEditor(); }, "The sprite shaders of Content/Shaders, with a live preview.");
	Add("Tools", "Input Mapping Editor", [](EditorContext&) { OpenInputMappingEditor(); }, "The input actions (Jump, Move...) and contexts (which keys, buttons and sticks drive them) of Content/Input, with a live test.");
	Tool("Input Debugger", &OpenInputDebugger, "Live view of the input: devices, pads, players, active contexts, actions and their state, history.");
	Tool("Gameplay Tags", &OpenGameplayTagsWindow, "The hierarchical tags of Settings/GameplayTags.cfg.");
	Tool("Network", &OpenNetworkWindow, "Host or join a network game, players, messages.");
	Tool("Profiler", &OpenProfiler, "Time spent per frame in each part of the engine.");
	Tool("Plugins", &OpenPluginsWindow, "The plugins of Plugins/: turn them on or off, make a new one.");

	// ---- View
	Add("View", "Show Navigation", [](EditorContext&) { NavigationSystem::showNavigation = !NavigationSystem::showNavigation; },
		"Shows the navigation meshes, modifiers, links and agent paths in the Viewport.");
	Last().checked = [](EditorContext&) { return NavigationSystem::showNavigation; };
	Last().globalShortcut = false;	// the Viewport checks its key while the mouse is over it

	// ---- Inspector (its preferences: Settings > Editor > Inspector)
	Add("View", "Inspector: Show All Components", [](EditorContext& _c)
		{
			_c.inspectorSettings->showAllComponents = !_c.inspectorSettings->showAllComponents;
			if (_c.savePreferences) _c.savePreferences();
		},
		"The Inspector shows the actor and all its components one under the other (off: only the one picked in its list).",
		[](EditorContext& _c) { return _c.inspectorSettings != nullptr; });
	Last().checked = [](EditorContext& _c) { return _c.inspectorSettings && _c.inspectorSettings->showAllComponents; };
	Add("View", "Inspector Preferences", [](EditorContext& _c) { _c.OpenSettings(false, "Inspector"); },
		"What the Inspector shows: list of components, groups open or closed, tools, C++ names, status bar.");

	// Synonyms for the Command palette: the words someone may type instead of the name.
	const std::pair<const char*, const char*> _keywords[] =
	{
		{ "New Scene",				"create level map" },
		{ "Save Scene",				"write level map" },
		{ "Save Scene As",			"write copy rename level map" },
		{ "Undo",					"back revert cancel" },
		{ "Redo",					"again forward" },
		{ "History",				"undo list changes" },
		{ "Copy",					"clipboard" },
		{ "Paste",					"clipboard" },
		{ "Duplicate",				"copy clone" },
		{ "Delete Selection",		"remove erase destroy" },
		{ "Play / Stop",			"run start test launch simulate" },
		{ "Pause / Resume",			"freeze break" },
		{ "Next Frame",				"step advance" },
		{ "Compile",				"build hot reload rebuild" },
		{ "Open Solution",			"visual studio vs ide code sln" },
		{ "Package Game",			"ship export release build exe distribute" },
		{ "Open Package Folder",	"ship export explorer" },
		{ "Animation Editor",		"frames anim sprite sheet" },
		{ "Animation Graph",		"state machine anim transitions" },
		{ "Sprite Editor",			"texture image trim pivot collider" },
		{ "Shape Editor",			"polygon collision" },
		{ "Curve Editor",			"graph easing timeline" },
		{ "Shader Editor",			"material glsl effect" },
		{ "Input Mapping Editor",	"keys bindings controls gamepad keyboard" },
		{ "Input Debugger",			"keys gamepad controls" },
		{ "Gameplay Tags",			"labels categories" },
		{ "Network",				"multiplayer online steam host join" },
		{ "Profiler",				"performance fps timing slow" },
		{ "Plugins",				"modules extensions" },
		{ "Show Navigation",		"navmesh pathfinding ai" },
	};
	for (const char* _window : { "Animation Editor", "Animation Graph", "Sprite Editor", "Shape Editor", "Curve Editor", "Shader Editor",
		"Input Mapping Editor", "Input Debugger", "Gameplay Tags", "Network", "Profiler", "Plugins", "History" })
	{
		EditorCommand* _command = const_cast<EditorCommand*>(Find(_window));
		assert(_command && "Commands::Initialize: unknown window command");
		if (_command) _command->checked = [_window](EditorContext&) { return EditorUI::IsWindowOpen(_window); };
	}

	for (const auto& [_id, _words] : _keywords)
	{
		const auto _it = std::find_if(state.commands.begin(), state.commands.end(), [_id](const EditorCommand& _c) { return _c.id == _id; });
		assert(_it != state.commands.end() && "Commands::Initialize: keywords for an unknown command");
		if (_it != state.commands.end()) _it->keywords = _words;
	}
}

const std::vector<EditorCommand>& Commands::All()
{
	return state.commands;
}

const EditorCommand* Commands::Find(const std::string& _id)
{
	for (const EditorCommand& _command : state.commands)
		if (_command.id == _id) return &_command;
	return nullptr;
}

bool Commands::CanRun(const std::string& _id, EditorContext& _context)
{
	const EditorCommand* _command = Find(_id);
	return _command && (!_command->canRun || _command->canRun(_context));
}

bool Commands::Run(const std::string& _id, EditorContext& _context)
{
	if (!CanRun(_id, _context)) return false;
	Find(_id)->run(_context);
	return true;
}

bool Commands::MenuItem(const std::string& _id, EditorContext& _context)
{
	const EditorCommand* _command = Find(_id);
	assert(_command && "Commands::MenuItem: unknown command");
	if (!_command) return false;

	const std::string _label = _command->label ? _command->label(_context) : _command->id;
	const bool _checked = _command->checked && _command->checked(_context);
	const bool _enabled = !_command->canRun || _command->canRun(_context);
	const bool _clicked = ImGui::MenuItem(_label.c_str(), Shortcuts::Text(_id).c_str(), _checked, _enabled);
	EditorUI::Tooltip(_command->tooltip.c_str());
	if (_clicked) _command->run(_context);
	return _clicked;
}

bool Commands::Button(const std::string& _id, EditorContext& _context, const char* _label, const ImVec2& _size)
{
	const EditorCommand* _command = Find(_id);
	assert(_command && "Commands::Button: unknown command");
	if (!_command) return false;

	const std::string _text = _label ? std::string(_label) : (_command->label ? _command->label(_context) : _command->id);
	const bool _enabled = !_command->canRun || _command->canRun(_context);
	ImGui::BeginDisabled(!_enabled);
	const bool _clicked = ImGui::Button((_text + "##" + _id).c_str(), _size);
	ImGui::EndDisabled();
	const std::string _key = Shortcuts::Text(_id);
	EditorUI::Tooltip((_key.empty() ? _command->tooltip : _command->tooltip + " (" + _key + ")").c_str());
	if (_clicked) _command->run(_context);
	return _clicked;
}

void Commands::HandleShortcuts(EditorContext& _context)
{
	for (const EditorCommand& _command : state.commands)
		if (_command.globalShortcut && Shortcuts::Pressed(_command.id) && (!_command.canRun || _command.canRun(_context)))
			_command.run(_context);
}
