#pragma once
#include "EditorContext.h"
#include "Reflection/Reflection.h"
#include <string>
#include <vector>
#include <functional>
#include <filesystem>
#include <imgui.h>

// What the files InspectorPanel*.cpp share (one Inspector, split in several files to stay readable).
namespace Krampus { class IShaded; class InspectorSettings; }

namespace Krampus::InspectorInternal
{
	enum class AssetKind { Texture, Font, Sound };

	extern bool g_propertyEdited;				// set by DrawProperty, read by DrawObjectProperties
	/// <returns>The Inspector's preferences (Settings > Editor > Inspector); their defaults outside the Inspector panel.</returns>
	const InspectorSettings& InspectorPrefs();

	// Motion (InspectorMotion.cpp): a fading highlight on what an action changed, a gliding scroll to a section.
	void Flash(const std::string& _key);
	void DrawFlash(const std::string& _key, const ImVec2& _min, const ImVec2& _max);
	/// <summary>Brings the cursor's place to the top of the window (gliding when animations are on).</summary>
	void ScrollHere();
	/// <summary>Every frame, in the window ScrollHere was called in, after its content.</summary>
	void UpdateScroll();
	extern EditorContext* g_historyContext;		// set while the Inspector draws: its edits can be undone
	extern bool g_recordEdits;					// false while an asset window draws an object that is not in the scene

	void RecordEdit(const std::string& _label, const std::string& _key = "");
	std::string KeyOf(const void* _object, const std::string& _what);
	std::string Lower(std::string _text);

	// InspectorPickers.cpp
	bool DrawAssetPicker(const char* _label, std::string& _path, const AssetKind& _kind, const char* _emptyChoice = nullptr);
	bool DrawShapePicker(const char* _label, std::string& _shape);
	bool DrawCurvePicker(const char* _label, std::string& _curve, CurveType _type);
	bool DrawScenePicker(const char* _label, std::string& _scene);
	bool DrawFlags(const PropertyInfo& _property, int& _bits);

	// InspectorEvents.cpp
	bool DrawEventList(const PropertyInfo& _property, IGameObject& _owner, std::string& _text, bool _eventValue = false);
	bool DrawInputBindings(const PropertyInfo& _property, IGameObject& _owner, std::string& _text, bool _messages = false);
	bool DrawReferencePicker(const PropertyInfo& _property, IGameObject& _owner, std::string& _text);
	/// <summary>One property of _object: its field, label, menu, validation; an edit is recorded and applied (InspectorPanel.cpp).</summary>
	void DrawProperty(const PropertyInfo& _property, IGameObject& _object);
	/// <summary>KPROPERTY(std::vector<...>): the list and its elements (InspectorArrays.cpp). _text is the list's value.</summary>
	/// <returns>True when the list changed.</returns>
	bool DrawArray(const PropertyInfo& _property, IGameObject& _object, std::string& _text, const char* _label, const bool& _locked);

	// InspectorMaterial.cpp: the shader and its parameters of what is drawn, the first animation of an animated sprite.
	void DrawMaterial(EditorContext& _context, IShaded& _shaded);
	void DrawStartAnimation(IGameObject& _component);

	// InspectorAddComponent.cpp: the Add Component button and its popup. Returns the class to add, or null.
	ClassInfo* DrawComponentPicker(const std::vector<ClassInfo*>& _classes, const std::function<bool(const ClassInfo&)>& _isPresent);

	/// <summary>The property search of the Inspector while it draws (nullptr otherwise: the Settings window and asset windows).</summary>
	struct PropertySearch
	{
		std::vector<std::string>	words;		// InspectorSearch::Words of the search field
		int							shown	= 0;	// properties drawn this frame (matches)
		std::string					idSuffix;	// added to the ids of open/closed sections: their state while searching is kept apart
	};
	extern PropertySearch* g_search;

	void DrawTransform(ITransformable& _actor);
	// InspectorWidgets.cpp: number fields that take calculations (a click types, Ctrl+click too), axes, colors, the transform.
	bool DragNumber(const char* _id, double& _value, float _speed, double _min, double _max, const char* _format, bool _integer);
	/// <summary>_count fields side by side (X, Y... with the gizmo's axis colors), as wide as one item minus _rightReserve. No label: DrawLabel.</summary>
	bool DragAxes(const char* _label, double* _values, int _count, float _speed, double _min, double _max, const char* _format, bool _integer, float _rightReserve = 0.f, const bool* _mixedAxes = nullptr);
	/// <summary>True when the last DragNumber change was a drag (not a typed value): an edit of several objects is then relative.</summary>
	extern bool g_numberDragged;
	/// <summary>Multi-selection: the same object (same class) on the other selected actors, while their common sections draw.</summary>
	extern std::vector<IGameObject*> g_peers;
	void DrawLabel(const char* _label);
	bool DrawColorField(const char* _label, Color& _color);

	// InspectorAssets.cpp: properties that name a file of Content.
	/// <returns>The file _value names (one of _extensions, the kinds' folders), or an empty path when there is none.</returns>
	std::filesystem::path FileOfAssetValue(const std::string& _value, const std::vector<std::string>& _extensions);
	/// <returns>True when a texture, font, sound or asset property names a file that does not exist.</returns>
	bool IsMissingAsset(const PropertyInfo& _property, const std::string& _value);
	/// <summary>The property menu's entries for files: use the one selected in the Content browser, show it there, clear.</summary>
	bool DrawAssetMenuItems(const PropertyInfo& _property, std::string& _value);

	// InspectorPanel.cpp
	/// <returns>The extensions of the files a property takes (dropped from the Content browser), none for other properties.</returns>
	std::vector<std::string> DropExtensionsOf(const PropertyInfo& _property);
	/// <returns>False when the values of a new object of its class cannot be read (Play, no level). References are left as they are.</returns>
	bool ResetToDefaults(IGameObject& _object);
	std::string ValueText(const PropertyValue& _value);
	/// <summary>The right click menu of a property (InspectorPropertyMenu.cpp).</summary>
	/// <returns>True when it changed _value.</returns>
	bool DrawPropertyMenu(const PropertyInfo& _property, IGameObject& _object, PropertyValue& _value);
	void DrawProperties(IGameObject& _object);
	/// <returns>How many properties of _object the search finds (all of them without a search).</returns>
	int CountMatches(IGameObject& _object);
	/// <returns>True when the search finds the Transform section (position, rotation, scale), or there is no search.</returns>
	bool TransformMatches(IGameObject& _object);
	/// <returns>True when a property of _object reports a problem (PropertyInfo::validate): the component list shows it.</returns>
	bool HasProblem(IGameObject& _object);
}
