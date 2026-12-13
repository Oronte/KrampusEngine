#include "SkeletonInstance.h"
#include <algorithm>
#include <cmath>
#include <SFML/Graphics/RenderTarget.hpp>

using namespace Krampus;

std::uint32_t Krampus::MultiplyColor(std::uint32_t _a, std::uint32_t _b)
{
	std::uint32_t _out = 0;
	for (int _shift = 0; _shift < 32; _shift += 8)
	{
		const std::uint32_t _x = (_a >> _shift) & 0xFF, _y = (_b >> _shift) & 0xFF;
		_out |= ((_x * _y + 127) / 255) << _shift;
	}
	return _out;
}

void SkeletonInstance::SetAsset(std::shared_ptr<const SkeletonAsset> _asset)
{
	asset = std::move(_asset);
	ResetPose();
	ikMix.clear();
	if (asset) for (const IkConstraintData& _ik : asset->iks) ikMix.push_back(_ik.mix);
	inverseBind.clear();
	if (asset)
	{
		BindWorld(*asset, inverseBind);
		for (Affine2D& _m : inverseBind)
			if (!_m.Inverse(_m)) _m = Affine2D();		// a bone of zero scale at bind: its vertices cannot be placed, kept where they are
	}
	world.assign(asset ? asset->bones.size() : 0, Affine2D());
	ResolveSkins();
	ResetSlots();
	ResetDrawOrder();
}

void SkeletonInstance::ResetPose()
{
	if (asset) RestPose(*asset, pose);
	else pose.clear();
}

void SkeletonInstance::UpdateWorld(const Affine2D& _root, PoseModifier* _modifier)
{
	if (!asset) return;
	world.resize(asset->bones.size());
	pose.resize(asset->bones.size());
	solved.assign(pose.begin(), pose.end());
	ComputeWorld(*asset, solved, world, _root);
	if (_modifier) _modifier->ModifyPose(*asset, solved, world, _root);
	if (!asset->iks.empty()) ApplyIK(*asset, solved, world, _root, ikMix);
}

bool SkeletonInstance::SetIkMix(int _ik, float _mix)
{
	if (_ik < 0 || _ik >= static_cast<int>(ikMix.size()) || !std::isfinite(_mix)) return false;
	ikMix[_ik] = std::clamp(_mix, 0.f, 1.f);
	return true;
}

void SkeletonInstance::SetSkins(std::vector<std::string> _skins, std::vector<std::string>* _unknown)
{
	skins = std::move(_skins);
	ResolveSkins();
	if (_unknown && asset)
		for (const std::string& _name : skins) if (asset->FindSkin(_name) < 0) _unknown->push_back(_name);
}

void SkeletonInstance::ResolveSkins()
{
	skinIndices.clear();
	if (asset)
	{
		for (auto _it = skins.rbegin(); _it != skins.rend(); ++_it)
			if (const int _skin = asset->FindSkin(*_it); _skin >= 0 && std::find(skinIndices.begin(), skinIndices.end(), _skin) == skinIndices.end())
				skinIndices.push_back(_skin);
		if (const int _default = asset->FindSkin(SkeletonAsset::DEFAULT_SKIN); _default >= 0 && std::find(skinIndices.begin(), skinIndices.end(), _default) == skinIndices.end())
			skinIndices.push_back(_default);
	}
	resolvedDirty = true;
}

bool SkeletonInstance::SetAttachment(int _slot, const std::string& _attachment)
{
	if (_slot < 0 || _slot >= static_cast<int>(slotStates.size())) return false;
	if (slotStates[_slot].attachment != _attachment)
	{
		slotStates[_slot].attachment = _attachment;
		resolvedDirty = true;
	}
	return true;
}

const std::string& SkeletonInstance::GetAttachment(int _slot) const
{
	static const std::string NONE;
	return _slot >= 0 && _slot < static_cast<int>(slotStates.size()) ? slotStates[_slot].attachment : NONE;
}

const RegionAttachment* SkeletonInstance::GetRegion(int _slot) const
{
	Resolve();
	return _slot >= 0 && _slot < static_cast<int>(resolved.size()) ? resolved[_slot] : nullptr;
}

bool SkeletonInstance::SetSlotColor(int _slot, std::uint32_t _rgba)
{
	if (_slot < 0 || _slot >= static_cast<int>(slotStates.size())) return false;
	slotStates[_slot].color = _rgba;
	return true;
}

bool SkeletonInstance::SetAnimationColor(int _slot, std::uint32_t _rgba)
{
	if (_slot < 0 || _slot >= static_cast<int>(slotStates.size())) return false;
	slotStates[_slot].animationColor = _rgba;
	return true;
}

void SkeletonInstance::ResetSlots()
{
	slotStates.clear();
	if (asset) for (const SlotData& _slot : asset->slots) slotStates.push_back({ _slot.attachment, 0xFFFFFFFF, 0xFFFFFFFF });
	resolvedDirty = true;
}

void SkeletonInstance::ResetDrawOrder()
{
	drawOrder.resize(asset ? asset->slots.size() : 0);
	for (size_t _i = 0; _i < drawOrder.size(); ++_i) drawOrder[_i] = static_cast<int>(_i);
}

void SkeletonInstance::Resolve() const
{
	if (!resolvedDirty) return;
	resolved.assign(slotStates.size(), nullptr);
	for (size_t _slot = 0; _slot < slotStates.size() && asset; ++_slot)
	{
		const std::string& _name = slotStates[_slot].attachment;
		if (_name.empty()) continue;
		for (const int _skin : skinIndices)
			if (const RegionAttachment* _region = asset->FindRegion(_skin, static_cast<int>(_slot), _name)) { resolved[_slot] = _region; break; }
	}
	resolvedDirty = false;
}

void SkeletonInstance::UpdateSkinning() const
{
	skinning.resize(world.size());
	for (size_t _i = 0; _i < world.size() && _i < inverseBind.size(); ++_i) skinning[_i] = world[_i] * inverseBind[_i];
}

FVector2 SkeletonInstance::SkinnedPosition(const MeshVertex& _vertex, int _slotBone) const
{
	const auto _valid = [&](int _bone) { return _bone >= 0 && _bone < static_cast<int>(skinning.size()); };	// the editor's asset can change before the preview
	if (_vertex.weights.empty()) return _valid(_slotBone) ? skinning[_slotBone].Apply(_vertex.position) : _vertex.position;
	FVector2 _sum(0.f, 0.f);
	for (const BoneWeight& _w : _vertex.weights)
	{
		if (!_valid(_w.bone)) continue;
		const FVector2 _p = skinning[_w.bone].Apply(_vertex.position);
		_sum.x += _p.x * _w.weight;
		_sum.y += _p.y * _w.weight;
	}
	return _sum;
}

bool SkeletonInstance::MeshPositions(int _slot, std::vector<FVector2>& _out) const
{
	_out.clear();
	const RegionAttachment* _region = GetRegion(_slot);
	if (!_region || _region->mesh.Empty() || !asset) return false;
	const int _bone = asset->slots[_slot].bone;
	if (_bone < 0 || _bone >= static_cast<int>(world.size())) return false;
	UpdateSkinning();
	for (const MeshVertex& _vertex : _region->mesh.vertices) _out.push_back(SkinnedPosition(_vertex, _bone));
	return true;
}

bool SkeletonInstance::RegionQuad(int _slot, const TextureSize& _textureSize, FVector2 _corners[4], float _rect[4]) const
{
	if (!asset) return false;
	Resolve();
	if (_slot < 0 || _slot >= static_cast<int>(resolved.size()) || _slot >= static_cast<int>(asset->slots.size())) return false;
	const RegionAttachment* _region = resolved[_slot];
	const SlotData& _data = asset->slots[_slot];
	if (!_region || _data.bone < 0 || _data.bone >= static_cast<int>(world.size())) return false;

	float _x = _region->x, _y = _region->y, _w = _region->w, _h = _region->h;
	if (_w <= 0.f || _h <= 0.f)
	{
		const FVector2 _size = _textureSize ? _textureSize(_region->texture) : FVector2(0.f, 0.f);
		_x = 0.f; _y = 0.f; _w = _size.x; _h = _size.y;
	}
	if (_w <= 0.f || _h <= 0.f) return false;		// texture unknown: nothing sensible to draw

	const Affine2D _m = world[_data.bone] * Affine2D::FromBone(_region->local);
	const float _left = -_region->pivot.x * _w, _top = -_region->pivot.y * _h;
	_corners[0] = _m.Apply({ _left, _top });
	_corners[1] = _m.Apply({ _left + _w, _top });
	_corners[2] = _m.Apply({ _left + _w, _top + _h });
	_corners[3] = _m.Apply({ _left, _top + _h });
	if (_rect) { _rect[0] = _x; _rect[1] = _y; _rect[2] = _w; _rect[3] = _h; }
	return true;
}

void SkeletonInstance::BuildVertices(std::vector<sf::Vertex>& _vertices, std::vector<Batch>& _batches, const TextureSize& _textureSize) const
{
	_vertices.clear();
	_batches.clear();
	if (!asset) return;
	Resolve();
	UpdateSkinning();
	for (const int _slot : drawOrder)
	{
		if (_slot < 0 || _slot >= static_cast<int>(resolved.size()) || _slot >= static_cast<int>(asset->slots.size())) continue;
		FVector2 _corners[4];
		float _rect[4];
		if (!RegionQuad(_slot, _textureSize, _corners, _rect)) continue;
		const RegionAttachment* _region = resolved[_slot];
		const SlotData& _data = asset->slots[_slot];
		const float _x = _rect[0], _y = _rect[1], _w = _rect[2], _h = _rect[3];

		const std::uint32_t _rgba = MultiplyColor(MultiplyColor(MultiplyColor(_data.color, _region->color), slotStates[_slot].color), slotStates[_slot].animationColor);
		if ((_rgba & 0xFF) == 0) continue;			// fully transparent
		const sf::Color _color(_rgba);
		const sf::Vector2f _uv[4] = { { _x, _y }, { _x + _w, _y }, { _x + _w, _y + _h }, { _x, _y + _h } };

		if (_batches.empty() || _batches.back().texture != _region->texture || _batches.back().blend != _data.blend)
			_batches.push_back({ _region->texture, _data.blend, _vertices.size(), 0 });
		if (const MeshData& _mesh = _region->mesh; !_mesh.Empty())
		{
			for (const int _index : _mesh.triangles)
			{
				const MeshVertex& _vertex = _mesh.vertices[_index];
				const FVector2 _p = SkinnedPosition(_vertex, _data.bone);
				_vertices.push_back(sf::Vertex{ sf::Vector2f(_p.x, _p.y), _color, sf::Vector2f(_x + _vertex.uv.x * _w, _y + _vertex.uv.y * _h) });
			}
			_batches.back().count += _mesh.triangles.size();
			continue;
		}
		for (const int _k : { 0, 1, 2, 0, 2, 3 })
			_vertices.push_back(sf::Vertex{ sf::Vector2f(_corners[_k].x, _corners[_k].y), _color, _uv[_k] });
		_batches.back().count += 6;
	}
}

void Krampus::DrawSkeletonBatches(sf::RenderTarget& _target, const std::vector<sf::Vertex>& _vertices, const std::vector<SkeletonInstance::Batch>& _batches,
	const std::function<const sf::Texture*(const std::string&)>& _texture, sf::RenderStates _states)
{
	for (const SkeletonInstance::Batch& _batch : _batches)
	{
		_states.texture = _texture(_batch.texture);
		_states.blendMode = _batch.blend == SlotBlend::Additive ? sf::BlendAdd : (_batch.blend == SlotBlend::Multiply ? sf::BlendMultiply : sf::BlendAlpha);
		_target.draw(_vertices.data() + _batch.first, _batch.count, sf::PrimitiveType::Triangles, _states);
	}
}
