#include "EditorTools.h"
#include "EditorAssets.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "EditorNotifications.h"
#include "NodeGraphCanvas.h"
#include "Shortcuts.h"
#include "Core/TextAssets.h"
#include "Managers/TextureManager.h"
#include "Skeletal/ControlRig.h"
#include "Utilities/Debug/Logger.h"
#include <SFML/Graphics/RenderTexture.hpp>
#include <SFML/Graphics/Texture.hpp>
#include <imgui.h>
#include <imgui-SFML.h>
#include <SFML/Graphics/View.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <filesystem>
#include <format>
#include <unordered_map>

using namespace Krampus;

// Control Rig Editor: one window per rig (.krig). The skeleton is drawn in its rest pose with the rig solved on it (the same
// ModifyPose as the game); controls are drawn as their shapes and moved by hand. Moving a control changes its preview value only
// (what the game would set from code); "Keep as default" writes it in the file. Everything else (hierarchy, inspector, graph) edits
// the file, with its own Undo / Redo, saved when the mouse is released.

namespace
{
	enum class Pick { None, Bone, Control, Null, Variable };
	enum class Tool { Move, Rotate, Scale };

	struct Instance
	{
		std::string							file;
		ControlRigAsset						asset;
		std::vector<std::string>			undo, redo;
		std::string							lastKey, savedText;
		bool								dirty			= false;
		unsigned							version			= 1, builtVersion = 0, seenTextVersion = 0;

		std::shared_ptr<const SkeletonAsset>	skeleton;		// the one the rig was last bound to
		SkeletonInstance					preview;
		ControlRigInstance					rig;
		bool								runClock		= true;

		Pick								pick			= Pick::None;
		int									picked			= -1;
		Tool								tool			= Tool::Move;
		NodeCanvas::State					canvas;
		char								nameBuffer[64]	= "";
		int									nameFor			= -2;		// picked index the buffer was filled for (and pick kind below)
		Pick								nameKind		= Pick::None;
		int									newControlType	= 0, newVariableType = 2;

		FVector2							center			= FVector2(0.f, 0.f);
		float								zoom			= 1.5f;
		bool								frameNext		= true;
		std::unique_ptr<sf::RenderTexture>	target;
		std::unordered_map<std::string, std::shared_ptr<sf::Texture>>	textures;
		std::vector<sf::Vertex>				vertices;
		std::vector<SkeletonInstance::Batch>	batches;
		bool								dragging		= false;
		Affine2D							dragGlobal;
		FVector2							dragStart;

		bool								open			= true;
		bool								focus			= true;
	};

	std::vector<std::unique_ptr<Instance>> instances;
	constexpr float RAD = 3.14159265358979f / 180.f;

	// ---- File, undo

	void Change(Instance& _instance, const std::string& _key = "")
	{
		_instance.dirty = true;
		++_instance.version;
		if (!_key.empty() && _key == _instance.lastKey) return;		// one drag = one step
		_instance.lastKey = _key;
		_instance.undo.push_back(_instance.asset.Encode());
		if (_instance.undo.size() > 200) _instance.undo.erase(_instance.undo.begin());
		_instance.redo.clear();
	}

	void Restore(Instance& _instance, bool _redo)
	{
		std::vector<std::string>& _from = _redo ? _instance.redo : _instance.undo;
		std::vector<std::string>& _to = _redo ? _instance.undo : _instance.redo;
		if (_from.empty()) return;
		_to.push_back(_instance.asset.Encode());
		ControlRigAsset::Decode(_from.back(), _instance.asset);
		_from.pop_back();
		_instance.lastKey.clear();
		_instance.dirty = true;
		++_instance.version;
		_instance.canvas.selected.clear();
		_instance.canvas.comment = -1;
	}

	void Save(Instance& _instance)
	{
		if (!_instance.dirty) return;
		_instance.dirty = false;
		// Saved even when the rig cannot run (shown in Problems): it loads, and is fixed here.
		if (ControlRigAsset::Save(_instance.file, _instance.asset)) _instance.savedText = _instance.asset.Encode();
		else LOG_WARNING("Control Rig Editor: could not write " + _instance.file + ControlRigAsset::EXTENSION);
	}

	void ReloadChangedFile(Instance& _instance)
	{
		if (_instance.seenTextVersion == TextAssets::Version()) return;
		_instance.seenTextVersion = TextAssets::Version();
		if (_instance.dirty) return;
		const std::string* _text = TextAssets::Read(_instance.file, ControlRigAsset::EXTENSION);
		if (!_text || *_text == _instance.savedText) return;
		ControlRigAsset _read;
		if (!ControlRigAsset::Decode(*_text, _read)) return;
		_instance.asset = std::move(_read);
		_instance.savedText = *_text;
		_instance.undo.clear();
		_instance.redo.clear();
		_instance.pick = Pick::None;
		++_instance.version;
	}

	// ---- Rig preview

	// Binds the rig again after a change of the file or of its skeleton; the preview values of the controls are kept (by name).
	void Rebuild(Instance& _instance)
	{
		std::shared_ptr<const SkeletonAsset> _skeleton = _instance.asset.skeleton.empty() ? nullptr : SkeletonAsset::Shared(_instance.asset.skeleton);
		if (_instance.builtVersion == _instance.version && _skeleton == _instance.skeleton) return;
		struct Kept { std::string name; ControlType type; BoneTransform transform; float value; FVector2 vector; };
		std::vector<Kept> _kept;
		if (const ControlRigAsset* _old = _instance.rig.GetAsset())
			for (int _i = 0; _i < static_cast<int>(_old->controls.size()); ++_i)
				_kept.push_back({ _old->controls[_i].name, _old->controls[_i].type, _instance.rig.GetControlTransform(_i), _instance.rig.GetControlValue(_i), _instance.rig.GetControlVector(_i) });
		if (_skeleton != _instance.skeleton)
		{
			_instance.preview.SetAsset(_skeleton);
			_instance.preview.SetSkins({ SkeletonAsset::DEFAULT_SKIN });
			_instance.frameNext = true;
		}
		_instance.skeleton = _skeleton;
		_instance.rig.SetAsset(std::make_shared<const ControlRigAsset>(_instance.asset), _skeleton);
		for (const Kept& _k : _kept)
		{
			const int _i = _instance.asset.FindControl(_k.name);
			if (_i < 0 || _instance.asset.controls[_i].type != _k.type) continue;
			_instance.rig.SetControlTransform(_i, _k.transform);
			_instance.rig.SetControlValue(_i, _k.value);
			_instance.rig.SetControlVector(_i, _k.vector);
		}
		_instance.builtVersion = _instance.version;
	}

	void Solve(Instance& _instance)
	{
		if (!_instance.skeleton) return;
		if (_instance.runClock) _instance.rig.Advance(ImGui::GetIO().DeltaTime);
		_instance.preview.ResetPose();
		_instance.preview.ResetSlots();
		_instance.preview.ResetDrawOrder();
		_instance.preview.UpdateWorld(Affine2D(), &_instance.rig);		// not ready: controls placed, pose untouched
	}

	// ---- Names and elements

	std::vector<std::string> ElementChoices(const Instance& _instance, std::string_view _filter)
	{
		std::vector<std::string> _out;
		if (_instance.skeleton && (_filter == "any" || _filter == "bone"))
			for (const BoneData& _b : _instance.skeleton->bones) _out.push_back(std::string("bone:") + _b.name);
		for (const RigControl& _c : _instance.asset.controls)
		{
			const bool _value = _c.type == ControlType::Float || _c.type == ControlType::Integer || _c.type == ControlType::Bool;
			if (_filter == "any" || (_filter == "control-value" && _value) || (_filter == "control-vector" && _c.type == ControlType::Vector))
				_out.push_back("control:" + _c.name);
		}
		if (_filter == "any") for (const RigNull& _n : _instance.asset.nulls) _out.push_back("null:" + _n.name);
		return _out;
	}

	bool ChoiceCombo(const char* _id, std::string& _value, const std::vector<std::string>& _choices, const char* _empty)
	{
		bool _changed = false;
		if (ImGui::BeginCombo(_id, _value.empty() ? _empty : _value.c_str()))
		{
			if (_empty && ImGui::Selectable(_empty, _value.empty())) { _value.clear(); _changed = true; }
			for (const std::string& _c : _choices)
				if (ImGui::Selectable(_c.c_str(), _c == _value)) { _value = _c; _changed = true; }
			ImGui::EndCombo();
		}
		return _changed;
	}

	// A control, null or variable renamed: the graph's constants and the parents that named it follow.
	void Rename(Instance& _instance, Pick _kind, const std::string& _old, const std::string& _new)
	{
		ControlRigAsset& _a = _instance.asset;
		const std::string _oldText = (_kind == Pick::Control ? "control:" : "null:") + _old, _newText = (_kind == Pick::Control ? "control:" : "null:") + _new;
		const NodeLibrary& _library = ControlRigAsset::Library();
		for (GraphNode& _node : _a.graph.nodes)
		{
			const NodeType* _type = _library.Find(_node.type);
			for (auto& [_pin, _value] : _node.values)
			{
				const int _p = _type ? _type->FindPin(_pin) : -1;
				if (_p < 0) continue;
				const PinType _pt = _type->pins[_p].type;
				if (_kind == Pick::Variable && _pt == PinType::Name && _value == _old) _value = _new;
				else if (_kind != Pick::Variable && _pt == PinType::Element && _value == _oldText) _value = _newText;
			}
		}
		if (_kind == Pick::Variable) return;
		for (RigControl& _c : _a.controls) if (_c.parent == _oldText) _c.parent = _newText;
		for (RigNull& _n : _a.nulls) if (_n.parent == _oldText) _n.parent = _newText;
	}

	std::string UniqueName(const std::string& _base, const std::function<bool(const std::string&)>& _taken)
	{
		if (!_taken(_base)) return _base;
		for (int _i = 2;; ++_i)
			if (const std::string _name = _base + std::to_string(_i); !_taken(_name)) return _name;
	}

	bool EditName(Instance& _instance, Pick _kind, std::string& _name, const std::function<bool(const std::string&)>& _taken)
	{
		if (_instance.nameFor != _instance.picked || _instance.nameKind != _kind)
		{
			std::snprintf(_instance.nameBuffer, sizeof(_instance.nameBuffer), "%s", _name.c_str());
			_instance.nameFor = _instance.picked;
			_instance.nameKind = _kind;
		}
		ImGui::InputText("Name", _instance.nameBuffer, sizeof(_instance.nameBuffer));
		if (!ImGui::IsItemDeactivatedAfterEdit()) return false;
		const std::string _new = _instance.nameBuffer;
		if (_new == _name) return false;
		if (_new.empty() || _new.find_first_of("|:;=\n") != std::string::npos || _taken(_new))
		{
			Notify("Control Rig Editor: \"" + _new + "\" is empty, has | : ; = or is taken", NotifyType::Warning);
			std::snprintf(_instance.nameBuffer, sizeof(_instance.nameBuffer), "%s", _name.c_str());
			return false;
		}
		Change(_instance);
		Rename(_instance, _kind, _name, _new);
		_name = _new;
		return true;
	}

	bool EditTransform(Instance& _instance, const char* _label, BoneTransform& _t, const std::string& _key)
	{
		ImGui::PushID(_label);
		ImGui::TextDisabled("%s", _label);
		BoneTransform _v = _t;
		bool _changed = ImGui::DragFloat2("Position", &_v.position.x, 0.5f, 0.f, 0.f, "%.2f");
		_changed |= ImGui::DragFloat("Rotation", &_v.rotation, 0.5f, 0.f, 0.f, "%.2f");
		_changed |= ImGui::DragFloat2("Scale", &_v.scale.x, 0.01f, 0.f, 0.f, "%.3f");
		ImGui::PopID();
		if (!_changed) return false;
		Change(_instance, _key);
		_t = _v;
		return true;
	}

	// ---- Panels

	void DrawHierarchy(Instance& _instance)
	{
		ControlRigAsset& _a = _instance.asset;
		const auto _row = [&](Pick _kind, int _i, const std::string& _label)
		{
			ImGui::PushID(static_cast<int>(_kind) * 100000 + _i);
			if (ImGui::Selectable(_label.c_str(), _instance.pick == _kind && _instance.picked == _i)) { _instance.pick = _kind; _instance.picked = _i; }
			ImGui::PopID();
		};
		if (ImGui::CollapsingHeader("Controls", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::SetNextItemWidth(110.f);
			const char* _types[] = { "Transform", "Position", "Rotation", "Scale", "Float", "Integer", "Bool", "Vector" };
			ImGui::Combo("##newControl", &_instance.newControlType, _types, IM_ARRAYSIZE(_types));
			ImGui::SameLine();
			if (ImGui::SmallButton("Add control"))
			{
				Change(_instance);
				RigControl _c;
				_c.type = static_cast<ControlType>(_instance.newControlType);
				_c.name = UniqueName(_types[_instance.newControlType], [&](const std::string& _n) { return _a.FindControl(_n) >= 0; });
				if (_c.type == ControlType::Rotation) _c.shape = ControlShape::RotationRing;
				_a.controls.push_back(_c);
				_instance.pick = Pick::Control;
				_instance.picked = static_cast<int>(_a.controls.size()) - 1;
			}
			EditorUI::Tooltip("A handle the graph reads (Get Transform, Get Control Value...). Its place is its parent, its offset, then its value.");
			for (int _i = 0; _i < static_cast<int>(_a.controls.size()); ++_i)
				_row(Pick::Control, _i, _a.controls[_i].name + "  (" + ControlTypeName(_a.controls[_i].type) + ")");
		}
		if (ImGui::CollapsingHeader("Nulls", ImGuiTreeNodeFlags_DefaultOpen))
		{
			if (ImGui::SmallButton("Add null"))
			{
				Change(_instance);
				RigNull _n;
				_n.name = UniqueName("Null", [&](const std::string& _s) { return _a.FindNull(_s) >= 0; });
				_a.nulls.push_back(_n);
				_instance.pick = Pick::Null;
				_instance.picked = static_cast<int>(_a.nulls.size()) - 1;
			}
			EditorUI::Tooltip("A helper transform (a pivot, a space for controls): never drawn in the game.");
			for (int _i = 0; _i < static_cast<int>(_a.nulls.size()); ++_i) _row(Pick::Null, _i, _a.nulls[_i].name);
		}
		if (ImGui::CollapsingHeader("Variables", ImGuiTreeNodeFlags_DefaultOpen))
		{
			const char* _types[] = { "Bool", "Int", "Float", "Vector", "Transform" };
			ImGui::SetNextItemWidth(110.f);
			ImGui::Combo("##newVariable", &_instance.newVariableType, _types, IM_ARRAYSIZE(_types));
			ImGui::SameLine();
			if (ImGui::SmallButton("Add variable"))
			{
				Change(_instance);
				RigVariable _v;
				_v.type = static_cast<PinType>(static_cast<int>(PinType::Bool) + _instance.newVariableType);
				_v.name = UniqueName("Var", [&](const std::string& _s) { return _a.FindVariable(_s) >= 0; });
				if (_v.type == PinType::Int) _v.value.i = 0;
				_a.variables.push_back(_v);
				_instance.pick = Pick::Variable;
				_instance.picked = static_cast<int>(_a.variables.size()) - 1;
			}
			EditorUI::Tooltip("A value kept between frames (Get / Set Variable nodes); it starts at its default after Reset.");
			for (int _i = 0; _i < static_cast<int>(_a.variables.size()); ++_i)
				_row(Pick::Variable, _i, _a.variables[_i].name + "  (" + PinTypeName(_a.variables[_i].type) + ")");
		}
		if (_instance.skeleton && ImGui::CollapsingHeader("Bones"))
			for (int _i = 0; _i < static_cast<int>(_instance.skeleton->bones.size()); ++_i) _row(Pick::Bone, _i, _instance.skeleton->bones[_i].name);
	}

	void DrawControlInspector(Instance& _instance, int _i)
	{
		ControlRigAsset& _a = _instance.asset;
		RigControl& _c = _a.controls[_i];
		const std::string _key = "control:" + std::to_string(_i) + ":";
		EditName(_instance, Pick::Control, _c.name, [&](const std::string& _n) { return _a.FindControl(_n) >= 0; });
		int _type = static_cast<int>(_c.type);
		const char* _types[] = { "Transform", "Position", "Rotation", "Scale", "Float", "Integer", "Bool", "Vector" };
		if (ImGui::Combo("Type", &_type, _types, IM_ARRAYSIZE(_types))) { Change(_instance); _c.type = static_cast<ControlType>(_type); }
		std::string _parent = _c.parent;
		std::vector<std::string> _choices = ElementChoices(_instance, "any");
		std::erase(_choices, "control:" + _c.name);
		if (ChoiceCombo("Parent", _parent, _choices, "(character)")) { Change(_instance); _c.parent = _parent; }
		EditorUI::Tooltip("The space of the control: it follows its parent (a bone, another control, a null).");
		EditTransform(_instance, "Offset", _c.offset, _key + "offset");

		ImGui::SeparatorText("Default value");
		if (_c.IsTransform()) EditTransform(_instance, "Value", _c.transform, _key + "transform");
		else if (_c.type == ControlType::Vector)
		{
			FVector2 _v = _c.vector;
			if (ImGui::DragFloat2("Value", &_v.x, 0.5f)) { Change(_instance, _key + "vector"); _c.vector = _v; }
		}
		else
		{
			float _v = _c.value;
			if (ImGui::DragFloat("Value", &_v, _c.type == ControlType::Float ? 0.01f : 1.f)) { Change(_instance, _key + "value"); _c.value = _c.ClampValue(_v); }
			bool _limited = _c.limited;
			if (ImGui::Checkbox("Limited", &_limited)) { Change(_instance); _c.limited = _limited; }
			if (_c.limited)
			{
				float _range[2] = { _c.minValue, _c.maxValue };
				if (ImGui::DragFloat2("Min / max", _range, 0.01f)) { Change(_instance, _key + "range"); _c.minValue = _range[0]; _c.maxValue = std::max(_range[0], _range[1]); }
			}
		}

		ImGui::SeparatorText("Preview value");
		ImGui::TextDisabled("What the game sets from code (not saved).");
		ControlRigInstance& _rig = _instance.rig;
		if (_rig.GetAsset() && _i < static_cast<int>(_rig.GetAsset()->controls.size()) && _rig.GetAsset()->controls[_i].type == _c.type)
		{
			if (_c.IsTransform())
			{
				BoneTransform _t = _rig.GetControlTransform(_i);
				bool _changed = ImGui::DragFloat2("Position##p", &_t.position.x, 0.5f, 0.f, 0.f, "%.2f");
				_changed |= ImGui::DragFloat("Rotation##p", &_t.rotation, 0.5f, 0.f, 0.f, "%.2f");
				_changed |= ImGui::DragFloat2("Scale##p", &_t.scale.x, 0.01f, 0.f, 0.f, "%.3f");
				if (_changed) _rig.SetControlTransform(_i, _t);
			}
			else if (_c.type == ControlType::Vector)
			{
				FVector2 _v = _rig.GetControlVector(_i);
				if (ImGui::DragFloat2("Value##p", &_v.x, 0.5f)) _rig.SetControlVector(_i, _v);
			}
			else if (_c.type == ControlType::Bool)
			{
				bool _on = _rig.GetControlValue(_i) > 0.5f;
				if (ImGui::Checkbox("Value##p", &_on)) _rig.SetControlValue(_i, _on ? 1.f : 0.f);
			}
			else
			{
				float _v = _rig.GetControlValue(_i);
				if (_c.limited ? ImGui::SliderFloat("Value##p", &_v, _c.minValue, _c.maxValue) : ImGui::DragFloat("Value##p", &_v, 0.01f)) _rig.SetControlValue(_i, _v);
			}
			if (ImGui::Button("Keep as default"))
			{
				Change(_instance);
				_c.transform = _rig.GetControlTransform(_i);
				_c.value = _rig.GetControlValue(_i);
				_c.vector = _rig.GetControlVector(_i);
			}
			EditorUI::Tooltip("Writes the preview value in the file: the value the control has when the game starts.");
		}

		ImGui::SeparatorText("Look");
		int _shape = static_cast<int>(_c.shape);
		const char* _shapes[] = { "Circle", "Square", "Rectangle", "Diamond", "Cross", "Arrow", "Rotation ring" };
		if (ImGui::Combo("Shape", &_shape, _shapes, IM_ARRAYSIZE(_shapes))) { Change(_instance); _c.shape = static_cast<ControlShape>(_shape); }
		float _size = _c.size;
		if (ImGui::DragFloat("Size", &_size, 0.2f, 2.f, 200.f, "%.1f px")) { Change(_instance, _key + "size"); _c.size = std::clamp(_size, 2.f, 200.f); }
		float _color[4];
		for (int _k = 0; _k < 4; ++_k) _color[_k] = static_cast<float>((_c.color >> (24 - 8 * _k)) & 0xFF) / 255.f;
		if (ImGui::ColorEdit4("Color", _color, ImGuiColorEditFlags_NoInputs))
		{
			Change(_instance, _key + "color");
			_c.color = 0;
			for (int _k = 0; _k < 4; ++_k) _c.color = (_c.color << 8) | static_cast<std::uint32_t>(std::clamp(_color[_k], 0.f, 1.f) * 255.f + 0.5f);
		}
		bool _visible = _c.visible, _locked = _c.locked;
		if (ImGui::Checkbox("Visible", &_visible)) { Change(_instance); _c.visible = _visible; }
		ImGui::SameLine();
		if (ImGui::Checkbox("Locked", &_locked)) { Change(_instance); _c.locked = _locked; }
		EditorUI::Tooltip("Shown, but not moved by hand in the viewport.");
		char _category[64];
		std::snprintf(_category, sizeof(_category), "%s", _c.category.c_str());
		if (ImGui::InputText("Category", _category, sizeof(_category)) && !std::strchr(_category, '|')) { Change(_instance, _key + "category"); _c.category = _category; }
	}

	void DrawInspector(Instance& _instance)
	{
		ControlRigAsset& _a = _instance.asset;
		const auto _remove = [&](auto& _list)
		{
			if (!ImGui::Button("Remove")) return;
			Change(_instance);
			_list.erase(_list.begin() + _instance.picked);
			_instance.pick = Pick::None;
		};
		switch (_instance.pick)
		{
		case Pick::Control:
			if (_instance.picked >= static_cast<int>(_a.controls.size())) break;
			DrawControlInspector(_instance, _instance.picked);
			ImGui::Separator();
			_remove(_a.controls);
			return;
		case Pick::Null:
		{
			if (_instance.picked >= static_cast<int>(_a.nulls.size())) break;
			RigNull& _n = _a.nulls[_instance.picked];
			EditName(_instance, Pick::Null, _n.name, [&](const std::string& _s) { return _a.FindNull(_s) >= 0; });
			std::string _parent = _n.parent;
			std::vector<std::string> _choices = ElementChoices(_instance, "any");
			std::erase(_choices, "null:" + _n.name);
			if (ChoiceCombo("Parent", _parent, _choices, "(character)")) { Change(_instance); _n.parent = _parent; }
			EditTransform(_instance, "Offset", _n.offset, "null:" + std::to_string(_instance.picked));
			ImGui::Separator();
			_remove(_a.nulls);
			return;
		}
		case Pick::Variable:
		{
			if (_instance.picked >= static_cast<int>(_a.variables.size())) break;
			RigVariable& _v = _a.variables[_instance.picked];
			EditName(_instance, Pick::Variable, _v.name, [&](const std::string& _s) { return _a.FindVariable(_s) >= 0; });
			ImGui::Text("Type: %s", PinTypeName(_v.type));
			const std::string _key = "variable:" + std::to_string(_instance.picked);
			GraphValue _value = _v.value;
			bool _changed = false;
			switch (_v.type)
			{
			case PinType::Bool:		_changed = ImGui::Checkbox("Default", &_value.b); break;
			case PinType::Int:		_changed = ImGui::DragInt("Default", &_value.i); break;
			case PinType::Float:	_changed = ImGui::DragFloat("Default", &_value.f, 0.01f); break;
			case PinType::Vector:	_changed = ImGui::DragFloat2("Default", &_value.v.x, 0.5f); break;
			case PinType::Transform:
			{
				BoneTransform _t = _value.t.Decompose();
				if (EditTransform(_instance, "Default", _t, _key)) _v.value.t = Affine2D::FromBone(_t);
				break;
			}
			default: break;
			}
			if (_changed) { Change(_instance, _key); _v.value = _value; }
			ImGui::Separator();
			_remove(_a.variables);
			return;
		}
		case Pick::Bone:
		{
			if (!_instance.skeleton || _instance.picked >= static_cast<int>(_instance.skeleton->bones.size())) break;
			const BoneData& _b = _instance.skeleton->bones[_instance.picked];
			ImGui::Text("Bone %s", _b.name.c_str());
			ImGui::TextDisabled("Bones are edited in the Skeletal Editor.");
			if (ImGui::Button("Add control on this bone"))
			{
				// A control in the character's space, where the bone is now: the usual start of an IK target or an FK handle.
				Change(_instance);
				RigControl _c;
				_c.name = UniqueName(_b.name + "_Ctrl", [&](const std::string& _n) { return _a.FindControl(_n) >= 0; });
				const std::vector<Affine2D>& _world = _instance.preview.GetWorld();
				if (_instance.picked < static_cast<int>(_world.size())) _c.offset = _world[_instance.picked].Decompose();
				_a.controls.push_back(_c);
				_instance.pick = Pick::Control;
				_instance.picked = static_cast<int>(_a.controls.size()) - 1;
			}
			return;
		}
		default: break;
		}
		ImGui::TextDisabled("Pick a control, null, variable or bone.");
	}

	// ---- Viewport

	struct View
	{
		ImVec2 min, size;
		FVector2 center;
		float zoom;
		ImVec2 ToScreen(const FVector2& _p) const { return ImVec2(min.x + size.x * 0.5f + (_p.x - center.x) * zoom, min.y + size.y * 0.5f + (_p.y - center.y) * zoom); }
		FVector2 ToWorld(const ImVec2& _p) const { return FVector2(center.x + (_p.x - min.x - size.x * 0.5f) / zoom, center.y + (_p.y - min.y - size.y * 0.5f) / zoom); }
	};

	const sf::Texture* TextureOf(Instance& _instance, const std::string& _name)
	{
		if (_name.empty()) return nullptr;
		auto _it = _instance.textures.find(_name);
		if (_it == _instance.textures.end()) _it = _instance.textures.emplace(_name, M_TEXTURE.GetSharedTexture(String(_name))).first;
		return _it->second.get();
	}

	ImU32 Rgba(std::uint32_t _rgba) { return IM_COL32((_rgba >> 24) & 0xFF, (_rgba >> 16) & 0xFF, (_rgba >> 8) & 0xFF, _rgba & 0xFF); }

	void DrawShape(ImDrawList* _draw, const RigControl& _c, ImVec2 _at, float _angle, bool _picked)
	{
		const ImU32 _color = _picked ? IM_COL32(255, 255, 255, 255) : Rgba(_c.color);
		const float _s = _c.size, _w = _picked ? 2.5f : 1.5f, _cs = std::cos(_angle), _sn = std::sin(_angle);
		const auto _p = [&](float _x, float _y) { return ImVec2(_at.x + _x * _cs - _y * _sn, _at.y + _x * _sn + _y * _cs); };
		switch (_c.shape)
		{
		case ControlShape::Circle:		_draw->AddCircle(_at, _s, _color, 0, _w); break;
		case ControlShape::Square:		_draw->AddQuad(_p(-_s, -_s), _p(_s, -_s), _p(_s, _s), _p(-_s, _s), _color, _w); break;
		case ControlShape::Rectangle:	_draw->AddQuad(_p(-_s * 1.5f, -_s * 0.6f), _p(_s * 1.5f, -_s * 0.6f), _p(_s * 1.5f, _s * 0.6f), _p(-_s * 1.5f, _s * 0.6f), _color, _w); break;
		case ControlShape::Diamond:		_draw->AddQuad(_p(0.f, -_s), _p(_s, 0.f), _p(0.f, _s), _p(-_s, 0.f), _color, _w); break;
		case ControlShape::Cross:
			_draw->AddLine(_p(-_s, 0.f), _p(_s, 0.f), _color, _w);
			_draw->AddLine(_p(0.f, -_s), _p(0.f, _s), _color, _w);
			break;
		case ControlShape::Arrow:
			_draw->AddLine(_p(-_s, 0.f), _p(_s, 0.f), _color, _w);
			_draw->AddTriangleFilled(_p(_s * 1.6f, 0.f), _p(_s, -_s * 0.5f), _p(_s, _s * 0.5f), _color);
			break;
		case ControlShape::RotationRing:
			_draw->AddCircle(_at, _s, _color, 0, _w);
			_draw->AddLine(_at, _p(_s, 0.f), _color, _w);
			break;
		}
	}

	void Frame(Instance& _instance, const ImVec2& _size)
	{
		_instance.frameNext = false;
		float _minX = 1e9f, _minY = 1e9f, _maxX = -1e9f, _maxY = -1e9f;
		const auto _add = [&](const FVector2& _p) { _minX = std::min(_minX, _p.x); _minY = std::min(_minY, _p.y); _maxX = std::max(_maxX, _p.x); _maxY = std::max(_maxY, _p.y); };
		const std::vector<Affine2D>& _world = _instance.preview.GetWorld();
		for (size_t _i = 0; _instance.skeleton && _i < _world.size() && _i < _instance.skeleton->bones.size(); ++_i)
		{
			_add(_world[_i].Origin());
			_add(_world[_i].Apply(FVector2(_instance.skeleton->bones[_i].length, 0.f)));
		}
		if (_minX > _maxX) { _minX = -100.f; _maxX = 100.f; _minY = -100.f; _maxY = 100.f; }
		const float _w = std::max(_maxX - _minX, 200.f), _h = std::max(_maxY - _minY, 200.f);
		_instance.center = FVector2((_minX + _maxX) * 0.5f, (_minY + _maxY) * 0.5f);
		_instance.zoom = std::clamp(std::min(_size.x / _w, _size.y / _h) * 0.7f, 0.05f, 50.f);
	}

	void DrawViewport(Instance& _instance)
	{
		const ImVec2 _size = ImGui::GetContentRegionAvail();
		if (_size.x < 8.f || _size.y < 8.f) return;
		const ImVec2 _min = ImGui::GetCursorScreenPos();
		if (!_instance.skeleton)
		{
			ImGui::TextWrapped("Pick the skeleton this rig runs on (toolbar).");
			return;
		}
		if (_instance.frameNext) Frame(_instance, _size);
		const unsigned _w = static_cast<unsigned>(_size.x), _h = static_cast<unsigned>(_size.y);
		if (!_instance.target || _instance.target->getSize() != sf::Vector2u(_w, _h))
		{
			_instance.target = std::make_unique<sf::RenderTexture>();
			if (!_instance.target->resize({ _w, _h })) { _instance.target.reset(); return; }
		}
		sf::RenderTexture& _target = *_instance.target;
		_target.setView(sf::View(sf::Vector2f(_instance.center.x, _instance.center.y), sf::Vector2f(_size.x / _instance.zoom, _size.y / _instance.zoom)));
		_target.clear(sf::Color(34, 34, 38));
		_instance.preview.BuildVertices(_instance.vertices, _instance.batches, [&](const std::string& _name)
		{
			const sf::Texture* _t = TextureOf(_instance, _name);
			return _t ? FVector2(static_cast<float>(_t->getSize().x), static_cast<float>(_t->getSize().y)) : FVector2(0.f, 0.f);
		});
		DrawSkeletonBatches(_target, _instance.vertices, _instance.batches, [&](const std::string& _name) { return TextureOf(_instance, _name); });
		_target.display();
		ImGui::Image(_target, sf::Vector2f(_size.x, _size.y));

		ImGui::SetCursorScreenPos(_min);
		ImGui::InvisibleButton("RigView", _size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_MouseButtonRight);
		const bool _hovered = ImGui::IsItemHovered(), _active = ImGui::IsItemActive();
		ImGuiIO& _io = ImGui::GetIO();
		View _view{ _min, _size, _instance.center, _instance.zoom };
		if (_hovered && _io.MouseWheel != 0.f)
		{
			const FVector2 _before = _view.ToWorld(_io.MousePos);
			_instance.zoom = std::clamp(_instance.zoom * (_io.MouseWheel > 0.f ? 1.15f : 1.f / 1.15f), 0.05f, 50.f);
			_view.zoom = _instance.zoom;
			const FVector2 _after = _view.ToWorld(_io.MousePos);
			_instance.center = FVector2(_instance.center.x + _before.x - _after.x, _instance.center.y + _before.y - _after.y);
		}
		if (_active && (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.f) || ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.f)))
			_instance.center = FVector2(_instance.center.x - _io.MouseDelta.x / _instance.zoom, _instance.center.y - _io.MouseDelta.y / _instance.zoom);
		_view.center = _instance.center;

		ImDrawList* _draw = ImGui::GetWindowDrawList();
		_draw->PushClipRect(_min, ImVec2(_min.x + _size.x, _min.y + _size.y), true);
		const SkeletonAsset& _s = *_instance.skeleton;
		const std::vector<Affine2D>& _world = _instance.preview.GetWorld();
		for (int _i = 0; _i < static_cast<int>(_s.bones.size()) && _i < static_cast<int>(_world.size()); ++_i)
		{
			const bool _picked = _instance.pick == Pick::Bone && _instance.picked == _i;
			_draw->AddLine(_view.ToScreen(_world[_i].Origin()), _view.ToScreen(_world[_i].Apply(FVector2(_s.bones[_i].length, 0.f))),
				_picked ? IM_COL32(255, 220, 120, 255) : IM_COL32(150, 150, 160, 150), _picked ? 3.f : 1.5f);
		}
		const ControlRigAsset* _bound = _instance.rig.GetAsset();
		if (_bound)
			for (int _i = 0; _i < static_cast<int>(_bound->nulls.size()); ++_i)
			{
				const Affine2D _g = _instance.rig.GetNullGlobal(_i);
				const ImVec2 _p = _view.ToScreen(_g.Origin());
				const ImU32 _color = _instance.pick == Pick::Null && _instance.picked == _i ? IM_COL32(255, 255, 255, 255) : IM_COL32(190, 120, 240, 220);
				_draw->AddLine(ImVec2(_p.x - 6.f, _p.y - 6.f), ImVec2(_p.x + 6.f, _p.y + 6.f), _color, 1.5f);
				_draw->AddLine(ImVec2(_p.x - 6.f, _p.y + 6.f), ImVec2(_p.x + 6.f, _p.y - 6.f), _color, 1.5f);
			}

		// Controls: drawn as their shape; the one under the mouse is picked and dragged (preview value).
		int _under = -1;
		if (_bound)
			for (int _i = 0; _i < static_cast<int>(_bound->controls.size()); ++_i)
			{
				const RigControl& _c = _bound->controls[_i];
				if (!_c.visible) continue;
				const Affine2D _g = _instance.rig.GetControlGlobal(_i);
				const ImVec2 _p = _view.ToScreen(_g.Origin());
				DrawShape(_draw, _c, _p, std::atan2(_g.b, _g.a), _instance.pick == Pick::Control && _instance.picked == _i);
				if (!_c.IsTransform())
				{
					const std::string _label = _c.type == ControlType::Vector
						? std::format("{} ({:.2f}, {:.2f})", _c.name, _instance.rig.GetControlVector(_i).x, _instance.rig.GetControlVector(_i).y)
						: std::format("{} {:.2f}", _c.name, _instance.rig.GetControlValue(_i));
					_draw->AddText(ImVec2(_p.x + _c.size + 4.f, _p.y - 7.f), Rgba(_c.color), _label.c_str());
				}
				const float _dx = _io.MousePos.x - _p.x, _dy = _io.MousePos.y - _p.y;
				if (_dx * _dx + _dy * _dy <= (_c.size + 4.f) * (_c.size + 4.f)) _under = _i;
			}
		_draw->PopClipRect();

		const FVector2 _mouse = _view.ToWorld(_io.MousePos);
		if (_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		{
			if (_under >= 0)
			{
				_instance.pick = Pick::Control;
				_instance.picked = _under;
				_instance.dragging = _bound->controls[_under].IsTransform() && !_bound->controls[_under].locked;
				_instance.dragGlobal = _instance.rig.GetControlGlobal(_under);
				_instance.dragStart = _mouse;
			}
			else
			{
				// A bone under the mouse, else nothing.
				int _bone = -1;
				float _best = 7.f;
				for (int _i = 0; _i < static_cast<int>(_s.bones.size()) && _i < static_cast<int>(_world.size()); ++_i)
				{
					const ImVec2 _a = _view.ToScreen(_world[_i].Origin()), _b = _view.ToScreen(_world[_i].Apply(FVector2(_s.bones[_i].length, 0.f)));
					const float _lx = _b.x - _a.x, _ly = _b.y - _a.y, _len2 = std::max(_lx * _lx + _ly * _ly, 1e-6f);
					const float _t = std::clamp(((_io.MousePos.x - _a.x) * _lx + (_io.MousePos.y - _a.y) * _ly) / _len2, 0.f, 1.f);
					const float _ex = _a.x + _lx * _t - _io.MousePos.x, _ey = _a.y + _ly * _t - _io.MousePos.y, _d = std::sqrt(_ex * _ex + _ey * _ey);
					if (_d < _best) { _best = _d; _bone = _i; }
				}
				_instance.pick = _bone >= 0 ? Pick::Bone : Pick::None;
				_instance.picked = _bone;
			}
		}
		if (_instance.dragging && _active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.f) && _instance.pick == Pick::Control && _bound
			&& _instance.picked < static_cast<int>(_bound->controls.size()))
		{
			const RigControl& _c = _bound->controls[_instance.picked];
			const Tool _tool = _c.type == ControlType::Position ? Tool::Move : _c.type == ControlType::Rotation ? Tool::Rotate : _c.type == ControlType::Scale ? Tool::Scale : _instance.tool;
			const Affine2D& _g0 = _instance.dragGlobal;
			const FVector2 _o = _g0.Origin();
			Affine2D _g = _g0;
			if (_tool == Tool::Move)
			{
				_g.tx += _mouse.x - _instance.dragStart.x;
				_g.ty += _mouse.y - _instance.dragStart.y;
			}
			else
			{
				BoneTransform _change;
				if (_tool == Tool::Rotate)
					_change.rotation = (std::atan2(_mouse.y - _o.y, _mouse.x - _o.x) - std::atan2(_instance.dragStart.y - _o.y, _instance.dragStart.x - _o.x)) / RAD;
				else
				{
					const float _from = std::hypot(_instance.dragStart.x - _o.x, _instance.dragStart.y - _o.y);
					const float _f = _from > 1e-3f ? std::hypot(_mouse.x - _o.x, _mouse.y - _o.y) / _from : 1.f;
					_change.scale = FVector2(_f, _f);
				}
				_g = Affine2D::Translation(_o) * Affine2D::FromBone(_change) * Affine2D::Translation(FVector2(-_o.x, -_o.y)) * _g0;
			}
			_instance.rig.SetControlGlobal(_instance.picked, _g);
		}
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) _instance.dragging = false;
	}

	// ---- Window

	void DrawToolbar(EditorContext& _context, Instance& _instance)
	{
		std::string _skeleton = _instance.asset.skeleton;
		if (DrawFilePicker(_context, "Skeleton", _skeleton, SkeletonAsset::EXTENSION, "(none)"))
		{
			Change(_instance);
			_instance.asset.skeleton = _skeleton;
		}
		ImGui::SameLine();
		ImGui::TextDisabled("|");
		ImGui::SameLine();
		const ImVec4 _lit = EditorTheme::Get(EditorTheme::Custom::Selection);
		for (const auto& [_tool, _name] : { std::pair{ Tool::Move, "Move" }, std::pair{ Tool::Rotate, "Rotate" }, std::pair{ Tool::Scale, "Scale" } })
		{
			if (_instance.tool == _tool) ImGui::PushStyleColor(ImGuiCol_Button, _lit);
			if (ImGui::Button(_name)) _instance.tool = _tool;
			if (_instance.tool == _tool) ImGui::PopStyleColor();
			ImGui::SameLine();
		}
		EditorUI::Tooltip("What a drag does to a Transform control (Position, Rotation and Scale controls do their own).");
		ImGui::Checkbox("Clock", &_instance.runClock);
		EditorUI::Tooltip("Advances the rig's time (Time, Delta Time nodes; variables change from frame to frame).");
		ImGui::SameLine();
		if (ImGui::Button("Reset")) _instance.rig.Reset();
		EditorUI::Tooltip("Preview values back to the defaults, variables too; Setup runs again.");
		ImGui::SameLine();
		if (ImGui::Button("Frame")) _instance.frameNext = true;
		ImGui::SameLine();
		ImGui::TextDisabled("|");
		ImGui::SameLine();
		ImGui::BeginDisabled(_instance.undo.empty());
		if (ImGui::Button("Undo")) Restore(_instance, false);
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(_instance.redo.empty());
		if (ImGui::Button("Redo")) Restore(_instance, true);
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (_instance.rig.IsReady()) ImGui::TextColored(ImVec4(0.5f, 0.85f, 0.5f, 1.f), "Runs");
		else ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.4f, 1.f), "Does not run");
	}

	void DrawProblems(Instance& _instance)
	{
		const std::vector<std::string>& _problems = _instance.rig.Problems();
		ImGui::TextDisabled(_problems.empty() ? "No problem" : "Problems (click: show the node)");
		for (size_t _i = 0; _i < _problems.size(); ++_i)
		{
			ImGui::PushID(static_cast<int>(_i));
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.6f, 0.5f, 1.f));
			const bool _clicked = ImGui::Selectable(_problems[_i].c_str(), false);
			ImGui::PopStyleColor();
			ImGui::PopID();
			unsigned _node = 0;
			if (_clicked && std::sscanf(_problems[_i].c_str(), "Node %u:", &_node) == 1)
				if (const int _n = _instance.asset.graph.FindNode(_node); _n >= 0)
				{
					const FVector2 _p = _instance.asset.graph.nodes[_n].position;
					_instance.canvas.selected = { _node };
					_instance.canvas.pan = ImVec2(120.f - _p.x * _instance.canvas.zoom, 80.f - _p.y * _instance.canvas.zoom);
				}
		}
	}

	void DrawGraph(Instance& _instance)
	{
		NodeCanvas::Hooks _hooks;
		_hooks.beforeChange = [&](const std::string& _key) { Change(_instance, _key.empty() ? "" : "graph:" + _key); };
		_hooks.editChoice = [&](const PinDef& _pin, std::string& _value)
		{
			std::vector<std::string> _choices;
			if (_pin.type == PinType::Name)
			{
				const std::string_view _type = _pin.filter.size() > 9 ? std::string_view(_pin.filter).substr(9) : std::string_view();
				for (const RigVariable& _v : _instance.asset.variables) if (_type == PinTypeName(_v.type)) _choices.push_back(_v.name);
			}
			else _choices = ElementChoices(_instance, _pin.filter.empty() ? "any" : _pin.filter);
			return ChoiceCombo("##v", _value, _choices, "(none)");
		};
		_hooks.nodeProblem = [&](std::uint32_t _node)
		{
			const std::string _prefix = std::format("Node {}: ", _node);
			for (const std::string& _p : _instance.rig.Problems()) if (_p.starts_with(_prefix)) return _p.substr(_prefix.size());
			return std::string();
		};
		NodeCanvas::Draw("Graph", _instance.canvas, _instance.asset.graph, ControlRigAsset::Library(), _hooks);
	}

	void DrawWindow(EditorContext& _context, Instance& _instance)
	{
		ReloadChangedFile(_instance);
		Rebuild(_instance);
		Solve(_instance);
		DrawToolbar(_context, _instance);
		const bool _focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
		if (_focused && !ImGui::GetIO().WantTextInput)
		{
			if (Shortcuts::Pressed("Undo")) Restore(_instance, false);
			if (Shortcuts::Pressed("Redo") || Shortcuts::Pressed("Redo (second key)")) Restore(_instance, true);
		}

		const float _bottom = std::max(220.f, ImGui::GetContentRegionAvail().y * 0.5f);
		ImGui::BeginChild("Top", ImVec2(0.f, -_bottom));
		ImGui::BeginChild("Hierarchy", ImVec2(230.f, 0.f), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX);
		DrawHierarchy(_instance);
		ImGui::EndChild();
		ImGui::SameLine();
		ImGui::BeginChild("Viewport", ImVec2(-320.f, 0.f), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		DrawViewport(_instance);
		ImGui::EndChild();
		ImGui::SameLine();
		ImGui::BeginChild("Inspector", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders);
		ImGui::PushItemWidth(-90.f);
		DrawInspector(_instance);
		ImGui::PopItemWidth();
		ImGui::EndChild();
		ImGui::EndChild();

		ImGui::BeginChild("GraphArea", ImVec2(-280.f, 0.f));
		DrawGraph(_instance);
		ImGui::EndChild();
		ImGui::SameLine();
		ImGui::BeginChild("Problems", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders);
		DrawProblems(_instance);
		ImGui::EndChild();
	}

	Instance& Find(const std::string& _file)
	{
		for (const std::unique_ptr<Instance>& _instance : instances)
			if (_instance->file == _file)
			{
				_instance->open = true;
				_instance->focus = true;
				return *_instance;
			}
		Instance& _new = *instances.emplace_back(std::make_unique<Instance>());
		_new.file = _file;
		const std::string* _text = TextAssets::Read(_file, ControlRigAsset::EXTENSION);
		std::vector<std::string> _errors;
		if (!_text || !ControlRigAsset::Decode(*_text, _new.asset, &_errors))
			Notify("Control Rig Editor: " + _file + ControlRigAsset::EXTENSION + " cannot be read" + (_errors.empty() ? "" : ": " + _errors.front()), NotifyType::Warning);
		_new.savedText = _new.asset.Encode();
		_new.seenTextVersion = TextAssets::Version();
		return _new;
	}
}

namespace Krampus
{
	void OpenControlRigEditor(const std::string& _rig)
	{
		Find(_rig);
	}

	void SaveControlRigEditorChanges()
	{
		for (const std::unique_ptr<Instance>& _instance : instances) Save(*_instance);
	}

	void DrawControlRigEditor(EditorContext& _context)
	{
		for (const std::unique_ptr<Instance>& _instance : instances)
		{
			if (!_instance->open) continue;
			const std::string _title = std::filesystem::path(_instance->file).filename().string() + (_instance->dirty ? " *" : "")
				+ " - Control Rig###ControlRig:" + _instance->file;
			ImGui::SetNextWindowSize(ImVec2(1280.f, 820.f), ImGuiCond_FirstUseEver);
			if (_instance->focus)
			{
				ImGui::SetNextWindowFocus();
				_instance->focus = false;
			}
			if (ImGui::Begin(_title.c_str(), &_instance->open)) DrawWindow(_context, *_instance);
			ImGui::End();
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
			{
				_instance->lastKey.clear();		// the next change is a new undo step
				Save(*_instance);
			}
		}
		std::erase_if(instances, [](const std::unique_ptr<Instance>& _instance)
		{
			if (_instance->open) return false;
			Save(*_instance);
			return true;
		});
	}
}
