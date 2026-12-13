#include "SkeletalEditorInternal.h"
#include "EditorWidgets.h"
#include "Utilities/Debug/Logger.h"
#include <SFML/Graphics/Image.hpp>
#include <SFML/Graphics/Texture.hpp>
#include <algorithm>
#include <cmath>

using namespace Krampus;
using namespace Krampus::SkeletalEditor;

// Skeletal Editor: meshes of the pictures (Setup). Make a grid mesh over a picture, choose the bones that bend it, compute weights,
// paint them in the viewport (SkeletalEditorViewport.cpp) or type them in the weight table. Every change takes an undo step first.

namespace
{
	bool ValidBone(const SkeletonAsset& _s, int _bone) { return _bone >= 0 && _bone < static_cast<int>(_s.bones.size()); }

	// Auto weights starts from the slot's bone, its parent and its children: the bones a picture on a joint usually bends with.
	void DefaultWeightBones(Instance& _instance, int _slot)
	{
		const SkeletonAsset& _s = _instance.skeleton;
		_instance.weightBones.clear();
		_instance.weightBonesSlot = _slot;
		const int _bone = _s.slots[_slot].bone;
		if (!ValidBone(_s, _bone)) return;
		_instance.weightBones.push_back(_bone);
		if (_s.bones[_bone].parent >= 0) _instance.weightBones.push_back(_s.bones[_bone].parent);
		for (int _i = 0; _i < static_cast<int>(_s.bones.size()); ++_i)
			if (_s.bones[_i].parent == _bone) _instance.weightBones.push_back(_i);
		if (!ValidBone(_s, _instance.paintBone)) _instance.paintBone = _bone;
	}

	void MakeMesh(Instance& _instance, int _skin, int _entry)
	{
		SkeletonAsset& _s = _instance.skeleton;
		const SkinData::Entry& _e = _s.skins[_skin].entries[_entry];
		const sf::Texture* _texture = TextureOf(_instance, _e.region.texture);
		const FVector2 _size = _texture ? FVector2(static_cast<float>(_texture->getSize().x), static_cast<float>(_texture->getSize().y)) : FVector2(0.f, 0.f);
		sf::Image _image;
		if (_instance.meshFit && _texture) _image = _texture->copyToImage();
		MeshData _mesh = GridMesh(_s, _e.slot, _e.region, _size, _instance.meshColumns, _instance.meshRows,
			_instance.meshFit && _image.getSize().x > 0 ? &_image : nullptr);
		if (_mesh.Empty())
		{
			LOG_WARNING("Skeletal Editor: no mesh made for \"" + _e.region.name + "\" (picture not loaded, or no opaque pixel in it)");
			return;
		}
		ChangeSkeleton(_instance);
		_s.skins[_skin].entries[_entry].region.mesh = std::move(_mesh);
	}

	// The bones the weight table shows: those the vertices use, the slot's bone and the bones chosen for Auto weights.
	std::vector<int> TableBones(const Instance& _instance, const MeshData& _mesh, int _slotBone)
	{
		std::vector<int> _bones;
		const auto _add = [&](int _b) { if (ValidBone(_instance.skeleton, _b) && std::find(_bones.begin(), _bones.end(), _b) == _bones.end()) _bones.push_back(_b); };
		_add(_slotBone);
		for (const MeshVertex& _v : _mesh.vertices) for (const BoneWeight& _w : _v.weights) _add(_w.bone);
		for (const int _b : _instance.weightBones) _add(_b);
		std::sort(_bones.begin(), _bones.end());
		return _bones;
	}

	void DrawWeightTable(Instance& _instance, int _skin, int _entry)
	{
		SkeletonAsset& _s = _instance.skeleton;
		const int _slotBone = _s.slots[_s.skins[_skin].entries[_entry].slot].bone;
		const std::vector<int> _bones = TableBones(_instance, _s.skins[_skin].entries[_entry].region.mesh, _slotBone);
		const int _columns = static_cast<int>(_bones.size()) + 1;
		if (_columns > 64 || !ImGui::BeginTable("##weights", _columns, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY,
			ImVec2(0.f, 220.f)))
			return;
		ImGui::TableSetupScrollFreeze(1, 1);
		ImGui::TableSetupColumn("Vertex", ImGuiTableColumnFlags_WidthFixed, 50.f);
		for (const int _b : _bones) ImGui::TableSetupColumn(_s.bones[_b].name.c_str(), ImGuiTableColumnFlags_WidthFixed, 70.f);
		ImGui::TableHeadersRow();
		ImGuiListClipper _clipper;
		_clipper.Begin(static_cast<int>(_s.skins[_skin].entries[_entry].region.mesh.vertices.size()));
		while (_clipper.Step())
			for (int _v = _clipper.DisplayStart; _v < _clipper.DisplayEnd; ++_v)
			{
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::Text("%d", _v);
				for (const int _b : _bones)
				{
					ImGui::TableNextColumn();
					MeshVertex& _vertex = _s.skins[_skin].entries[_entry].region.mesh.vertices[_v];
					float _w = VertexWeight(_vertex, _b, _slotBone);
					ImGui::PushID(_v * 1024 + _b);
					ImGui::SetNextItemWidth(-FLT_MIN);
					if (ImGui::DragFloat("##w", &_w, 0.005f, 0.f, 1.f, "%.3f"))
					{
						ChangeSkeleton(_instance, "weightTable." + std::to_string(_v) + "." + std::to_string(_b));
						SetVertexWeight(_s.skins[_skin].entries[_entry].region.mesh.vertices[_v], _b, _w, _slotBone);
					}
					ImGui::PopID();
				}
			}
		ImGui::EndTable();
	}
}

RegionAttachment* SkeletalEditor::ShownRegion(Instance& _instance, int _slot)
{
	const RegionAttachment* _shown = _instance.preview.GetRegion(_slot);
	for (SkinData& _skin : _instance.skeleton.skins)
		for (SkinData::Entry& _entry : _skin.entries)
			if (&_entry.region == _shown) return &_entry.region;
	return nullptr;
}

bool SkeletalEditor::PaintingWeights(Instance& _instance)
{
	if (!_instance.weightPaint || _instance.mode != Mode::Setup || _instance.pick != Pick::Slot) return false;
	if (_instance.picked < 0 || _instance.picked >= static_cast<int>(_instance.skeleton.slots.size())) return false;
	const RegionAttachment* _region = ShownRegion(_instance, _instance.picked);
	return _region && !_region->mesh.Empty() && ValidBone(_instance.skeleton, _instance.paintBone);
}

std::uint32_t SkeletalEditor::WeightColor(float _weight, std::uint8_t _alpha)
{
	const float _w = std::clamp(_weight, 0.f, 1.f);
	const auto _byte = [](float _v) { return static_cast<std::uint32_t>(std::clamp(_v, 0.f, 1.f) * 255.f + 0.5f); };
	return (_byte(_w) << 24) | (_byte(1.f - std::abs(2.f * _w - 1.f)) << 16) | (_byte(1.f - _w) << 8) | _alpha;
}

void SkeletalEditor::DrawMeshInspector(Instance& _instance, int _skin, int _entry)
{
	SkeletonAsset& _s = _instance.skeleton;
	const int _slot = _s.skins[_skin].entries[_entry].slot;
	if (_slot < 0 || _slot >= static_cast<int>(_s.slots.size())) return;
	if (_instance.weightBonesSlot != _slot) DefaultWeightBones(_instance, _slot);
	const MeshData& _mesh = _s.skins[_skin].entries[_entry].region.mesh;

	ImGui::SeparatorText("Mesh");
	if (_mesh.Empty()) ImGui::TextDisabled("A plain rectangle. A mesh lets bones bend the picture.");
	else ImGui::Text("%d vertices, %d triangles", static_cast<int>(_mesh.vertices.size()), static_cast<int>(_mesh.triangles.size() / 3));
	int _grid[2] = { _instance.meshColumns, _instance.meshRows };
	if (ImGui::DragInt2("Columns, rows", _grid, 0.1f, 1, 64)) { _instance.meshColumns = std::clamp(_grid[0], 1, 64); _instance.meshRows = std::clamp(_grid[1], 1, 64); }
	EditorUI::Tooltip("Cells of the grid laid over the picture. More cells bend more smoothly.");
	ImGui::Checkbox("Follow the picture's shape", &_instance.meshFit);
	EditorUI::Tooltip("Leave out the cells with no visible pixel (alpha), so the mesh hugs the picture.");
	if (ImGui::Button(_mesh.Empty() ? "Make mesh" : "Make mesh again")) MakeMesh(_instance, _skin, _entry);
	EditorUI::Tooltip("A grid placed where the picture is at the bind pose. Making it again drops the weights.");
	if (_s.skins[_skin].entries[_entry].region.mesh.Empty()) return;
	ImGui::SameLine();
	if (ImGui::Button("Back to a rectangle"))
	{
		ChangeSkeleton(_instance);
		_s.skins[_skin].entries[_entry].region.mesh = MeshData();
		_instance.weightPaint = false;
		return;
	}

	ImGui::SeparatorText("Weights");
	if (ImGui::TreeNodeEx("Bones for Auto weights", ImGuiTreeNodeFlags_SpanAvailWidth))
	{
		for (int _b = 0; _b < static_cast<int>(_s.bones.size()); ++_b)
		{
			auto _it = std::find(_instance.weightBones.begin(), _instance.weightBones.end(), _b);
			bool _on = _it != _instance.weightBones.end();
			ImGui::PushID(_b);
			if (ImGui::Checkbox(_s.bones[_b].name.c_str(), &_on))
			{
				if (_on) _instance.weightBones.push_back(_b);
				else _instance.weightBones.erase(_it);
			}
			ImGui::PopID();
		}
		ImGui::TreePop();
	}
	ImGui::BeginDisabled(_instance.weightBones.empty());
	if (ImGui::Button("Auto weights"))
	{
		ChangeSkeleton(_instance);
		AutoWeights(_s, _s.skins[_skin].entries[_entry].region.mesh, _instance.weightBones);
	}
	ImGui::EndDisabled();
	EditorUI::Tooltip("Each vertex goes to the nearest bones (at the bind pose) of the list above, up to 4. Replaces the weights.");

	ImGui::Checkbox("Paint weights", &_instance.weightPaint);
	EditorUI::Tooltip("In the viewport, the left button paints the bone below on the picked picture; the colors show its weight (blue 0, red 1).");
	if (_instance.weightPaint)
	{
		const char* _preview = ValidBone(_s, _instance.paintBone) ? _s.bones[_instance.paintBone].name.c_str() : "(none)";
		if (ImGui::BeginCombo("Paint bone", _preview))
		{
			for (int _b = 0; _b < static_cast<int>(_s.bones.size()); ++_b)
				if (ImGui::Selectable(_s.bones[_b].name.c_str(), _b == _instance.paintBone)) _instance.paintBone = _b;
			ImGui::EndCombo();
		}
		ImGui::SliderFloat("Brush radius", &_instance.brushRadius, 4.f, 200.f, "%.0f px");
		ImGui::SliderFloat("Brush strength", &_instance.brushStrength, 0.05f, 4.f, "%.2f / s");
		EditorUI::Tooltip("Weight added (or removed) per second at the center of the brush; less toward its edge.");
		if (ImGui::RadioButton("Add", !_instance.brushRemove)) _instance.brushRemove = false;
		ImGui::SameLine();
		if (ImGui::RadioButton("Remove", _instance.brushRemove)) _instance.brushRemove = true;
		EditorUI::Tooltip("Removed weight goes to the vertex's other bones. A vertex's only bone cannot be removed.");
	}
	if (ImGui::TreeNodeEx("Weight table", ImGuiTreeNodeFlags_SpanAvailWidth))
	{
		DrawWeightTable(_instance, _skin, _entry);
		ImGui::TreePop();
	}
}
