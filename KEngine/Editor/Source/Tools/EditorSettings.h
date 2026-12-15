#pragma once
#include "EditorContext.h"
#include "ViewportSettings.h"	// KVIEWPORT_ENUM
#include "Reflection/Reflection.h"

namespace Krampus
{

	/// <summary>
	/// Preferences of the editor itself (not of the game). Stored in Settings/Editor/EditorSettings.cfg and edited in the Settings window,
	/// the same way as the engine settings.
	/// </summary>
	class EditorSettings : public SettingsSection
	{
		KCLASS(EditorSettings, IGameObject)

	public:
		const char* Title() const override { return "Editor"; }
		const char* Description() const override { return "Look and behavior of the editor: interface size, Console, move arrows."; }

		KPROPERTY_RANGE(Float, uiScale, 0.7f, 2.0f) = 1.0f;			// size of the interface
		KPROPERTY(Bool, showGizmo) = true;							// move arrows on the selection
		KPROPERTY_RANGE(Float, gizmoSize, 40.f, 140.f) = 70.f;		// length of the arrows in pixels
		KPROPERTY(Bool, showBillboards) = true;						// icons of the BillboardComponents in the Viewport
		KPROPERTY(Bool, throwCamera) = true;						// the view slides on when the drag is let go while moving
		KPROPERTY(Bool, smoothCamera) = true;						// the editor camera glides to where it goes
		KPROPERTY(Bool, showGrid) = true;							// lines of the grid in the Viewport
		KPROPERTY(Bool, snapToGrid) = false;						// the gizmo snaps (Shift does the opposite)
		KPROPERTY_RANGE(Int, gridSize, 1, 512) = 32;				// world units between two lines, and the arrow keys step
		KPROPERTY(Bool, showNavigation) = false;					// navigation meshes, modifiers, links and agent paths (key P)
		KPROPERTY_RANGE(Int, consoleMaxLines, 100, 1000000) = 50000;	// lines kept by the Console
		KPROPERTY(Bool, autoScrollConsole) = true;
		KPROPERTY_AS(String, newSceneTemplate, Scene) = "";			// scene copied by File > New Scene (empty: an empty scene)
		KPROPERTY_RANGE(Int, autoSaveMinutes, 0, 60) = 5;			// 0: no autosave
		KPROPERTY(Bool, reopenLastScene) = true;					// the editor starts on the last scene opened
		KPROPERTY(Bool, uiAnimations) = true;						// short transitions of the interface (tooltips, palette, notifications...)
		KPROPERTY_RANGE(Float, uiAnimationSpeed, 0.25f, 4.f) = 1.f;	// 2: twice as fast
		KPROPERTY(Bool, reducedMotion) = false;						// no sliding or moving, fades kept

		// Console filters (the check boxes at the top of the Console), kept from one session to the next.
		KPROPERTY(Bool, consoleShowVerbose) = true;		// Verbose and VeryVerbose
		KPROPERTY(Bool, consoleShowLog) = true;
		KPROPERTY(Bool, consoleShowMessages) = true;	// Display
		KPROPERTY(Bool, consoleShowWarnings) = true;
		KPROPERTY(Bool, consoleShowErrors) = true;		// Error and Fatal
		KPROPERTY(Bool, consoleShowSource) = false;		// the "(File : ... | Func : ... | Line : ...)" end of each line

		// The local MCP bridge (McpBridge): an AI agent such as Claude Code drives the editor through KEngine/MCP.
		KPROPERTY(Bool, mcpEnabled) = true;
		KVIEWPORT_ENUM(mcpPermissionMode, "ReadOnly", "SafeEditing", "Developer") = 2;	// what the agent may do (McpInternal.h PERMISSION_MODES)

		KTOOLTIP(uiScale, "Size of the whole interface (text, buttons, panels). Applied when the slider is let go.");
		KMETA(uiScale, .Applied(::Krampus::SettingApply::OnRelease).Keywords("dpi zoom size font"));
		KTOOLTIP(uiAnimations, "Short transitions of the interface: tooltips, Command palette and notifications fade in. Off: everything appears at once. Actions never wait for an animation.");
		KTOOLTIP(uiAnimationSpeed, "Speed of the interface transitions: 2 is twice as fast, 0.5 twice as slow.");
		KTOOLTIP(reducedMotion, "Nothing of the interface slides or moves (the notifications appear in place). Fades and color changes are kept.");
		KMETA(uiAnimations, .Category("Animations").Keywords("motion transition gamefeel"));
		KMETA(uiAnimationSpeed, .Category("Animations").Keywords("motion transition duration"));
		KMETA(reducedMotion, .Category("Animations").Keywords("motion accessibility slide"));
		KTOOLTIP(showGizmo, "Shows the move / rotate / scale handles on the selected object in the Viewport.");
		KTOOLTIP(gizmoSize, "Length of the gizmo arrows, in screen pixels.");
		KTOOLTIP(showBillboards, "Shows the icons of the BillboardComponents (lights, sounds, logic...) in the Viewport. Never shown in the game.");
		KTOOLTIP(throwCamera, "Let go of the right (or middle) mouse button while moving: the view slides on and slows down, like a thrown object.");
		KTOOLTIP(smoothCamera, "The editor camera glides when it zooms, focuses or goes to a bookmark, instead of jumping.");
		KTOOLTIP(showGrid, "Shows the grid in the Viewport. Its lines get wider apart when you zoom out.");
		KTOOLTIP(snapToGrid, "The gizmo snaps: position on the grid, rotation by 15 degrees, scale by 0.1. Hold Shift to do the opposite. Key G.");
		KTOOLTIP(gridSize, "World units between two lines of the grid. Also the step of the arrow keys (Shift: 10 steps).");
		KTOOLTIP(showNavigation, "Shows the navigation meshes, modifiers, links and agent paths in the Viewport (key P).");
		KTOOLTIP(consoleMaxLines, "Lines kept by the Console: the oldest ones are dropped (the log file keeps everything).");
		KTOOLTIP(autoScrollConsole, "The Console follows the newest line.");
		KTOOLTIP(newSceneTemplate, "Scene of Content/Scenes that File > New Scene starts from. It is a copy: saving asks for a new name and the template is never changed. None = an empty scene with a camera.");
		KTOOLTIP(autoSaveMinutes, "Every this many minutes, unsaved changes are copied to Saved/Editor. After a crash the editor offers to get them back. 0: never.");
		KTOOLTIP(reopenLastScene, "The editor starts on the last scene you opened instead of the start scene of the game.");
		KTOOLTIP(consoleShowVerbose, "Console filter: Verbose and VeryVerbose lines (repeated details).");
		KTOOLTIP(consoleShowLog, "Console filter: Log lines (useful context, grey).");
		KTOOLTIP(consoleShowMessages, "Console filter: Display messages (milestones).");
		KTOOLTIP(consoleShowWarnings, "Console filter: warnings.");
		KTOOLTIP(consoleShowErrors, "Console filter: errors and fatal errors.");
		KTOOLTIP(consoleShowSource, "Console: shows where each line was written in the code (File, Func, Line).");
		KTOOLTIP(mcpEnabled, "Lets a local AI agent (Claude Code, through KEngine/MCP) look at and edit the open scene. Only programs of your Windows account on this computer can connect. Off: the bridge is closed at once.");
		KTOOLTIP(mcpPermissionMode, "What the AI agent may do. ReadOnly: look only (scene, classes, logs, Viewport picture). SafeEditing: also change the scene; every change is one Undo step named 'MCP'. Developer: also Play and Stop. Applies to the next request.");
		KMETA(mcpEnabled, .Category("MCP").Keywords("ai agent claude bridge pipe"));
		KMETA(mcpPermissionMode, .Category("MCP").Keywords("ai agent claude permissions read only"));


		static std::filesystem::path GetPath()
		{
			return EDITOR_DATA_DIRECTORY / "EditorSettings.cfg";
		}
	};
}
