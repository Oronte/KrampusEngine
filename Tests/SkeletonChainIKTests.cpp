#include "TestFramework.h"
#include "Skeletal/SkeletonInstance.h"
#include <cmath>

using namespace Krampus;

namespace
{
	float Distance(FVector2 _a, FVector2 _b) { return std::hypot(_a.x - _b.x, _a.y - _b.y); }

	BoneTransform At(float _x, float _y, float _rot = 0.f)
	{
		BoneTransform _t;
		_t.position = FVector2(_x, _y);
		_t.rotation = _rot;
		return _t;
	}

	// Root -> A -> B -> C -> D: four bones of length 50 in a straight line along X (reach 200), and a Target bone under Root.
	struct Chain
	{
		SkeletonAsset s;
		int root, a, b, c, d, target, ik;
		explicit Chain(IkSolver _solver, FVector2 _targetAt = FVector2(120.f, 80.f))
		{
			root = s.AddBone("Root", -1, {});
			a = s.AddBone("A", root, At(0, 0), 50.f);
			b = s.AddBone("B", a, At(50, 0), 50.f);
			c = s.AddBone("C", b, At(50, 0), 50.f);
			d = s.AddBone("D", c, At(50, 0), 50.f);
			target = s.AddBone("Target", root, At(_targetAt.x, _targetAt.y));
			ik = s.AddIk("TailIK", a, -1, target);
			s.SetIkSolver(ik, _solver);
		}
		SkeletonInstance Solve(float _mix = -1.f) const
		{
			SkeletonInstance _i;
			_i.SetAsset(std::make_shared<SkeletonAsset>(s));
			if (_mix >= 0.f) _i.SetIkMix(ik, _mix);
			_i.UpdateWorld({});
			return _i;
		}
		FVector2 TipOf(const SkeletonInstance& _i) const { return _i.GetWorld()[d].Apply(FVector2(50.f, 0.f)); }
	};
}

TEST(IKChain_SolverPicksTheChainEnd)
{
	Chain _ccd(IkSolver::CCD);
	CHECK(_ccd.s.iks[0].solver == IkSolver::CCD && _ccd.s.iks[0].bones[1] == _ccd.d);		// deepest first child
	CHECK(_ccd.s.IkProblem(0).empty());
	CHECK((_ccd.s.IkChain(0) == std::vector<int>{ _ccd.a, _ccd.b, _ccd.c, _ccd.d }));
	CHECK(_ccd.s.SetIkSolver(0, IkSolver::TwoBone) && _ccd.s.iks[0].bones[1] == _ccd.b);
	CHECK(_ccd.s.SetIkSolver(0, IkSolver::OneBone) && _ccd.s.iks[0].bones[1] == -1);
	const int _leafIk = _ccd.s.AddIk("Leaf", _ccd.d, -1, _ccd.target);
	CHECK(!_ccd.s.SetIkSolver(_leafIk, IkSolver::FABRIK) && _ccd.s.iks[_leafIk].solver == IkSolver::OneBone);		// D has no child: refused, unchanged

	Chain _bad(IkSolver::FABRIK);
	_bad.s.iks[0].bones[1] = _bad.target;		// not below A
	CHECK(!_bad.s.IkProblem(0).empty() && _bad.s.IkChain(0).empty());
	const SkeletonInstance _i = _bad.Solve();
	CHECK(_i.GetSolvedPose()[_bad.a].rotation == 0.f);		// skipped
}

TEST(IKChain_CcdAndFabrikReachTheTarget)
{
	for (const IkSolver _solver : { IkSolver::CCD, IkSolver::FABRIK })
	{
		Chain _chain(_solver);
		_chain.s.iks[0].iterations = 50;
		const SkeletonInstance _i = _chain.Solve();
		CHECK(Distance(_chain.TipOf(_i), FVector2(120.f, 80.f)) < 0.5f);
		// Bones keep their lengths: the joints stay 50 apart, A stays at the origin.
		const auto& _w = _i.GetWorld();
		CHECK(Distance(_w[_chain.a].Origin(), FVector2(0.f, 0.f)) < 1e-3f);
		CHECK(std::abs(Distance(_w[_chain.a].Origin(), _w[_chain.b].Origin()) - 50.f) < 1e-2f);
		CHECK(std::abs(Distance(_w[_chain.c].Origin(), _w[_chain.d].Origin()) - 50.f) < 1e-2f);
		CHECK(_i.GetPose()[_chain.b].rotation == 0.f);		// the input pose is left alone
	}
}

TEST(IKChain_OutOfReachPointsStraight)
{
	for (const IkSolver _solver : { IkSolver::CCD, IkSolver::FABRIK })
	{
		Chain _chain(_solver, FVector2(0.f, 500.f));
		_chain.s.iks[0].iterations = 100;		// CCD creeps toward the straight line out of reach (197.5 of 200 after 10 passes here)
		const SkeletonInstance _i = _chain.Solve();
		CHECK(Distance(_chain.TipOf(_i), FVector2(0.f, 200.f)) < 0.5f);		// along the line to the target, at full reach
	}
}

TEST(IKChain_JointLimitsHold)
{
	for (const IkSolver _solver : { IkSolver::CCD, IkSolver::FABRIK, IkSolver::TwoBone })
	{
		Chain _chain(_solver, FVector2(20.f, 60.f));		// close: the chain must fold a lot
		// The joint that bends most when free gets a +-10 degree limit.
		const SkeletonInstance _free = _chain.Solve();
		int _joint = _chain.b;
		for (const int _bone : _chain.s.IkChain(0))
			if (_bone != _chain.a && std::abs(_free.GetSolvedPose()[_bone].rotation) > std::abs(_free.GetSolvedPose()[_joint].rotation)) _joint = _bone;
		CHECK(std::abs(_free.GetSolvedPose()[_joint].rotation) > 10.f);
		_chain.s.bones[_joint].limited = true;
		_chain.s.bones[_joint].minRotation = -10.f;
		_chain.s.bones[_joint].maxRotation = 10.f;
		CHECK(_chain.s.Validate());
		const float _r = _chain.Solve().GetSolvedPose()[_joint].rotation;
		CHECK(_r >= -10.f - 1e-4f && _r <= 10.f + 1e-4f);
	}
	Chain _bad(IkSolver::CCD);
	_bad.s.bones[_bad.b].limited = true;
	_bad.s.bones[_bad.b].minRotation = 20.f;
	_bad.s.bones[_bad.b].maxRotation = -20.f;
	CHECK(!_bad.s.Validate());
}

TEST(IKChain_InstanceMixBlendsFkAndIk)
{
	Chain _chain(IkSolver::CCD);
	const SkeletonInstance _full = _chain.Solve();
	const SkeletonInstance _none = _chain.Solve(0.f);
	const SkeletonInstance _half = _chain.Solve(0.5f);
	for (const int _bone : { _chain.a, _chain.b, _chain.c, _chain.d })
	{
		CHECK(_none.GetSolvedPose()[_bone].rotation == 0.f);
		CHECK(std::abs(_half.GetSolvedPose()[_bone].rotation - 0.5f * _full.GetSolvedPose()[_bone].rotation) < 1e-3f);
	}
	SkeletonInstance _i = _chain.Solve();
	CHECK(!_i.SetIkMix(5, 1.f) && _i.SetIkMix(0, 7.f) && _i.GetIkMix(0) == 1.f);		// clamped
	CHECK(_chain.s.iks[0].mix == 1.f);		// the asset is not changed
}

TEST(IKChain_FileRoundTripAndOldFiles)
{
	Chain _chain(IkSolver::FABRIK);
	_chain.s.iks[0].iterations = 25;
	_chain.s.bones[_chain.c].limited = true;
	_chain.s.bones[_chain.c].minRotation = -45.f;
	_chain.s.bones[_chain.c].maxRotation = 30.f;
	const std::string _text = _chain.s.Encode();
	SkeletonAsset _back;
	std::vector<std::string> _errors;
	CHECK(SkeletonAsset::Decode(_text, _back, &_errors));
	CHECK(_errors.empty());
	CHECK(_back.Encode() == _text);
	CHECK(_back.iks[0].solver == IkSolver::FABRIK && _back.iks[0].iterations == 25 && _back.iks[0].bones[1] == _back.FindBone("D"));
	const BoneData& _c = _back.bones[_back.FindBone("C")];
	CHECK(_c.limited && _c.minRotation == -45.f && _c.maxRotation == 30.f);

	// A file written before solvers existed: 7 fields, the kind comes from the end bone.
	std::string _old = _text;
	const size_t _at = _old.find("ik = ");
	const size_t _endOfLine = _old.find('\n', _at);
	std::string _line = _old.substr(_at, _endOfLine - _at);
	_line = _line.substr(0, _line.rfind(" | ", _line.rfind(" | ") - 1));		// drop solver and iterations
	_old.replace(_at, _endOfLine - _at, _line);
	CHECK(SkeletonAsset::Decode(_old, _back));
	CHECK(_back.iks[0].solver == IkSolver::TwoBone);		// it had an end bone (D): read as two bones, now a problem the editor shows
	CHECK(!_back.IkProblem(0).empty());

	std::string _badIterations = _text;
	_badIterations.replace(_badIterations.find(" | 3 | 25"), 9, " | 3 | 0");
	CHECK(!SkeletonAsset::Decode(_badIterations, _back));
	std::string _badLimit = _text;
	_badLimit.replace(_badLimit.find("limit = "), 8, "limit = 999 | ");
	CHECK(!SkeletonAsset::Decode(_badLimit, _back));
}

TEST(IKChain_FollowsBoneRemoval)
{
	Chain _chain(IkSolver::CCD);
	CHECK(_chain.s.RemoveBone(_chain.c));		// C and D go: the chain's end is gone
	CHECK(_chain.s.iks.empty() && _chain.s.Validate());
}
