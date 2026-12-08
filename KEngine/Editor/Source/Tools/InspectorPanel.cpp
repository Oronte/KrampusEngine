#include "EditorContext.h"
#include "EditorPanels.h"
#include "EditorWidgets.h"
#include "EditorThumbnails.h"
#include "InputEditorInternal.h"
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
#include "InspectorInternal.h"
#include "EditorAssets.h"

using namespace Krampus;
using namespace Krampus::InspectorInternal;

namespace Krampus::InspectorInternal
{
	bool g_recordEdits = true;
	bool g_propertyEdited = false;	// set by DrawProperty, read by DrawObjectProperties
	EditorContext* g_historyContext = nullptr;	// set while the Inspector draws: its edits can be undone (the Settings page edits no scene object)

	void RecordEdit(const std::string& _label, const std::string& _key)
	{
		if (g_historyContext && g_recordEdits) g_historyContext->history.Record(*g_historyContext, _label, _key);
	}

	std::string KeyOf(const void* _object, const std::string& _what)
	{
		return std::to_string(reinterpret_cast<std::uintptr_t>(_object)) + "." + _what;
	}

	std::string ValueText(const PropertyValue& _value)
	{
		return std::visit([](const auto& _v) -> std::string
		{
			using V = std::decay_t<decltype(_v)>;
			if constexpr (std::is_same_v<V, bool>)			return _v ? "true" : "false";
			else if constexpr (std::is_same_v<V, int>)		return std::to_string(_v);
			else if constexpr (std::is_same_v<V, float>)	return std::to_string(_v);
			else if constexpr (std::is_same_v<V, std::string>) return "\"" + _v + "\"";
			else if constexpr (std::is_same_v<V, FVector2>)	return "(" + std::to_string(_v.x) + ", " + std::to_string(_v.y) + ")";
			else										return "rgba(" + std::to_string(_v.r) + ", " + std::to_string(_v.g) + ", " + std::to_string(_v.b) + ", " + std::to_string(_v.a) + ")";
		}, _value);
	}

	// ---- Right click on a property: Copy, Paste, Reset to default.
	namespace {
	struct PropertyMenuState
	{
		bool			hasCopy		= false;
		PropertyType	copyType	= PropertyType::Bool;
		size_t			copyNames	= 0;	// an Enum or Flags value only goes to one with as many names
		PropertyValue	copy;
		// Values of a fresh object of each class (as + Add Actor / Add Component / Add Widget makes it), read once.
		std::unordered_map<std::string, std::unordered_map<std::string, PropertyValue>>	defaults;
	} propertyMenu;

	// Spawns a throwaway object of the class in the level, reads its values and destroys it at once (never saved, never in the undo).
	const std::unordered_map<std::string, PropertyValue>* DefaultsOf(IGameObject& _object)
	{
		const std::string _class = _object.ClassName();
		if (const auto _known = propertyMenu.defaults.find(_class); _known != propertyMenu.defaults.end()) return &_known->second;
		const ClassInfo* _info = ClassRegistry::Find(_class);
		Level* _level = g_historyContext ? g_historyContext->GetLevel() : nullptr;
		if (!_info || !_level || g_historyContext->playing) return nullptr;

		IGameObject* _fresh = nullptr;
		Actor* _holder = nullptr;
		Widget* _widget = nullptr;
		if (_info->factory)
			_fresh = _holder = _info->factory(_level);
		else if (_info->componentFactory)
		{
			const ClassInfo* _empty = ClassRegistry::Find("EmptyActor");
			if (_empty && _empty->factory && (_holder = _empty->factory(_level))) _fresh = _info->componentFactory(_holder);
		}
		else if (_info->widgetFactory)
			_fresh = _widget = _info->widgetFactory(_level);

		std::unordered_map<std::string, PropertyValue> _values;
		if (_fresh)
			for (const PropertyInfo* _property : _info->GetProperties())
				if (!_property->IsReference()) _values[_property->name] = _property->get(_fresh);
		if (_holder) _holder->Destroy();
		if (_widget) _widget->Destroy();
		if (!_fresh) return nullptr;
		LOG(VerbosityType::Verbose, "Inspector: default values of " + _class + " read");
		return &(propertyMenu.defaults[_class] = std::move(_values));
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

	/// <returns>True when the value was changed (pasted or reset).</returns>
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
		ImGui::EndPopup();
		return _changed;
	}
	}

	// ---- Event lists (like Unity events): which function of which object is called when something happens.
	// The files of the Content browser a property takes when one is dropped on it (none: it takes no file).
	std::vector<std::string> DropExtensionsOf(const PropertyInfo& _property)
	{
		switch (_property.type)
		{
		case PropertyType::Texture:			return { ".png", ".jpg", ".jpeg", ".gif", ".bmp", ".tga", ".psd", ".hdr", ".pic", ".pnm" };
		case PropertyType::Font:			return { ".ttf", ".otf" };
		case PropertyType::Sound:			return { ".wav", ".mp3" };
		case PropertyType::Scene:			return { ".ka7" };
		case PropertyType::Shape:			return { ".kshape" };
		case PropertyType::Curve:
		case PropertyType::CurveVector:
		case PropertyType::CurveColor:		return { ".kcurve" };
		case PropertyType::InputContexts:	return { ".kinputcontext" };
		case PropertyType::Asset:			return _property.flagNames.empty() ? std::vector<std::string>() : std::vector<std::string>{ _property.flagNames[0] };
		default:							return { };
		}
	}

	void DrawProperty(const PropertyInfo& _property, IGameObject& _object)
	{
		PropertyValue _value = _property.get(&_object);
		bool _changed = false;
		const bool _limited = _property.min != _property.max;

		ImGui::BeginGroup();	// the whole property, for its tooltip
		ImGui::BeginDisabled(_property.readOnly);
		switch (_property.type)
		{
		case PropertyType::Bool:
			_changed = ImGui::Checkbox(_property.name.c_str(), &std::get<bool>(_value));
			break;
		case PropertyType::Int:
			_changed = ImGui::DragInt(_property.name.c_str(), &std::get<int>(_value), 1.f,
				static_cast<int>(_property.min), static_cast<int>(_property.max));
			break;
		case PropertyType::Float:
			_changed = _limited
				? EditorUI::SliderFloat(_property.name.c_str(), &std::get<float>(_value), _property.min, _property.max)
				: ImGui::DragFloat(_property.name.c_str(), &std::get<float>(_value), 0.1f);
			break;
		case PropertyType::String:
		{
			char _buffer[256];
			std::snprintf(_buffer, sizeof(_buffer), "%s", std::get<std::string>(_value).c_str());
			// Applied on Enter or when the field loses focus, so a path is not loaded at every keystroke.
			const bool _edited = ImGui::InputText(_property.name.c_str(), _buffer, sizeof(_buffer), ImGuiInputTextFlags_EnterReturnsTrue);
			if (_edited || ImGui::IsItemDeactivatedAfterEdit())
			{
				std::get<std::string>(_value) = _buffer;
				_changed = true;
			}
			break;
		}
		case PropertyType::MessageBindings:
			_changed = DrawInputBindings(_property, _object, std::get<std::string>(_value), true);
			break;
		case PropertyType::InputBindings:
			_changed = DrawInputBindings(_property, _object, std::get<std::string>(_value));
			break;
		case PropertyType::Events:
			_changed = DrawEventList(_property, _object, std::get<std::string>(_value));
			break;
		case PropertyType::GameplayTag:
			_changed = DrawGameplayTagPicker(_property.name.c_str(), std::get<std::string>(_value));
			break;
		case PropertyType::GameplayTagContainer:
			_changed = DrawGameplayTagContainerEditor(_property.name.c_str(), std::get<std::string>(_value));
			break;
		case PropertyType::GameplayTagQuery:
			_changed = DrawGameplayTagQueryEditor(_property.name.c_str(), std::get<std::string>(_value));
			break;
		case PropertyType::Enum:
		{
			int& _index = std::get<int>(_value);
			const int _total = static_cast<int>(_property.flagNames.size());
			const char* _current = (_index >= 0 && _index < _total) ? _property.flagNames[_index].c_str() : "?";
			if (ImGui::BeginCombo(_property.name.c_str(), _current))
			{
				for (int _i = 0; _i < _total; ++_i)
				{
					if (ImGui::Selectable(_property.flagNames[_i].c_str(), _i == _index))
					{
						_index = _i;
						_changed = true;
					}
				}
				ImGui::EndCombo();
			}
			break;
		}
		case PropertyType::Scene:
			_changed = DrawScenePicker(_property.name.c_str(), std::get<std::string>(_value));
			break;
		case PropertyType::Flags:
			_changed = DrawFlags(_property, std::get<int>(_value));
			break;
		case PropertyType::Texture:
			// A name in flagNames: the property may be empty, shown with that name (a particle without texture is a soft dot).
			_changed = DrawAssetPicker(_property.name.c_str(), std::get<std::string>(_value), AssetKind::Texture, _property.flagNames.empty() ? nullptr : _property.flagNames[0].c_str());
			break;
		case PropertyType::Font:
			_changed = DrawAssetPicker(_property.name.c_str(), std::get<std::string>(_value), AssetKind::Font);
			break;
		case PropertyType::Sound:
			_changed = DrawAssetPicker(_property.name.c_str(), std::get<std::string>(_value), AssetKind::Sound);
			break;
		case PropertyType::Shape:
			_changed = DrawShapePicker(_property.name.c_str(), std::get<std::string>(_value));
			break;
		case PropertyType::Curve:
		case PropertyType::CurveVector:
		case PropertyType::CurveColor:
			_changed = DrawCurvePicker(_property.name.c_str(), std::get<std::string>(_value), _property.type == PropertyType::Curve ? CurveType::Float
				: _property.type == PropertyType::CurveVector ? CurveType::Vector : CurveType::LinearColor);
			break;
		case PropertyType::InputContexts:
			_changed = InputEditor::DrawContextsPicker(_property.name.c_str(), std::get<std::string>(_value));
			break;
		case PropertyType::Asset:
			if (g_historyContext && !_property.flagNames.empty())
				_changed = DrawFilePicker(*g_historyContext, _property.name.c_str(), std::get<std::string>(_value), _property.flagNames[0].c_str(), _property.flagNames.size() > 1 ? _property.flagNames[1].c_str() : "(none)");
			break;
		case PropertyType::ActorRef:
		case PropertyType::ComponentRef:
			_changed = DrawReferencePicker(_property, _object, std::get<std::string>(_value));
			break;
		case PropertyType::Vector2:
		{
			FVector2& _vector = std::get<FVector2>(_value);
			float _components[2] = { _vector.x, _vector.y };
			if (ImGui::DragFloat2(_property.name.c_str(), _components, 0.1f))
			{
				_vector = FVector2(_components[0], _components[1]);
				_changed = true;
			}
			break;
		}
		case PropertyType::Color:
		{
			Color& _color = std::get<Color>(_value);
			float _components[4] = { _color.r / 255.f, _color.g / 255.f, _color.b / 255.f, _color.a / 255.f };
			if (ImGui::ColorEdit4(_property.name.c_str(), _components))
			{
				_color = Color(
					static_cast<std::uint8_t>(_components[0] * 255.f + 0.5f), static_cast<std::uint8_t>(_components[1] * 255.f + 0.5f),
					static_cast<std::uint8_t>(_components[2] * 255.f + 0.5f), static_cast<std::uint8_t>(_components[3] * 255.f + 0.5f));
				_changed = true;
			}
			break;
		}
		}
		ImGui::EndDisabled();
		ImGui::EndGroup();

		// A file of the Content browser dropped on a property of its kind.
		if (const std::vector<std::string> _extensions = DropExtensionsOf(_property); !_extensions.empty() && !_property.readOnly)
			if (std::string _dropped; AcceptAssetDrop(_dropped, _extensions))
			{
				std::string& _text = std::get<std::string>(_value);
				if (_property.type == PropertyType::InputContexts) _text = _text.empty() ? _dropped : _text + ", " + _dropped;	// a list: added
				else _text = _dropped;
				_changed = true;
			}

		// Over the first line only: an open event list or tag list must not be covered by it while it is edited.
		if (!_property.tooltip.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)
			&& ImGui::GetIO().MousePos.y < ImGui::GetItemRectMin().y + ImGui::GetFrameHeightWithSpacing())
			EditorUI::ShowTooltip(_property.tooltip.c_str());
		if (DrawPropertyMenu(_property, _object, _value)) _changed = true;

		if (_changed && !_property.readOnly)
		{
			g_propertyEdited = true;
			RecordEdit("Edit " + _property.name, KeyOf(&_object, _property.name));
			LOG(VerbosityType::Verbose, "Inspector: " + _object.GetName() + "." + _property.name + " = " + ValueText(_value));
			_property.set(&_object, _value);
		}
	}

	void DrawProperties(IGameObject& _object)
	{
		const ClassInfo* _class = ClassRegistry::Find(_object.ClassName());
		if (!_class) return;

		for (const PropertyInfo* _property : _class->GetProperties())
		{
			if (_property->visible && !_property->visible(&_object)) continue;	// e.g. the radius of a rectangle
			DrawProperty(*_property, _object);
		}
	}

	// A child shows (and edits) its place in its parent, like the gizmo moves it in the world.
	void DrawTransform(ITransformable& _actor)
	{
		const bool _local = _actor.HasParentTransform();
		Transform _transform = _actor.GetLocalTransform();
		if (_local) ImGui::TextDisabled("In the parent (local)");

		float _positionValues[2] = { _transform.position.x, _transform.position.y };
		if (ImGui::DragFloat2("Position", _positionValues, 0.5f))
		{
			RecordEdit("Move", KeyOf(&_actor, "position"));
			_transform.position = FVector2(_positionValues[0], _positionValues[1]);
			_actor.SetLocalTransform(_transform);
		}
		// Attached to a parent, the values are in the parent: the tooltip also gives the place in the world.
		const std::string _world = _local ? std::format("\nIn the world: {:.1f}, {:.1f}, rotation {:.1f}", _actor.GetPosition().x, _actor.GetPosition().y,
			static_cast<float>(_actor.GetRotation().ToDegrees())) : std::string();
		EditorUI::Tooltip(("Position in pixels (x right, y down)" + std::string(_local ? ", from the parent." : ".") + _world).c_str());

		float _rotation = _transform.rotation.ToDegrees();
		if (ImGui::DragFloat("Rotation", &_rotation, 0.5f))
		{
			RecordEdit("Rotate", KeyOf(&_actor, "rotation"));
			_transform.rotation = Angle::FromDegrees(_rotation);
			_actor.SetLocalTransform(_transform);
		}
		EditorUI::Tooltip(("Rotation in degrees, clockwise (0 = facing right)" + std::string(_local ? ", added to the parent's." : ".") + _world).c_str());

		float _scaleValues[2] = { _transform.scale.x, _transform.scale.y };
		if (ImGui::DragFloat2("Scale", _scaleValues, 0.01f))
		{
			RecordEdit("Scale", KeyOf(&_actor, "scale"));
			_transform.scale = FVector2(_scaleValues[0], _scaleValues[1]);
			_actor.SetLocalTransform(_transform);
		}
		EditorUI::Tooltip(("Size multiplier on x and y (1 = normal, -1 = mirrored). The components and the children are scaled too." + _world).c_str());
	}
}

bool Krampus::DrawObjectProperties(IGameObject& _object)
{
	g_propertyEdited = false;
	DrawProperties(_object);
	return g_propertyEdited;
}
