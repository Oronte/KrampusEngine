#pragma once
#include "Core/Settings.h"
#include "Reflection/Reflection.h"

namespace Krampus
{
	/// <summary>
	/// Preferences of the Inspector. Saved next to EditorSettings in Settings/Editor/EditorSettings.cfg, under [InspectorSettings].
	/// Personal and editor only: the scene and the game never see them.
	/// </summary>
	class InspectorSettings : public SettingsSection
	{
		KCLASS(InspectorSettings, IGameObject)

	public:
		const char* Title() const override { return "Inspector"; }
		const char* Description() const override { return "What the Inspector shows and how: the list of components, the sections, the tools, the C++ names. Editor only: the game never sees them."; }

		KPROPERTY(Bool, showAllComponents) = true;
		KPROPERTY_RANGE(Int, componentListRows, 3, 20) = 7;
		KPROPERTY(Bool, categoriesOpen) = true;
		KPROPERTY(Bool, showComponentTools) = true;
		KPROPERTY(Bool, showCppNames) = true;
		KPROPERTY(Bool, showStatusBar) = true;
		KPROPERTY(Bool, animations) = true;

		KTOOLTIP(showAllComponents, "On: the actor and all its components one under the other, a click in the list scrolls to one. Off: only the one picked in the list. Same as Show all in the Inspector.");
		KTOOLTIP(componentListRows, "How many lines the list of components shows before it scrolls.");
		KTOOLTIP(categoriesOpen, "The groups of properties (Body, Movement...) start open. Off: they start closed and open with a click. Groups already opened or closed keep their state.");
		KTOOLTIP(showComponentTools, "The tools under some components: preview of particles and sounds, computed mass, material, editors to open.");
		KTOOLTIP(showCppNames, "The C++ names: in the help of each property (\"C++: gravityScale\") and the class on the right of each component of the list.");
		KTOOLTIP(animations, "Short transitions of the Inspector: a glide to the component picked in the list, a fading highlight on what Paste, Reset or a menu just changed. Also needs Settings > Editor > Animations. Actions never wait for them.");
		KTOOLTIP(showStatusBar, "The line at the bottom of the Inspector: how many are selected, how many properties the search finds.");
	};
}
