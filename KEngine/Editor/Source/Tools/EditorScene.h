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

	// Hot reload (Session.cpp): the scene being edited survives a rebuild of the game.
	bool IsHotReloading();
	void SaveSession(EditorContext& _context);
	void RestoreSession(EditorContext& _context);

	/// <summary>
	/// Deletes the selected actor or HUD widget (the default camera cannot be deleted). Undoable.
	/// </summary>
	void DeleteSelection(EditorContext& _context);

	// Copy / Paste / Duplicate of the selected actors, with their children, components and references (HierarchyPanel.cpp).
	void CopySelection(EditorContext& _context);
	void PasteActors(EditorContext& _context);
	void DuplicateSelection(EditorContext& _context);
	bool CanPaste();
}
