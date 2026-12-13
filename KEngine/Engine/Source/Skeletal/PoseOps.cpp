#include "PoseOps.h"
#include <algorithm>
#include <cmath>

using namespace Krampus;

BoneMask BoneMask::Uniform(const SkeletonAsset& _skeleton, float _weight)
{
	return { std::vector<float>(_skeleton.bones.size(), std::clamp(_weight, 0.f, 1.f)) };
}

void BoneMask::Set(const SkeletonAsset& _skeleton, int _bone, float _weight, bool _branch)
{
	if (weights.size() != _skeleton.bones.size()) weights.resize(_skeleton.bones.size(), 1.f);
	if (_bone < 0 || _bone >= static_cast<int>(weights.size())) return;
	const float _w = std::clamp(_weight, 0.f, 1.f);
	weights[_bone] = _w;
	if (!_branch) return;
	// Parents first: one pass reaches every descendant.
	std::vector<bool> _in(weights.size());
	_in[_bone] = true;
	for (size_t _i = _bone + 1; _i < weights.size(); ++_i)
	{
		const int _parent = _skeleton.bones[_i].parent;
		if (_parent >= 0 && _in[_parent]) { _in[_i] = true; weights[_i] = _w; }
	}
}

float Krampus::ShortestAngle(float _from, float _to)
{
	float _turn = std::remainder(_to - _from, 360.f);
	if (_turn <= -180.f) _turn += 360.f;
	return _turn;
}

void Krampus::BlendPose(const std::vector<BoneTransform>& _a, const std::vector<BoneTransform>& _b, float _weight, std::vector<BoneTransform>& _out, const BoneMask* _mask)
{
	const size_t _count = std::min(_a.size(), _b.size());
	_out.resize(_count);
	for (size_t _i = 0; _i < _count; ++_i)
	{
		const float _w = _weight * (_mask ? _mask->Of(static_cast<int>(_i)) : 1.f);
		_out[_i] = BlendTransform(_a[_i], _b[_i], _w);
	}
}

BoneTransform Krampus::BlendTransform(const BoneTransform& _a, const BoneTransform& _b, float _weight)
{
	BoneTransform _o;
	_o.position = _a.position + (_b.position - _a.position) * _weight;
	_o.rotation = _a.rotation + ShortestAngle(_a.rotation, _b.rotation) * _weight;
	_o.scale = _a.scale + (_b.scale - _a.scale) * _weight;
	_o.shear = _a.shear + ShortestAngle(_a.shear, _b.shear) * _weight;
	return _o;
}

void Krampus::BlendPoses(const std::vector<const std::vector<BoneTransform>*>& _poses, const std::vector<float>& _weights, std::vector<BoneTransform>& _out)
{
	if (_poses.empty() || !_poses[0]) { _out.clear(); return; }
	float _total = 0.f;
	for (size_t _p = 0; _p < _poses.size() && _p < _weights.size(); ++_p) _total += std::max(0.f, _weights[_p]);
	const std::vector<BoneTransform> _first = *_poses[0];		// copy: _out may be one of the poses
	if (_total <= 0.f) { _out = _first; return; }
	_out.assign(_first.size(), BoneTransform());
	for (size_t _i = 0; _i < _first.size(); ++_i)
	{
		BoneTransform _sum;
		_sum.position = FVector2(0.f, 0.f);
		_sum.scale = FVector2(0.f, 0.f);
		float _turn = 0.f, _shear = 0.f;
		for (size_t _p = 0; _p < _poses.size() && _p < _weights.size(); ++_p)
		{
			if (!_poses[_p] || _i >= _poses[_p]->size()) continue;
			const float _w = std::max(0.f, _weights[_p]) / _total;
			const BoneTransform& _t = _p == 0 ? _first[_i] : (*_poses[_p])[_i];
			_sum.position = _sum.position + _t.position * _w;
			_sum.scale = _sum.scale + _t.scale * _w;
			_turn += ShortestAngle(_first[_i].rotation, _t.rotation) * _w;
			_shear += ShortestAngle(_first[_i].shear, _t.shear) * _w;
		}
		_sum.rotation = _first[_i].rotation + _turn;
		_sum.shear = _first[_i].shear + _shear;
		_out[_i] = _sum;
	}
}

void Krampus::AddPose(std::vector<BoneTransform>& _base, const std::vector<BoneTransform>& _additive, const std::vector<BoneTransform>& _reference, float _weight, const BoneMask* _mask)
{
	const size_t _count = std::min({ _base.size(), _additive.size(), _reference.size() });
	const auto _ratio = [](float _add, float _ref) { return std::fabs(_ref) > 1e-6f ? _add / _ref : 1.f; };
	for (size_t _i = 0; _i < _count; ++_i)
	{
		const float _w = _weight * (_mask ? _mask->Of(static_cast<int>(_i)) : 1.f);
		const BoneTransform& _add = _additive[_i];
		const BoneTransform& _ref = _reference[_i];
		BoneTransform& _b = _base[_i];
		_b.position = _b.position + (_add.position - _ref.position) * _w;
		_b.rotation += ShortestAngle(_ref.rotation, _add.rotation) * _w;
		_b.shear += ShortestAngle(_ref.shear, _add.shear) * _w;
		_b.scale = FVector2(_b.scale.x * (1.f + _w * (_ratio(_add.scale.x, _ref.scale.x) - 1.f)), _b.scale.y * (1.f + _w * (_ratio(_add.scale.y, _ref.scale.y) - 1.f)));
	}
}
