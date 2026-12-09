#include "EditorContext.h"
#include "EditorTools.h"
#include "EditorPanels.h"
#include "EditorWidgets.h"
#include "EditorThumbnails.h"
#include "Reflection/Reflection.h"
#include "Graphics/Resources/Animation.h"
#include "UI/Widgets/Widget.h"
#include "Actors/Actor.h"
#include "Components/InputComponent.h"
#include "Managers/InputManager.h"
#include "Graphics/Shapes/ShapeAssets.h"
#include "Graphics/Shaders/ShaderMaterial.h"
#include "EditorTheme.h"
#include "GameplayTagWidgets.h"
#include "Components/GameplayTagComponent.h"
#include <imgui.h>
#include <algorithm>
#include <functional>
#include "InspectorInternal.h"
#include "EditorIcons.h"
#include "InspectorSearch.h"
#include <imgui_internal.h>
#include "Shortcuts.h"

using namespace Krampus;

// The tools some components add under their properties: the material (shader parameters), the first animation.
namespace Krampus::InspectorInternal
{
	// Material: the shader of what is drawn, and its parameters (read from the shader file: the Inspector shows what it declares).
	void DrawMaterial(EditorContext& _context, IShaded& _shaded)
	{
		ShaderMaterial& _material = _shaded.material;
		ImGui::SeparatorText("Material");
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::BeginCombo("##shader", _material.shader.empty() ? "(no shader)" : _material.shader.c_str(), ImGuiComboFlags_HeightLarge))
		{
			if (ImGui::Selectable("(no shader)", _material.shader.empty())) { if (g_recordEdits) _context.history.Record(_context, "Set shader"); _material.shader.clear(); }
			for (const std::string& _name : ShaderLibrary::List())
				if (ImGui::Selectable(_name.c_str(), _name == _material.shader)) { if (g_recordEdits) _context.history.Record(_context, "Set shader"); _material.shader = _name; }
			ImGui::EndCombo();
		}
		EditorUI::Tooltip("The shader that draws this component (Content/Shaders). Its parameters are listed below.");
		if (_material.shader.empty()) return;

		const ShaderAsset* _asset = ShaderLibrary::Get(_material.shader);
		if (!_asset) { ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "No file %s", ShaderLibrary::FragmentPath(_material.shader).generic_string().c_str()); return; }
		if (!_asset->IsReady())
		{
			ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleError), "Does not compile (drawn without it)");
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", _asset->error.c_str());
		}
		for (const ShaderParam& _param : _asset->params)
		{
			std::string _value = _material.ValueOf(_param);
			if (DrawShaderParam(_param, _value))
			{
				if (g_recordEdits) _context.history.Record(_context, "Edit material", "material." + std::to_string(reinterpret_cast<std::uintptr_t>(&_shaded)) + "." + _param.name);
				_material.values[_param.name] = _value;
			}
		}
		const float _half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
		if (ImGui::Button("Open in Shader Editor", ImVec2(_half, 0.f))) OpenShaderEditor(_material.shader);
		ImGui::SameLine();
		ImGui::BeginDisabled(_material.values.empty());
		if (ImGui::Button("Default values", ImVec2(-1.f, 0.f))) { if (g_recordEdits) _context.history.Record(_context, "Reset material"); _material.values.clear(); }
		ImGui::EndDisabled();
	}

	// Animation components: the list of their animations is edited in the Animation Editor; here one is picked as the starting one.
	void DrawStartAnimation(IGameObject& _component)
	{
		const ClassInfo* _class = ClassRegistry::Find(_component.ClassName());
		if (!_class) return;
		const PropertyInfo* _list = nullptr;
		const PropertyInfo* _start = nullptr;
		for (const PropertyInfo* _property : _class->GetProperties())
		{
			if (_property->name == "animations") _list = _property;
			else if (_property->name == "startAnimation") _start = _property;
		}
		if (!_list || !_start) return;

		const std::vector<AnimationClip> _clips = AnimationClips::Decode(std::get<std::string>(_list->get(&_component)));
		const std::string _current = std::get<std::string>(_start->get(&_component));
		const std::string _shown = _clips.empty() ? "(no animation)" : (_current.empty() ? _clips.front().name + " (first)" : _current);

		if (ImGui::BeginCombo("Start animation", _shown.c_str()))
		{
			for (const AnimationClip& _clip : _clips)
			{
				const std::string _name = _clip.name;
				if (!ImGui::Selectable(_name.c_str(), _name == _current)) continue;
				RecordEdit("Edit startAnimation", KeyOf(&_component, "startAnimation"));
				_start->set(&_component, PropertyValue(_name));
			}
			ImGui::EndCombo();
		}
		EditorUI::Tooltip("The animation shown first (the clips are made in the Animation Editor).");
	}
}
