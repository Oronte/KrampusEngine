#pragma once
#include "Core/Layer.h"
#include "Utilities/Debug/Logger.h"
#include "EditorContext.h"
#include "EditorSettings.h"
#include "ViewportSettings.h"
#include "OutlinerSettings.h"
#include "InspectorSettings.h"
#include "ConsoleSettings.h"
#include "ViewportInternal.h"
#include "McpBridge.h"
#include <imgui.h>

namespace Krampus
{

	/// <summary>
	/// ImGui overlay: main menu, dockable Viewport (the game picture), Hierarchy, Inspector, Content browser and Console (the Logger output).
	/// Push it above the layers that must appear in the Viewport.
	/// Known limit: the game still renders at window size and is only scaled into the Viewport.
	/// </summary>
	class EditorLayer : public Layer
	{

		Window&						window;
		EditorContext				context;
		sf::Clock					clock;
		sf::Texture					viewportTexture;
		std::uint64_t				viewportFrame		= 0;		// Logger::currentFrame of the picture in viewportTexture (the MCP capture checks it is fresh)
		std::string					iniPath				= (EDITOR_DATA_DIRECTORY / "imgui.ini").generic_string();
		bool						initialized			= false;
		bool						viewportHovered		= false;
		bool						imguiFocus			= false;	// the focus ImGui-SFML believes the window has (see OnUpdate)
		bool						cameraDragging		= false;	// right or middle mouse held: the editor camera is being moved
		bool						layoutChecked		= false;
		float						appliedUiScale		= 0.f;		// interface scale the font and sizes were made for
		bool						appliedNavigation	= false;	// NavigationSystem::showNavigation as set last frame
		std::vector<std::pair<class Actor*, ImVec4>>	billboardRects;	// icons drawn this frame (min x, min y, max x, max y), for clicks

		int							gizmoAxis			= -1;		// handle being dragged: 0 X arrow, 1 Y arrow, 2 center, 3 rotation ring, 4 X box, 5 Y box, 6 grey box, -1 none
		int							gizmoMode			= 0;		// 0 all tools, 1 move, 2 rotate, 3 scale
		float						gizmoStartRotation	= 0.f;		// degrees
		FVector2					gizmoStartScale;
		float						gizmoLastAngle		= 0.f;		// radians, mouse around the center
		float						gizmoAccum			= 0.f;		// radians turned since the drag started
		ImVec2						gizmoStartMouse;
		FVector2					gizmoStartPosition;
		std::vector<std::pair<class Actor*, Transform>>	gizmoGroup;	// the other selected actors and where they were when the drag started

		// The editor camera gliding to a goal (smoothCamera). Anchored: a zoom around the mouse, the anchor stays under it.
		bool						cameraGliding		= false;
		bool						cameraThrown		= false;	// let go while moving: slides on and slows down
		FVector2					cameraVelocity;				// world units per second of the drag, kept when it is let go
		bool						glideAnchored		= false;
		FVector2					glideCenter;
		float						glideZoom			= 1.f;
		FVector2					glideAnchorWorld;
		FVector2					glideAnchorOffset;			// window pixels from the middle of the picture

		bool						boxSelecting		= false;	// a drag on nothing in the Viewport: a rectangle selects what is inside
		ImVec2						boxStart;

		EditorSettings				editorSettings;		// preferences of the editor (Settings window)
		ViewportSettings			viewportSettings;	// preferences of the Viewport (Settings window, Viewport toolbar)
		OutlinerSettings			outlinerSettings;	// columns of the World Outliner (Settings window, its View menu)
		InspectorSettings			inspectorSettings;	// preferences of the Inspector (Settings window, Show all)
		ConsoleSettings				consoleSettings;	// preferences of the Console (Settings window, its View and More menus)
		Viewport::State				viewport;			// what the Viewport remembers between frames (hover, snapping, tools, modes)
		bool						settingsDirty		= false;	// a setting was changed and not saved yet
		McpBridge					mcp;				// the local MCP bridge: a member (not a static) so it is stopped in OnDetach, never at DLL unload

	public:
		EditorLayer(Engine* _engine)
			: window(_engine->GetWindowRef())
		{
			context.engine = _engine;
			context.settings = &editorSettings;
		}

		void OnAttach() override;
		void OnDetach() override;
		void OnUpdate(const Float& _deltaTime) override;
		Bool BlocksInput() const override { return !context.playing; } // outside Play mode the game gets no input
		/// <summary>After a hot reload: opens again the scene that was being edited. Call it once the game chose its first scene.</summary>
		void RestoreSession();

		Bool OnEvent(const sf::Event& _event) override;
		void OnRender(Window& _window) override;

	private:
		void BuildDefaultLayout(unsigned int _dockspace, const bool& _reset = false);
		void DrawViewport();
		/// <summary>The toolbar, the picture and everything drawn over it, in the current window (docked, or immersive).</summary>
		void DrawViewportContents();
		/// <returns>What owns the mouse in the Viewport now (one interaction at a time).</returns>
		Viewport::Interaction CurrentInteraction() const;
		/// <summary>Once per frame: the mapping of the picture and the visible actors (hover, pick, rectangle, snapping use it).</summary>
		void RefreshViewportItems(const ImVec2& _min, const ImVec2& _max);
		/// <returns>The actors under a screen point, front first (icons, then draw order, then the last made).</returns>
		std::vector<Actor*> ActorsUnder(const ImVec2& _screen);
		void DrawWorldOverlays();
		void DrawDistances();
		void DrawMeasureTool();
		void DrawResolutionPreview();
		void DrawViewportContextMenu();
		void DrawPlacementPreview(const ImVec2& _min, const ImVec2& _max);
		/// <summary>The camera glides to frame these actors (and their children), with the margin of the Viewport settings.</summary>
		void FocusOn(const std::vector<Actor*>& _actors, const char* _what);
		void FrameScene();
		void GoToBookmark(const int& _slot);
		void SetBookmark(const int& _slot);
		void ToggleIsolation();
		/// <summary>Lines up the selected actors on one side of their bounds (0 left, 1 right, 2 top, 3 bottom, 4 center X, 5 center Y), or spreads them evenly (6 X, 7 Y).</summary>
		void AlignSelection(const int& _how);
		/// <returns>The move of the dragged selection after object snapping (and the smart guides of this frame).</returns>
		FVector2 SnapMove(const FVector2& _move, const bool& _axisX, const bool& _axisY);
		void DrawSnapGuides();
		/// <returns>A world point snapped to the grid (snap on) or to whole pixels (Pixel Perfect).</returns>
		FVector2 SnapPoint(const FVector2& _world) const;
		/// <summary>Zoom of the editor camera kept in the Viewport settings limits (and whole factors in Pixel Perfect).</summary>
		float ClampZoom(const float& _zoom) const;
		void DrawGizmo(const ImVec2& _min, const ImVec2& _max);
		void DrawViewportOverlay(const ImVec2& _min, const ImVec2& _max);
		void PickInViewport(const ImVec2& _min, const ImVec2& _max);
		/// <summary>A file dragged from the Content panel onto the Viewport: a texture makes a sprite actor there, a scene opens.</summary>
		void DropContentOnViewport(const ImVec2& _min, const ImVec2& _max);
		void BoxSelectInViewport(const ImVec2& _min, const ImVec2& _max);
		void DrawSelectionOutlines(const ImVec2& _min, const ImVec2& _max);
		void DrawBillboards(const ImVec2& _min, const ImVec2& _max);
		void MoveCamera(const ImVec2& _min, const ImVec2& _max);
		void GlideCamera(const FVector2& _center, const float& _zoom);
		void FocusSelection();
		void DrawGrid(const ImVec2& _min, const ImVec2& _max);
		void DrawViewportToolbar();
		void HandleViewportShortcuts();
		void DrawShowMenu();
		void DrawGridMenu();
		void DrawBookmarksMenu();
		/// <summary>The View menu of the menu bar: the Viewport's tools, modes and camera (the same menus as its toolbar).</summary>
		void DrawViewMenu();
		/// <summary>The Actor menu of the menu bar: the actions of the Outliner and Viewport menus on the selection (ActorMenu.cpp).</summary>
		void DrawActorMenu();
		/// <summary>Writes EditorSettings.cfg (editor and Viewport sections) after a change made from the Viewport toolbar or menus.</summary>
		void SaveViewportPrefs();
		void NudgeSelection();
		void DrawSettingsWindow();
		void HandleShortcuts();
		void SaveSettings();
	};
}
