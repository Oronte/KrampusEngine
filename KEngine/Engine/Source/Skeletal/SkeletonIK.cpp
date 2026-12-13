#include "Skeleton.h"
#include <algorithm>
#include <cmath>

using namespace Krampus;

// IK works in world space: it turns a bone's world matrix about its origin, then writes back the local transform that gives
// it (LocalFromWorld), so every inherit mode, scale and mirror is handled by the same code as forward kinematics.
namespace
{
	constexpr float DEG = Affine2D::DEG;
	constexpr float TINY = 1e-6f;

	float AngleOf(const FVector2& _v) { return std::atan2(_v.y, _v.x) / DEG; }
	float Length(const FVector2& _v) { return std::sqrt(_v.x * _v.x + _v.y * _v.y); }

	/// <summary>Turns bone _b by _degrees in world space (about its origin) and refreshes _world.</summary>
	void TurnBone(const SkeletonAsset& _s, std::span<BoneTransform> _local, std::span<Affine2D> _world, const Affine2D& _root, int _b, float _degrees)
	{
		if (std::fabs(_degrees) < 1e-6f) return;
		const float _cos = std::cos(_degrees * DEG), _sin = std::sin(_degrees * DEG);
		Affine2D _w = _world[_b];
		const float _a = _w.a, _bb = _w.b, _c = _w.c, _d = _w.d;
		_w.a = _cos * _a - _sin * _bb;	_w.b = _sin * _a + _cos * _bb;
		_w.c = _cos * _c - _sin * _d;	_w.d = _sin * _c + _cos * _d;
		const int _parent = _s.bones[_b].parent;
		BoneTransform _new = LocalFromWorld(_parent >= 0 ? _world[_parent] : _root, _s.bones[_b].inherit, _w);
		const BoneTransform& _old = _local[_b];
		_new.position = _old.position;		// unchanged by a turn about the origin: keep it exactly
		_new.rotation = _old.rotation + std::remainder(_new.rotation - _old.rotation, 360.f);	// near the animated value, never wrapped
		if (_s.bones[_b].limited) _new.rotation = std::clamp(_new.rotation, _s.bones[_b].minRotation, _s.bones[_b].maxRotation);
		_local[_b] = _new;
		// shortcut: recomputes every bone after each turn; fine for character rigs (tens of bones), upgrade to the bone's subtree if rigs grow large.
		ComputeWorld(_s, _local, _world, _root);
	}

	/// <returns>The turn (degrees, -180..180) that takes direction _from to _to.</returns>
	float TurnBetween(const FVector2& _from, const FVector2& _to)
	{
		return std::remainder(AngleOf(_to) - AngleOf(_from), 360.f);
	}

	FVector2 Tip(const SkeletonAsset& _s, std::span<const Affine2D> _world, int _bone) { return _world[_bone].Apply(FVector2(_s.bones[_bone].length, 0.f)); }

	/// <summary>Turns _bone so the direction from its origin to _from points to _to (nothing when either is too short).</summary>
	void Aim(const SkeletonAsset& _s, std::span<BoneTransform> _local, std::span<Affine2D> _world, const Affine2D& _root, int _bone, FVector2 _from, FVector2 _to)
	{
		const FVector2 _o = _world[_bone].Origin();
		_from = _from - _o;
		_to = _to - _o;
		if (Length(_from) < TINY || Length(_to) < TINY) return;
		TurnBone(_s, _local, _world, _root, _bone, TurnBetween(_from, _to));
	}

	constexpr float REACHED = 1e-3f;	// units: the tip is on the target

	// CCD: from the tip's bone to the chain's root, each bone turns so the tip points at the target; repeated.
	void SolveCcd(const SkeletonAsset& _s, std::span<BoneTransform> _local, std::span<Affine2D> _world, const Affine2D& _root,
		const std::vector<int>& _chain, FVector2 _target, int _iterations)
	{
		const int _end = _chain.back();
		for (int _pass = 0; _pass < _iterations; ++_pass)
		{
			for (auto _it = _chain.rbegin(); _it != _chain.rend(); ++_it) Aim(_s, _local, _world, _root, *_it, Tip(_s, _world, _end), _target);
			if (Length(Tip(_s, _world, _end) - _target) < REACHED) break;
		}
	}

	// FABRIK: the joints (bone origins, then the tip) are moved, keeping the distances between them: pulled from the tip to the
	// target, then pushed back from the fixed root; repeated. Each bone is then turned toward its next joint, root first.
	void SolveFabrik(const SkeletonAsset& _s, std::span<BoneTransform> _local, std::span<Affine2D> _world, const Affine2D& _root,
		const std::vector<int>& _chain, FVector2 _target, int _iterations)
	{
		const size_t _n = _chain.size();
		std::vector<FVector2> _p(_n + 1);
		std::vector<float> _d(_n);
		for (size_t _k = 0; _k < _n; ++_k) _p[_k] = _world[_chain[_k]].Origin();
		_p[_n] = Tip(_s, _world, _chain.back());
		float _total = 0.f;
		for (size_t _k = 0; _k < _n; ++_k) _total += _d[_k] = Length(_p[_k + 1] - _p[_k]);
		const auto _toward = [](FVector2 _from, FVector2 _to, float _distance)
		{
			const FVector2 _v = _to - _from;
			const float _l = Length(_v);
			return _l < TINY ? _from : FVector2(_from.x + _v.x / _l * _distance, _from.y + _v.y / _l * _distance);
		};
		const FVector2 _base = _p[0];
		if (Length(_target - _base) >= _total)
			for (size_t _k = 0; _k < _n; ++_k) _p[_k + 1] = _toward(_p[_k], _target, _d[_k]);		// out of reach: straight at it
		else
			for (int _pass = 0; _pass < _iterations && Length(_p[_n] - _target) >= REACHED; ++_pass)
			{
				_p[_n] = _target;
				for (size_t _k = _n; _k-- > 0;) _p[_k] = _toward(_p[_k + 1], _p[_k], _d[_k]);
				_p[0] = _base;
				for (size_t _k = 0; _k < _n; ++_k) _p[_k + 1] = _toward(_p[_k], _p[_k + 1], _d[_k]);
			}
		for (size_t _k = 0; _k < _n; ++_k)
		{
			const FVector2 _next = _k + 1 < _n ? _world[_chain[_k + 1]].Origin() : Tip(_s, _world, _chain.back());
			Aim(_s, _local, _world, _root, _chain[_k], _next, _p[_k + 1]);
		}
	}
}

void Krampus::SolveIK(const SkeletonAsset& _s, std::span<BoneTransform> _local, std::span<Affine2D> _world, const Affine2D& _root,
	IkSolver _solver, std::span<const int> _chain, FVector2 _target, float _mix, bool _bendPositive, int _iterations)
{
	if (!(_mix > 0.f) || _chain.empty() || _local.size() < _s.bones.size() || _world.size() < _s.bones.size()) return;
	for (const int _b : _chain) if (_b < 0 || _b >= static_cast<int>(_s.bones.size())) return;
	_mix = std::min(_mix, 1.f);
	const int _p = _chain[0];

	if (_solver == IkSolver::CCD || _solver == IkSolver::FABRIK)
	{
		// Solved fully, then the rotations blended with the pose by mix (an iterative solve cannot be scaled step by step).
		const std::vector<int> _bones(_chain.begin(), _chain.end());
		std::vector<float> _before;
		for (const int _b : _bones) _before.push_back(_local[_b].rotation);
		_iterations = std::clamp(_iterations, 1, IkConstraintData::MAX_ITERATIONS);
		if (_solver == IkSolver::CCD) SolveCcd(_s, _local, _world, _root, _bones, _target, _iterations);
		else SolveFabrik(_s, _local, _world, _root, _bones, _target, _iterations);
		if (_mix < 1.f)
		{
			for (size_t _k = 0; _k < _bones.size(); ++_k) _local[_bones[_k]].rotation = _before[_k] + (_local[_bones[_k]].rotation - _before[_k]) * _mix;
			ComputeWorld(_s, _local, _world, _root);
		}
		return;
	}

	if (_solver == IkSolver::OneBone || _chain.size() < 2)
	{
		// One bone: its X axis aims at the target.
		const FVector2 _axis(_world[_p].a, _world[_p].b), _toTarget = _target - _world[_p].Origin();
		if (Length(_axis) < TINY || Length(_toTarget) < TINY) return;
		TurnBone(_s, _local, _world, _root, _p, TurnBetween(_axis, _toTarget) * _mix);
		return;
	}

	// Two bones: law of cosines on the triangle (parent origin A, child origin B, target T), the child's tip on T when reachable.
	const int _c = _chain[1];
	const FVector2 _a = _world[_p].Origin(), _b = _world[_c].Origin();
	const FVector2 _toTarget = _target - _a, _toChild = _b - _a;
	const float _l1 = Length(_toChild);
	const float _l2 = _s.bones[_c].length * Length(FVector2(_world[_c].a, _world[_c].b));
	const float _d = Length(_toTarget);
	if (_d < TINY) return;
	if (_l1 > TINY)
	{
		const float _cos = std::clamp((_l1 * _l1 + _d * _d - _l2 * _l2) / (2.f * _l1 * _d), -1.f, 1.f);
		const float _angleAtA = std::acos(_cos) / DEG;		// 0 when out of reach: the chain points straight at the target
		const float _wanted = AngleOf(_toTarget) + (_bendPositive ? _angleAtA : -_angleAtA);
		TurnBone(_s, _local, _world, _root, _p, std::remainder(_wanted - AngleOf(_toChild), 360.f) * _mix);
	}
	const FVector2 _axis(_world[_c].a, _world[_c].b), _childToTarget = _target - _world[_c].Origin();
	if (Length(_axis) < TINY || Length(_childToTarget) < TINY) return;
	TurnBone(_s, _local, _world, _root, _c, TurnBetween(_axis, _childToTarget) * _mix);
}

void Krampus::ApplyIK(const SkeletonAsset& _s, std::span<BoneTransform> _local, std::span<Affine2D> _world, const Affine2D& _root,
	std::span<const float> _mixes)
{
	if (_local.size() < _s.bones.size() || _world.size() < _s.bones.size()) return;
	for (size_t _i = 0; _i < _s.iks.size(); ++_i)
	{
		const IkConstraintData& _ik = _s.iks[_i];
		const float _mix = _mixes.size() == _s.iks.size() ? _mixes[_i] : _ik.mix;
		if (!(_mix > 0.f)) continue;
		const std::vector<int> _chain = _s.IkChain(static_cast<int>(_i));		// empty with an IkProblem: skipped
		SolveIK(_s, _local, _world, _root, _ik.solver, _chain, _world[_ik.target].Origin(), _mix, _ik.bendPositive, _ik.iterations);
	}
}
