#include "Skeleton.h"
#include <SFML/Graphics/Image.hpp>
#include <algorithm>
#include <cmath>

using namespace Krampus;

void Krampus::BindWorld(const SkeletonAsset& _skeleton, std::vector<Affine2D>& _out)
{
	std::vector<BoneTransform> _bind;
	BindPose(_skeleton, _bind);
	_out.assign(_bind.size(), Affine2D());
	ComputeWorld(_skeleton, _bind, _out);
}

MeshData Krampus::GridMesh(const SkeletonAsset& _skeleton, int _slot, const RegionAttachment& _region, FVector2 _textureSize, int _columns, int _rows,
	const sf::Image* _alpha, std::uint8_t _alphaThreshold)
{
	MeshData _mesh;
	if (_slot < 0 || _slot >= static_cast<int>(_skeleton.slots.size())) return _mesh;
	const int _bone = _skeleton.slots[_slot].bone;
	if (_bone < 0 || _bone >= static_cast<int>(_skeleton.bones.size())) return _mesh;
	float _x = _region.x, _y = _region.y, _w = _region.w, _h = _region.h;
	if (_w <= 0.f || _h <= 0.f) { _x = 0.f; _y = 0.f; _w = _textureSize.x; _h = _textureSize.y; }
	if (_w <= 0.f || _h <= 0.f) return _mesh;
	_columns = std::clamp(_columns, 1, 64);
	_rows = std::clamp(_rows, 1, 64);

	std::vector<Affine2D> _bindWorld;
	BindWorld(_skeleton, _bindWorld);
	const Affine2D _m = _bindWorld[_bone] * Affine2D::FromBone(_region.local);
	const float _left = -_region.pivot.x * _w, _top = -_region.pivot.y * _h;

	// A cell is kept when one of its pixels is opaque enough (cells share their border pixels: never too strict).
	const auto _kept = [&](int _i, int _j)
	{
		if (!_alpha) return true;
		const sf::Vector2u _size = _alpha->getSize();
		const auto _range = [](float _from, float _to, unsigned _limit)
		{
			const int _a = std::max(0, static_cast<int>(std::floor(_from))), _b = std::min(static_cast<int>(_limit), static_cast<int>(std::ceil(_to)));
			return std::pair<int, int>(_a, _b);
		};
		const auto [_x0, _x1] = _range(_x + _w * _i / _columns, _x + _w * (_i + 1) / _columns, _size.x);
		const auto [_y0, _y1] = _range(_y + _h * _j / _rows, _y + _h * (_j + 1) / _rows, _size.y);
		for (int _py = _y0; _py < _y1; ++_py)
			for (int _px = _x0; _px < _x1; ++_px)
				if (_alpha->getPixel({ static_cast<unsigned>(_px), static_cast<unsigned>(_py) }).a >= _alphaThreshold) return true;
		return false;
	};

	std::vector<int> _index(static_cast<size_t>((_columns + 1) * (_rows + 1)), -1);
	const auto _vertex = [&](int _i, int _j)
	{
		int& _k = _index[static_cast<size_t>(_j * (_columns + 1) + _i)];
		if (_k < 0)
		{
			_k = static_cast<int>(_mesh.vertices.size());
			const FVector2 _uv(static_cast<float>(_i) / _columns, static_cast<float>(_j) / _rows);
			_mesh.vertices.push_back({ _m.Apply(FVector2(_left + _uv.x * _w, _top + _uv.y * _h)), _uv, {} });
		}
		return _k;
	};
	for (int _j = 0; _j < _rows; ++_j)
		for (int _i = 0; _i < _columns; ++_i)
		{
			if (!_kept(_i, _j)) continue;
			const int _a = _vertex(_i, _j), _b = _vertex(_i + 1, _j), _c = _vertex(_i + 1, _j + 1), _d = _vertex(_i, _j + 1);
			_mesh.triangles.insert(_mesh.triangles.end(), { _a, _b, _c, _a, _c, _d });
		}
	return _mesh;
}

void Krampus::AutoWeights(const SkeletonAsset& _skeleton, MeshData& _mesh, std::span<const int> _bones, int _maxInfluences)
{
	std::vector<Affine2D> _bindWorld;
	BindWorld(_skeleton, _bindWorld);
	_maxInfluences = std::max(1, _maxInfluences);
	std::vector<BoneWeight> _candidates;
	for (MeshVertex& _vertex : _mesh.vertices)
	{
		_candidates.clear();
		for (const int _bone : _bones)
		{
			if (_bone < 0 || _bone >= static_cast<int>(_skeleton.bones.size())) continue;
			const FVector2 _a = _bindWorld[_bone].Origin(), _b = _bindWorld[_bone].Apply(FVector2(_skeleton.bones[_bone].length, 0.f));
			const FVector2 _ab(_b.x - _a.x, _b.y - _a.y), _ap(_vertex.position.x - _a.x, _vertex.position.y - _a.y);
			const float _lengthSq = _ab.x * _ab.x + _ab.y * _ab.y;
			const float _t = _lengthSq > 1e-8f ? std::clamp((_ap.x * _ab.x + _ap.y * _ab.y) / _lengthSq, 0.f, 1.f) : 0.f;
			const float _dx = _ap.x - _ab.x * _t, _dy = _ap.y - _ab.y * _t;
			_candidates.push_back({ _bone, 1.f / (_dx * _dx + _dy * _dy + 1.f) });		// +1: a vertex on a bone stays finite
		}
		std::sort(_candidates.begin(), _candidates.end(), [](const BoneWeight& _l, const BoneWeight& _r) { return _l.weight > _r.weight; });
		if (static_cast<int>(_candidates.size()) > _maxInfluences) _candidates.resize(static_cast<size_t>(_maxInfluences));
		float _sum = 0.f;
		for (const BoneWeight& _w : _candidates) _sum += _w.weight;
		_vertex.weights.clear();
		for (const BoneWeight& _w : _candidates)
			if (_w.weight / _sum >= 0.001f) _vertex.weights.push_back({ _w.bone, _w.weight / _sum });
		_sum = 0.f;
		for (const BoneWeight& _w : _vertex.weights) _sum += _w.weight;
		for (BoneWeight& _w : _vertex.weights) _w.weight /= _sum;
	}
}

float Krampus::VertexWeight(const MeshVertex& _vertex, int _bone, int _slotBone)
{
	if (_vertex.weights.empty()) return _bone == _slotBone ? 1.f : 0.f;
	for (const BoneWeight& _w : _vertex.weights) if (_w.bone == _bone) return _w.weight;
	return 0.f;
}

void Krampus::SetVertexWeight(MeshVertex& _vertex, int _bone, float _weight, int _slotBone)
{
	if (_bone < 0 || !std::isfinite(_weight)) return;
	if (_vertex.weights.empty()) _vertex.weights.push_back({ _slotBone, 1.f });
	_weight = std::clamp(_weight, 0.f, 1.f);
	float _others = 0.f;
	for (const BoneWeight& _w : _vertex.weights) if (_w.bone != _bone) _others += _w.weight;
	if (_others <= 1e-6f) return;		// the only bone: it keeps everything
	const float _scale = (1.f - _weight) / _others;
	bool _found = false;
	for (BoneWeight& _w : _vertex.weights)
	{
		if (_w.bone == _bone) { _w.weight = _weight; _found = true; }
		else _w.weight *= _scale;
	}
	if (!_found) _vertex.weights.push_back({ _bone, _weight });
	std::erase_if(_vertex.weights, [](const BoneWeight& _w) { return _w.weight < 0.001f; });
	float _sum = 0.f;
	for (const BoneWeight& _w : _vertex.weights) _sum += _w.weight;
	for (BoneWeight& _w : _vertex.weights) _w.weight /= _sum;
}
