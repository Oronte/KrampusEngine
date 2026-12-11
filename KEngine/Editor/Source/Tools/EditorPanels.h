#pragma once
#include "EditorContext.h"
#include <functional>

// The menu, the status bar and the docked panels, drawn every frame (EditorLayer).
namespace Krampus
{
	// Panels and menu, drawn every frame between ImGui::NewFrame and Render.
	/// <summary>The menu bar. _viewMenu and _actorMenu draw the content of View and Actor (EditorLayer: they need the Viewport).</summary>
	void DrawMainMenuBar(EditorContext& _context, const std::function<void()>& _viewMenu, const std::function<void()>& _actorMenu);
	/// <summary>The bar at the bottom of the window: scene and its unsaved changes, mode, selection, build, frame rate.</summary>
	void DrawStatusBar(EditorContext& _context);
	void DrawHierarchyPanel(EditorContext& _context);
	/// <summary>The Console (EditorConsole.cpp): the Logger's lines, filters, details. Takes the new lines even while closed.</summary>
	void DrawConsolePanel(EditorContext& _context, class EditorSettings& _editorSettings, class ConsoleSettings& _settings);
	/// <summary>Empties the Console (not the log file).</summary>
	void ClearConsole();
	/// <summary>
	/// Brings the Console to the front with this search ("level:error", "actor:42", "asset:\"Textures/A.png\"", "frame:1200"; "" for none) and
	/// channel (LogChannel: 0 All, 1 Engine, 2 Gameplay, 3 Editor, 4 Build, 5 Network, 6 Plugins). What other panels use to show their logs.
	/// </summary>
	void ShowConsole(const std::string& _search, int _channel = 0);
	/// <summary>The Bug Report window: a local Markdown report (environment, scene, plugins, Console lines, last build, last crash).</summary>
	void OpenBugReport();
	/// <summary>For the status bar: the warnings and errors in the Console now (since its last Clear, without the oldest lines it dropped
	/// past Max Lines), and whether errors came since the Console last had the focus.</summary>
	struct ConsoleIndicator { uint64_t warnings = 0, errors = 0; bool unseenErrors = false; float glow = 0.f; /* 1 -> 0 after an error (animations) */ };
	ConsoleIndicator GetConsoleIndicator();
	/// <summary>The Console's commands: the engine's, the editor's (one per EditorCommand, plugins' included), scene.open... Call after the plugins started.</summary>
	void RegisterConsoleCommands(EditorContext& _context);
	void UnregisterConsoleCommands();
	void DrawInspectorPanel(EditorContext& _context);
	void DrawContentPanel(EditorContext& _context);
	void StopContentBrowser();

	/// <returns>True while a Content browser has the focus: the Undo key then undoes the file changes, not the scene's.</returns>
	bool ContentBrowserFocused();
	void ToggleContentDrawer();		// ContentDrawer.cpp: the shortcut, the command and the status bar button
	void DrawContentDrawerButton();	// in the status bar	// OnDetach: ends the Content watcher thread (before the module unloads) and saves the index snapshot
	/// <summary>The content of the Assets menu: the Content browser's actions on its folder and selected file (ContentMenu.cpp).</summary>
	void DrawAssetsMenu(EditorContext& _context);

	/// <summary>
	/// Draws the properties of an object (the Inspector widgets). Returns true if one was edited this frame.
	/// </summary>
	bool DrawObjectProperties(IGameObject& _object);

	/// <summary>The Inspector's properties (and Material section) of an object that is not in the scene (an asset window): no scene undo.</summary>
	void DrawAssetObject(EditorContext& _context, IGameObject& _object, bool _materialOnly = false);
}
