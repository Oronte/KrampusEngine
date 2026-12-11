#include "InspectorInternal.h"
#include "EditorWidgets.h"
#include "Reflection/Reflection.h"
#include <imgui.h>
#include <algorithm>

// KPROPERTY(std::vector<...>, name): a list whose elements are edited with the field of their type (a number, a file, an actor...).
// Each element is drawn by DrawProperty itself, on a property made for it ("waypoints[2]"); the whole list is one value of the real
// property, so Undo, Copy / Paste, Reset and the editing of several actors work on the list as a whole.

using namespace Krampus;

namespace Krampus::InspectorInternal
{
	namespace
	{
		constexpr const char* ELEMENT_PAYLOAD = "KRAMPUS_ARRAY_ELEMENT";

		struct ElementDrag
		{
			const void*	array	= nullptr;	// the list the dragged element comes from (its object and property)
			int			index	= -1;
		};

		// What the element's own field shows and edits: the array's description, for one element.
		PropertyInfo ElementOf(const PropertyInfo& _array, const int& _index, std::vector<PropertyValue>& _values, bool& _edited)
		{
			PropertyInfo _element = _array;
			_element.name = _array.name + "[" + std::to_string(_index) + "]";
			_element.displayName = "##" + std::to_string(_index);	// no label: the handle before it shows its number
			_element.type = _array.elementType;
			_element.tooltip.clear();
			_element.validate = nullptr;
			_element.visible = nullptr;
			_element.getObjects = nullptr;
			_element.setObjects = nullptr;
			_element.get = [&_values, _index](IGameObject*) { return _values[_index]; };
			_element.set = [&_values, &_edited, _index](IGameObject*, const PropertyValue& _value) { _values[_index] = _value; _edited = true; };
			return _element;
		}
	}

	bool DrawArray(const PropertyInfo& _property, IGameObject& _object, std::string& _text, const char* _label, const bool& _locked)
	{
		std::vector<PropertyValue> _values;
		for (const std::string& _element : Reflection::DecodeList(_text)) _values.push_back(Reflection::ElementValue(_property.elementType, _element));
		bool _edited = false;
		enum class Action { None, Insert, Duplicate, Up, Down, Remove, Move } _action = Action::None;
		int _at = -1, _to = -1;

		const bool _open = ImGui::TreeNodeEx("##array", ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_AllowOverlap, "%s  (%d)", _label, static_cast<int>(_values.size()));
		const float _addWidth = ImGui::CalcTextSize("+ Add").x + ImGui::GetStyle().FramePadding.x * 2.f;
		ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetContentRegionMax().x - _addWidth));
		ImGui::BeginDisabled(_locked);
		if (ImGui::SmallButton("+ Add")) { _action = Action::Insert; _at = static_cast<int>(_values.size()); }
		ImGui::EndDisabled();
		EditorUI::Tooltip("Adds an element at the end of the list.");

		if (_open)
		{
			// The elements: no undo step of their own (the list is the value) and never applied to other selected actors one by one.
			const bool _recording = g_recordEdits;
			const std::vector<IGameObject*> _peers = std::move(g_peers);
			g_peers.clear();
			g_recordEdits = false;
			const float _handle = ImGui::GetFrameHeight() * 1.4f;
			for (int _i = 0; _i < static_cast<int>(_values.size()); ++_i)
			{
				ImGui::PushID(_i);
				// The handle: its number; click = the element's menu, drag = move it in the list.
				ImGui::BeginDisabled(_locked);
				if (ImGui::Button(std::to_string(_i).c_str(), ImVec2(_handle, 0.f))) ImGui::OpenPopup("##element");
				ImGui::EndDisabled();
				EditorUI::Tooltip("Element of the list. Click: insert, duplicate, move, remove. Drag it on another number to move it there.");
				if (!_locked && ImGui::BeginDragDropSource())
				{
					const ElementDrag _drag{ &_text, _i };
					ImGui::SetDragDropPayload(ELEMENT_PAYLOAD, &_drag, sizeof(_drag));
					ImGui::Text("Move element %d", _i);
					ImGui::EndDragDropSource();
				}
				if (ImGui::BeginDragDropTarget())
				{
					if (const ImGuiPayload* _payload = ImGui::AcceptDragDropPayload(ELEMENT_PAYLOAD))
					{
						const ElementDrag _drag = *static_cast<const ElementDrag*>(_payload->Data);
						if (_drag.array == &_text && _drag.index != _i) { _action = Action::Move; _at = _drag.index; _to = _i; }
					}
					ImGui::EndDragDropTarget();
				}
				if (ImGui::BeginPopup("##element"))
				{
					const int _last = static_cast<int>(_values.size()) - 1;
					if (ImGui::MenuItem("Insert above")) { _action = Action::Insert; _at = _i; }
					if (ImGui::MenuItem("Duplicate")) { _action = Action::Duplicate; _at = _i; }
					if (ImGui::MenuItem("Move up", nullptr, false, _i > 0)) { _action = Action::Up; _at = _i; }
					if (ImGui::MenuItem("Move down", nullptr, false, _i < _last)) { _action = Action::Down; _at = _i; }
					ImGui::Separator();
					if (ImGui::MenuItem("Remove")) { _action = Action::Remove; _at = _i; }
					ImGui::EndPopup();
				}

				ImGui::SameLine();
				ImGui::PushItemWidth(std::max(60.f, ImGui::CalcItemWidth() - _handle - ImGui::GetStyle().ItemSpacing.x));
				DrawProperty(ElementOf(_property, _i, _values, _edited), _object);
				ImGui::PopItemWidth();
				ImGui::PopID();
			}
			if (_values.empty()) ImGui::TextDisabled("Empty: + Add makes the first element.");
			g_recordEdits = _recording;
			g_peers = _peers;
			ImGui::TreePop();
		}

		switch (_action)
		{
		case Action::Insert:	_values.insert(_values.begin() + _at, Reflection::ElementValue(_property.elementType, "")); break;
		case Action::Duplicate:	_values.insert(_values.begin() + _at + 1, _values[_at]); break;
		case Action::Up:		std::swap(_values[_at], _values[_at - 1]); break;
		case Action::Down:		std::swap(_values[_at], _values[_at + 1]); break;
		case Action::Remove:	_values.erase(_values.begin() + _at); break;
		case Action::Move:
		{
			PropertyValue _moved = _values[_at];
			_values.erase(_values.begin() + _at);
			_values.insert(_values.begin() + _to, std::move(_moved));
			break;
		}
		case Action::None:		if (!_edited) return false; break;
		}

		std::vector<std::string> _texts;
		for (const PropertyValue& _value : _values) _texts.push_back(Reflection::ElementText(_value));
		_text = Reflection::EncodeList(_texts);
		return true;
	}
}
