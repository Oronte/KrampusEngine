#pragma once
#include "EditorContext.h"

// Scene commands, Play mode, hot reload session and the selection commands (EditorMenu, PlayMode, Session, HierarchyPanel).
namespace Krampus
{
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
	/// <summary>Pauses the game in Play, or resumes it.</summary>
	void TogglePause(EditorContext& _context);
	/// <summary>In Play: pauses the game if needed, then runs exactly one frame of it.</summary>
	void StepFrame(EditorContext& _context);

	// Hot reload (Session.cpp): the scene being edited survives a rebuild of the game.
	bool IsHotReloading();
	void SaveSession(EditorContext& _context);
	void RestoreSession(EditorContext& _context);

	// Scene safety (SceneSafety.cpp): autosave and its recovery after a crash, recent scenes, the window title.
	/// <summary>Every frame, after DrawMainMenuBar: autosave, recent scenes, title, and at start the recovery question or the last scene.</summary>
	void UpdateSceneSafety(EditorContext& _context, void* _nativeWindow, const int& _autoSaveMinutes, const bool& _reopenLastScene);
	/// <summary>Normal exit of the editor (not a hot reload): the autosave is no longer needed.</summary>
	void DeleteAutoSave();
	/// <summary>Scenes opened lately, newest first (only those that still exist).</summary>
	std::vector<std::filesystem::path> RecentScenes();
	void ClearRecentScenes();

	/// <summary>A short message in the bottom right corner of the editor, gone after a few seconds (Scene saved, Compile OK...).</summary>
	void Notify(const std::string& _text, const bool& _error = false);
	void DrawNotifications();

	/// <summary>
	/// Deletes the selected actor or HUD widget (the default camera cannot be deleted). Undoable.
	/// </summary>
	void DeleteSelection(EditorContext& _context);

	// Copy / Paste / Duplicate of the selected actors, with their children, components and references (HierarchyPanel.cpp).
	void CopySelection(EditorContext& _context);
	void PasteActors(EditorContext& _context);
	/// <returns>The copies (selected), in the order of SelectedRoots. In place: on the originals, else a bit to the side.</returns>
	std::vector<Actor*> DuplicateSelection(EditorContext& _context, const bool& _inPlace = false);
	bool CanPaste();
}
