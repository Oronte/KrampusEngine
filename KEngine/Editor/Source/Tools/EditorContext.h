#pragma once
#include "Core/Engine.h"
#include "EditHistory.h"

namespace Krampus
{

	class Actor;
	class Level;
	class Widget;
	class EditorSettings;

	/// <summary>
	/// State shared by the editor panels (Hierarchy, Inspector, Content...) and its menu.
	/// </summary>
	struct EditorContext
	{
		Engine*						engine		= nullptr;
		const EditorSettings*		settings	= nullptr;	// preferences of the editor (EditorLayer::editorSettings)
		Actor*						selected	= nullptr;
		Widget*						selectedWidget	= nullptr;	// a HUD widget is selected instead of an actor
		bool						playing		= false;	// the level runs (Play) or is frozen (edit mode)
		bool						hasSnapshot	= false;	// the scene was saved at Play and is restored at Stop
		bool						settingsOpen	= false;	// the Settings window is shown
		int							settingsPage	= 0;		// section shown in it
		std::filesystem::path		scenePath;	// scene being edited, empty until it is saved once
		EditHistory					history;	// Undo / Redo

		// Unsaved changes: every recorded edit (and undo / redo) counts; saving remembers the count.
		int							sceneChanges	= 0;
		int							savedChanges	= 0;
		bool SceneDirty() const { return sceneChanges != savedChanges; }

		// A scene to open, or the editor to close, once the user answered about the unsaved changes (EditorMenu.cpp).
		std::filesystem::path		pendingScene;
		bool						askUnsaved		= false;	// show the question for pendingScene
		bool						askQuit			= false;	// show the question before closing
		bool						quitAsked		= false;	// the question is on screen: closing the window again quits for good

		// The editor's own camera, used to look at the scene when it is not playing (right mouse to move, wheel to zoom).
		// It is not an actor of the scene: it is never saved and the game does not see it.
		bool						cameraReady	= false;	// false until it has been put at the center of the window once
		FVector2					cameraCenter;			// world position seen at the middle of the Viewport
		float						cameraZoom	= 1.f;		// 2 = twice as close

		/// <returns>The level shown in the Viewport.</returns>
		Level* GetLevel() const;

		/// <returns>The view of the editor's camera for a window of this size.</returns>
		sf::View GetCameraView(const sf::Vector2f& _windowSize) const;

		// Multi-selection: every selected actor. `selected` is the one the Inspector and the gizmo show (the last clicked); code that
		// sets `selected` directly selects only it (SyncSelection, every frame).
		std::vector<Actor*>			selection;

		/// <summary>Only this actor (nullptr: nothing).</summary>
		void Select(Actor* _actor);
		/// <summary>Ctrl+click: in the selection or out of it.</summary>
		void ToggleSelected(Actor* _actor);
		/// <summary>Adds it, and makes it the one the Inspector shows.</summary>
		void AddToSelection(Actor* _actor);
		bool IsSelected(const Actor* _actor) const;
		/// <summary>The selected actors without those inside another selected one (they move with it), in the level's order.</summary>
		std::vector<Actor*> SelectedRoots() const;
		/// <summary>Every frame: follows `selected` when code set it, and forgets destroyed actors.</summary>
		void SyncSelection();
	};

	inline const std::filesystem::path		CONTENT_DIRECTORY	= "Content";
	inline const std::filesystem::path		SCENES_DIRECTORY	= "Content/Scenes";
	inline const std::filesystem::path		SCRIPTS_DIRECTORY	= "Content/Scripts";
	// The editor's preferences (EditorSettings.cfg, Theme.cfg, Shortcuts.cfg, imgui.ini) are in Settings/Editor. What it makes as it
	// works (undo steps, Play snapshot, reload backup, session, clipboard) is in Saved/Editor, which can be deleted. Files of older
	// versions (Content/Editor, Content/_internal/Editor, the temporary files and logs once in Settings/) are moved at start
	// (MoveOldEditorFiles).
	inline const std::filesystem::path		EDITOR_DATA_DIRECTORY	= "Settings/Editor";
	inline const std::filesystem::path		EDITOR_SAVED_DIRECTORY	= "Saved/Editor";
	inline const std::filesystem::path		OLD_EDITOR_DATA_DIRECTORIES[]	= { "Content/_internal/Editor", "Content/Editor" };
	inline const std::filesystem::path		PLAY_SNAPSHOT_PATH	= EDITOR_SAVED_DIRECTORY / "_play_snapshot.ka7";	// scene saved at Play, restored at Stop
	inline const std::filesystem::path		RELOAD_BACKUP_PATH	= EDITOR_SAVED_DIRECTORY / "_reload_backup.ka7";	// scene being edited, saved before the game is reloaded
	inline const std::filesystem::path		SESSION_FILE		= EDITOR_SAVED_DIRECTORY / "session.txt";			// path of that scene

	/// <returns>True for a path that has an _internal folder in it (engine and editor files, hidden from the Content panel).</returns>
	inline bool IsInternalPath(const std::filesystem::path& _path)
	{
		for (const std::filesystem::path& _part : _path)
			if (_part == "_internal") return true;
		return false;
	}

	/// <summary>Moves the editor files and logs of older versions where they go now (Settings/Editor, Saved/). Called once when the editor starts.</summary>
	void MoveOldEditorFiles();

	// Scene commands (EditorMenu.cpp)
	void NewScene(EditorContext& _context);
	void OpenScene(EditorContext& _context, const std::filesystem::path& _path);
	bool SaveScene(EditorContext& _context, const std::filesystem::path& _path);
	/// <summary>Opens a scene (empty path: a new one), after asking what to do with the unsaved changes of the current one.</summary>
	void RequestOpenScene(EditorContext& _context, const std::filesystem::path& _path);

	// Play mode (PlayMode.cpp): Play runs the level, Stop freezes it and brings back the scene as it was before Play.
	void Play(EditorContext& _context);
	void Stop(EditorContext& _context);

	// Compile button (Compile.cpp): builds EditorModule in the background, messages go to the Console.
	void StartCompile();

	/// <summary>
	/// Asks where to write the game (a folder picker, Settings > Ship > packageFolder), then builds the engine and the game in Ship
	/// mode and gathers the game to give away (launcher, Binaries, Content) in GetPackageDirectory(). Same background build as Compile.
	/// </summary>
	void StartShip(EditorContext& _context);
	bool IsShipping();	// the build in progress is a package
	/// <returns>Where the package goes: <packageFolder, or Binaries/windows-x64/Ship/Package>/<gameName> (KEngine/CMake/Package.cmake does the same).</returns>
	std::filesystem::path GetPackageDirectory(const EditorContext& _context);
	bool IsCompiling();
	void PumpCompile();	// every frame

	// Hot reload (Session.cpp): the scene being edited survives a rebuild of the game.
	bool IsHotReloading();
	void SaveSession(EditorContext& _context);
	void RestoreSession(EditorContext& _context);

	// Visual Studio (VisualStudio.cpp): the solution is how the game is compiled; the editor then reloads it by itself.

	/// <summary>
	/// Opens the solution in Visual Studio (generated, or updated with the newest scripts, by CMake first) and, if given, a source file of it.
	/// </summary>
	void OpenSolution(const std::filesystem::path& _file = { });

	/// <summary>
	/// Adds to the solution the scripts created since it was generated, and with _force drops the deleted ones (does not wait; does nothing if there is no solution yet).
	/// </summary>
	void RefreshSolution(const bool& _force = false);

	/// <summary>
	/// Runs CMake (and waits) if scripts were added or removed since the solution was generated, so that the next build sees them.
	/// </summary>
	void PrepareSolutionForBuild();

	/// <summary>
	/// Draws the properties of an object (the Inspector widgets). Returns true if one was edited this frame.
	/// </summary>
	bool DrawObjectProperties(IGameObject& _object);

	/// <summary>
	/// Deletes the selected actor or HUD widget (the default camera cannot be deleted). Undoable.
	/// </summary>
	void DeleteSelection(EditorContext& _context);

	// Copy / Paste / Duplicate of the selected actors, with their children, components and references (HierarchyPanel.cpp).
	inline const std::filesystem::path		CLIPBOARD_PATH		= EDITOR_SAVED_DIRECTORY / "_clipboard.ka7";		// kept between sessions
	inline const std::filesystem::path		DUPLICATE_PATH		= EDITOR_SAVED_DIRECTORY / "_duplicate.ka7";		// Duplicate leaves the clipboard alone
	void CopySelection(EditorContext& _context);
	void PasteActors(EditorContext& _context);
	void DuplicateSelection(EditorContext& _context);
	bool CanPaste();

	// Panels and menu, drawn every frame between ImGui::NewFrame and Render.
	void DrawMainMenuBar(EditorContext& _context);
	/// <summary>The bar at the bottom of the window: scene and its unsaved changes, mode, selection, build, frame rate.</summary>
	void DrawStatusBar(EditorContext& _context);
	void DrawHierarchyPanel(EditorContext& _context);
	void DrawInspectorPanel(EditorContext& _context);
	void DrawContentPanel(EditorContext& _context);

	/// <summary>Opens the Animation Editor window (it edits the animation component of the selected actor or widget).</summary>
	void OpenAnimationEditor();
	void DrawAnimationEditor(EditorContext& _context);

	/// <summary>Opens the Shader Editor, on the shader _name (Content/Shaders, without extension) when it is given.</summary>
	void OpenShaderEditor(const std::string& _name = "");
	void DrawShaderEditor(EditorContext& _context);
	/// <summary>Saves the shader being edited if it has changes (before a hot reload).</summary>
	void SaveShaderEditorChanges();
	/// <summary>The widget of one shader parameter (Shader Editor, Inspector). Returns true when the value changed.</summary>
	bool DrawShaderParam(const struct ShaderParam& _param, std::string& _value);

	/// <summary>Opens the Animation Graph (the state machine of the selected AnimationComponentSM: transitions and their conditions).</summary>
	void OpenAnimationGraph();
	void DrawAnimationGraph(EditorContext& _context);

	/// <summary>Opens the Network window (host, join, players, messages).</summary>
	/// <summary>The search box of every command (Ctrl+K): scene, Play, Compile, tools, add or select an actor.</summary>
	void OpenCommandPalette();
	void DrawCommandPalette(EditorContext& _context);

	void OpenNetworkWindow();
	void OpenProfiler();
	void DrawProfiler(EditorContext& _context);
	void DrawNetworkWindow(EditorContext& _context);

	/// <summary>Opens the Shape Editor (the polygons of Content/Shapes), on _shape when it is given.</summary>
	void OpenShapeEditor(const std::string& _shape = "");
	void DrawShapeEditor(EditorContext& _context);
	/// <summary>Saves the shape being edited if it has changes (before a hot reload, which would lose them).</summary>
	void SaveShapeEditorChanges();

	/// <summary>Opens the Curve Editor (the float curves of Content/Curves), on _curve when it is given.</summary>
	void OpenCurveEditor(const std::string& _curve = "");
	void DrawCurveEditor(EditorContext& _context);
	/// <summary>Saves the curve being edited if it has changes (before a hot reload, which would lose them).</summary>
	void SaveCurveEditorChanges();
	/// <summary>True while the Curve Editor has the focus: Undo, Copy, Paste and Save act on the curve, not on the scene.</summary>
	bool CurveEditorFocused();
}
