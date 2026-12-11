#include "EditorContext.h"
#include "Core/ContentPath.h"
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
#include "InspectorSettings.h"
#include "EditorAssets.h"
#include "EditorIcons.h"
#include "InspectorSearch.h"
#include "InspectorMultiEdit.h"
#include <imgui_internal.h>
#include <algorithm>

using namespace Krampus;
using namespace Krampus::InspectorInternal;

namespace Krampus::InspectorInternal
{
	bool g_recordEdits = true;
	bool g_propertyEdited = false;	// set by DrawProperty, read by DrawObjectProperties
	const InspectorSettings& InspectorPrefs()
	{
		static const InspectorSettings DEFAULTS;	// only read: no resource behind it
		return g_historyContext && g_historyContext->inspectorSettings ? *g_historyContext->inspectorSettings : DEFAULTS;
	}

	EditorContext* g_historyContext = nullptr;	// set while the Inspector draws: its edits can be undone (the Settings page edits no scene object)
	PropertySearch* g_search = nullptr;
	std::vector<IGameObject*> g_peers;

	// ---- Search: the words of the Inspector's search field against a property, its object ("Physics Component") and its texts.
	namespace {
	std::string SearchContext(IGameObject& _object)
	{
		const std::string _class = ClassNameOf(_object);
		return Reflection::ReadableName(_class) + " " + _class + " " + _object.GetName();
	}

	bool PropertyMatches(const PropertyInfo& _property, const std::string& _context)
	{
		return !g_search || InspectorSearch::Score(g_search->words, Reflection::DisplayNameOf(_property), _property.name,
			_property.category + " " + _property.keywords, _property.tooltip, _context) >= 0;
	}
	}

	int CountMatches(IGameObject& _object)
	{
		const ClassInfo* _class = ClassRegistry::Find(_object.ClassName());
		if (!_class) return 0;
		const std::string _context = SearchContext(_object);
		int _count = 0;
		for (const PropertyInfo* _property : _class->GetProperties())
			if ((!_property->visible || _property->visible(&_object)) && PropertyMatches(*_property, _context)) ++_count;
		return _count;
	}

	bool TransformMatches(IGameObject& _object)
	{
		if (!g_search) return true;
		const std::string _context = SearchContext(_object);
		for (const char* _name : { "Position", "Rotation", "Scale" })
			if (InspectorSearch::Score(g_search->words, _name, _name, "Transform location place angle size", "", _context) >= 0) return true;
		return false;
	}

	bool HasProblem(IGameObject& _object)
	{
		const ClassInfo* _class = ClassRegistry::Find(_object.ClassName());
		if (!_class) return false;
		for (const PropertyInfo* _property : _class->GetProperties())
			if (_property->validate && (!_property->visible || _property->visible(&_object)) && !_property->validate(&_object).text.empty()) return true;
		return false;
	}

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

	// ---- Event lists (like Unity events): which function of which object is called when something happens.
	// The files of the Content browser a property takes when one is dropped on it (none: it takes no file).
	std::vector<std::string> DropExtensionsOf(const PropertyInfo& _property)
	{
		switch (_property.type)
		{
		// The extensions come from the engine's list of kinds (ContentPath), the same the Content browser's types use.
		case PropertyType::Texture:			return ContentPath::ExtensionsOf("Textures");
		case PropertyType::Font:			return ContentPath::ExtensionsOf("Fonts");
		case PropertyType::Sound:			return ContentPath::ExtensionsOf("Audio");
		case PropertyType::Scene:			return ContentPath::ExtensionsOf("Scenes");
		case PropertyType::Shape:			return ContentPath::ExtensionsOf("Shapes");
		case PropertyType::Curve:
		case PropertyType::CurveVector:
		case PropertyType::CurveColor:		return ContentPath::ExtensionsOf("Curves");
		case PropertyType::InputContexts:	return { ".kinputcontext" };
		case PropertyType::Asset:			return _property.flagNames.empty() ? std::vector<std::string>() : std::vector<std::string>{ _property.flagNames[0] };
		default:							return { };
		}
	}

	// The printf format of a number of _property: its decimals (Precision) and its unit.
	std::string NumberFormat(const PropertyInfo& _property, const bool _integer)
	{
		std::string _format = _integer ? "%d" : "%." + std::to_string(_property.precision >= 0 ? std::min(_property.precision, 9) : 3) + "f";
		if (!_property.unit.empty())
		{
			std::string _unit = _property.unit;
			for (size_t _at = _unit.find('%'); _at != std::string::npos; _at = _unit.find('%', _at + 2)) _unit.insert(_at, "%");	// "%" shown as is
			_format += " " + _unit;
		}
		return _format;
	}

	// A number property as a drag field that takes calculations (InspectorWidgets.cpp), its label after it.
	template <typename T>
	bool DragNumberLabeled(const char* _label, T& _number, const PropertyInfo& _property, const char* _format)
	{
		constexpr bool INTEGER = std::is_integral_v<T>;
		double _value = static_cast<double>(_number);
		const bool _changed = DragNumber("##value", _value, _property.step > 0.f ? _property.step : (INTEGER ? 1.f : 0.1f), _property.min, _property.max, _format, INTEGER);
		DrawLabel(_label);
		if (_changed) _number = static_cast<T>(_value);
		return _changed;
	}

	void DrawProperty(const PropertyInfo& _property, IGameObject& _object)
	{
		PropertyValue _value = _property.get(&_object);
		bool _changed = false;
		const float _rowTop = ImGui::GetCursorScreenPos().y;
		const bool _limited = _property.min < _property.max;
		const bool _locked = _property.readOnly || (_property.editable && !_property.editable(&_object));	// EditIf: greyed, still shown
		const std::string _labelText = Reflection::DisplayNameOf(_property);
		const char* _label = _labelText.c_str();	// ids come from PushID(name): the shown name can change without losing state
		const std::string _format = NumberFormat(_property, _property.type == PropertyType::Int);

		// Several objects selected (g_peers: the same object on the others): a value that differs shows as mixed, an edit goes to all.
		std::vector<std::pair<IGameObject*, PropertyValue>> _peerValues;
		bool _mixed = false, _mixedAxes[2] = { false, false };
		for (IGameObject* _peer : g_peers)
		{
			if (_property.visible && !_property.visible(_peer)) continue;
			PropertyValue _peerValue = _property.get(_peer);
			_mixed |= !InspectorMultiEdit::SameValue(_value, _peerValue);
			for (int _axis = 0; _axis < 2; ++_axis) _mixedAxes[_axis] |= InspectorMultiEdit::AxisDiffers(_value, _peerValue, _axis);
			_peerValues.emplace_back(_peer, std::move(_peerValue));
		}
		const PropertyValue _before = _value;
		const std::string _shownFormat = _mixed ? "Multiple Values" : _format;	// a format without % shows that text
		g_numberDragged = false;

		ImGui::PushID(_property.name.c_str());
		ImGui::BeginGroup();	// the whole property, for its tooltip
		ImGui::BeginDisabled(_locked);
		switch (_property.type)
		{
		case PropertyType::Bool:
			if (_mixed) ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, true);	// a dash in the box
			_changed = ImGui::Checkbox(_label, &std::get<bool>(_value));
			if (_mixed) ImGui::PopItemFlag();
			break;
		case PropertyType::Int:
			_changed = _property.widget == PropertyWidget::Slider && _limited
				? EditorUI::SliderInt(_label, &std::get<int>(_value), static_cast<int>(_property.min), static_cast<int>(_property.max), _shownFormat.c_str())
				: DragNumberLabeled(_label, std::get<int>(_value), _property, _shownFormat.c_str());
			break;
		case PropertyType::Float:
			_changed = _limited && _property.widget != PropertyWidget::Drag
				? EditorUI::SliderFloat(_label, &std::get<float>(_value), _property.min, _property.max, _shownFormat.c_str())
				: DragNumberLabeled(_label, std::get<float>(_value), _property, _shownFormat.c_str());
			break;
		case PropertyType::String:
		{
			const bool _multiline = _property.widget == PropertyWidget::Multiline;
			char _buffer[4096];
			std::snprintf(_buffer, _multiline ? sizeof(_buffer) : 256, "%s", std::get<std::string>(_value).c_str());
			// Applied on Enter (one line) or when the field loses focus, so a path is not loaded at every keystroke.
			const bool _edited = _multiline
				? (ImGui::InputTextMultiline(_label, _buffer, sizeof(_buffer), ImVec2(0.f, ImGui::GetTextLineHeight() * 5.f)), false)
				: ImGui::InputText(_label, _buffer, 256, ImGuiInputTextFlags_EnterReturnsTrue);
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
			_changed = DrawGameplayTagPicker(_label, std::get<std::string>(_value));
			break;
		case PropertyType::GameplayTagContainer:
			_changed = DrawGameplayTagContainerEditor(_label, std::get<std::string>(_value));
			break;
		case PropertyType::GameplayTagQuery:
			_changed = DrawGameplayTagQueryEditor(_label, std::get<std::string>(_value));
			break;
		case PropertyType::Enum:
		{
			int& _index = std::get<int>(_value);
			const int _total = static_cast<int>(_property.flagNames.size());
			const char* _current = (_index >= 0 && _index < _total) ? _property.flagNames[_index].c_str() : "?";
			if (ImGui::BeginCombo(_label, _mixed ? "Multiple Values" : _current))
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
			_changed = DrawScenePicker(_label, std::get<std::string>(_value));
			break;
		case PropertyType::Flags:
			_changed = DrawFlags(_property, std::get<int>(_value));
			break;
		case PropertyType::Texture:
			// A name in flagNames: the property may be empty, shown with that name (a particle without texture is a soft dot).
			_changed = DrawAssetPicker(_label, std::get<std::string>(_value), AssetKind::Texture, _property.flagNames.empty() ? nullptr : _property.flagNames[0].c_str());
			break;
		case PropertyType::Font:
			_changed = DrawAssetPicker(_label, std::get<std::string>(_value), AssetKind::Font);
			break;
		case PropertyType::Sound:
			_changed = DrawAssetPicker(_label, std::get<std::string>(_value), AssetKind::Sound);
			break;
		case PropertyType::Shape:
			_changed = DrawShapePicker(_label, std::get<std::string>(_value));
			break;
		case PropertyType::Curve:
		case PropertyType::CurveVector:
		case PropertyType::CurveColor:
			_changed = DrawCurvePicker(_label, std::get<std::string>(_value), _property.type == PropertyType::Curve ? CurveType::Float
				: _property.type == PropertyType::CurveVector ? CurveType::Vector : CurveType::LinearColor);
			break;
		case PropertyType::InputContexts:
			_changed = InputEditor::DrawContextsPicker(_label, std::get<std::string>(_value));
			break;
		case PropertyType::Asset:
			if (g_historyContext && !_property.flagNames.empty())
				_changed = DrawFilePicker(*g_historyContext, _label, std::get<std::string>(_value), _property.flagNames[0].c_str(), _property.flagNames.size() > 1 ? _property.flagNames[1].c_str() : "(none)");
			break;
		case PropertyType::ActorRef:
		case PropertyType::ComponentRef:
			_changed = DrawReferencePicker(_property, _object, std::get<std::string>(_value));
			break;
		case PropertyType::Vector2:
		{
			FVector2& _vector = std::get<FVector2>(_value);
			double _components[2] = { _vector.x, _vector.y };
			if (DragAxes(_label, _components, 2, _property.step > 0.f ? _property.step : 0.1f, _property.min, _property.max, _format.c_str(), false, 0.f, _peerValues.empty() ? nullptr : _mixedAxes))
			{
				_vector = FVector2(static_cast<float>(_components[0]), static_cast<float>(_components[1]));
				_changed = true;
			}
			DrawLabel(_label);
			break;
		}
		case PropertyType::Array:
			ImGui::EndDisabled();	// a locked list still opens: DrawArray greys what edits it
			_changed = DrawArray(_property, _object, std::get<std::string>(_value), _label, _locked);
			ImGui::BeginDisabled(_locked);
			break;
		case PropertyType::Color:
		{
			_changed = DrawColorField(_label, std::get<Color>(_value));
			break;
		}
		}
		ImGui::EndDisabled();
		ImGui::EndGroup();

		// A file of the Content browser dropped on a property of its kind.
		if (const std::vector<std::string> _extensions = DropExtensionsOf(_property); !_extensions.empty() && !_locked)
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
			EditorUI::ShowTooltip((_property.tooltip + (InspectorPrefs().showCppNames ? "\n\nC++: " + _property.name : std::string()) + (_locked && !_property.readOnly ? "\nNot editable now (depends on another value)." : "")
				+ (DropExtensionsOf(_property).empty() ? "" : "\nDrop a file from the Content browser here. Right click: use the selected file, show it, clear.")).c_str());
		if (DrawPropertyMenu(_property, _object, _value) && !_locked) { _changed = true; Flash(KeyOf(&_object, _property.name)); }

		// Validation: what is wrong with the value, under it (an icon and a color, never the color alone).
		if (_property.validate)
			if (const PropertyCheck _check = _property.validate(&_object); !_check.text.empty())
				EditorUI::Status(_check.warning ? NotifyType::Warning : NotifyType::Error, "%s", _check.text.c_str());
		if (_mixed && _property.type != PropertyType::Bool && _property.type != PropertyType::Int && _property.type != PropertyType::Float
			&& _property.type != PropertyType::Vector2 && _property.type != PropertyType::Enum)
			ImGui::TextDisabled("Multiple values: a change sets it on all %d", static_cast<int>(_peerValues.size()) + 1);
		if (std::holds_alternative<std::string>(_value) && IsMissingAsset(_property, std::get<std::string>(_value)))
			EditorUI::Status(NotifyType::Warning, "File not found: %s", std::get<std::string>(_value).c_str());
		ImGui::PopID();
		const float _left = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMin().x;
		DrawFlash(KeyOf(&_object, _property.name), ImVec2(_left, _rowTop), ImVec2(_left + ImGui::GetContentRegionAvail().x, ImGui::GetItemRectMax().y));

		if (_changed && !_locked)
		{
			g_propertyEdited = true;
			RecordEdit("Edit " + _property.name, KeyOf(&_object, _property.name));
			LOG(VerbosityType::Verbose, "Inspector: " + _object.GetName() + "." + _property.name + " = " + ValueText(_value));
			_property.set(&_object, _value);
			// The others: a drag moves each by the same amount, a typed value is set; only what changed (x, a flag) is given.
			const bool _relative = g_numberDragged && (_property.type == PropertyType::Int || _property.type == PropertyType::Float || _property.type == PropertyType::Vector2);
			for (const auto& [_peer, _peerValue] : _peerValues)
			{
				if (_property.editable && !_property.editable(_peer)) continue;
				if (_property.type == PropertyType::Flags)
				{
					const int _flipped = std::get<int>(_before) ^ std::get<int>(_value);
					_property.set(_peer, PropertyValue((std::get<int>(_peerValue) & ~_flipped) | (std::get<int>(_value) & _flipped)));
				}
				else _property.set(_peer, InspectorMultiEdit::EditedValue(_before, _value, _peerValue, _relative, _property.min, _property.max));
			}
		}
	}

	void DrawProperties(IGameObject& _object)
	{
		const ClassInfo* _class = ClassRegistry::Find(_object.ClassName());
		if (!_class) return;

		// Grouped by category ("Body", "Body/Damping"): the groups in the order their top category first appears (parents' first),
		// the properties of a group by Order, then in declaration order. Hidden ones (VisibleIf) are left out, their value kept.
		struct Group
		{
			std::string_view				top;		// "Body"
			std::string_view				sub;		// "Damping", or empty
			size_t							rank	= 0;	// where its top category first appears
			std::vector<const PropertyInfo*>	properties;
		};
		std::vector<Group> _groups;
		std::vector<std::string_view> _tops;
		const std::string _context = g_search ? SearchContext(_object) : std::string();
		for (const PropertyInfo* _property : _class->GetProperties())
		{
			if (_property->visible && !_property->visible(&_object)) continue;	// e.g. the radius of a rectangle
			if (!PropertyMatches(*_property, _context)) continue;	// the search: only what it finds, its category open
			if (g_search) ++g_search->shown;
			const std::string_view _category = _property->category;
			const size_t _slash = _category.find('/');
			const std::string_view _top = _category.substr(0, _slash);
			const std::string_view _sub = _slash == std::string_view::npos ? std::string_view() : _category.substr(_slash + 1);
			auto _group = std::find_if(_groups.begin(), _groups.end(), [&](const Group& _g) { return _g.top == _top && _g.sub == _sub; });
			if (_group == _groups.end())
			{
				size_t _rank = std::find(_tops.begin(), _tops.end(), _top) - _tops.begin();
				if (_rank == _tops.size()) _tops.push_back(_top);
				_groups.push_back({ _top, _sub, _rank, { } });
				_group = _groups.end() - 1;
			}
			_group->properties.push_back(_property);
		}
		std::stable_sort(_groups.begin(), _groups.end(), [](const Group& _a, const Group& _b) { return _a.rank < _b.rank; });

		// The icon of a category: the first Icon given by one of its properties.
		const auto _iconOf = [](const Group& _group) -> std::string
		{
			for (const PropertyInfo* _property : _group.properties)
				if (const char* _icon = Icons::Find(_property->icon); *_icon) return std::string(_icon) + "  ";
			return "";
		};

		bool _topOpen = false;
		std::string_view _openTop;
		for (Group& _group : _groups)
		{
			std::stable_sort(_group.properties.begin(), _group.properties.end(), [](const PropertyInfo* _a, const PropertyInfo* _b) { return _a->order < _b->order; });
			if (_group.top != _openTop || _group.top.empty())
			{
				if (_topOpen) ImGui::TreePop();
				_openTop = _group.top;
				_topOpen = false;
				if (!_group.top.empty())
				{
					const std::string _top(_group.top);
					if (g_search) ImGui::SetNextItemOpen(true);	// a category the search finds in is open (its own id: its state before the search is kept)
					_topOpen = ImGui::TreeNodeEx(("##category." + _top + (g_search ? g_search->idSuffix : "")).c_str(), (InspectorPrefs().categoriesOpen ? ImGuiTreeNodeFlags_DefaultOpen : 0) | ImGuiTreeNodeFlags_SpanAvailWidth,
						"%s%s", _group.sub.empty() ? _iconOf(_group).c_str() : "", _top.c_str());
				}
			}
			if (!_group.top.empty() && !_topOpen) continue;	// closed category

			bool _subOpen = true;
			if (!_group.sub.empty())
			{
				const std::string _sub(_group.sub);
				if (g_search) ImGui::SetNextItemOpen(true);
				_subOpen = ImGui::TreeNodeEx(("##sub." + _sub + (g_search ? g_search->idSuffix : "")).c_str(), (InspectorPrefs().categoriesOpen ? ImGuiTreeNodeFlags_DefaultOpen : 0) | ImGuiTreeNodeFlags_SpanAvailWidth, "%s%s", _iconOf(_group).c_str(), _sub.c_str());
			}
			if (_subOpen)
				for (const PropertyInfo* _property : _group.properties)
					DrawProperty(*_property, _object);
			if (!_group.sub.empty() && _subOpen) ImGui::TreePop();
		}
		if (_topOpen) ImGui::TreePop();
	}
}

bool Krampus::DrawObjectProperties(IGameObject& _object)
{
	g_propertyEdited = false;
	DrawProperties(_object);
	return g_propertyEdited;
}
