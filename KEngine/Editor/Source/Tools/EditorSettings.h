#pragma once
#include "EditorContext.h"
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
		KPROPERTY(Bool, showNavigation) = false;					// navigation meshes, modifiers, links and agent paths (key P)
		KPROPERTY_RANGE(Int, consoleMaxLines, 100, 20000) = 2000;	// lines kept by the Console
		KPROPERTY(Bool, autoScrollConsole) = true;
		KPROPERTY_AS(String, newSceneTemplate, Scene) = "";			// scene copied by File > New Scene (empty: an empty scene)

		// Console filters (the check boxes at the top of the Console), kept from one session to the next.
		KPROPERTY(Bool, consoleShowVerbose) = true;		// Verbose and VeryVerbose
		KPROPERTY(Bool, consoleShowLog) = true;
		KPROPERTY(Bool, consoleShowMessages) = true;	// Display
		KPROPERTY(Bool, consoleShowWarnings) = true;
		KPROPERTY(Bool, consoleShowErrors) = true;		// Error and Fatal
		KPROPERTY(Bool, consoleShowSource) = false;		// the "(File : ... | Func : ... | Line : ...)" end of each line

		KTOOLTIP(uiScale, "Size of the whole interface (text, buttons, panels). Applied when the slider is let go.");
		KTOOLTIP(showGizmo, "Shows the move / rotate / scale handles on the selected object in the Viewport.");
		KTOOLTIP(gizmoSize, "Length of the gizmo arrows, in screen pixels.");
		KTOOLTIP(showBillboards, "Shows the icons of the BillboardComponents (lights, sounds, logic...) in the Viewport. Never shown in the game.");
		KTOOLTIP(showNavigation, "Shows the navigation meshes, modifiers, links and agent paths in the Viewport (key P).");
		KTOOLTIP(consoleMaxLines, "Lines kept by the Console: the oldest ones are dropped (the log file keeps everything).");
		KTOOLTIP(autoScrollConsole, "The Console follows the newest line.");
		KTOOLTIP(newSceneTemplate, "Scene of Content/Scenes that File > New Scene starts from. It is a copy: saving asks for a new name and the template is never changed. None = an empty scene with a camera.");
		KTOOLTIP(consoleShowVerbose, "Console filter: Verbose and VeryVerbose lines (repeated details).");
		KTOOLTIP(consoleShowLog, "Console filter: Log lines (useful context, grey).");
		KTOOLTIP(consoleShowMessages, "Console filter: Display messages (milestones).");
		KTOOLTIP(consoleShowWarnings, "Console filter: warnings.");
		KTOOLTIP(consoleShowErrors, "Console filter: errors and fatal errors.");
		KTOOLTIP(consoleShowSource, "Console: shows where each line was written in the code (File, Func, Line).");

		void ResetToDefaults() override
		{
			uiScale = 1.0f;
			showGizmo = true;
			gizmoSize = 70.f;
			showBillboards = true;
			showNavigation = false;
			consoleMaxLines = 2000;
			autoScrollConsole = true;
			newSceneTemplate.clear();
			consoleShowVerbose = true;
			consoleShowLog = true;
			consoleShowMessages = true;
			consoleShowWarnings = true;
			consoleShowErrors = true;
			consoleShowSource = false;
		}

		static std::filesystem::path GetPath()
		{
			return EDITOR_DATA_DIRECTORY / "EditorSettings.cfg";
		}
	};
}
