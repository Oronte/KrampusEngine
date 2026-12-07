#pragma once
#include "EditorContext.h"
#include "Input/InputAsset.h"
#include <imgui.h>

// Shared by the Input Mapping Editor (InputMappingEditor*.cpp), the Input Debugger and the Inspector's context picker.
namespace Krampus::InputEditor
{
	/// <returns>"Keys", "Mouse" or "Pad": the device of a source (empty for an invalid one).</returns>
	const char* DeviceTag(const InputSource& _source);

	/// <summary>A small tag of the source's device, then its text ("Key.Space"). Red "(none)" for an invalid source.</summary>
	void SourceLabel(const InputSource& _source);

	/// <summary>A stick: the circle, the dead zone (filled), the value (a dot), in a square of _size pixels at the cursor.</summary>
	void DrawStick(const FVector2& _value, const Float _deadZone, const float _size);

	/// <summary>One axis as a bar from _min to _max (a trigger 0..1, an axis -1..1), with the dead zone shaded.</summary>
	void DrawAxisBar(const Float _value, const Float _min, const Float _max, const Float _deadZone, const float _width);

	/// <summary>
	/// The response of a chain of modifiers: input magnitude 0..1 on X, output on Y (a fresh memory per point: Smoothing
	/// shows as a straight line). _marker >= 0: a dot at that input.
	/// </summary>
	void DrawResponse(const std::vector<std::shared_ptr<const InputModifier>>& _modifiers, const InputValueType _type, const ImVec2& _size, const Float _marker = -1.f);

	/// <summary>A copy of a trigger or modifier (same kind and parameters) that can be changed.</summary>
	template<typename T>
	std::unique_ptr<T> Clone(const T& _extension)
	{
		std::unique_ptr<T> _copy = T::Registry::Create(_extension.GetKindName());
		if (!_copy) return nullptr;
		std::vector<std::string> _parts;
		for (const auto& [_name, _value] : _extension.GetParamTexts()) _parts.push_back(_name + "=" + _value);
		_copy->ParseParams(_parts, nullptr);
		return _copy;
	}

	/// <summary>
	/// The parameters of a trigger or modifier as widgets (each with its tooltip). A "curve" parameter gets a Curve Editor button.
	/// _id: a unique id for this list. Returns true when one changed.
	/// </summary>
	bool DrawParams(InputExtension& _extension, const char* _id);

	/// <summary>The Inspector's InputContexts property: the names, a "+" list of Content/Input contexts, "x" to remove one.</summary>
	bool DrawContextsPicker(const char* _label, std::string& _contexts);
}
