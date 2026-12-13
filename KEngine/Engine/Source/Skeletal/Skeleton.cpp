#include "Skeleton.h"
#include "Core/TextAssets.h"
#include "Skeletal/SharedAsset.h"
#include "Skeletal/TextParse.h"
#include <algorithm>
#include <charconv>
#include <format>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

using namespace Krampus;
using namespace Krampus::TextParse;

namespace
{
	bool ParseTransform(std::string_view _text, BoneTransform& _out)
	{
		std::vector<std::string_view> _values;
		for (std::string_view _v : Split(_text, ' ')) if (!_v.empty()) _values.push_back(_v);
		return _values.size() == 6 && Parse(_values[0], _out.position.x) && Parse(_values[1], _out.position.y) && Parse(_values[2], _out.rotation)
			&& Parse(_values[3], _out.scale.x) && Parse(_values[4], _out.scale.y) && Parse(_values[5], _out.shear) && _out.IsFinite();
	}

	std::string Write(const BoneTransform& _t)
	{
		return std::format("{} {} {} {} {} {}", _t.position.x, _t.position.y, _t.rotation, _t.scale.x, _t.scale.y, _t.shear);
	}

}

// ---- Lookup

int SkeletonAsset::FindBone(const std::string& _name) const
{
	for (size_t _i = 0; _i < bones.size(); ++_i) if (bones[_i].name == _name) return static_cast<int>(_i);
	return -1;
}

int SkeletonAsset::FindBoneById(std::uint32_t _id) const
{
	for (size_t _i = 0; _i < bones.size(); ++_i) if (bones[_i].id == _id) return static_cast<int>(_i);
	return -1;
}

int SkeletonAsset::FindSlot(const std::string& _name) const
{
	for (size_t _i = 0; _i < slots.size(); ++_i) if (slots[_i].name == _name) return static_cast<int>(_i);
	return -1;
}

int SkeletonAsset::FindSkin(const std::string& _name) const
{
	for (size_t _i = 0; _i < skins.size(); ++_i) if (skins[_i].name == _name) return static_cast<int>(_i);
	return -1;
}

const RegionAttachment* SkeletonAsset::FindRegion(int _skin, int _slot, const std::string& _name) const
{
	if (_skin < 0 || _skin >= static_cast<int>(skins.size())) return nullptr;
	for (const SkinData::Entry& _entry : skins[_skin].entries)
		if (_entry.slot == _slot && _entry.region.name == _name) return &_entry.region;
	return nullptr;
}

int SkeletonAsset::FindSocket(const std::string& _name) const
{
	for (size_t _i = 0; _i < sockets.size(); ++_i) if (sockets[_i].name == _name) return static_cast<int>(_i);
	return -1;
}

int SkeletonAsset::FindIk(const std::string& _name) const
{
	for (size_t _i = 0; _i < iks.size(); ++_i) if (iks[_i].name == _name) return static_cast<int>(_i);
	return -1;
}

bool SkeletonAsset::IsDescendant(int _bone, int _ancestor) const
{
	// Bounded walk: a broken (cyclic) asset cannot loop forever.
	for (size_t _steps = 0; _bone >= 0 && _bone < static_cast<int>(bones.size()) && _steps <= bones.size(); ++_steps)
	{
		if (_bone == _ancestor) return true;
		_bone = bones[_bone].parent;
	}
	return false;
}

// ---- Structure

std::string SkeletonAsset::UniqueBoneName(const std::string& _wanted, int _ignore) const
{
	std::string _base = CleanName(_wanted);
	if (_base.empty()) _base = "Bone";
	const auto _taken = [&](const std::string& _name)
	{
		const int _found = FindBone(_name);
		return _found >= 0 && _found != _ignore;
	};
	if (!_taken(_base)) return _base;
	for (int _n = 2;; ++_n)
		if (std::string _name = std::format("{}_{}", _base, _n); !_taken(_name)) return _name;
}

int SkeletonAsset::AddBone(const std::string& _name, int _parent, const BoneTransform& _rest, float _length)
{
	if (_parent < -1 || _parent >= static_cast<int>(bones.size()) || !_rest.IsFinite() || !std::isfinite(_length)) return -1;
	BoneData _bone;
	_bone.id = nextId++;
	_bone.name = UniqueBoneName(_name);
	_bone.parent = _parent;
	_bone.rest = _bone.bind = _rest;
	_bone.length = std::max(0.f, _length);
	bones.push_back(std::move(_bone));		// after its parent: the order stays parents-first, no other index moves
	return static_cast<int>(bones.size()) - 1;
}

bool SkeletonAsset::RemoveBone(int _bone)
{
	if (_bone < 0 || _bone >= static_cast<int>(bones.size())) return false;
	std::vector<int> _remap(bones.size(), -1);
	std::vector<BoneData> _kept;
	for (size_t _i = 0; _i < bones.size(); ++_i)
	{
		const int _parent = bones[_i].parent;
		const bool _removed = static_cast<int>(_i) == _bone || (_parent >= 0 && _remap[_parent] < 0);	// parents first: one pass
		if (_removed) continue;
		_remap[_i] = static_cast<int>(_kept.size());
		_kept.push_back(std::move(bones[_i]));
		_kept.back().parent = _parent >= 0 ? _remap[_parent] : -1;
	}
	bones = std::move(_kept);
	std::vector<bool> _dropSlots(slots.size());
	for (size_t _i = 0; _i < slots.size(); ++_i)
	{
		const int _b = slots[_i].bone;
		_dropSlots[_i] = _b < 0 || _b >= static_cast<int>(_remap.size()) || _remap[_b] < 0;
		if (!_dropSlots[_i]) slots[_i].bone = _remap[_b];
	}
	DropSlots(_dropSlots);
	std::erase_if(sockets, [&](const SocketData& _s) { return _s.bone < 0 || _s.bone >= static_cast<int>(_remap.size()) || _remap[_s.bone] < 0; });
	for (SocketData& _socket : sockets) _socket.bone = _remap[_socket.bone];
	const auto _gone = [&](int _b) { return _b < 0 || _b >= static_cast<int>(_remap.size()) || _remap[_b] < 0; };
	std::erase_if(iks, [&](const IkConstraintData& _ik) { return _gone(_ik.bones[0]) || (_ik.bones[1] >= 0 && _gone(_ik.bones[1])) || _gone(_ik.target); });
	for (IkConstraintData& _ik : iks)
	{
		_ik.bones[0] = _remap[_ik.bones[0]];
		if (_ik.bones[1] >= 0) _ik.bones[1] = _remap[_ik.bones[1]];
		_ik.target = _remap[_ik.target];
	}
	RemapMeshBones(_remap);
	return true;
}

bool SkeletonAsset::SetParent(int _bone, int _parent, bool _keepWorld, std::string* _error)
{
	const int _count = static_cast<int>(bones.size());
	if (_bone < 0 || _bone >= _count || _parent < -1 || _parent >= _count)
	{
		if (_error) *_error = "Invalid bone";
		return false;
	}
	if (_parent >= 0 && IsDescendant(_parent, _bone))
	{
		if (_error) *_error = std::format("\"{}\" cannot be parented to \"{}\": it is one of its descendants", bones[_bone].name, bones[_parent].name);
		return false;
	}
	if (_keepWorld)
	{
		// Rest and bind both keep their world placement, so meshes bound to the old hierarchy do not jump.
		std::vector<BoneTransform> _local;
		std::vector<Affine2D> _world(bones.size());
		for (const bool _bind : { false, true })
		{
			_bind ? BindPose(*this, _local) : RestPose(*this, _local);
			ComputeWorld(*this, _local, _world);
			const BoneTransform _new = LocalFromWorld(_parent >= 0 ? _world[_parent] : Affine2D(), bones[_bone].inherit, _world[_bone]);
			(_bind ? bones[_bone].bind : bones[_bone].rest) = _new;
		}
	}
	bones[_bone].parent = _parent;
	Reorder();
	return true;
}

bool SkeletonAsset::RenameBone(int _bone, const std::string& _name)
{
	if (_bone < 0 || _bone >= static_cast<int>(bones.size())) return false;
	const std::string _clean = CleanName(_name);
	if (_clean.empty()) return false;
	const int _other = FindBone(_clean);
	if (_other >= 0 && _other != _bone) return false;
	bones[_bone].name = _clean;
	return true;
}

int SkeletonAsset::AddSocket(const std::string& _name, int _bone, const BoneTransform& _local)
{
	if (_bone < 0 || _bone >= static_cast<int>(bones.size()) || !_local.IsFinite()) return -1;
	std::string _base = CleanName(_name);
	if (_base.empty()) _base = "Socket";
	std::string _unique = _base;
	for (int _n = 2; FindSocket(_unique) >= 0; ++_n) _unique = std::format("{}_{}", _base, _n);
	sockets.push_back({ nextId++, _unique, _bone, _local });
	return static_cast<int>(sockets.size()) - 1;
}

void SkeletonAsset::Reorder()
{
	const int _count = static_cast<int>(bones.size());
	std::vector<std::vector<int>> _children(_count);
	std::vector<int> _stack;
	for (int _i = _count - 1; _i >= 0; --_i)
	{
		const int _parent = bones[_i].parent;
		if (_parent >= 0 && _parent < _count) _children[_parent].push_back(_i);
		else _stack.push_back(_i);
	}
	// Children were pushed last-first: popping visits siblings in their current order.
	std::vector<int> _order, _remap(_count, -1);
	while (!_stack.empty())
	{
		const int _i = _stack.back();
		_stack.pop_back();
		if (_remap[_i] >= 0) continue;
		_remap[_i] = static_cast<int>(_order.size());
		_order.push_back(_i);
		for (int _child : _children[_i]) _stack.push_back(_child);
	}
	// A bone left out sits in a cycle: kept at the end as a root (Validate reports nothing then, Decode checks cycles before).
	for (int _i = 0; _i < _count; ++_i)
		if (_remap[_i] < 0) { _remap[_i] = static_cast<int>(_order.size()); _order.push_back(_i); bones[_i].parent = -1; }

	std::vector<BoneData> _sorted;
	_sorted.reserve(_count);
	for (int _old : _order)
	{
		_sorted.push_back(std::move(bones[_old]));
		if (_sorted.back().parent >= 0) _sorted.back().parent = _remap[_sorted.back().parent];
	}
	bones = std::move(_sorted);
	for (SocketData& _socket : sockets) if (_socket.bone >= 0 && _socket.bone < _count) _socket.bone = _remap[_socket.bone];
	for (SlotData& _slot : slots) if (_slot.bone >= 0 && _slot.bone < _count) _slot.bone = _remap[_slot.bone];
	for (IkConstraintData& _ik : iks)
		for (int* _b : { &_ik.bones[0], &_ik.bones[1], &_ik.target }) if (*_b >= 0 && *_b < _count) *_b = _remap[*_b];
	RemapMeshBones(_remap);
}

void SkeletonAsset::RemapMeshBones(const std::vector<int>& _remap)
{
	for (SkinData& _skin : skins)
		for (SkinData::Entry& _entry : _skin.entries)
			for (MeshVertex& _vertex : _entry.region.mesh.vertices)
			{
				// A removed bone's part goes to the others (the vertex follows its slot's bone when none is left).
				std::erase_if(_vertex.weights, [&](const BoneWeight& _w) { return _w.bone < 0 || _w.bone >= static_cast<int>(_remap.size()) || _remap[_w.bone] < 0; });
				float _sum = 0.f;
				for (BoneWeight& _w : _vertex.weights) { _w.bone = _remap[_w.bone]; _sum += _w.weight; }
				if (_sum <= 1e-6f) _vertex.weights.clear();
				else for (BoneWeight& _w : _vertex.weights) _w.weight /= _sum;
			}
}

int SkeletonAsset::AddIk(const std::string& _name, int _bone, int _childBone, int _target)
{
	const int _count = static_cast<int>(bones.size());
	if (_bone < 0 || _bone >= _count || _childBone < -1 || _childBone >= _count || _target < 0 || _target >= _count) return -1;
	std::string _base = TextParse::CleanName(_name);
	if (_base.empty()) _base = "IK";
	std::string _unique = _base;
	for (int _n = 2; FindIk(_unique) >= 0; ++_n) _unique = std::format("{}_{}", _base, _n);
	IkConstraintData _ik;
	_ik.id = nextId++;
	_ik.name = _unique;
	_ik.bones[0] = _bone;
	_ik.bones[1] = _childBone;
	_ik.target = _target;
	_ik.solver = _childBone >= 0 ? IkSolver::TwoBone : IkSolver::OneBone;
	if (_childBone >= 0)
	{
		// The bend side the rest pose already has, so adding the constraint does not flip the chain.
		std::vector<BoneTransform> _local;
		std::vector<Affine2D> _world(bones.size());
		RestPose(*this, _local);
		ComputeWorld(*this, _local, _world);
		const FVector2 _a = _world[_bone].Origin(), _toJoint = _world[_childBone].Origin() - _a, _toTarget = _world[_target].Origin() - _a;
		_ik.bendPositive = _toTarget.x * _toJoint.y - _toTarget.y * _toJoint.x >= 0.f;
	}
	iks.push_back(std::move(_ik));
	return static_cast<int>(iks.size()) - 1;
}

bool SkeletonAsset::RemoveIk(int _ik)
{
	if (_ik < 0 || _ik >= static_cast<int>(iks.size())) return false;
	iks.erase(iks.begin() + _ik);
	return true;
}

std::string SkeletonAsset::IkProblem(int _ik) const
{
	if (_ik < 0 || _ik >= static_cast<int>(iks.size())) return "No such IK constraint";
	const IkConstraintData& _c = iks[_ik];
	const int _count = static_cast<int>(bones.size());
	const auto _valid = [&](int _b) { return _b >= 0 && _b < _count; };
	if (!_valid(_c.bones[0])) return "No bone";
	if (_c.bones[1] >= 0 && !_valid(_c.bones[1])) return "No end bone";
	if (!_valid(_c.target)) return "No target bone";
	switch (_c.solver)
	{
	case IkSolver::OneBone:
		if (_c.bones[1] >= 0) return "A one-bone IK has no end bone";
		break;
	case IkSolver::TwoBone:
		if (_c.bones[1] < 0) return "A two-bone IK needs a child bone";
		if (bones[_c.bones[1]].parent != _c.bones[0])
			return std::format("\"{}\" is not a direct child of \"{}\"", bones[_c.bones[1]].name, bones[_c.bones[0]].name);
		break;
	default:
		if (_c.bones[1] < 0 || _c.bones[1] == _c.bones[0] || !IsDescendant(_c.bones[1], _c.bones[0]))
			return std::format("The end bone must be below \"{}\" (a chain of 2 bones or more)", bones[_c.bones[0]].name);
		break;
	}
	if (IsDescendant(_c.target, _c.bones[0]))
		return std::format("The target \"{}\" must not be \"{}\" or below it (it would move with the chain)", bones[_c.target].name, bones[_c.bones[0]].name);
	return {};
}

std::vector<int> SkeletonAsset::IkChain(int _ik) const
{
	std::vector<int> _chain;
	if (!IkProblem(_ik).empty()) return _chain;
	const IkConstraintData& _c = iks[_ik];
	for (int _b = _c.bones[1] >= 0 ? _c.bones[1] : _c.bones[0]; _b >= 0; _b = _b == _c.bones[0] ? -1 : bones[_b].parent) _chain.push_back(_b);
	std::reverse(_chain.begin(), _chain.end());
	return _chain;
}

bool SkeletonAsset::SetIkSolver(int _ik, IkSolver _solver)
{
	if (_ik < 0 || _ik >= static_cast<int>(iks.size())) return false;
	IkConstraintData& _c = iks[_ik];
	const int _start = _c.bones[0];
	if (_start < 0 || _start >= static_cast<int>(bones.size())) return false;
	const auto _firstChild = [&](int _b) { for (int _i = _b + 1; _i < static_cast<int>(bones.size()); ++_i) if (bones[_i].parent == _b) return _i; return -1; };
	int _end = -1;
	if (_solver == IkSolver::TwoBone)
	{
		_end = _c.bones[1] >= 0 && bones[_c.bones[1]].parent == _start ? _c.bones[1] : _firstChild(_start);
		if (_end < 0) return false;
	}
	else if (_solver != IkSolver::OneBone)
	{
		// Keep a valid end; else follow first children down to the deepest bone.
		if (_c.bones[1] >= 0 && _c.bones[1] != _start && IsDescendant(_c.bones[1], _start)) _end = _c.bones[1];
		else for (int _b = _firstChild(_start); _b >= 0; _b = _firstChild(_b)) _end = _b;
		if (_end < 0) return false;
	}
	_c.solver = _solver;
	_c.bones[1] = _end;
	return true;
}

// ---- Slots, skins, attachments

int SkeletonAsset::AddSlot(const std::string& _name, int _bone, const std::string& _attachment)
{
	if (_bone < 0 || _bone >= static_cast<int>(bones.size())) return -1;
	std::string _base = CleanName(_name);
	if (_base.empty()) _base = "Slot";
	std::string _unique = _base;
	for (int _n = 2; FindSlot(_unique) >= 0; ++_n) _unique = std::format("{}_{}", _base, _n);
	SlotData _slot;
	_slot.id = nextId++;
	_slot.name = _unique;
	_slot.bone = _bone;
	_slot.attachment = CleanName(_attachment);
	slots.push_back(std::move(_slot));
	return static_cast<int>(slots.size()) - 1;
}

void SkeletonAsset::DropSlots(const std::vector<bool>& _drop)
{
	std::vector<int> _remap(slots.size(), -1);
	std::vector<SlotData> _kept;
	for (size_t _i = 0; _i < slots.size(); ++_i)
	{
		if (_i < _drop.size() && _drop[_i]) continue;
		_remap[_i] = static_cast<int>(_kept.size());
		_kept.push_back(std::move(slots[_i]));
	}
	slots = std::move(_kept);
	for (SkinData& _skin : skins)
	{
		std::erase_if(_skin.entries, [&](const SkinData::Entry& _e) { return _e.slot < 0 || _e.slot >= static_cast<int>(_remap.size()) || _remap[_e.slot] < 0; });
		for (SkinData::Entry& _entry : _skin.entries) _entry.slot = _remap[_entry.slot];
	}
}

bool SkeletonAsset::RemoveSlot(int _slot)
{
	if (_slot < 0 || _slot >= static_cast<int>(slots.size())) return false;
	std::vector<bool> _drop(slots.size());
	_drop[_slot] = true;
	DropSlots(_drop);
	return true;
}

bool SkeletonAsset::MoveSlot(int _from, int _to)
{
	const int _count = static_cast<int>(slots.size());
	if (_from < 0 || _from >= _count || _to < 0 || _to >= _count) return false;
	if (_from == _to) return true;
	const auto _moved = [&](int _i)		// where index _i ends up
	{
		if (_i == _from) return _to;
		if (_from < _to && _i > _from && _i <= _to) return _i - 1;
		if (_to < _from && _i >= _to && _i < _from) return _i + 1;
		return _i;
	};
	SlotData _slot = std::move(slots[_from]);
	slots.erase(slots.begin() + _from);
	slots.insert(slots.begin() + _to, std::move(_slot));
	for (SkinData& _skin : skins) for (SkinData::Entry& _entry : _skin.entries) _entry.slot = _moved(_entry.slot);
	return true;
}

int SkeletonAsset::AddSkin(const std::string& _name)
{
	std::string _base = CleanName(_name);
	if (_base.empty()) _base = "Skin";
	std::string _unique = _base;
	for (int _n = 2; FindSkin(_unique) >= 0; ++_n) _unique = std::format("{}_{}", _base, _n);
	skins.push_back({ _unique, {} });
	return static_cast<int>(skins.size()) - 1;
}

int SkeletonAsset::DuplicateSkin(int _skin, const std::string& _name)
{
	if (_skin < 0 || _skin >= static_cast<int>(skins.size())) return -1;
	const int _copy = AddSkin(_name);
	skins[_copy].entries = skins[_skin].entries;
	return _copy;
}

bool SkeletonAsset::RenameSkin(int _skin, const std::string& _name)
{
	if (_skin < 0 || _skin >= static_cast<int>(skins.size())) return false;
	const std::string _clean = CleanName(_name);
	const int _other = FindSkin(_clean);
	if (_clean.empty() || (_other >= 0 && _other != _skin)) return false;
	skins[_skin].name = _clean;
	return true;
}

bool SkeletonAsset::RemoveSkin(int _skin)
{
	if (_skin < 0 || _skin >= static_cast<int>(skins.size())) return false;
	skins.erase(skins.begin() + _skin);
	return true;
}

bool SkeletonAsset::SetRegion(int _skin, int _slot, const RegionAttachment& _region)
{
	if (_skin < 0 || _skin >= static_cast<int>(skins.size()) || _slot < 0 || _slot >= static_cast<int>(slots.size())) return false;
	RegionAttachment _clean = _region;
	_clean.name = CleanName(_region.name);
	_clean.texture = CleanName(_region.texture);
	if (_clean.name.empty() || !_clean.local.IsFinite()) return false;
	for (SkinData::Entry& _entry : skins[_skin].entries)
		if (_entry.slot == _slot && _entry.region.name == _clean.name) { _entry.region = std::move(_clean); return true; }
	skins[_skin].entries.push_back({ _slot, std::move(_clean) });
	return true;
}

// ---- Poses

void SkeletonAsset::SaveBindPose()		{ for (BoneData& _bone : bones) _bone.bind = _bone.rest; }
void SkeletonAsset::RestoreBindPose()	{ for (BoneData& _bone : bones) _bone.rest = _bone.bind; }

void Krampus::RestPose(const SkeletonAsset& _skeleton, std::vector<BoneTransform>& _out)
{
	_out.resize(_skeleton.bones.size());
	for (size_t _i = 0; _i < _out.size(); ++_i) _out[_i] = _skeleton.bones[_i].rest;
}

void Krampus::BindPose(const SkeletonAsset& _skeleton, std::vector<BoneTransform>& _out)
{
	_out.resize(_skeleton.bones.size());
	for (size_t _i = 0; _i < _out.size(); ++_i) _out[_i] = _skeleton.bones[_i].bind;
}

// ---- Forward kinematics

Affine2D Krampus::InheritedBasis(const Affine2D& _p, BoneInherit _mode)
{
	Affine2D _basis = _p;
	switch (_mode)
	{
	case BoneInherit::Full:
		break;
	case BoneInherit::NoRotationOrReflection:
	{
		const float _sx = std::sqrt(_p.a * _p.a + _p.b * _p.b);
		const float _sy = _sx > 1e-12f ? std::fabs(_p.Determinant()) / _sx : 0.f;
		_basis.a = _sx; _basis.b = 0.f; _basis.c = 0.f; _basis.d = _sy;
		break;
	}
	case BoneInherit::NoScale:
	case BoneInherit::NoScaleOrReflection:
	{
		const float _length = std::sqrt(_p.a * _p.a + _p.b * _p.b);
		const float _x = _length > 1e-12f ? _p.a / _length : 1.f, _y = _length > 1e-12f ? _p.b / _length : 0.f;
		const float _mirror = _mode == BoneInherit::NoScale && _p.Determinant() < 0.f ? -1.f : 1.f;
		_basis.a = _x; _basis.b = _y; _basis.c = -_y * _mirror; _basis.d = _x * _mirror;
		break;
	}
	case BoneInherit::TranslationOnly:
		_basis.a = 1.f; _basis.b = 0.f; _basis.c = 0.f; _basis.d = 1.f;
		break;
	}
	return _basis;
}

void Krampus::ComputeWorld(const SkeletonAsset& _skeleton, std::span<const BoneTransform> _local, std::span<Affine2D> _world, const Affine2D& _root)
{
	const size_t _count = std::min({ _skeleton.bones.size(), _local.size(), _world.size() });
	for (size_t _i = 0; _i < _count; ++_i)
	{
		const BoneData& _bone = _skeleton.bones[_i];
		const Affine2D& _parent = _bone.parent >= 0 ? _world[_bone.parent] : _root;	// parents first: already computed
		Affine2D _w = InheritedBasis(_parent, _bone.inherit) * Affine2D::FromBone(_local[_i]);
		const FVector2 _origin = _parent.Apply(_local[_i].position);
		_w.tx = _origin.x;
		_w.ty = _origin.y;
		_world[_i] = _w;
	}
}

BoneTransform Krampus::LocalFromWorld(const Affine2D& _parentWorld, BoneInherit _mode, const Affine2D& _world)
{
	Affine2D _inverseBasis, _inverseParent;
	Affine2D _local = _world;
	if (InheritedBasis(_parentWorld, _mode).Inverse(_inverseBasis)) _local = _inverseBasis * _world;
	// The origin goes through the whole parent matrix; a flat parent cannot be undone: the basis inverse is the best left.
	const FVector2 _position = _parentWorld.Inverse(_inverseParent) ? _inverseParent.Apply(_world.Origin()) : _local.Origin();
	_local.tx = _position.x;
	_local.ty = _position.y;
	return _local.Decompose();
}

Affine2D Krampus::SocketWorld(const SkeletonAsset& _skeleton, int _socket, std::span<const Affine2D> _world)
{
	if (_socket < 0 || _socket >= static_cast<int>(_skeleton.sockets.size())) return {};
	const SocketData& _data = _skeleton.sockets[_socket];
	if (_data.bone < 0 || _data.bone >= static_cast<int>(_world.size())) return {};
	return _world[_data.bone] * Affine2D::FromBone(_data.local);
}

// ---- Checks and files

bool SkeletonAsset::Validate(std::vector<std::string>* _errors) const
{
	size_t _found = 0;
	const auto _report = [&](std::string _line) { ++_found; if (_errors) _errors->push_back(std::move(_line)); };

	std::unordered_set<std::uint32_t> _ids;
	std::unordered_set<std::string> _names;
	for (size_t _i = 0; _i < bones.size(); ++_i)
	{
		const BoneData& _bone = bones[_i];
		const std::string _label = std::format("Bone {} \"{}\"", _i, _bone.name);
		if (_bone.id == 0 || _bone.id >= nextId) _report(_label + ": invalid id");
		if (!_ids.insert(_bone.id).second) _report(_label + ": id used twice");
		if (_bone.name.empty()) _report(_label + ": no name");
		else if (!_names.insert(_bone.name).second) _report(_label + ": name used twice");
		if (_bone.parent < -1 || _bone.parent >= static_cast<int>(_i)) _report(_label + ": parent must come before the bone");
		if (!_bone.rest.IsFinite()) _report(_label + ": rest pose is not finite");
		if (!_bone.bind.IsFinite()) _report(_label + ": bind pose is not finite");
		if (!std::isfinite(_bone.length) || _bone.length < 0.f) _report(_label + ": invalid length");
		if (static_cast<int>(_bone.inherit) > static_cast<int>(BoneInherit::TranslationOnly)) _report(_label + ": unknown inherit mode");
		if (_bone.limited && (!std::isfinite(_bone.minRotation) || !std::isfinite(_bone.maxRotation) || _bone.minRotation > _bone.maxRotation))
			_report(_label + ": joint limit needs finite min <= max");
	}
	std::unordered_set<std::string> _socketNames;
	for (size_t _i = 0; _i < sockets.size(); ++_i)
	{
		const SocketData& _socket = sockets[_i];
		const std::string _label = std::format("Socket {} \"{}\"", _i, _socket.name);
		if (_socket.id == 0 || _socket.id >= nextId) _report(_label + ": invalid id");
		if (!_ids.insert(_socket.id).second) _report(_label + ": id used twice");
		if (_socket.name.empty()) _report(_label + ": no name");
		else if (!_socketNames.insert(_socket.name).second) _report(_label + ": name used twice");
		if (_socket.bone < 0 || _socket.bone >= static_cast<int>(bones.size())) _report(_label + ": no bone");
		if (!_socket.local.IsFinite()) _report(_label + ": transform is not finite");
	}
	std::unordered_set<std::string> _ikNames;
	for (size_t _i = 0; _i < iks.size(); ++_i)
	{
		const IkConstraintData& _ik = iks[_i];
		const std::string _label = std::format("IK {} \"{}\"", _i, _ik.name);
		const int _count = static_cast<int>(bones.size());
		if (_ik.id == 0 || _ik.id >= nextId) _report(_label + ": invalid id");
		if (!_ids.insert(_ik.id).second) _report(_label + ": id used twice");
		if (_ik.name.empty()) _report(_label + ": no name");
		else if (!_ikNames.insert(_ik.name).second) _report(_label + ": name used twice");
		if (_ik.bones[0] < 0 || _ik.bones[0] >= _count || _ik.bones[1] < -1 || _ik.bones[1] >= _count || _ik.target < 0 || _ik.target >= _count)
			_report(_label + ": no such bone");
		if (!std::isfinite(_ik.mix) || _ik.mix < 0.f || _ik.mix > 1.f) _report(_label + ": mix must be in 0..1");
		if (static_cast<int>(_ik.solver) > static_cast<int>(IkSolver::FABRIK)) _report(_label + ": unknown solver");
		if (_ik.iterations < 1 || _ik.iterations > IkConstraintData::MAX_ITERATIONS) _report(_label + ": iterations must be in 1..100");
	}
	std::unordered_set<std::string> _slotNames;
	for (size_t _i = 0; _i < slots.size(); ++_i)
	{
		const SlotData& _slot = slots[_i];
		const std::string _label = std::format("Slot {} \"{}\"", _i, _slot.name);
		if (_slot.id == 0 || _slot.id >= nextId) _report(_label + ": invalid id");
		if (!_ids.insert(_slot.id).second) _report(_label + ": id used twice");
		if (_slot.name.empty()) _report(_label + ": no name");
		else if (!_slotNames.insert(_slot.name).second) _report(_label + ": name used twice");
		if (_slot.bone < 0 || _slot.bone >= static_cast<int>(bones.size())) _report(_label + ": no bone");
		if (static_cast<int>(_slot.blend) > static_cast<int>(SlotBlend::Multiply)) _report(_label + ": unknown blend");
	}
	std::unordered_set<std::string> _skinNames;
	for (const SkinData& _skin : skins)
	{
		const std::string _label = std::format("Skin \"{}\"", _skin.name);
		if (_skin.name.empty()) _report(_label + ": no name");
		else if (!_skinNames.insert(_skin.name).second) _report(_label + ": name used twice");
		std::unordered_set<std::string> _keys;
		for (const SkinData::Entry& _entry : _skin.entries)
		{
			const RegionAttachment& _r = _entry.region;
			const std::string _where = std::format("{}, attachment \"{}\"", _label, _r.name);
			if (_entry.slot < 0 || _entry.slot >= static_cast<int>(slots.size())) { _report(_where + ": no slot"); continue; }
			if (_r.name.empty()) _report(_where + ": no name");
			if (!_keys.insert(std::to_string(_entry.slot) + "|" + _r.name).second) _report(_where + ": twice on the same slot");
			if (!_r.local.IsFinite() || !std::isfinite(_r.x) || !std::isfinite(_r.y) || !std::isfinite(_r.w) || !std::isfinite(_r.h)
				|| !std::isfinite(_r.pivot.x) || !std::isfinite(_r.pivot.y)) _report(_where + ": values are not finite");
			const MeshData& _mesh = _r.mesh;
			if (_mesh.Empty()) continue;
			const int _vertices = static_cast<int>(_mesh.vertices.size());
			if (_vertices < 3 || _mesh.triangles.empty() || _mesh.triangles.size() % 3 != 0) _report(_where + ": mesh needs 3+ vertices and whole triangles");
			if (std::any_of(_mesh.triangles.begin(), _mesh.triangles.end(), [&](int _i) { return _i < 0 || _i >= _vertices; })) _report(_where + ": mesh triangle uses a missing vertex");
			for (const MeshVertex& _v : _mesh.vertices)
			{
				if (!std::isfinite(_v.position.x) || !std::isfinite(_v.position.y) || !std::isfinite(_v.uv.x) || !std::isfinite(_v.uv.y))
				{
					_report(_where + ": mesh values are not finite");
					break;
				}
				float _sum = 0.f;
				bool _bad = false;
				for (const BoneWeight& _w : _v.weights)
				{
					_bad |= _w.bone < 0 || _w.bone >= static_cast<int>(bones.size()) || !std::isfinite(_w.weight) || _w.weight < 0.f;
					_bad |= std::count_if(_v.weights.begin(), _v.weights.end(), [&](const BoneWeight& _o) { return _o.bone == _w.bone; }) > 1;
					_sum += _w.weight;
				}
				if (_bad || (!_v.weights.empty() && std::abs(_sum - 1.f) > 0.001f))
				{
					_report(_where + ": mesh weights must be existing bones (each once), summing to 1");
					break;
				}
			}
		}
	}
	return _found == 0;
}

std::string SkeletonAsset::Encode() const
{
	std::string _text = std::format("# Krampus skeleton\nversion = {}\nnextId = {}\n", VERSION, nextId);
	for (const BoneData& _bone : bones)
		_text += std::format("bone = {} | {} | {} | {} | {} | {} | {} | {:08X}\n", _bone.id, _bone.name, _bone.parent >= 0 ? bones[_bone.parent].id : 0u,
			Write(_bone.rest), Write(_bone.bind), _bone.length, static_cast<int>(_bone.inherit), _bone.color);
	for (const BoneData& _bone : bones)
		if (_bone.limited) _text += std::format("limit = {} | {} | {}\n", _bone.id, _bone.minRotation, _bone.maxRotation);
	for (const SocketData& _socket : sockets)
		_text += std::format("socket = {} | {} | {} | {}\n", _socket.id, _socket.name, _socket.bone >= 0 ? bones[_socket.bone].id : 0u, Write(_socket.local));
	for (const IkConstraintData& _ik : iks)
		_text += std::format("ik = {} | {} | {} | {} | {} | {} | {} | {} | {}\n", _ik.id, _ik.name, bones[_ik.bones[0]].id, _ik.bones[1] >= 0 ? bones[_ik.bones[1]].id : 0u,
			bones[_ik.target].id, _ik.mix, _ik.bendPositive ? 1 : -1, static_cast<int>(_ik.solver), _ik.iterations);
	for (const SlotData& _slot : slots)
		_text += std::format("slot = {} | {} | {} | {} | {:08X} | {}\n", _slot.id, _slot.name, _slot.bone >= 0 ? bones[_slot.bone].id : 0u, _slot.attachment, _slot.color, static_cast<int>(_slot.blend));
	for (const SkinData& _skin : skins)
	{
		_text += std::format("skin = {}\n", _skin.name);
		for (const SkinData::Entry& _e : _skin.entries)
		{
			const RegionAttachment& _r = _e.region;
			_text += std::format("region = {} | {} | {} | {} | {} {} {} {} | {} | {} {} | {:08X}\n", _skin.name, _e.slot >= 0 ? slots[_e.slot].id : 0u,
				_r.name, _r.texture, _r.x, _r.y, _r.w, _r.h, Write(_r.local), _r.pivot.x, _r.pivot.y, _r.color);
			if (_r.mesh.Empty()) continue;
			_text += std::format("mesh = {} | {} | {} |", _skin.name, _e.slot >= 0 ? slots[_e.slot].id : 0u, _r.name);
			for (const int _i : _r.mesh.triangles) _text += std::format(" {}", _i);
			_text += " |";
			for (size_t _i = 0; _i < _r.mesh.vertices.size(); ++_i)
			{
				const MeshVertex& _v = _r.mesh.vertices[_i];
				_text += std::format("{} {} {} {} {}", _i ? " ;" : "", _v.position.x, _v.position.y, _v.uv.x, _v.uv.y);
				for (const BoneWeight& _w : _v.weights) _text += std::format(" {}:{}", bones[_w.bone].id, _w.weight);
			}
			_text += "\n";
		}
	}
	return _text;
}

bool SkeletonAsset::Decode(const std::string& _text, SkeletonAsset& _out, std::vector<std::string>* _errors)
{
	_out = SkeletonAsset();
	SkeletonAsset _asset;
	std::vector<std::string> _problems;
	std::vector<std::uint32_t> _parentIds, _socketBoneIds, _slotBoneIds;
	struct RawIk { std::uint32_t bone = 0, child = 0, target = 0; };
	struct RawLimit { std::uint32_t boneId = 0; float min = 0.f, max = 0.f; };
	std::vector<RawLimit> _limits;
	std::vector<RawIk> _rawIks;
	struct RawRegion { std::string skin; std::uint32_t slotId = 0; RegionAttachment region; };
	std::vector<RawRegion> _regions;
	struct RawMesh { std::string skin, region; std::uint32_t slotId = 0; MeshData mesh; std::vector<std::vector<std::uint32_t>> boneIds; int line = 0; };
	std::vector<RawMesh> _meshes;
	std::uint32_t _maxId = 0;

	std::istringstream _in(_text);
	std::string _line;
	for (int _number = 1; std::getline(_in, _line); ++_number)
	{
		const std::string_view _clean = Trim(_line);
		if (_clean.empty() || _clean[0] == '#') continue;
		const size_t _equal = _clean.find('=');
		if (_equal == std::string_view::npos) continue;
		const std::string_view _key = Trim(_clean.substr(0, _equal)), _value = Trim(_clean.substr(_equal + 1));
		const std::string _where = std::format("Line {}", _number);

		if (_key == "version")
		{
			int _version = 0;
			if (!Parse(_value, _version) || _version < 1) _problems.push_back(_where + ": bad version");
			else if (_version > VERSION) _problems.push_back(std::format("{}: made by a newer engine (version {})", _where, _version));
		}
		else if (_key == "nextId")
		{
			if (!Parse(_value, _asset.nextId)) _problems.push_back(_where + ": bad nextId");
		}
		else if (_key == "bone")
		{
			const std::vector<std::string_view> _f = Split(_value, '|');
			BoneData _bone;
			std::uint32_t _parentId = 0;
			int _inherit = 0;
			if (_f.size() != 8 || !Parse(_f[0], _bone.id) || !Parse(_f[2], _parentId) || !ParseTransform(_f[3], _bone.rest) || !ParseTransform(_f[4], _bone.bind)
				|| !Parse(_f[5], _bone.length) || !Parse(_f[6], _inherit) || _inherit < 0 || _inherit > static_cast<int>(BoneInherit::TranslationOnly)
				|| !Parse(_f[7], _bone.color, 16))
			{
				_problems.push_back(_where + ": broken bone");
				continue;
			}
			_bone.name = CleanName(_f[1]);
			_bone.inherit = static_cast<BoneInherit>(_inherit);
			_maxId = std::max(_maxId, _bone.id);
			_asset.bones.push_back(std::move(_bone));
			_parentIds.push_back(_parentId);
		}
		else if (_key == "limit")
		{
			const std::vector<std::string_view> _f = Split(_value, '|');
			RawLimit _limit;
			if (_f.size() != 3 || !Parse(_f[0], _limit.boneId) || !Parse(_f[1], _limit.min) || !Parse(_f[2], _limit.max))
			{
				_problems.push_back(_where + ": broken limit");
				continue;
			}
			_limits.push_back(_limit);
		}
		else if (_key == "socket")
		{
			const std::vector<std::string_view> _f = Split(_value, '|');
			SocketData _socket;
			std::uint32_t _boneId = 0;
			if (_f.size() != 4 || !Parse(_f[0], _socket.id) || !Parse(_f[2], _boneId) || !ParseTransform(_f[3], _socket.local))
			{
				_problems.push_back(_where + ": broken socket");
				continue;
			}
			_socket.name = CleanName(_f[1]);
			_maxId = std::max(_maxId, _socket.id);
			_asset.sockets.push_back(std::move(_socket));
			_socketBoneIds.push_back(_boneId);
		}
		else if (_key == "ik")
		{
			const std::vector<std::string_view> _f = Split(_value, '|');
			IkConstraintData _ik;
			RawIk _raw;
			int _bend = 0, _solver = 0;
			// 7 fields: written before the solver kind existed (one bone without end, else two bones).
			if ((_f.size() != 7 && _f.size() != 9) || !Parse(_f[0], _ik.id) || !Parse(_f[2], _raw.bone) || !Parse(_f[3], _raw.child) || !Parse(_f[4], _raw.target)
				|| !Parse(_f[5], _ik.mix) || !Parse(_f[6], _bend) || (_bend != 1 && _bend != -1)
				|| (_f.size() == 9 && (!Parse(_f[7], _solver) || _solver < 0 || _solver > static_cast<int>(IkSolver::FABRIK) || !Parse(_f[8], _ik.iterations))))
			{
				_problems.push_back(_where + ": broken ik");
				continue;
			}
			_ik.solver = _f.size() == 9 ? static_cast<IkSolver>(_solver) : (_raw.child == 0 ? IkSolver::OneBone : IkSolver::TwoBone);
			_ik.name = CleanName(_f[1]);
			_ik.bendPositive = _bend > 0;
			_maxId = std::max(_maxId, _ik.id);
			_asset.iks.push_back(std::move(_ik));
			_rawIks.push_back(_raw);
		}
		else if (_key == "slot")
		{
			const std::vector<std::string_view> _f = Split(_value, '|');
			SlotData _slot;
			std::uint32_t _boneId = 0;
			int _blend = 0;
			if (_f.size() != 6 || !Parse(_f[0], _slot.id) || !Parse(_f[2], _boneId) || !Parse(_f[4], _slot.color, 16)
				|| !Parse(_f[5], _blend) || _blend < 0 || _blend > static_cast<int>(SlotBlend::Multiply))
			{
				_problems.push_back(_where + ": broken slot");
				continue;
			}
			_slot.name = CleanName(_f[1]);
			_slot.attachment = CleanName(_f[3]);
			_slot.blend = static_cast<SlotBlend>(_blend);
			_maxId = std::max(_maxId, _slot.id);
			_asset.slots.push_back(std::move(_slot));
			_slotBoneIds.push_back(_boneId);
		}
		else if (_key == "skin")
		{
			if (_asset.FindSkin(CleanName(_value)) < 0) _asset.skins.push_back({ CleanName(_value), {} });
		}
		else if (_key == "region")
		{
			const std::vector<std::string_view> _f = Split(_value, '|');
			std::vector<std::string_view> _rect, _pivot;
			if (_f.size() == 8)
			{
				for (std::string_view _v : Split(_f[4], ' ')) if (!_v.empty()) _rect.push_back(_v);
				for (std::string_view _v : Split(_f[6], ' ')) if (!_v.empty()) _pivot.push_back(_v);
			}
			RawRegion _raw;
			RegionAttachment& _r = _raw.region;
			if (_f.size() != 8 || !Parse(_f[1], _raw.slotId) || _rect.size() != 4 || _pivot.size() != 2
				|| !Parse(_rect[0], _r.x) || !Parse(_rect[1], _r.y) || !Parse(_rect[2], _r.w) || !Parse(_rect[3], _r.h)
				|| !ParseTransform(_f[5], _r.local) || !Parse(_pivot[0], _r.pivot.x) || !Parse(_pivot[1], _r.pivot.y) || !Parse(_f[7], _r.color, 16))
			{
				_problems.push_back(_where + ": broken region");
				continue;
			}
			_raw.skin = CleanName(_f[0]);
			_r.name = CleanName(_f[2]);
			_r.texture = CleanName(_f[3]);
			_regions.push_back(std::move(_raw));
		}
		else if (_key == "mesh")
		{
			const std::vector<std::string_view> _f = Split(_value, '|');
			RawMesh _raw;
			_raw.line = _number;
			bool _ok = _f.size() == 5 && Parse(_f[1], _raw.slotId);
			if (_ok)
				for (std::string_view _v : Split(_f[3], ' '))
					if (!_v.empty()) { int _i = 0; _ok &= Parse(_v, _i); _raw.mesh.triangles.push_back(_i); }
			if (_ok)
				for (std::string_view _vertexText : Split(_f[4], ';'))
				{
					std::vector<std::string_view> _p;
					for (std::string_view _v : Split(_vertexText, ' ')) if (!_v.empty()) _p.push_back(_v);
					MeshVertex _vertex;
					std::vector<std::uint32_t> _ids;
					_ok &= _p.size() >= 4 && Parse(_p[0], _vertex.position.x) && Parse(_p[1], _vertex.position.y) && Parse(_p[2], _vertex.uv.x) && Parse(_p[3], _vertex.uv.y);
					for (size_t _k = 4; _ok && _k < _p.size(); ++_k)
					{
						const size_t _colon = _p[_k].find(':');
						std::uint32_t _id = 0;
						BoneWeight _w;
						_ok &= _colon != std::string_view::npos && Parse(_p[_k].substr(0, _colon), _id) && Parse(_p[_k].substr(_colon + 1), _w.weight);
						_ids.push_back(_id);
						_vertex.weights.push_back(_w);
					}
					_raw.mesh.vertices.push_back(std::move(_vertex));
					_raw.boneIds.push_back(std::move(_ids));
				}
			if (!_ok)
			{
				_problems.push_back(_where + ": broken mesh");
				continue;
			}
			_raw.skin = CleanName(_f[0]);
			_raw.region = CleanName(_f[2]);
			_meshes.push_back(std::move(_raw));
		}
	}

	// Links by id, then cycles, then parents-first order.
	for (size_t _i = 0; _i < _asset.bones.size(); ++_i)
	{
		if (_parentIds[_i] == 0) continue;
		_asset.bones[_i].parent = _asset.FindBoneById(_parentIds[_i]);
		if (_asset.bones[_i].parent < 0) _problems.push_back(std::format("Bone \"{}\": parent {} does not exist", _asset.bones[_i].name, _parentIds[_i]));
	}
	for (size_t _i = 0; _i < _asset.bones.size(); ++_i)
	{
		int _at = _asset.bones[_i].parent;
		size_t _steps = 0;
		for (; _at >= 0 && _steps <= _asset.bones.size(); ++_steps) _at = _asset.bones[_at].parent;
		if (_at >= 0) { _problems.push_back(std::format("Bone \"{}\": its parents make a cycle", _asset.bones[_i].name)); break; }
	}
	for (const RawLimit& _limit : _limits)
	{
		const int _bone = _asset.FindBoneById(_limit.boneId);
		if (_bone < 0) { _problems.push_back(std::format("Limit: bone {} does not exist", _limit.boneId)); continue; }
		_asset.bones[_bone].limited = true;
		_asset.bones[_bone].minRotation = _limit.min;
		_asset.bones[_bone].maxRotation = _limit.max;
	}
	for (size_t _i = 0; _i < _asset.sockets.size(); ++_i)
	{
		_asset.sockets[_i].bone = _asset.FindBoneById(_socketBoneIds[_i]);
		if (_asset.sockets[_i].bone < 0) _problems.push_back(std::format("Socket \"{}\": bone {} does not exist", _asset.sockets[_i].name, _socketBoneIds[_i]));
	}
	for (size_t _i = 0; _i < _asset.iks.size(); ++_i)
	{
		IkConstraintData& _ik = _asset.iks[_i];
		_ik.bones[0] = _asset.FindBoneById(_rawIks[_i].bone);
		_ik.bones[1] = _rawIks[_i].child == 0 ? -1 : _asset.FindBoneById(_rawIks[_i].child);
		_ik.target = _asset.FindBoneById(_rawIks[_i].target);
		if (_ik.bones[0] < 0 || _ik.target < 0 || (_rawIks[_i].child != 0 && _ik.bones[1] < 0))
			_problems.push_back(std::format("IK \"{}\": a bone does not exist", _ik.name));
	}
	for (size_t _i = 0; _i < _asset.slots.size(); ++_i)
	{
		_asset.slots[_i].bone = _asset.FindBoneById(_slotBoneIds[_i]);
		if (_asset.slots[_i].bone < 0) _problems.push_back(std::format("Slot \"{}\": bone {} does not exist", _asset.slots[_i].name, _slotBoneIds[_i]));
	}
	for (RawRegion& _raw : _regions)
	{
		int _skin = _asset.FindSkin(_raw.skin);
		if (_skin < 0) { _asset.skins.push_back({ _raw.skin, {} }); _skin = static_cast<int>(_asset.skins.size()) - 1; }
		int _slot = -1;
		for (size_t _i = 0; _i < _asset.slots.size(); ++_i) if (_asset.slots[_i].id == _raw.slotId) _slot = static_cast<int>(_i);
		if (_slot < 0) { _problems.push_back(std::format("Region \"{}\": slot {} does not exist", _raw.region.name, _raw.slotId)); continue; }
		_asset.skins[_skin].entries.push_back({ _slot, std::move(_raw.region) });
	}
	for (RawMesh& _raw : _meshes)
	{
		const int _skin = _asset.FindSkin(_raw.skin);
		RegionAttachment* _region = nullptr;
		if (_skin >= 0)
			for (SkinData::Entry& _entry : _asset.skins[_skin].entries)
				if (_entry.slot >= 0 && _asset.slots[_entry.slot].id == _raw.slotId && _entry.region.name == _raw.region) _region = &_entry.region;
		if (!_region) { _problems.push_back(std::format("Line {}: mesh of a region that does not exist (\"{}\")", _raw.line, _raw.region)); continue; }
		for (size_t _i = 0; _i < _raw.mesh.vertices.size(); ++_i)
			for (size_t _k = 0; _k < _raw.boneIds[_i].size(); ++_k)
			{
				const int _bone = _asset.FindBoneById(_raw.boneIds[_i][_k]);
				if (_bone < 0) _problems.push_back(std::format("Line {}: mesh weight on bone {} that does not exist", _raw.line, _raw.boneIds[_i][_k]));
				_raw.mesh.vertices[_i].weights[_k].bone = _bone;
			}
		_region->mesh = std::move(_raw.mesh);
	}
	if (_problems.empty())
	{
		_asset.nextId = std::max(_asset.nextId, _maxId + 1);
		_asset.Reorder();
		_asset.Validate(&_problems);
	}
	if (!_problems.empty())
	{
		if (_errors) _errors->insert(_errors->end(), _problems.begin(), _problems.end());
		return false;
	}
	_out = std::move(_asset);
	return true;
}

bool SkeletonAsset::Load(const std::string& _name, SkeletonAsset& _out)
{
	const std::string* _text = TextAssets::Read(_name, EXTENSION);
	return _text && Decode(*_text, _out);
}

bool SkeletonAsset::Save(const std::string& _name, const SkeletonAsset& _asset)
{
	return _asset.Validate() && TextAssets::Save(_name, EXTENSION, _asset.Encode());
}

std::shared_ptr<const SkeletonAsset> SkeletonAsset::Shared(const std::string& _name)
{
	return SharedTextAsset<SkeletonAsset>(_name);
}
