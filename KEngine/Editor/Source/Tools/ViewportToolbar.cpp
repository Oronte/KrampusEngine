#include "EditorLayer.h"
#include "Shortcuts.h"
#include "EditorTheme.h"
#include "EditorIcons.h"
#include "EditorWidgets.h"
#include "EditorScene.h"
#include <imgui.h>
#include "GameFramework/Level.h"
#include "Actors/Actor.h"
#include "Navigation/NavigationSystem.h"
#include "Components/CameraComponent.h"

using namespace Krampus;

namespace
{
	// A tooltip with the shortcut of the action when it has one.
	std::string Tip(const std::string& _text, const char* _shortcut)
	{
		const std::string _key = _shortcut ? Shortcuts::Text(_shortcut) : "";
		return _key.empty() ? _text : _text + "\nShortcut: " + _key;
	}
}

void EditorLayer::SaveViewportPrefs()
{
	EngineSettings::SaveSections(EditorSettings::GetPath(), { &editorSettings, &viewportSettings, &outlinerSettings });
}

// The Viewport shortcuts, read once the picture is drawn (they need to know the mouse is over it, which the toolbar,
// drawn above the picture, cannot know yet).
void EditorLayer::HandleViewportShortcuts()
{
	const ImGuiIO& _io = ImGui::GetIO();
	bool _changed = false;
	const bool _keys = viewportHovered && !_io.WantTextInput && !context.playing;
	if (_keys && gizmoAxis < 0 && !cameraDragging)	// W A S D are free while the right button flies the camera
	{
		if (Shortcuts::Pressed("Gizmo: All tools")) gizmoMode = 0;
		if (Shortcuts::Pressed("Gizmo: Move")) gizmoMode = 1;
		if (Shortcuts::Pressed("Gizmo: Rotate")) gizmoMode = 2;
		if (Shortcuts::Pressed("Gizmo: Scale")) gizmoMode = 3;
		if (Shortcuts::Pressed("Gizmo: Select")) gizmoMode = 4;
	}
	if (_keys)
	{
		const auto _flip = [&](const char* _id, Bool& _value) { if (Shortcuts::Pressed(_id)) { _value = !_value; _changed = true; } };
		_flip("Toggle Grid Snap", editorSettings.snapToGrid);
		_flip("Toggle Grid", editorSettings.showGrid);
		_flip("Toggle Local / World", viewportSettings.localSpace);
		_flip("Toggle Object Snap", viewportSettings.objectSnap);
		_flip("Toggle Smart Guides", viewportSettings.smartGuides);
		_flip("Pixel Perfect", viewportSettings.pixelPerfect);
		_flip("Resolution Preview", viewportSettings.showResolution);
		if (Shortcuts::Pressed("Isolate Selection")) ToggleIsolation();
	}
	if (_changed) SaveViewportPrefs();
}

// The toolbar above the picture, in four groups: transform (tools, Local / World, pivot), snapping, display, camera. Each group has
// its quick buttons and a menu with every setting of the group; when the panel is narrow the quick buttons give way to the menus,
// and below that everything goes in one menu. Every button has a tooltip with its shortcut.
void EditorLayer::DrawViewportToolbar()
{
	ImGuiIO& _io = ImGui::GetIO();
	bool _changed = false;

	const float _scale = editorSettings.uiScale;
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.f * _scale, 3.f * _scale));
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(3.f * _scale, 4.f * _scale));
	ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.f * _scale);
	ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + 6.f * _scale, ImGui::GetCursorPosY() + 4.f * _scale));
	ImGui::BeginDisabled(context.playing);

	const float _width = ImGui::GetContentRegionAvail().x;
	const int _tier = _width >= 860.f * _scale ? 2 : _width >= 470.f * _scale ? 1 : 0;	// 2 full, 1 menus, 0 one menu

	const ImVec4 _accent = EditorTheme::Get(EditorTheme::Custom::Selection);
	const auto _button = [&](const char* _label, const bool& _on, const std::string& _tip)
	{
		if (_on)
		{
			ImGui::PushStyleColor(ImGuiCol_Button, _accent);
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(_accent.x * 1.15f, _accent.y * 1.15f, _accent.z * 1.15f, 1.f));
		}
		const bool _clicked = ImGui::Button(_label);
		if (_on) ImGui::PopStyleColor(2);
		EditorUI::Tooltip(_tip.c_str());
		ImGui::SameLine();
		return _clicked;
	};
	const auto _separator = [&]()
	{
		const ImVec2 _p = ImGui::GetCursorScreenPos();
		const float _h = ImGui::GetFrameHeight();
		ImGui::GetWindowDrawList()->AddLine(ImVec2(_p.x + 3.f * _scale, _p.y + 3.f), ImVec2(_p.x + 3.f * _scale, _p.y + _h - 3.f), ImGui::GetColorU32(ImGuiCol_Separator));
		ImGui::Dummy(ImVec2(7.f * _scale, _h));
		ImGui::SameLine();
	};
	const auto _menuButton = [&](const char* _label, const char* _popup, const std::string& _tip, const bool& _on = false)
	{
		if (_button(_label, _on, _tip)) ImGui::OpenPopup(_popup);
	};
	const auto _sym = [](const char* _icon, const char* _fallback) { return Icons::Get(_icon, _fallback); };

	// ---- Transform group: always shown.
	static const char* TOOL_TIPS[5] = { "All tools: move, rotate and scale handles together.", "Move: arrows and the square.", "Rotate: the ring.", "Scale: the boxes.",
		"Select: no handles, clicks only select." };
	static const char* TOOL_KEYS[5] = { "Gizmo: All tools", "Gizmo: Move", "Gizmo: Rotate", "Gizmo: Scale", "Gizmo: Select" };
	const char* _tools[5] = { _sym(Icons::Transform, "All"), _sym(Icons::Move, "Move"), _sym(Icons::Rotate, "Rot"), _sym(Icons::Scale, "Scale"), _sym(Icons::Select, "Sel") };
	const int _order[5] = { 4, 0, 1, 2, 3 };
	for (const int _mode : _order)
	{
		ImGui::PushID(_mode);
		if (_button(_tools[_mode], gizmoMode == _mode, Tip(TOOL_TIPS[_mode], TOOL_KEYS[_mode])) && gizmoAxis < 0) gizmoMode = _mode;
		ImGui::PopID();
	}
	if (_button(viewportSettings.localSpace ? "Local" : "World", viewportSettings.localSpace,
		Tip("Gizmo axes: World (the world X and Y) or Local (turned with the actor). Click to switch.", "Toggle Local / World")))
	{ viewportSettings.localSpace = !viewportSettings.localSpace; _changed = true; }
	static const char* PIVOTS[3] = { "Active actor", "Selection center", "Each actor" };
	_menuButton(_tier == 2 ? (std::string(_sym(Icons::Pivot, "P")) + " " + PIVOTS[std::clamp(viewportSettings.pivotMode, 0, 2)]).c_str() : _sym(Icons::Pivot, "Pivot"),
		"##pivot", "Pivot of a rotation or scale of several actors: around the active actor, the center of the selection, or each around itself.");
	if (ImGui::BeginPopup("##pivot"))
	{
		Viewport::CloseOnEscape();
		for (int _i = 0; _i < 3; ++_i)
			if (ImGui::MenuItem(PIVOTS[_i], nullptr, viewportSettings.pivotMode == _i)) { viewportSettings.pivotMode = _i; _changed = true; }
		ImGui::EndPopup();
	}
	_separator();

	// ---- Snap group.
	if (_tier == 2)
	{
		if (_button(_sym(Icons::Grid, "Grid"), editorSettings.showGrid, Tip("Show the grid. Its lines get wider apart when you zoom out.", "Toggle Grid")))
		{ editorSettings.showGrid = !editorSettings.showGrid; _changed = true; }
		if (_button("Snap", editorSettings.snapToGrid, Tip("Grid snapping of moves (and the arrow keys step). Shift does the opposite while dragging.", "Toggle Grid Snap")))
		{ editorSettings.snapToGrid = !editorSettings.snapToGrid; _changed = true; }
		std::string _grid = std::to_string(editorSettings.gridSize);
		if (viewport.gridStep > 0.f && static_cast<int>(viewport.gridStep) != editorSettings.gridSize) _grid += " (" + std::to_string(static_cast<int>(viewport.gridStep)) + ")";
		_menuButton((_grid + "##gridsize").c_str(), "##grid", "Grid size in world units (in brackets: the lines drawn at this zoom). The snap step and the step of the arrow keys.");
		char _rotation[32];
		std::snprintf(_rotation, sizeof(_rotation), "%s %g\xC2\xB0", _sym(Icons::Rotate, "R"), viewportSettings.rotationSnap);
		if (_button(_rotation, viewportSettings.snapRotation, "Rotation snapping: the ring turns by this step. Right click: change the step."))
		{ viewportSettings.snapRotation = !viewportSettings.snapRotation; _changed = true; }
		if (ImGui::BeginPopupContextItem("##rotationStep"))
		{
			Viewport::CloseOnEscape();
			for (const float _step : { 1.f, 5.f, 10.f, 15.f, 30.f, 45.f, 90.f })
				if (ImGui::MenuItem((std::to_string(static_cast<int>(_step)) + " degrees").c_str(), nullptr, viewportSettings.rotationSnap == _step)) { viewportSettings.rotationSnap = _step; _changed = true; }
			ImGui::EndPopup();
		}
		char _scaleText[32];
		std::snprintf(_scaleText, sizeof(_scaleText), "%s %g", _sym(Icons::Scale, "S"), viewportSettings.scaleSnap);
		if (_button(_scaleText, viewportSettings.snapScale, "Scale snapping: the boxes change the scale by this step. Right click: change the step."))
		{ viewportSettings.snapScale = !viewportSettings.snapScale; _changed = true; }
		if (ImGui::BeginPopupContextItem("##scaleStep"))
		{
			Viewport::CloseOnEscape();
			for (const float _step : { 0.01f, 0.05f, 0.1f, 0.25f, 0.5f, 1.f })
				if (ImGui::MenuItem(std::to_string(_step).substr(0, 4).c_str(), nullptr, viewportSettings.scaleSnap == _step)) { viewportSettings.scaleSnap = _step; _changed = true; }
			ImGui::EndPopup();
		}
		if (_button(_sym(Icons::ObjectSnap, "Obj"), viewportSettings.objectSnap, Tip("Object snapping: edges, centers and pivots stick to the actors around while moving.", "Toggle Object Snap")))
		{ viewportSettings.objectSnap = !viewportSettings.objectSnap; _changed = true; }
		if (_button(_sym(Icons::Guides, "Guides"), viewportSettings.smartGuides, Tip("Smart guides: lines show alignments and equal gaps while moving.", "Toggle Smart Guides")))
		{ viewportSettings.smartGuides = !viewportSettings.smartGuides; _changed = true; }
	}
	else if (_tier == 1)
		_menuButton((std::string("Snap") + (editorSettings.snapToGrid || viewportSettings.objectSnap ? " *" : "")).c_str(), "##grid", "Grid, snapping and guides.",
			editorSettings.snapToGrid || viewportSettings.snapRotation || viewportSettings.snapScale);
	if (ImGui::BeginPopup("##grid")) { Viewport::CloseOnEscape(); DrawGridMenu(); ImGui::EndPopup(); }
	if (_tier >= 1) _separator();

	// ---- Display group.
	if (_tier >= 1)
	{
		_menuButton((std::string(_sym(Icons::Show, "")) + " Show").c_str(), "##show", "Show: choose the overlays of the Viewport (grid, outlines, names, cameras, guides...).");
		if (_button(_sym(Icons::Isolate, "Iso"), !viewport.isolated.empty(), Tip("Isolation: only the selected actors (and their children) are shown and picked. Click again to leave.", "Isolate Selection")))
			ToggleIsolation();
		if (_button(_sym(Icons::PixelPerfect, "Px"), viewportSettings.pixelPerfect, Tip("Pixel Perfect: moves on whole pixels, whole zoom factors, no smoothing of the picture. Editor only.", "Pixel Perfect")))
		{ viewportSettings.pixelPerfect = !viewportSettings.pixelPerfect; _changed = true; if (viewportSettings.pixelPerfect) GlideCamera(context.cameraCenter, context.cameraZoom); }
		if (_button(_sym(Icons::Measure, "Ruler"), viewport.measureTool, Tip("Measure: drag in the Viewport to measure a distance, its X and Y and its angle.", "Measure Tool")))
		{ viewport.measureTool = !viewport.measureTool; if (viewport.measureTool) context.Select(nullptr); }
		_separator();
	}
	if (ImGui::BeginPopup("##show")) { Viewport::CloseOnEscape(); DrawShowMenu(); ImGui::EndPopup(); }

	// ---- Camera group.
	if (_tier >= 1)
	{
		char _zoom[24];
		std::snprintf(_zoom, sizeof(_zoom), "%d%%##zoom", static_cast<int>(std::round(context.cameraZoom * 100.f)));
		_menuButton(_zoom, "##zoomMenu", Tip("Zoom of the editor camera: presets, or type a value.", "Zoom 100%"));
		if (_button(_sym(Icons::Focus, "Focus"), false, Tip("Focus: frame the selection (the whole scene when nothing is selected).", "Focus Selection")))
		{ if (context.selected) FocusSelection(); else FrameScene(); }
		_menuButton(_sym(Icons::Bookmark, "Marks"), "##bookmarks", "Camera bookmarks: places of the view you named, saved with the scene. Ctrl+1..9 to set, 1..9 to go.");
		_menuButton(_sym(Icons::Resolution, "Res"), "##resolution", Tip("Resolution preview: the frame the game would see at a resolution, around a camera of the level.", "Resolution Preview"), viewportSettings.showResolution);
		if (_button(_sym(Icons::Immersive, "Max"), viewport.immersive, Tip("Immersive: the Viewport fills the editor window; the panels come back as they were.", "Immersive Viewport")))
		{ viewport.immersive = !viewport.immersive; if (viewport.immersive) ImGui::SetNextWindowFocus(); }
	}
	else
	{
		// Narrow: one menu with everything.
		_menuButton("\xC2\xBB##more", "##more", "Snap, Show, camera, modes: the rest of the toolbar (the panel is narrow).");
		if (ImGui::BeginPopup("##more"))
		{
			Viewport::CloseOnEscape();
			if (ImGui::BeginMenu("Snap and Grid")) { DrawGridMenu(); ImGui::EndMenu(); }
			if (ImGui::BeginMenu("Show")) { DrawShowMenu(); ImGui::EndMenu(); }
			if (ImGui::BeginMenu("Camera Bookmarks")) { DrawBookmarksMenu(); ImGui::EndMenu(); }
			if (ImGui::MenuItem("Isolate Selection", Shortcuts::Text("Isolate Selection").c_str(), !viewport.isolated.empty())) ToggleIsolation();
			if (ImGui::MenuItem("Pixel Perfect", Shortcuts::Text("Pixel Perfect").c_str(), viewportSettings.pixelPerfect)) { viewportSettings.pixelPerfect = !viewportSettings.pixelPerfect; _changed = true; }
			if (ImGui::MenuItem("Measure Tool", Shortcuts::Text("Measure Tool").c_str(), viewport.measureTool)) viewport.measureTool = !viewport.measureTool;
			if (ImGui::MenuItem("Resolution Preview", Shortcuts::Text("Resolution Preview").c_str(), viewportSettings.showResolution)) { viewportSettings.showResolution = !viewportSettings.showResolution; _changed = true; }
			if (ImGui::MenuItem("Focus Selection", Shortcuts::Text("Focus Selection").c_str())) FocusSelection();
			if (ImGui::MenuItem("Frame Scene", Shortcuts::Text("Frame Scene").c_str())) FrameScene();
			if (ImGui::MenuItem("Zoom 100%", Shortcuts::Text("Zoom 100%").c_str())) GlideCamera(context.cameraCenter, 1.f);
			if (ImGui::MenuItem("Immersive", Shortcuts::Text("Immersive Viewport").c_str(), viewport.immersive)) viewport.immersive = !viewport.immersive;
			ImGui::EndPopup();
		}
	}

	if (ImGui::BeginPopup("##zoomMenu"))
	{
		Viewport::CloseOnEscape();
		for (const int _percent : { 25, 50, 100, 200, 400 })
			if (ImGui::MenuItem((std::to_string(_percent) + "%").c_str(), _percent == 100 ? Shortcuts::Text("Zoom 100%").c_str() : nullptr)) GlideCamera(context.cameraCenter, _percent / 100.f);
		ImGui::Separator();
		if (ImGui::IsWindowAppearing()) std::snprintf(viewport.zoomText, sizeof(viewport.zoomText), "%d", static_cast<int>(std::round(context.cameraZoom * 100.f)));
		ImGui::SetNextItemWidth(80.f * _scale);
		if (ImGui::InputText("%##typed", viewport.zoomText, sizeof(viewport.zoomText), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsDecimal))
		{
			const float _typed = static_cast<float>(std::atof(viewport.zoomText));
			if (_typed > 0.f) GlideCamera(context.cameraCenter, _typed / 100.f);
			ImGui::CloseCurrentPopup();
		}
		EditorUI::Tooltip("Type a zoom in percent and press Enter.");
		ImGui::Separator();
		if (ImGui::MenuItem("Focus Selection", Shortcuts::Text("Focus Selection").c_str(), false, context.selected != nullptr)) FocusSelection();
		if (ImGui::MenuItem("Frame Scene", Shortcuts::Text("Frame Scene").c_str())) FrameScene();
		ImGui::EndPopup();
	}
	if (ImGui::BeginPopup("##bookmarks")) { Viewport::CloseOnEscape(); DrawBookmarksMenu(); ImGui::EndPopup(); }
	if (ImGui::BeginPopup("##resolution"))
	{
		Viewport::CloseOnEscape();
		if (ImGui::MenuItem("Show the frame", Shortcuts::Text("Resolution Preview").c_str(), viewportSettings.showResolution)) { viewportSettings.showResolution = !viewportSettings.showResolution; _changed = true; }
		static const char* PRESETS[11] = { "640 x 360", "1280 x 720", "1920 x 1080", "2560 x 1440", "3840 x 2160", "16:9", "16:10", "4:3", "21:9", "9:16", "Custom" };
		ImGui::SeparatorText("Resolution");
		for (int _i = 0; _i < 11; ++_i)
			if (ImGui::MenuItem(PRESETS[_i], nullptr, viewportSettings.resolutionPreset == _i)) { viewportSettings.resolutionPreset = _i; viewportSettings.showResolution = true; _changed = true; }
		if (viewportSettings.resolutionPreset == 10)
		{
			int _size[2] = { viewportSettings.customWidth, viewportSettings.customHeight };
			ImGui::SetNextItemWidth(140.f * _scale);
			if (ImGui::InputInt2("Size", _size)) { viewportSettings.customWidth = std::clamp(_size[0], 16, 8192); viewportSettings.customHeight = std::clamp(_size[1], 16, 8192); _changed = true; }
			EditorUI::Tooltip("Width and height of the Custom resolution, in pixels.");
		}
		if (ImGui::MenuItem("Safe area", nullptr, viewportSettings.showSafeArea)) { viewportSettings.showSafeArea = !viewportSettings.showSafeArea; _changed = true; }
		EditorUI::Tooltip("90 % of the frame: where a TV never cuts. Keep the HUD inside.");
		// Which camera.
		if (Level* _level = context.GetLevel())
		{
			ImGui::SeparatorText("Camera");
			int _index = 0;
			for (const std::unique_ptr<Actor>& _actor : _level->GetActorManager().GetActors())
				if (_actor->GetComponent<CameraComponent>())
				{
					if (ImGui::MenuItem((_actor->GetName() + "##camera" + std::to_string(_index)).c_str(), nullptr, viewport.previewCamera == _index)) viewport.previewCamera = _index;
					++_index;
				}
			if (_index == 0) ImGui::TextDisabled("No CameraComponent in this scene");
		}
		ImGui::EndPopup();
	}

	ImGui::EndDisabled();
	ImGui::PopStyleVar(3);
	ImGui::NewLine();

	// Rename of an actor (context menu) or of a bookmark: a small popup with the name.
	if (viewport.renaming != -1 && !ImGui::IsPopupOpen("##renameViewport")) ImGui::OpenPopup("##renameViewport");
	if (ImGui::BeginPopup("##renameViewport"))
	{
		ImGui::TextUnformatted(viewport.renaming == -2 ? "Rename actor" : "Rename bookmark");
		if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
		if (ImGui::InputText("##name", viewport.renameText, sizeof(viewport.renameText), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll))
		{
			if (viewport.renaming == -2 && context.selected && viewport.renameText[0])
			{
				context.history.Record(context, "Rename " + context.selected->GetName());
				context.selected->SetName(viewport.renameText);
			}
			else if (viewport.renaming >= 0 && viewport.renaming < 9 && viewport.bookmarks[viewport.renaming])
			{
				viewport.bookmarks[viewport.renaming]->name = viewport.renameText;
				Viewport::SaveBookmarks(viewport);
			}
			viewport.renaming = -1;
			ImGui::CloseCurrentPopup();
		}
		if (ImGui::IsKeyPressed(ImGuiKey_Escape)) { viewport.renaming = -1; ImGui::CloseCurrentPopup(); }
		ImGui::EndPopup();
	}
	else viewport.renaming = -1;

	if (_changed) SaveViewportPrefs();
}

void EditorLayer::DrawGridMenu()
{
	bool _changed = false;
	if (ImGui::MenuItem("Show Grid", Shortcuts::Text("Toggle Grid").c_str(), editorSettings.showGrid)) { editorSettings.showGrid = !editorSettings.showGrid; _changed = true; }
	if (ImGui::MenuItem("Snap to Grid", Shortcuts::Text("Toggle Grid Snap").c_str(), editorSettings.snapToGrid)) { editorSettings.snapToGrid = !editorSettings.snapToGrid; _changed = true; }
	EditorUI::Tooltip("Moves land on the grid. Shift does the opposite while dragging.");
	if (ImGui::MenuItem("Adaptive Grid", nullptr, viewportSettings.gridAdaptive)) { viewportSettings.gridAdaptive = !viewportSettings.gridAdaptive; _changed = true; }
	EditorUI::Tooltip("On: the grid gets wider apart when zoomed out. Off: the grid keeps its size (locked) and hides when too dense.");
	if (ImGui::BeginMenu("Grid Size"))
	{
		for (const int _size : { 1, 2, 4, 8, 16, 32, 64, 128, 256 })
			if (ImGui::MenuItem(std::to_string(_size).c_str(), nullptr, editorSettings.gridSize == _size)) { editorSettings.gridSize = _size; _changed = true; }
		ImGui::EndMenu();
	}
	if (viewport.gridStep > 0.f) ImGui::TextDisabled("Lines drawn every %.0f units at this zoom", viewport.gridStep);
	ImGui::Separator();
	if (ImGui::MenuItem("Snap Rotation", nullptr, viewportSettings.snapRotation)) { viewportSettings.snapRotation = !viewportSettings.snapRotation; _changed = true; }
	if (ImGui::BeginMenu("Rotation Step"))
	{
		for (const float _step : { 1.f, 5.f, 10.f, 15.f, 30.f, 45.f, 90.f })
			if (ImGui::MenuItem((std::to_string(static_cast<int>(_step)) + " degrees").c_str(), nullptr, viewportSettings.rotationSnap == _step)) { viewportSettings.rotationSnap = _step; _changed = true; }
		ImGui::EndMenu();
	}
	if (ImGui::MenuItem("Snap Scale", nullptr, viewportSettings.snapScale)) { viewportSettings.snapScale = !viewportSettings.snapScale; _changed = true; }
	if (ImGui::BeginMenu("Scale Step"))
	{
		for (const float _step : { 0.01f, 0.05f, 0.1f, 0.25f, 0.5f, 1.f })
			if (ImGui::MenuItem(std::to_string(_step).substr(0, 4).c_str(), nullptr, viewportSettings.scaleSnap == _step)) { viewportSettings.scaleSnap = _step; _changed = true; }
		ImGui::EndMenu();
	}
	ImGui::Separator();
	if (ImGui::MenuItem("Object Snapping", Shortcuts::Text("Toggle Object Snap").c_str(), viewportSettings.objectSnap)) { viewportSettings.objectSnap = !viewportSettings.objectSnap; _changed = true; }
	EditorUI::Tooltip("Moving with the gizmo: edges, centers and pivots stick to those of the actors around, the origin and the resolution frame.");
	if (ImGui::MenuItem("Smart Guides", Shortcuts::Text("Toggle Smart Guides").c_str(), viewportSettings.smartGuides)) { viewportSettings.smartGuides = !viewportSettings.smartGuides; _changed = true; }
	EditorUI::Tooltip("Lines show what lines up and equal gaps while moving.");
	if (_changed) SaveViewportPrefs();
}

// The overlays, by category, with a search, presets and a reset. Editor only: none of them is ever drawn by the game.
void EditorLayer::DrawShowMenu()
{
	bool _changed = false;
	ViewportSettings& _s = viewportSettings;
	if (ImGui::IsWindowAppearing()) viewport.showFilter.Clear();
	viewport.showFilter.Draw("##search", 180.f * editorSettings.uiScale);
	EditorUI::Tooltip("Search an overlay by name.");

	struct Entry { const char* category; const char* name; Bool* value; const char* tip; };
	Bool _navigation = editorSettings.showNavigation;
	const Entry ENTRIES[] = {
		{ "Scene", "Grid", &editorSettings.showGrid, "Lines of the grid." },
		{ "Scene", "Axes and origin", &_s.showAxes, "The world X and Y axes and the 0,0 point." },
		{ "Scene", "Actor icons", &editorSettings.showBillboards, "Icons of the BillboardComponents (actors nothing shows)." },
		{ "Scene", "Navigation", &_navigation, "Navigation meshes, links and paths." },
		{ "Scene", "Cameras", &_s.showCameras, "The frame of each CameraComponent." },
		{ "Scene", "Audio zones", &_s.showAudioZones, "Full-volume and half-volume distances of each spatial sound." },
		{ "Selection", "Gizmo", &editorSettings.showGizmo, "Move, rotate and scale handles." },
		{ "Selection", "Selection outlines", &_s.showSelectionOutline, "Outline of the selected actors." },
		{ "Selection", "Hover outline", &_s.showHoverOutline, "Faint outline and name of the actor under the mouse." },
		{ "Actors", "Names", &_s.showActorNames, "The name of every visible actor." },
		{ "Actors", "Pivots", &_s.showPivots, "A cross at every actor's position." },
		{ "Actors", "Bounds", &_s.showBounds, "The bounding box of every visible actor." },
		{ "Precision", "Smart guides", &_s.smartGuides, "Alignment lines and equal gaps while moving." },
		{ "Precision", "Distances (Alt)", &_s.showDistances, "Hold Alt: gaps from the selection to the actor under the mouse." },
		{ "Precision", "Resolution frame", &_s.showResolution, "The frame of the game at the chosen resolution." },
		{ "Viewport", "Help and coordinates", &_s.showHints, "The help line and the mouse coordinates at the bottom." },
		{ "Viewport", "Performance stats", &_s.showStats, "Frame rate, Viewport time and actor counts." },
	};
	const char* _category = "";
	for (const Entry& _entry : ENTRIES)
	{
		if (!viewport.showFilter.PassFilter(_entry.name) && !viewport.showFilter.PassFilter(_entry.category)) continue;
		if (std::strcmp(_category, _entry.category) != 0) { ImGui::SeparatorText(_entry.category); _category = _entry.category; }
		if (ImGui::MenuItem(_entry.name, nullptr, *_entry.value)) { *_entry.value = !*_entry.value; _changed = true; }
		EditorUI::Tooltip(_entry.tip);
	}
	if (_navigation != editorSettings.showNavigation) { editorSettings.showNavigation = _navigation; NavigationSystem::showNavigation = _navigation; }

	ImGui::SeparatorText("Presets");
	if (ImGui::MenuItem("Default"))
	{
		const ViewportSettings _defaults;
		_s.showAxes = _defaults.showAxes; _s.showSelectionOutline = _defaults.showSelectionOutline; _s.showHoverOutline = _defaults.showHoverOutline;
		_s.showActorNames = _defaults.showActorNames; _s.showPivots = _defaults.showPivots; _s.showBounds = _defaults.showBounds;
		_s.showCameras = _defaults.showCameras; _s.showAudioZones = _defaults.showAudioZones; _s.showDistances = _defaults.showDistances;
		_s.showHints = _defaults.showHints; _s.showStats = _defaults.showStats; _s.smartGuides = _defaults.smartGuides;
		editorSettings.showGrid = editorSettings.showGizmo = editorSettings.showBillboards = true;
		_changed = true;
	}
	EditorUI::Tooltip("Puts every overlay back as it is in a new project.");
	if (ImGui::MenuItem("Minimal"))
	{
		_s.showAxes = _s.showHoverOutline = _s.showActorNames = _s.showPivots = _s.showBounds = _s.showCameras = _s.showAudioZones = _s.showHints = _s.showStats = false;
		editorSettings.showGrid = editorSettings.showBillboards = false;
		_s.showSelectionOutline = true;
		editorSettings.showGizmo = true;
		_changed = true;
	}
	EditorUI::Tooltip("Only the selection and the gizmo: the scene as the game draws it.");
	if (ImGui::MenuItem("Everything"))
	{
		_s.showAxes = _s.showSelectionOutline = _s.showHoverOutline = _s.showActorNames = _s.showPivots = _s.showBounds = _s.showCameras = _s.showAudioZones = _s.showDistances = _s.showHints = _s.showStats = true;
		editorSettings.showGrid = editorSettings.showGizmo = editorSettings.showBillboards = true;
		_changed = true;
	}
	EditorUI::Tooltip("Every overlay at once (for debugging a scene).");
	if (_changed) SaveViewportPrefs();
}

void EditorLayer::DrawBookmarksMenu()
{
	bool _any = false;
	for (int _i = 0; _i < 9; ++_i)
	{
		const std::optional<Viewport::Bookmark>& _bookmark = viewport.bookmarks[_i];
		if (!_bookmark) continue;
		_any = true;
		ImGui::PushID(_i);
		char _label[96];
		std::snprintf(_label, sizeof(_label), "%d  %s   (%d%%)", _i + 1, _bookmark->name.c_str(), static_cast<int>(std::round(_bookmark->zoom * 100.f)));
		if (ImGui::BeginMenu(_label))
		{
			if (ImGui::MenuItem("Go", Shortcuts::Text("Camera Bookmark " + std::to_string(_i + 1)).c_str())) GoToBookmark(_i);
			if (ImGui::MenuItem("Update to this view", Shortcuts::Text("Set Camera Bookmark " + std::to_string(_i + 1)).c_str())) SetBookmark(_i);
			if (ImGui::MenuItem("Rename..."))
			{
				std::snprintf(viewport.renameText, sizeof(viewport.renameText), "%s", _bookmark->name.c_str());
				viewport.renaming = _i;
			}
			if (ImGui::MenuItem("Delete"))
			{
				viewport.bookmarks[_i].reset();
				Viewport::SaveBookmarks(viewport);
			}
			ImGui::EndMenu();
		}
		ImGui::PopID();
	}
	if (!_any) ImGui::TextDisabled("No bookmark in this scene yet");
	ImGui::Separator();
	int _free = -1;
	for (int _i = 0; _i < 9 && _free < 0; ++_i) if (!viewport.bookmarks[_i]) _free = _i;
	if (ImGui::MenuItem("Add Bookmark Here", _free >= 0 ? Shortcuts::Text("Set Camera Bookmark " + std::to_string(_free + 1)).c_str() : nullptr, false, _free >= 0)) SetBookmark(_free);
	if (_free < 0) EditorUI::Tooltip("The 9 places are taken: update or delete one.");
	if (ImGui::MenuItem("Next", Shortcuts::Text("Next Camera Bookmark").c_str(), false, _any))
		for (int _k = 1; _k <= 9; ++_k) { const int _slot = (std::max(viewport.lastBookmark, -1) + _k + 9) % 9; if (viewport.bookmarks[_slot]) { GoToBookmark(_slot); break; } }
	if (ImGui::MenuItem("Previous", Shortcuts::Text("Previous Camera Bookmark").c_str(), false, _any))
		for (int _k = 1; _k <= 9; ++_k) { const int _slot = ((viewport.lastBookmark < 0 ? 9 : viewport.lastBookmark) - _k + 18) % 9; if (viewport.bookmarks[_slot]) { GoToBookmark(_slot); break; } }
}

void EditorLayer::DrawViewMenu()
{
	bool _changed = false;
	const auto _flip = [&](const char* _label, const char* _shortcut, Bool& _value, const char* _tip)
	{
		if (ImGui::MenuItem(_label, _shortcut ? Shortcuts::Text(_shortcut).c_str() : nullptr, _value)) { _value = !_value; _changed = true; }
		EditorUI::Tooltip(_tip);
	};

	ImGui::SeparatorText("Gizmo");
	static const char* NAMES[5] = { "All Tools", "Move", "Rotate", "Scale", "Select" };
	static const char* KEYS[5] = { "Gizmo: All tools", "Gizmo: Move", "Gizmo: Rotate", "Gizmo: Scale", "Gizmo: Select" };
	static const char* TIPS[5] = { "Move, rotate and scale handles together.", "Arrows and the square.", "The ring.", "The boxes.", "No handles: clicks only select." };
	for (const int _mode : { 4, 0, 1, 2, 3 })
	{
		if (ImGui::MenuItem(NAMES[_mode], Shortcuts::Text(KEYS[_mode]).c_str(), gizmoMode == _mode)) gizmoMode = _mode;
		EditorUI::Tooltip(TIPS[_mode]);
	}
	_flip("Local Axes", "Toggle Local / World", viewportSettings.localSpace, "Gizmo axes turned with the actor (off: the world X and Y).");

	ImGui::SeparatorText("Viewport");
	if (ImGui::BeginMenu("Snap and Grid")) { DrawGridMenu(); ImGui::EndMenu(); }
	EditorUI::Tooltip("The grid, its size, and the snapping of moves, turns and scales.");
	if (ImGui::BeginMenu("Show")) { DrawShowMenu(); ImGui::EndMenu(); }
	EditorUI::Tooltip("The overlays of the Viewport: grid, outlines, names, cameras, colliders, navigation...");
	if (ImGui::MenuItem("Isolate Selection", Shortcuts::Text("Isolate Selection").c_str(), !viewport.isolated.empty())) ToggleIsolation();
	EditorUI::Tooltip("Only the selected actors (and their children) are shown and picked. Again to leave.");
	if (ImGui::MenuItem("Pixel Perfect", Shortcuts::Text("Pixel Perfect").c_str(), viewportSettings.pixelPerfect))
	{
		viewportSettings.pixelPerfect = !viewportSettings.pixelPerfect;
		_changed = true;
		if (viewportSettings.pixelPerfect) GlideCamera(context.cameraCenter, context.cameraZoom);
	}
	EditorUI::Tooltip("Moves on whole pixels, whole zoom factors, no smoothing of the picture. Editor only.");
	if (ImGui::MenuItem("Measure Tool", Shortcuts::Text("Measure Tool").c_str(), viewport.measureTool))
	{
		viewport.measureTool = !viewport.measureTool;
		if (viewport.measureTool) context.Select(nullptr);
	}
	EditorUI::Tooltip("Drag in the Viewport to measure a distance, its X and Y and its angle.");
	_flip("Resolution Preview", "Resolution Preview", viewportSettings.showResolution, "The frame the game would see at a resolution, around a camera of the level.");
	if (ImGui::MenuItem("Immersive", Shortcuts::Text("Immersive Viewport").c_str(), viewport.immersive)) viewport.immersive = !viewport.immersive;
	EditorUI::Tooltip("The Viewport fills the editor window; the panels come back as they were (Escape leaves).");

	ImGui::SeparatorText("Camera");
	if (ImGui::MenuItem("Focus Selection", Shortcuts::Text("Focus Selection").c_str(), false, context.selected != nullptr)) FocusSelection();
	EditorUI::Tooltip("Frames the selected actors.");
	if (ImGui::MenuItem("Frame Scene", Shortcuts::Text("Frame Scene").c_str())) FrameScene();
	EditorUI::Tooltip("Frames every actor of the scene.");
	if (ImGui::MenuItem("Zoom 100%", Shortcuts::Text("Zoom 100%").c_str())) GlideCamera(context.cameraCenter, 1.f);
	EditorUI::Tooltip("One pixel of the world on one pixel of the screen.");
	if (ImGui::BeginMenu("Camera Bookmarks")) { DrawBookmarksMenu(); ImGui::EndMenu(); }
	EditorUI::Tooltip("Places of the view you named, saved with the scene. Ctrl+1..9 to set, 1..9 to go.");

	if (_changed) SaveViewportPrefs();
}
