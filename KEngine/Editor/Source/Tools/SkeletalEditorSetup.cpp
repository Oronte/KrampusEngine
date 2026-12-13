#include "SkeletalEditorInternal.h"
#include "EditorWidgets.h"
#include "EditorAssets.h"
#include "InspectorInternal.h"
#include "Utilities/Debug/Logger.h"
#include <filesystem>

using namespace Krampus;
using namespace Krampus::SkeletalEditor;

// Skeletal Editor: the hierarchy (bones with their slots and sockets, draw order, skins) and the inspector of the setup.
// Every change takes an undo step first (ChangeSkeleton); a field dragged is one step.

namespace
{
	const char* const INHERIT_NAMES[] = { "Full", "No rotation or reflection", "No scale", "No scale or reflection", "Translation only" };
	const char* const BLEND_NAMES[] = { "Normal", "Additive", "Multiply" };

	void PickThis(Instance& _instance, Pick _pick, int _index)
	{
		_instance.pick = _pick;
		_instance.picked = _index;
	}

	std::string Key(const Instance& _instance, const char* _field)
	{
		return std::string(_field) + "." + std::to_string(static_cast<int>(_instance.pick)) + "." + std::to_string(_instance.picked);
	}

	// A transform's fields; true (and the undo step taken) when one changed.
	bool EditTransform(Instance& _instance, BoneTransform& _t, const char* _field)
	{
		BoneTransform _edit = _t;
		bool _changed = false;
		_changed |= ImGui::DragFloat2("Position", &_edit.position.x, 0.5f);
		EditorUI::Tooltip("In the parent's space (pixels).");
		_changed |= ImGui::DragFloat("Rotation", &_edit.rotation, 0.5f, 0.f, 0.f, "%.2f deg");
		EditorUI::Tooltip("Degrees, clockwise on screen. Never wrapped: 360 is a whole turn.");
		_changed |= ImGui::DragFloat2("Scale", &_edit.scale.x, 0.01f);
		EditorUI::Tooltip("A negative scale mirrors.");
		_changed |= ImGui::DragFloat("Shear", &_edit.shear, 0.5f, 0.f, 0.f, "%.2f deg");
		EditorUI::Tooltip("Slants the Y axis by this angle.");
		if (!_changed || !_edit.IsFinite()) return false;
		ChangeSkeleton(_instance, Key(_instance, _field));
		_t = _edit;
		return true;
	}

	bool BoneCombo(const SkeletonAsset& _s, const char* _label, int& _bone, bool _allowNone, int _exclude = -2)
	{
		bool _changed = false;
		const char* _preview = _bone >= 0 && _bone < static_cast<int>(_s.bones.size()) ? _s.bones[_bone].name.c_str() : "(none)";
		if (ImGui::BeginCombo(_label, _preview))
		{
			if (_allowNone && ImGui::Selectable("(none)", _bone < 0)) { _bone = -1; _changed = true; }
			for (int _i = 0; _i < static_cast<int>(_s.bones.size()); ++_i)
			{
				if (_exclude >= 0 && _s.IsDescendant(_i, _exclude)) continue;	// a bone cannot go under itself
				if (ImGui::Selectable(_s.bones[_i].name.c_str(), _i == _bone)) { _bone = _i; _changed = true; }
			}
			ImGui::EndCombo();
		}
		return _changed;
	}

	void DrawBoneNode(Instance& _instance, int _bone)
	{
		SkeletonAsset& _s = _instance.skeleton;
		const BoneData& _data = _s.bones[_bone];
		bool _hasChildren = false;
		for (const BoneData& _other : _s.bones) if (_other.parent == _bone) { _hasChildren = true; break; }
		for (const SlotData& _slot : _s.slots) if (_slot.bone == _bone) { _hasChildren = true; break; }
		for (const SocketData& _socket : _s.sockets) if (_socket.bone == _bone) { _hasChildren = true; break; }

		ImGuiTreeNodeFlags _flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth;
		if (!_hasChildren) _flags |= ImGuiTreeNodeFlags_Leaf;
		if (_instance.pick == Pick::Bone && _instance.picked == _bone) _flags |= ImGuiTreeNodeFlags_Selected;
		const bool _open = ImGui::TreeNodeEx(reinterpret_cast<void*>(static_cast<std::intptr_t>(_data.id)), _flags, "%s", _data.name.c_str());
		if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) PickThis(_instance, Pick::Bone, _bone);

		// Drag a bone onto another to make it its child (it stays where it is).
		if (ImGui::BeginDragDropSource())
		{
			ImGui::SetDragDropPayload("SKEL_BONE", &_bone, sizeof(int));
			ImGui::Text("Move %s", _data.name.c_str());
			ImGui::EndDragDropSource();
		}
		if (ImGui::BeginDragDropTarget())
		{
			if (const ImGuiPayload* _payload = ImGui::AcceptDragDropPayload("SKEL_BONE"))
			{
				const int _moved = *static_cast<const int*>(_payload->Data);
				std::string _error;
				SkeletonAsset _test = _s;
				if (_test.SetParent(_moved, _bone, true, &_error))
				{
					ChangeSkeleton(_instance);
					const std::uint32_t _id = _s.bones[_moved].id;
					_s.SetParent(_moved, _bone, true);
					PickThis(_instance, Pick::Bone, _s.FindBoneById(_id));
				}
				else LOG_WARNING("Skeletal Editor: " + _error);
			}
			ImGui::EndDragDropTarget();
		}

		if (!_open) return;
		for (int _i = 0; _i < static_cast<int>(_s.slots.size()); ++_i)
		{
			if (_s.slots[_i].bone != _bone) continue;
			const bool _picked = _instance.pick == Pick::Slot && _instance.picked == _i;
			ImGui::TreeNodeEx(reinterpret_cast<void*>(static_cast<std::intptr_t>(0x40000000 | _s.slots[_i].id)),
				ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth | (_picked ? ImGuiTreeNodeFlags_Selected : 0),
				"[slot] %s", _s.slots[_i].name.c_str());
			if (ImGui::IsItemClicked()) PickThis(_instance, Pick::Slot, _i);
		}
		for (int _i = 0; _i < static_cast<int>(_s.sockets.size()); ++_i)
		{
			if (_s.sockets[_i].bone != _bone) continue;
			const bool _picked = _instance.pick == Pick::Socket && _instance.picked == _i;
			ImGui::TreeNodeEx(reinterpret_cast<void*>(static_cast<std::intptr_t>(0x20000000 | _s.sockets[_i].id)),
				ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth | (_picked ? ImGuiTreeNodeFlags_Selected : 0),
				"[socket] %s", _s.sockets[_i].name.c_str());
			if (ImGui::IsItemClicked()) PickThis(_instance, Pick::Socket, _i);
		}
		for (int _i = 0; _i < static_cast<int>(_s.bones.size()); ++_i)
			if (_s.bones[_i].parent == _bone) DrawBoneNode(_instance, _i);
		ImGui::TreePop();
	}

	void DrawDrawOrder(Instance& _instance)
	{
		SkeletonAsset& _s = _instance.skeleton;
		if (_s.slots.empty()) { ImGui::TextDisabled("No slot yet."); return; }
		ImGui::TextDisabled("Back first, front last");
		for (int _i = 0; _i < static_cast<int>(_s.slots.size()); ++_i)
		{
			ImGui::PushID(_i);
			ImGui::BeginDisabled(_i == 0);
			if (ImGui::ArrowButton("up", ImGuiDir_Up)) { ChangeSkeleton(_instance); _s.MoveSlot(_i, _i - 1); if (_instance.pick == Pick::Slot && _instance.picked == _i) --_instance.picked; }
			ImGui::EndDisabled();
			ImGui::SameLine();
			ImGui::BeginDisabled(_i + 1 >= static_cast<int>(_s.slots.size()));
			if (ImGui::ArrowButton("down", ImGuiDir_Down)) { ChangeSkeleton(_instance); _s.MoveSlot(_i, _i + 1); if (_instance.pick == Pick::Slot && _instance.picked == _i) ++_instance.picked; }
			ImGui::EndDisabled();
			ImGui::SameLine();
			if (ImGui::Selectable(_s.slots[_i].name.c_str(), _instance.pick == Pick::Slot && _instance.picked == _i)) PickThis(_instance, Pick::Slot, _i);
			ImGui::PopID();
		}
	}

	void DrawSkins(Instance& _instance)
	{
		SkeletonAsset& _s = _instance.skeleton;
		for (int _i = 0; _i < static_cast<int>(_s.skins.size()); ++_i)
			if (ImGui::Selectable(_s.skins[_i].name.c_str(), _s.skins[_i].name == _instance.skin))
			{
				_instance.skin = _s.skins[_i].name;
				++_instance.skeletonVersion;
			}
		const int _current = _s.FindSkin(_instance.skin);
		if (ImGui::Button("New skin"))
		{
			ChangeSkeleton(_instance);
			_instance.skin = _s.skins[_s.AddSkin("skin")].name;
		}
		EditorUI::Tooltip("A skin holds pictures for the slots: the same skeleton and animations with another look. A slot's picture is looked up in the skin worn, then in \"default\".");
		ImGui::SameLine();
		ImGui::BeginDisabled(_current < 0);
		if (ImGui::Button("Duplicate"))
		{
			ChangeSkeleton(_instance);
			const int _copy = _s.DuplicateSkin(_current, _instance.skin + "Copy");
			if (_copy >= 0) _instance.skin = _s.skins[_copy].name;
		}
		ImGui::SameLine();
		ImGui::BeginDisabled(_instance.skin == SkeletonAsset::DEFAULT_SKIN);
		if (ImGui::Button("Delete"))
		{
			ChangeSkeleton(_instance);
			_s.RemoveSkin(_current);
			_instance.skin = SkeletonAsset::DEFAULT_SKIN;
		}
		EditorUI::Tooltip("\"default\" cannot be deleted: it is where a picture is looked for last.");
		ImGui::EndDisabled();
		ImGui::EndDisabled();
		if (_current >= 0 && _instance.skin != SkeletonAsset::DEFAULT_SKIN)
		{
			std::snprintf(_instance.renameBuffer, sizeof(_instance.renameBuffer), "%s", _instance.skin.c_str());
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (ImGui::InputText("##skinName", _instance.renameBuffer, sizeof(_instance.renameBuffer), ImGuiInputTextFlags_EnterReturnsTrue) && _s.FindSkin(_instance.renameBuffer) < 0)
			{
				ChangeSkeleton(_instance);
				if (_s.RenameSkin(_current, _instance.renameBuffer)) _instance.skin = _s.skins[_current].name;
			}
			EditorUI::Tooltip("Renames the skin (Enter). Components that wear it by name must be given the new one.");
		}
	}

	void DrawBoneInspector(Instance& _instance)
	{
		SkeletonAsset& _s = _instance.skeleton;
		const int _b = _instance.picked;
		BoneData& _bone = _s.bones[_b];
		char _name[64];
		std::snprintf(_name, sizeof(_name), "%s", _bone.name.c_str());
		if (ImGui::InputText("Name", _name, sizeof(_name), ImGuiInputTextFlags_EnterReturnsTrue) && _s.FindBone(_name) < 0)
		{
			ChangeSkeleton(_instance);
			_s.RenameBone(_b, _name);
		}
		EditorUI::Tooltip("Enter to rename. Animations find bones by id: renaming breaks nothing.");
		int _parent = _bone.parent;
		if (BoneCombo(_s, "Parent", _parent, true, _b))
		{
			ChangeSkeleton(_instance);
			const std::uint32_t _id = _bone.id;
			std::string _error;
			if (!_s.SetParent(_b, _parent, true, &_error)) LOG_WARNING("Skeletal Editor: " + _error);
			_instance.picked = _s.FindBoneById(_id);
			return;
		}
		EditorUI::Tooltip("The bone stays where it is; its rest pose is changed to the new parent's space.");
		ImGui::SeparatorText("Rest pose");
		EditTransform(_instance, _s.bones[_b].rest, "rest");
		float _length = _s.bones[_b].length;
		if (ImGui::DragFloat("Length", &_length, 0.5f, 0.f, 100000.f) && std::isfinite(_length))
		{
			ChangeSkeleton(_instance, Key(_instance, "length"));
			_s.bones[_b].length = std::max(0.f, _length);
		}
		EditorUI::Tooltip("Along the bone's X axis: how it is drawn, and the reach used by IK.");
		int _inherit = static_cast<int>(_s.bones[_b].inherit);
		if (ImGui::Combo("Inherit", &_inherit, INHERIT_NAMES, IM_ARRAYSIZE(INHERIT_NAMES)))
		{
			ChangeSkeleton(_instance);
			_s.bones[_b].inherit = static_cast<BoneInherit>(_inherit);
		}
		EditorUI::Tooltip("What the bone takes from its parent besides the position: everything, or not its rotation / scale / reflection.");
		bool _limited = _s.bones[_b].limited;
		if (ImGui::Checkbox("Joint limit", &_limited))
		{
			ChangeSkeleton(_instance);
			BoneData& _bone = _s.bones[_b];
			_bone.limited = _limited;
			if (_limited) { _bone.minRotation = _bone.rest.rotation - 45.f; _bone.maxRotation = _bone.rest.rotation + 45.f; }
		}
		EditorUI::Tooltip("IK never turns the bone outside this range of its rotation (degrees, like Rotation above). Animations are not limited.");
		if (_s.bones[_b].limited)
		{
			float _range[2] = { _s.bones[_b].minRotation, _s.bones[_b].maxRotation };
			if (ImGui::DragFloat2("Min, max", _range, 0.5f, -3600.f, 3600.f, "%.1f deg") && std::isfinite(_range[0]) && std::isfinite(_range[1]))
			{
				ChangeSkeleton(_instance, Key(_instance, "limit"));
				_s.bones[_b].minRotation = std::min(_range[0], _range[1]);
				_s.bones[_b].maxRotation = std::max(_range[0], _range[1]);
			}
			EditorUI::Tooltip("Shown as an arc at the bone's origin when it is picked.");
		}
		float _color[4];
		UnpackColor(_s.bones[_b].color, _color);
		if (ImGui::ColorEdit4("Color", _color, ImGuiColorEditFlags_NoInputs))
		{
			ChangeSkeleton(_instance, Key(_instance, "color"));
			_s.bones[_b].color = PackColor(_color);
		}
		EditorUI::Tooltip("Editor only: the color the bone is drawn with.");

		ImGui::SeparatorText("Add");
		if (ImGui::Button("Child bone"))
		{
			ChangeSkeleton(_instance);
			BoneTransform _t;
			_t.position = FVector2(_s.bones[_b].length, 0.f);
			const int _new = _s.AddBone("bone", _b, _t, std::max(20.f, _s.bones[_b].length * 0.75f));
			if (_new >= 0) PickThis(_instance, Pick::Bone, _new);
			return;
		}
		EditorUI::Tooltip("A bone at the tip of this one (or draw one with \"Create bone\").");
		ImGui::SameLine();
		if (ImGui::Button("Slot"))
		{
			ChangeSkeleton(_instance);
			const int _slot = _s.AddSlot(_s.bones[_b].name, _b);
			if (_slot >= 0) PickThis(_instance, Pick::Slot, _slot);
			return;
		}
		EditorUI::Tooltip("A place for a picture on this bone (or drop a picture from the Content browser in the viewport).");
		ImGui::SameLine();
		if (ImGui::Button("Socket"))
		{
			ChangeSkeleton(_instance);
			const int _socket = _s.AddSocket(_s.bones[_b].name + "Socket", _b);
			if (_socket >= 0) PickThis(_instance, Pick::Socket, _socket);
			return;
		}
		EditorUI::Tooltip("A named point on this bone the game can attach things to (GetSocketWorldTransform).");
		ImGui::SameLine();
		if (ImGui::Button("IK"))
		{
			// Two-bone chain (parent, this bone) when there is a parent, else this bone alone; the target is a new bone placed at
			// this bone's tip, beside the chain (under the chain's parent) so it does not move with it.
			const int _chain = _s.bones[_b].parent >= 0 ? _s.bones[_b].parent : _b;
			const int _child = _chain != _b ? _b : -1;
			const int _targetParent = _s.bones[_chain].parent;
			const std::vector<Affine2D>& _world = _instance.preview.GetWorld();
			if (_b < static_cast<int>(_world.size()))
			{
				ChangeSkeleton(_instance);
				const std::uint32_t _boneId = _s.bones[_b].id, _chainId = _s.bones[_chain].id;
				const Affine2D _parentWorld = _targetParent >= 0 && _targetParent < static_cast<int>(_world.size()) ? _world[_targetParent] : Affine2D();
				const FVector2 _tip = _world[_b].Apply(FVector2(_s.bones[_b].length, 0.f));
				BoneTransform _t;
				_t.position = LocalFromWorld(_parentWorld, BoneInherit::Full, Affine2D::Translation(_tip)).position;
				const int _target = _s.AddBone(_s.bones[_b].name + "Target", _targetParent, _t, 0.f);
				const int _ik = _s.AddIk(_s.bones[_b].name + "IK", _s.FindBoneById(_chainId), _child >= 0 ? _s.FindBoneById(_boneId) : -1, _target);
				if (_ik >= 0) PickThis(_instance, Pick::Bone, _target);
			}
			return;
		}
		EditorUI::Tooltip("An IK constraint ending at this bone's tip (with its parent when it has one: two-bone IK), and a new target bone\n"
			"at the tip: move the target (Move tool, Setup or Animate) and the chain follows.");
		if (ImGui::Button("Delete bone"))
		{
			ChangeSkeleton(_instance);
			_s.RemoveBone(_b);
			PickThis(_instance, Pick::None, -1);
		}
		EditorUI::Tooltip("Removes the bone, the bones under it, and their slots and sockets.");
	}

	void DrawRegion(Instance& _instance, int _skin, int _entry)
	{
		SkeletonAsset& _s = _instance.skeleton;
		RegionAttachment _region = _s.skins[_skin].entries[_entry].region;
		const RegionAttachment _before = _region;
		ImGui::PushID(_entry);
		const bool _open = ImGui::TreeNodeEx("##region", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth, "%s", _region.name.c_str());
		if (!_open) { ImGui::PopID(); return; }
		char _name[64];
		std::snprintf(_name, sizeof(_name), "%s", _region.name.c_str());
		bool _renamed = false;
		if (ImGui::InputText("Name", _name, sizeof(_name), ImGuiInputTextFlags_EnterReturnsTrue) && _name[0]) { _region.name = _name; _renamed = true; }
		EditorUI::Tooltip("The attachment name: what a slot's \"Shows\" and the animations' attachment keys refer to.");
		InspectorInternal::DrawAssetPicker("Texture", _region.texture, InspectorInternal::AssetKind::Texture, "(none)");
		if (std::string _dropped; AcceptAssetDrop(_dropped, { ".png", ".jpg", ".jpeg", ".bmp", ".tga", ".gif", ".psd", ".hdr" })) _region.texture = _dropped;
		float _rect[4] = { _region.x, _region.y, _region.w, _region.h };
		if (ImGui::DragFloat4("Rect x y w h", _rect, 1.f, 0.f, 16384.f)) { _region.x = _rect[0]; _region.y = _rect[1]; _region.w = _rect[2]; _region.h = _rect[3]; }
		EditorUI::Tooltip("The part of the texture shown, in pixels. w or h at 0: the whole texture.");
		float _color[4];
		UnpackColor(_region.color, _color);
		if (ImGui::ColorEdit4("Tint", _color, ImGuiColorEditFlags_NoInputs)) _region.color = PackColor(_color);
		// A mesh has its own points: pivot and transform only place the next "Make mesh again".
		const bool _meshed = !_region.mesh.Empty();
		ImGui::BeginDisabled(_meshed);
		ImGui::DragFloat2("Pivot", &_region.pivot.x, 0.01f, 0.f, 1.f);
		EditorUI::Tooltip("The point of the picture (0..1) put at its position: 0.5 0.5 is the middle.");
		EditTransform(_instance, _s.skins[_skin].entries[_entry].region.local, "regionLocal");
		_region.local = _s.skins[_skin].entries[_entry].region.local;
		ImGui::EndDisabled();
		if (_meshed) ImGui::TextDisabled("Pivot and transform: back to a rectangle to change them.");
		const bool _changed = _region.name != _before.name || _region.texture != _before.texture || _region.x != _before.x || _region.y != _before.y
			|| _region.w != _before.w || _region.h != _before.h || _region.pivot.x != _before.pivot.x || _region.pivot.y != _before.pivot.y || _region.color != _before.color;
		if (_changed)
		{
			ChangeSkeleton(_instance, Key(_instance, "region"));
			SlotData& _slot = _s.slots[_s.skins[_skin].entries[_entry].slot];
			if (_renamed && _slot.attachment == _before.name) _slot.attachment = _region.name;	// the slot keeps showing it
			_s.skins[_skin].entries[_entry].region = _region;
		}
		if (_instance.mode == Mode::Setup) DrawMeshInspector(_instance, _skin, _entry);
		ImGui::Separator();
		if (ImGui::SmallButton("Remove picture"))
		{
			ChangeSkeleton(_instance);
			_s.skins[_skin].entries.erase(_s.skins[_skin].entries.begin() + _entry);
		}
		ImGui::TreePop();
		ImGui::PopID();
	}

	void DrawSlotInspector(Instance& _instance)
	{
		SkeletonAsset& _s = _instance.skeleton;
		const int _i = _instance.picked;
		char _name[64];
		std::snprintf(_name, sizeof(_name), "%s", _s.slots[_i].name.c_str());
		if (ImGui::InputText("Name", _name, sizeof(_name), ImGuiInputTextFlags_EnterReturnsTrue) && _name[0] && _s.FindSlot(_name) < 0)
		{
			ChangeSkeleton(_instance);
			_s.slots[_i].name = _name;
		}
		EditorUI::Tooltip("Enter to rename (unique). The game finds slots by name (SetAttachment).");
		int _bone = _s.slots[_i].bone;
		if (BoneCombo(_s, "Bone", _bone, false))
		{
			ChangeSkeleton(_instance);
			_s.slots[_i].bone = _bone;
		}
		EditorUI::Tooltip("The bone the slot follows. Its pictures keep their position relative to the bone (they move with the change).");

		// What the slot shows at setup: the names of its pictures in every skin.
		std::vector<std::string> _names;
		for (const SkinData& _skin : _s.skins)
			for (const SkinData::Entry& _entry : _skin.entries)
				if (_entry.slot == _i && std::find(_names.begin(), _names.end(), _entry.region.name) == _names.end()) _names.push_back(_entry.region.name);
		if (ImGui::BeginCombo("Shows", _s.slots[_i].attachment.empty() ? "(nothing)" : _s.slots[_i].attachment.c_str()))
		{
			if (ImGui::Selectable("(nothing)", _s.slots[_i].attachment.empty())) { ChangeSkeleton(_instance); _s.slots[_i].attachment.clear(); }
			for (const std::string& _n : _names)
				if (ImGui::Selectable(_n.c_str(), _n == _s.slots[_i].attachment)) { ChangeSkeleton(_instance); _s.slots[_i].attachment = _n; }
			ImGui::EndCombo();
		}
		EditorUI::Tooltip("The picture shown at setup (looked up by name in the skin worn, then \"default\"). Animations and the game can change it.");
		float _color[4];
		UnpackColor(_s.slots[_i].color, _color);
		if (ImGui::ColorEdit4("Tint", _color, ImGuiColorEditFlags_NoInputs))
		{
			ChangeSkeleton(_instance, Key(_instance, "slotColor"));
			_s.slots[_i].color = PackColor(_color);
		}
		int _blend = static_cast<int>(_s.slots[_i].blend);
		if (ImGui::Combo("Blend", &_blend, BLEND_NAMES, IM_ARRAYSIZE(BLEND_NAMES)))
		{
			ChangeSkeleton(_instance);
			_s.slots[_i].blend = static_cast<SlotBlend>(_blend);
		}
		EditorUI::Tooltip("How the slot is drawn over what is behind it.");

		int _skin = _s.FindSkin(_instance.skin);
		ImGui::SeparatorText(("Pictures in skin \"" + _instance.skin + "\"").c_str());
		if (_skin >= 0)
			for (int _e = 0; _e < static_cast<int>(_s.skins[_skin].entries.size()); ++_e)
				if (_s.skins[_skin].entries[_e].slot == _i) { DrawRegion(_instance, _skin, _e); if (_e >= static_cast<int>(_s.skins[_skin].entries.size())) break; }
		std::string _texture;
		ImGui::Button("Drop a picture here to add it", ImVec2(-FLT_MIN, 0.f));
		EditorUI::Tooltip("Drop a picture from the Content browser: a new attachment of this slot in this skin, shown at once.");
		if (AcceptAssetDrop(_texture, { ".png", ".jpg", ".jpeg", ".bmp", ".tga", ".gif", ".psd", ".hdr" }))
		{
			ChangeSkeleton(_instance);
			if (_skin < 0) _skin = _s.AddSkin(_instance.skin);
			RegionAttachment _region;
			_region.name = std::filesystem::path(_texture).stem().string();
			_region.texture = _texture;
			_s.SetRegion(_skin, _i, _region);
			_s.slots[_i].attachment = _region.name;
		}
		if (ImGui::Button("Delete slot"))
		{
			ChangeSkeleton(_instance);
			_s.RemoveSlot(_i);
			PickThis(_instance, Pick::None, -1);
		}
	}

	void DrawSocketInspector(Instance& _instance)
	{
		SkeletonAsset& _s = _instance.skeleton;
		const int _i = _instance.picked;
		char _name[64];
		std::snprintf(_name, sizeof(_name), "%s", _s.sockets[_i].name.c_str());
		if (ImGui::InputText("Name", _name, sizeof(_name), ImGuiInputTextFlags_EnterReturnsTrue) && _name[0] && _s.FindSocket(_name) < 0)
		{
			ChangeSkeleton(_instance);
			_s.sockets[_i].name = _name;
		}
		EditorUI::Tooltip("Enter to rename (unique). The game finds sockets by name (GetSocketWorldTransform).");
		int _bone = _s.sockets[_i].bone;
		if (BoneCombo(_s, "Bone", _bone, false))
		{
			ChangeSkeleton(_instance);
			_s.sockets[_i].bone = _bone;
		}
		ImGui::SeparatorText("On the bone");
		EditTransform(_instance, _s.sockets[_i].local, "socket");
		if (ImGui::Button("Delete socket"))
		{
			ChangeSkeleton(_instance);
			_s.sockets.erase(_s.sockets.begin() + _i);
			PickThis(_instance, Pick::None, -1);
		}
	}

	void DrawIkInspector(Instance& _instance)
	{
		SkeletonAsset& _s = _instance.skeleton;
		const int _i = _instance.picked;
		IkConstraintData& _ik = _s.iks[_i];
		char _name[64];
		std::snprintf(_name, sizeof(_name), "%s", _ik.name.c_str());
		if (ImGui::InputText("Name", _name, sizeof(_name), ImGuiInputTextFlags_EnterReturnsTrue) && _name[0] && _s.FindIk(_name) < 0)
		{
			ChangeSkeleton(_instance);
			_s.iks[_i].name = _name;
			return;
		}
		EditorUI::Tooltip("Enter to rename (unique).");
		static const char* const SOLVERS[] = { "One bone", "Two bones", "CCD chain", "FABRIK chain" };
		int _solver = static_cast<int>(_ik.solver);
		if (ImGui::Combo("Solver", &_solver, SOLVERS, IM_ARRAYSIZE(SOLVERS)) && _solver != static_cast<int>(_ik.solver))
		{
			SkeletonAsset _trial = _s;		// no undo step for a change that cannot be made
			if (!_trial.SetIkSolver(_i, static_cast<IkSolver>(_solver)))
				LOG_WARNING("Skeletal Editor: \"" + _s.bones[_ik.bones[0]].name + "\" has no child bone for that solver");
			else
			{
				ChangeSkeleton(_instance);
				_s.SetIkSolver(_i, static_cast<IkSolver>(_solver));
			}
			return;
		}
		EditorUI::Tooltip("One bone: the bone aims at the target.\nTwo bones: exact, with a bend side.\nCCD / FABRIK: a chain of any length from Bone down to End bone; "
			"CCD turns the bones one by one from the tip, FABRIK spreads the bend along the chain.");
		int _bone = _ik.bones[0], _child = _ik.bones[1], _target = _ik.target;
		if (BoneCombo(_s, "Bone", _bone, false)) { ChangeSkeleton(_instance); _s.iks[_i].bones[0] = _bone; return; }
		EditorUI::Tooltip("The first bone of the chain (turned about its origin).");
		if (_ik.solver != IkSolver::OneBone)
		{
			if (BoneCombo(_s, _ik.IsChain() ? "End bone" : "Child bone", _child, false)) { ChangeSkeleton(_instance); _s.iks[_i].bones[1] = _child; return; }
			EditorUI::Tooltip(_ik.IsChain() ? "The last bone of the chain (below Bone): its tip reaches the target." : "A direct child of Bone: its tip reaches the target.");
		}
		if (BoneCombo(_s, "Target", _target, false)) { ChangeSkeleton(_instance); _s.iks[_i].target = _target; return; }
		EditorUI::Tooltip("A bone outside the chain: move it and the chain follows.");
		if (ImGui::Button("Pick target")) { PickThis(_instance, Pick::Bone, _ik.target); return; }
		float _mix = _ik.mix;
		if (ImGui::SliderFloat("Mix", &_mix, 0.f, 1.f))
		{
			ChangeSkeleton(_instance, Key(_instance, "mix"));
			_s.iks[_i].mix = _mix;
		}
		EditorUI::Tooltip("0: the pose is untouched, 1: fully solved.");
		if (_ik.solver == IkSolver::TwoBone)
		{
			bool _positive = _ik.bendPositive;
			if (ImGui::Checkbox("Bend positive", &_positive))
			{
				ChangeSkeleton(_instance);
				_s.iks[_i].bendPositive = _positive;
			}
			EditorUI::Tooltip("Which side the joint goes to.");
		}
		if (_ik.IsChain())
		{
			int _iterations = _ik.iterations;
			if (ImGui::SliderInt("Iterations", &_iterations, 1, IkConstraintData::MAX_ITERATIONS))
			{
				ChangeSkeleton(_instance, Key(_instance, "iterations"));
				_s.iks[_i].iterations = std::clamp(_iterations, 1, IkConstraintData::MAX_ITERATIONS);
			}
			EditorUI::Tooltip("Passes at most (fewer once the tip is on the target). CCD needs more than FABRIK to straighten toward a target out of reach.");
			const std::vector<int> _chain = _s.IkChain(_i);
			if (!_chain.empty()) ImGui::TextDisabled("%d bones in the chain", static_cast<int>(_chain.size()));
		}
		const std::string _problem = _s.IkProblem(_i);
		if (!_problem.empty()) ImGui::TextColored(ImVec4(1.f, 0.55f, 0.35f, 1.f), "Not solved: %s", _problem.c_str());
		if (ImGui::Button("Delete IK"))
		{
			ChangeSkeleton(_instance);
			_s.RemoveIk(_i);
			PickThis(_instance, Pick::None, -1);
		}
		EditorUI::Tooltip("Removes the constraint (the target bone stays).");
	}
}

void SkeletalEditor::DrawHierarchy(Instance& _instance)
{
	SkeletonAsset& _s = _instance.skeleton;
	if (ImGui::Button("+ Root bone"))
	{
		ChangeSkeleton(_instance);
		const int _bone = _s.AddBone(_s.bones.empty() ? "Root" : "root", -1, {}, 40.f);
		if (_bone >= 0) PickThis(_instance, Pick::Bone, _bone);
	}
	EditorUI::Tooltip("A bone with no parent. Drag a bone onto another in the list to make it its child; onto \"Roots\" to free it.");

	if (ImGui::CollapsingHeader("Bones", ImGuiTreeNodeFlags_DefaultOpen))
	{
		ImGui::Selectable("Roots", false);
		if (ImGui::BeginDragDropTarget())
		{
			if (const ImGuiPayload* _payload = ImGui::AcceptDragDropPayload("SKEL_BONE"))
			{
				const int _moved = *static_cast<const int*>(_payload->Data);
				ChangeSkeleton(_instance);
				const std::uint32_t _id = _s.bones[_moved].id;
				_s.SetParent(_moved, -1, true);
				PickThis(_instance, Pick::Bone, _s.FindBoneById(_id));
			}
			ImGui::EndDragDropTarget();
		}
		for (int _i = 0; _i < static_cast<int>(_s.bones.size()); ++_i)
			if (_s.bones[_i].parent < 0) DrawBoneNode(_instance, _i);
	}
	if (ImGui::CollapsingHeader("IK constraints"))
	{
		if (_s.iks.empty()) ImGui::TextDisabled("None: pick a bone, then \"IK\" in the inspector.");
		ImGui::TextDisabled("Solved top to bottom");
		for (int _i = 0; _i < static_cast<int>(_s.iks.size()); ++_i)
		{
			ImGui::PushID(_i);
			const bool _broken = !_s.IkProblem(_i).empty();
			if (_broken) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 0.55f, 0.35f, 1.f));
			if (ImGui::Selectable(_s.iks[_i].name.c_str(), _instance.pick == Pick::Ik && _instance.picked == _i)) PickThis(_instance, Pick::Ik, _i);
			if (_broken) ImGui::PopStyleColor();
			ImGui::PopID();
		}
	}
	if (ImGui::CollapsingHeader("Draw order")) DrawDrawOrder(_instance);
	if (ImGui::CollapsingHeader("Skins")) DrawSkins(_instance);
}

void SkeletalEditor::DrawSetupInspector(Instance& _instance)
{
	SkeletonAsset& _s = _instance.skeleton;
	ImGui::PushItemWidth(-100.f);
	if (_instance.pick == Pick::Bone && _instance.picked >= 0 && _instance.picked < static_cast<int>(_s.bones.size())) DrawBoneInspector(_instance);
	else if (_instance.pick == Pick::Slot && _instance.picked >= 0 && _instance.picked < static_cast<int>(_s.slots.size())) DrawSlotInspector(_instance);
	else if (_instance.pick == Pick::Socket && _instance.picked >= 0 && _instance.picked < static_cast<int>(_s.sockets.size())) DrawSocketInspector(_instance);
	else if (_instance.pick == Pick::Ik && _instance.picked >= 0 && _instance.picked < static_cast<int>(_s.iks.size())) DrawIkInspector(_instance);
	else
	{
		ImGui::TextWrapped("Pick a bone, slot or socket in the viewport or the list.");
		ImGui::Spacing();
		ImGui::TextDisabled("%d bones, %d slots, %d skins, %d sockets", static_cast<int>(_s.bones.size()), static_cast<int>(_s.slots.size()),
			static_cast<int>(_s.skins.size()), static_cast<int>(_s.sockets.size()));
		ImGui::SeparatorText("Bind pose");
		if (ImGui::Button("Set bind pose from rest"))
		{
			ChangeSkeleton(_instance);
			_s.SaveBindPose();
		}
		EditorUI::Tooltip("The bind pose is what meshes will be skinned against: copied from the rest pose only when asked.");
		ImGui::SameLine();
		if (ImGui::Button("Rest from bind pose"))
		{
			ChangeSkeleton(_instance);
			_s.RestoreBindPose();
		}
	}
	ImGui::PopItemWidth();
}
