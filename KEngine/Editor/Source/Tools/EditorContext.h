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
		// The pipette of a reference of the Inspector: while actorPickKey is set, a click in the Viewport gives the actor under the
		// mouse (actorPicked, Reflection::EncodeReference) instead of selecting it. The Inspector reads it and clears both.
		std::string					actorPickKey;
		std::string					actorPickLabel;	// what is picked, for the banner ("Target (ActorRef)")
		std::string					actorPicked;
		bool						playing		= false;	// the level runs (Play) or is frozen (edit mode)
		bool						hasSnapshot	= false;
		bool						stepFrame	= false;	// Next Frame: the game runs one frame, then pauses again	// the scene was saved at Play and is restored at Stop
		// The two settings windows (SettingsWindow.cpp): Project Settings (the game) and Editor Preferences (this editor only).
		struct SettingsView
		{
			bool					open			= false;
			std::string				page;						// title of the page shown (SettingsPages.h); empty: the first
		};
		SettingsView				projectSettings;
		SettingsView				editorPreferences;
		/// <summary>Opens Project Settings (_project) or Editor Preferences, on the page titled _page when it is given.</summary>
		void OpenSettings(const bool& _project, const std::string& _page = "")
		{
			SettingsView& _view = _project ? projectSettings : editorPreferences;
			_view.open = true;
			if (!_page.empty()) _view.page = _page;
		}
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
		bool						saveAsRequested	= false;	// the Save Scene As popup opens (Save Scene As command, or Save Scene of a scene never saved)

		// The editor's own camera, used to look at the scene when it is not playing (right mouse to move, wheel to zoom).
		// It is not an actor of the scene: it is never saved and the game does not see it.
		bool						cameraReady	= false;	// false until it has been put at the center of the window once
		FVector2					cameraCenter;			// world position seen at the middle of the Viewport
		float						cameraZoom	= 1.f;		// 2 = twice as close
		bool						resetLayoutRequested = false;	// Window > Reset Layout: the panels go back to the first-run layout
		bool						focusRequested	= false;	// the Viewport frames the selection next frame (double click in the Hierarchy)
		class OutlinerSettings*		outlinerSettings	= nullptr;	// columns of the World Outliner (EditorLayer::outlinerSettings)
		class InspectorSettings*	inspectorSettings	= nullptr;	// preferences of the Inspector (EditorLayer::inspectorSettings)
		std::function<void()>		savePreferences;			// writes the editor's preference files (after a change made outside the Settings window)
		std::unordered_set<std::uint64_t>*	isolated	= nullptr;	// the ids of the Viewport's Isolation mode (EditorLayer::viewport.isolated): the Outliner isolates through it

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
	inline const std::filesystem::path		AUTOSAVE_PATH		= EDITOR_SAVED_DIRECTORY / "_autosave.ka7";		// unsaved changes, every few minutes (deleted at a normal exit)
	inline const std::filesystem::path		AUTOSAVE_INFO		= EDITOR_SAVED_DIRECTORY / "_autosave.txt";		// path of that scene and time of the save
	inline const std::filesystem::path		RECENT_SCENES_FILE	= EDITOR_DATA_DIRECTORY / "RecentScenes.txt";		// File > Recent Scenes, newest first
	inline const std::filesystem::path		CONTENT_FAVORITES_FILE	= EDITOR_DATA_DIRECTORY / "ContentFavorites.txt";	// folders pinned at the top of the Content panel

	/// <returns>True for a path that has an _internal folder in it (engine and editor files, hidden from the Content panel).</returns>
	inline bool IsInternalPath(const std::filesystem::path& _path)
	{
		for (const std::filesystem::path& _part : _path)
			if (_part == "_internal") return true;
		return false;
	}
}
