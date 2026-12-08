#pragma once
#include "EditorContext.h"
#include "Reflection/Reflection.h"

// An Int shown as a drop-down list in the Settings window: KVIEWPORT_ENUM(pivotMode, "A", "B") = 0;
#define KVIEWPORT_ENUM(Name, ...) \
private: \
	static void _KDeclare_##Name(::Krampus::ClassInfo& _info) \
	{ \
		std::vector<std::string> _names = { __VA_ARGS__ }; \
		const float _max = static_cast<float>(_names.size() - 1); \
		_info.AddProperty<ThisClass, Int>(#Name, &ThisClass::Name, 0.f, _max, false).Type(::Krampus::PropertyType::Enum, std::move(_names)); \
	} \
	static inline ::Krampus::PropertyRegistrar _KPropertyRegistrar_##Name{ KClassName, &_KDeclare_##Name }; \
public: \
	Int Name

namespace Krampus
{

	/// <summary>
	/// Preferences of the Viewport (camera, selection, snapping, overlays). Saved next to EditorSettings in Settings/Editor/EditorSettings.cfg,
	/// under [ViewportSettings]. The older Viewport switches (showGrid, snapToGrid, gridSize, smoothCamera, throwCamera, showGizmo,
	/// gizmoSize, showBillboards) stay in EditorSettings so the saved values of existing projects are kept.
	/// Editor only: the game never reads them.
	/// </summary>
	class ViewportSettings : public SettingsSection
	{
		KCLASS(ViewportSettings, IGameObject)

	public:
		const char* Title() const override { return "Viewport"; }
		const char* Description() const override { return "Camera, selection, snapping, guides and overlays of the Viewport. Editor only: the game never sees them."; }

		// ---- Navigation and camera
		KPROPERTY_RANGE(Float, zoomMin, 0.01f, 1.f) = 0.05f;
		KPROPERTY_RANGE(Float, zoomMax, 1.f, 64.f) = 20.f;
		KPROPERTY_RANGE(Float, zoomStep, 1.02f, 2.f) = 1.15f;
		KPROPERTY_RANGE(Float, cameraSharpness, 4.f, 40.f) = 15.f;
		KPROPERTY_RANGE(Float, throwFriction, 1.f, 12.f) = 4.f;
		KPROPERTY(Bool, panWithSpace) = true;
		KPROPERTY_RANGE(Float, focusMargin, 0.f, 0.9f) = 0.3f;

		// ---- Grid
		KPROPERTY_RANGE(Int, gridMajorEvery, 2, 32) = 8;
		KPROPERTY(Bool, gridAdaptive) = true;

		// ---- Selection
		KPROPERTY(Bool, boxSelectInside) = false;
		KPROPERTY_RANGE(Float, hoverNameDelay, 0.f, 3.f) = 0.6f;

		// ---- Gizmo and snapping
		KPROPERTY(Bool, localSpace) = false;
		KVIEWPORT_ENUM(pivotMode, "Active actor", "Selection center", "Each actor") = 0;
		KPROPERTY(Bool, snapRotation) = false;
		KPROPERTY_RANGE(Float, rotationSnap, 1.f, 90.f) = 15.f;
		KPROPERTY(Bool, snapScale) = false;
		KPROPERTY_RANGE(Float, scaleSnap, 0.01f, 1.f) = 0.1f;
		KPROPERTY(Bool, objectSnap) = true;
		KPROPERTY(Bool, smartGuides) = true;
		KPROPERTY_RANGE(Float, snapDistance, 2.f, 30.f) = 8.f;

		// ---- Overlays (the Show menu of the Viewport)
		KPROPERTY(Bool, showAxes) = true;
		KPROPERTY(Bool, showSelectionOutline) = true;
		KPROPERTY(Bool, showHoverOutline) = true;
		KPROPERTY(Bool, showActorNames) = false;
		KPROPERTY(Bool, showPivots) = false;
		KPROPERTY(Bool, showBounds) = false;
		KPROPERTY(Bool, showCameras) = true;
		KPROPERTY(Bool, showAudioZones) = false;
		KPROPERTY(Bool, showDistances) = true;
		KPROPERTY(Bool, showHints) = true;
		KPROPERTY(Bool, showStats) = false;

		// ---- Appearance and animations
		KPROPERTY_RANGE(Float, ghostOpacity, 0.1f, 1.f) = 0.55f;
		KPROPERTY(Bool, animations) = true;

		// ---- Pixel art
		KPROPERTY(Bool, pixelPerfect) = false;
		KPROPERTY(Bool, pixelGrid) = true;

		// ---- Game resolution preview
		KPROPERTY(Bool, showResolution) = false;
		KVIEWPORT_ENUM(resolutionPreset, "640 x 360", "1280 x 720", "1920 x 1080", "2560 x 1440", "3840 x 2160",
			"16:9", "16:10", "4:3", "21:9", "9:16", "Custom") = 2;
		KPROPERTY_RANGE(Int, customWidth, 16, 8192) = 1280;
		KPROPERTY_RANGE(Int, customHeight, 16, 8192) = 720;
		KPROPERTY(Bool, showSafeArea) = false;

		KTOOLTIP(zoomMin, "Smallest zoom of the editor camera (0.05 = 5 %: far away).");
		KTOOLTIP(zoomMax, "Largest zoom of the editor camera (20 = 2000 %: very close).");
		KTOOLTIP(zoomStep, "Zoom factor of one notch of the mouse wheel. Fast turns add up.");
		KTOOLTIP(cameraSharpness, "How fast the camera glides to its goal (zoom, focus, bookmarks). Higher = snappier. Only with Smooth Camera.");
		KTOOLTIP(throwFriction, "How fast a thrown view slows down (Editor > throwCamera). Higher = stops sooner.");
		KTOOLTIP(panWithSpace, "Hold Space and drag with the left mouse button to move the view (as in drawing programs).");
		KTOOLTIP(focusMargin, "Part of the view left empty around what Focus frames (0 = edge to edge, 0.5 = half of the view).");
		KTOOLTIP(gridMajorEvery, "One strong line every this many grid lines.");
		KTOOLTIP(gridAdaptive, "The grid gets wider apart when you zoom out (lines fade in and out). Off: the grid keeps its size and hides when too dense.");
		KTOOLTIP(boxSelectInside, "Rectangle selection: on = only what is fully inside, off = everything it touches. Hold Alt while dragging to remove instead.");
		KTOOLTIP(hoverNameDelay, "Seconds the mouse rests on an actor before its name shows. 0: at once.");
		KTOOLTIP(localSpace, "The gizmo arrows follow the rotation of the actor (Local) instead of the world axes (World).");
		KTOOLTIP(pivotMode, "Several actors selected: they turn and scale around the active actor, around the center of the selection, or each around itself.");
		KTOOLTIP(snapRotation, "The gizmo ring turns by steps of rotationSnap degrees. Shift does the opposite while dragging.");
		KTOOLTIP(snapScale, "The gizmo scale boxes change the scale by steps of scaleSnap. Shift does the opposite while dragging.");
		KTOOLTIP(rotationSnap, "Rotation step when snapping is on, in degrees.");
		KTOOLTIP(scaleSnap, "Scale step when snapping is on.");
		KTOOLTIP(objectSnap, "Moving with the gizmo: edges, centers and pivots stick to those of the actors around.");
		KTOOLTIP(smartGuides, "Moving with the gizmo: lines show what lines up with the actors around, and equal gaps.");
		KTOOLTIP(snapDistance, "How close (screen pixels) an edge or center must come to stick. The same at any zoom.");
		KTOOLTIP(showAxes, "Show: the world X and Y axes and the origin.");
		KTOOLTIP(showSelectionOutline, "Show: outline of the selected actors (the active one thicker).");
		KTOOLTIP(showHoverOutline, "Show: faint outline of the actor under the mouse, and its name after a moment.");
		KTOOLTIP(showActorNames, "Show: the name of every visible actor.");
		KTOOLTIP(showPivots, "Show: a small cross at the position (pivot) of every visible actor.");
		KTOOLTIP(showBounds, "Show: the bounding box of every visible actor.");
		KTOOLTIP(showCameras, "Show: the frame of each CameraComponent (what it sees with the current window size).");
		KTOOLTIP(showAudioZones, "Show: the hearing distance (maxDistance) of each spatial sound.");
		KTOOLTIP(showDistances, "Show: hold Alt with an actor selected to see the gaps to the actor under the mouse. Also shown while moving.");
		KTOOLTIP(showHints, "Show: the help line and the mouse coordinates at the bottom of the Viewport.");
		KTOOLTIP(showStats, "Show: frame time and actor counts at the top right of the Viewport.");
		KTOOLTIP(ghostOpacity, "Opacity of the preview shown while a picture is dragged from the Content browser.");
		KTOOLTIP(animations, "Small editor animations (fades of outlines and guides). Off: everything changes at once.");
		KTOOLTIP(pixelPerfect, "Pixel art: moves land on whole pixels, the zoom goes by whole factors, the picture is not smoothed. Changes nothing in the game.");
		KTOOLTIP(pixelGrid, "Pixel Perfect mode: a grid of pixels when zoomed in close (8x and more).");
		KTOOLTIP(showResolution, "Shows the frame the game would see at this resolution, around the main camera; outside is darkened.");
		KTOOLTIP(resolutionPreset, "Resolution or aspect ratio of the preview frame. An aspect ratio keeps the height of the current window.");
		KTOOLTIP(customWidth, "Width of the Custom resolution, in pixels.");
		KTOOLTIP(customHeight, "Height of the Custom resolution, in pixels.");
		KTOOLTIP(showSafeArea, "Resolution preview: the safe area (90 % of the frame, where a TV never cuts).");

		void ResetToDefaults() override
		{
			Engine* _engine = engine;
			*this = ViewportSettings();	// the defaults are written once, above
			engine = _engine;
		}
	};
}
