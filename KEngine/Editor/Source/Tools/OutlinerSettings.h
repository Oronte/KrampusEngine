#pragma once
#include "Core/Settings.h"
#include "Reflection/Reflection.h"

namespace Krampus
{
	/// <summary>
	/// Preferences of the World Outliner: which columns it shows and how wide. Saved next to EditorSettings in
	/// Settings/Editor/EditorSettings.cfg, under [OutlinerSettings]. Personal and editor only: the scene and the game never see them.
	/// </summary>
	class OutlinerSettings : public SettingsSection
	{
		KCLASS(OutlinerSettings, IGameObject)

	public:
		const char* Title() const override { return "World Outliner"; }
		const char* Description() const override { return "Look and behavior of the World Outliner: lines, selection, navigation, drag and drop, animations, columns. Editor only: the game never sees them."; }

		// ---- Appearance
		KPROPERTY_RANGE(Float, rowPadding, 0.f, 16.f) = 6.f;
		KPROPERTY_RANGE(Float, indentation, 0.5f, 2.5f) = 1.f;
		KPROPERTY(Bool, showActorIcons) = true;
		KPROPERTY(Bool, showFolderColors) = true;

		// ---- Selection
		KPROPERTY(Bool, revealSelection) = true;
		KPROPERTY(Bool, focusOnDoubleClick) = true;

		// ---- Navigation
		KPROPERTY(Bool, rememberState) = true;
		KPROPERTY(Bool, smoothScrolling) = true;
		KPROPERTY_RANGE(Float, scrollSpeed, 0.25f, 4.f) = 1.f;

		// ---- Drag and drop
		KPROPERTY_RANGE(Float, autoExpandDelay, 0.f, 3.f) = 0.7f;
		KPROPERTY_RANGE(Float, autoScrollSpeed, 100.f, 3000.f) = 900.f;
		KPROPERTY(Bool, keepLocalOffset) = false;

		// ---- Animation
		KPROPERTY(Bool, animations) = true;

		// ---- Columns

		KPROPERTY(Bool, showClass) = false;
		KPROPERTY(Bool, showComponents) = false;
		KPROPERTY(Bool, showTags) = false;
		KPROPERTY(Bool, showActive) = false;
		KPROPERTY(Bool, showNetwork) = false;
		KPROPERTY_RANGE(Float, classWidth, 40.f, 400.f) = 110.f;
		KPROPERTY_RANGE(Float, componentsWidth, 40.f, 400.f) = 130.f;
		KPROPERTY_RANGE(Float, tagsWidth, 40.f, 400.f) = 120.f;
		KPROPERTY_RANGE(Float, networkWidth, 40.f, 200.f) = 70.f;

		KTOOLTIP(rowPadding, "Space added to the text height of each line, in pixels (0: compact, 16: airy).");
		KTOOLTIP(indentation, "How far a child line is pushed right, in text heights (1: one text height per level).");
		KTOOLTIP(showActorIcons, "The small symbol before each actor's name (camera, light, sound, sprite...). Off: names only.");
		KTOOLTIP(showFolderColors, "Folders drawn in the color chosen with Set Folder Color. Off: all folders in the theme's folder color.");
		KTOOLTIP(revealSelection, "An actor selected elsewhere (Viewport, Command palette) opens its folders and parents here and the list scrolls to it.");
		KTOOLTIP(focusOnDoubleClick, "A double click on an actor frames it in the Viewport.");
		KTOOLTIP(rememberState, "Each scene remembers its closed lines, search, filters, sort and scroll (a personal file in Saved/Editor/Outliner). Off: nothing is read nor written.");
		KTOOLTIP(smoothScrolling, "The mouse wheel and the moves to a selection glide instead of jumping. Dragging the scrollbar stays immediate. Off with Reduced Motion.");
		KTOOLTIP(scrollSpeed, "Distance of one notch of the mouse wheel, in lines times three (1: as usual).");
		KTOOLTIP(autoExpandDelay, "While dragging, a closed line the mouse rests on opens after this many seconds. 0: never.");
		KTOOLTIP(autoScrollSpeed, "While dragging near the top or bottom edge, the list scrolls this many pixels a second (at the very edge).");
		KTOOLTIP(keepLocalOffset, "Dropping an actor on another: off = it keeps its place in the world (Alt: keeps its offset instead); on = the opposite.");
		KTOOLTIP(animations, "Short transitions of the Outliner: hover, selection, opening arrows, a flash on what was just created or moved. Also needs Settings > Editor > Animations. Actions never wait for them.");
		KTOOLTIP(showClass, "Column: the class of each actor or widget.");
		KTOOLTIP(showComponents, "Column: how many components each actor has, and their classes.");
		KTOOLTIP(showTags, "Column: the gameplay tags of each actor (its GameplayTagComponent).");
		KTOOLTIP(showActive, "Column: Active, the game's own on / off (saved in the scene, seen by the game). Not the eye of the editor.");
		KTOOLTIP(showNetwork, "Column: \"Synced\" when the actor has a NetworkSyncComponent.");
		KTOOLTIP(classWidth, "Width of the Class column, in pixels (or drag its left edge in the Outliner header).");
		KTOOLTIP(componentsWidth, "Width of the Components column, in pixels.");
		KTOOLTIP(tagsWidth, "Width of the Tags column, in pixels.");
		KTOOLTIP(networkWidth, "Width of the Network column, in pixels.");

		KMETA(rowPadding, .Category("Appearance"));
		KMETA(indentation, .Category("Appearance"));
		KMETA(showActorIcons, .Category("Appearance"));
		KMETA(showFolderColors, .Category("Appearance"));
		KMETA(revealSelection, .Category("Selection"));
		KMETA(focusOnDoubleClick, .Category("Selection"));
		KMETA(rememberState, .Category("Navigation"));
		KMETA(smoothScrolling, .Category("Navigation").Keywords("motion scroll wheel"));
		KMETA(scrollSpeed, .Category("Navigation").Keywords("scroll wheel"));
		KMETA(autoExpandDelay, .Category("Drag and drop"));
		KMETA(autoScrollSpeed, .Category("Drag and drop"));
		KMETA(keepLocalOffset, .Category("Drag and drop").Keywords("parent attach world local"));
		KMETA(animations, .Category("Animation").Keywords("motion gamefeel"));
		KMETA(showClass, .Category("Columns"));
		KMETA(showComponents, .Category("Columns"));
		KMETA(showTags, .Category("Columns"));
		KMETA(showActive, .Category("Columns"));
		KMETA(showNetwork, .Category("Columns"));
		KMETA(classWidth, .Category("Columns"));
		KMETA(componentsWidth, .Category("Columns"));
		KMETA(tagsWidth, .Category("Columns"));
		KMETA(networkWidth, .Category("Columns"));
	};
}
