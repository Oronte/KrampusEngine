#include "EditorContext.h"
#include "EditorWidgets.h"
#include "Reflection/Reflection.h"
#include "UI/Widgets/Widget.h"
#include "Actors/Actor.h"
#include "InspectorInternal.h"
#include <imgui.h>
#include <unordered_map>

using namespace Krampus;
using namespace Krampus::InspectorInternal;

// The right click menu of a property (Copy, Paste, Reset to default, the asset items) and the default values of each class.
namespace Krampus::InspectorInternal
{
	// ---- Right click on a property: Copy, Paste, Reset to default.
	namespace {
	struct PropertyMenuState
	{
		bool			hasCopy		= false;
		PropertyType	copyType	= PropertyType::Bool;
		size_t			copyNames	= 0;	// an Enum or Flags value only goes to one with as many names
		PropertyValue	copy;
	} propertyMenu;

	// The values of the first object of the class made in this session (ClassDefaults, read by the engine just after its Construct).
	const std::unordered_map<std::string, PropertyValue>* DefaultsOf(IGameObject& _object)
	{
		return ClassDefaults::Find(_object.ClassName());
	}

	/// <returns>True when the property gets the menu: its editor has no right click of its own and its value can be copied.</returns>
	bool HasPropertyMenu(const PropertyInfo& _property)
	{
		switch (_property.type)
		{
		case PropertyType::Events: case PropertyType::InputBindings: case PropertyType::MessageBindings:
		case PropertyType::GameplayTag: case PropertyType::GameplayTagContainer: case PropertyType::GameplayTagQuery:
		case PropertyType::ActorRef: case PropertyType::ComponentRef:
			return false;
		default:
			return true;
		}
	}
	}

	bool DrawPropertyMenu(const PropertyInfo& _property, IGameObject& _object, PropertyValue& _value)
	{
		if (!HasPropertyMenu(_property) || !ImGui::BeginPopupContextItem(("##propertyMenu" + _property.name).c_str())) return false;
		bool _changed = false;

		if (ImGui::MenuItem("Copy"))
		{
			propertyMenu.hasCopy = true;
			propertyMenu.copyType = _property.type;
			propertyMenu.copyNames = _property.flagNames.size();
			propertyMenu.copy = _value;
			ImGui::SetClipboardText(ValueText(_value).c_str());
		}
		EditorUI::Tooltip("Keeps this value, to paste it on a property of the same type (any object). Also copied as text.");

		const bool _canPaste = propertyMenu.hasCopy && propertyMenu.copyType == _property.type && propertyMenu.copyNames == _property.flagNames.size() && !_property.readOnly;
		if (ImGui::MenuItem("Paste", propertyMenu.hasCopy ? ValueText(propertyMenu.copy).c_str() : nullptr, false, _canPaste))
		{
			_value = propertyMenu.copy;
			_changed = true;
		}
		EditorUI::Tooltip("Puts the copied value here. Only from a property of the same type.");

		if (g_historyContext)
		{
			const PropertyValue* _default = nullptr;
			if (const auto* _defaults = DefaultsOf(_object))
				if (const auto _found = _defaults->find(_property.name); _found != _defaults->end()) _default = &_found->second;
			if (ImGui::MenuItem("Reset to default", _default ? ValueText(*_default).c_str() : nullptr, false, _default && !_property.readOnly))
			{
				_value = *_default;
				_changed = true;
			}
			EditorUI::Tooltip("Back to the value a new object of this class has.");
		}
		if (std::holds_alternative<std::string>(_value) && DrawAssetMenuItems(_property, std::get<std::string>(_value))) _changed = true;
		ImGui::EndPopup();
		return _changed;
	}

	bool ResetToDefaults(IGameObject& _object)
	{
		const ClassInfo* _class = ClassRegistry::Find(_object.ClassName());
		const auto* _defaults = DefaultsOf(_object);
		if (!_class || !_defaults) return false;
		for (const PropertyInfo* _property : _class->GetProperties())
			if (const auto _found = _defaults->find(_property->name); _found != _defaults->end() && !_property->readOnly)
				_property->set(&_object, _found->second);
		return true;
	}
}
