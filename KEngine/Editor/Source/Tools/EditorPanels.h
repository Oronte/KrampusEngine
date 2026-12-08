#pragma once
#include "EditorContext.h"

// The menu, the status bar and the docked panels, drawn every frame (EditorLayer).
namespace Krampus
{
	// Panels and menu, drawn every frame between ImGui::NewFrame and Render.
	void DrawMainMenuBar(EditorContext& _context);
	/// <summary>The bar at the bottom of the window: scene and its unsaved changes, mode, selection, build, frame rate.</summary>
	void DrawStatusBar(EditorContext& _context);
	void DrawHierarchyPanel(EditorContext& _context);
	void DrawInspectorPanel(EditorContext& _context);
	void DrawContentPanel(EditorContext& _context);

	/// <summary>
	/// Draws the properties of an object (the Inspector widgets). Returns true if one was edited this frame.
	/// </summary>
	bool DrawObjectProperties(IGameObject& _object);

	/// <summary>The Inspector's properties (and Material section) of an object that is not in the scene (an asset window): no scene undo.</summary>
	void DrawAssetObject(EditorContext& _context, IGameObject& _object, bool _materialOnly = false);
}
