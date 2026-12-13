#include "TestFramework.h"
#include "SkeletalEditing.h"

using namespace Krampus;
using namespace Krampus::SkeletalEditing;

namespace
{
	constexpr float EPS = 1e-4f;

	std::vector<float> Times(const RichCurve& _curve)
	{
		std::vector<float> _times;
		for (const CurveKey& _k : _curve.keys) _times.push_back(_k.time);
		return _times;
	}

	bool Same(const std::vector<float>& _a, const std::vector<float>& _b)
	{
		if (_a.size() != _b.size()) return false;
		for (size_t _i = 0; _i < _a.size(); ++_i) if (std::fabs(_a[_i] - _b[_i]) > EPS) return false;
		return true;
	}
}

TEST(SkeletalEditing_SetKeyReplacesAndUnwraps)
{
	SkeletalAnimation _a;
	SetKey(_a, 7, BoneChannel::Rotation, 0.f, 350.f);
	SetKey(_a, 7, BoneChannel::Rotation, 1.f, 10.f);			// next to 350: 370, the short way
	CHECK(_a.boneTracks.size() == 1);
	CHECK_NEAR(_a.boneTracks[0].curve.keys[1].value, 370.f, EPS);
	SetKey(_a, 7, BoneChannel::Rotation, 1.f, 20.f, false);		// typed by hand: kept, and replaces the key at 1
	CHECK(_a.boneTracks[0].curve.keys.size() == 2);
	CHECK_NEAR(_a.boneTracks[0].curve.keys[1].value, 20.f, EPS);

	_a.boneTracks[0].curve.keys[0].interp = CurveInterp::Constant;
	SetKey(_a, 7, BoneChannel::Rotation, 0.5f, 0.f);
	CHECK(_a.boneTracks[0].curve.keys[1].interp == CurveInterp::Constant);	// continues the key before
	CHECK(_a.Validate());

	BoneTransform _pose;
	_pose.position = FVector2(3.f, 4.f);
	_pose.scale = FVector2(2.f, 1.f);
	CHECK(KeyBone(_a, 9, 0.25f, _pose, Bit(BoneChannel::X) | Bit(BoneChannel::ScaleX)) == 2);
	CHECK(FindTrack(_a, 9, BoneChannel::X) >= 0 && FindTrack(_a, 9, BoneChannel::Y) < 0);
	CHECK_NEAR(_a.boneTracks[FindTrack(_a, 9, BoneChannel::ScaleX)].curve.Eval(0.25f), 2.f, EPS);

	CHECK(RemoveBoneKeys(_a, 9, 0.25f) == 2);
	CHECK(FindTrack(_a, 9, BoneChannel::X) < 0);					// tracks left empty are removed
}

TEST(SkeletalEditing_MoveScaleReverse)
{
	SkeletalAnimation _a;
	_a.duration = 2.f;
	for (float _t : { 0.f, 0.5f, 1.f }) SetKey(_a, 1, BoneChannel::X, _t, _t * 10.f);
	SetAttachmentKey(_a, 3, 0.5f, "Fist");
	AnimationEvent _e; _e.time = 1.5f; _e.name = "Step";
	_a.events.push_back(_e);

	// Move 0.5 onto 1: the key at 1 (not selected) is replaced; returned refs follow the moved key.
	std::vector<KeyRef> _sel = MoveKeys(_a, { { Row::Bone, 0, 1 } }, 0.5f);
	CHECK(Same(Times(_a.boneTracks[0].curve), { 0.f, 1.f }));
	CHECK(_sel.size() == 1 && _sel[0].key == 1);
	CHECK_NEAR(_a.boneTracks[0].curve.keys[1].value, 5.f, EPS);
	CHECK(MoveKeys(_a, { { Row::Bone, 0, 0 } }, -3.f)[0].key == 0);	// never before 0
	CHECK_NEAR(_a.boneTracks[0].curve.keys[0].time, 0.f, EPS);
	MoveKeys(_a, { { Row::Event, 0, 0 } }, 5.f);
	CHECK_NEAR(_a.events[0].time, 2.f, EPS);							// events stay inside the animation
	CHECK(_a.Validate());

	// Scale around 0 by 2: times double, slopes halve.
	_a.boneTracks[0].curve.keys[1].tangentMode = CurveTangentMode::User;
	_a.boneTracks[0].curve.keys[1].arriveTangent = 4.f;
	ScaleKeys(_a, { { Row::Bone, 0, 0 }, { Row::Bone, 0, 1 }, { Row::Attachment, 0, 0 } }, 0.f, 2.f);
	CHECK(Same(Times(_a.boneTracks[0].curve), { 0.f, 2.f }));
	CHECK_NEAR(_a.boneTracks[0].curve.keys[1].arriveTangent, 2.f, EPS);
	CHECK_NEAR(_a.attachmentTracks[0].keys[0].time, 1.f, EPS);

	// Reverse three keys: values play backward, the interpolation moves with its segment.
	SkeletalAnimation _r;
	SetKey(_r, 1, BoneChannel::Y, 0.f, 0.f);
	SetKey(_r, 1, BoneChannel::Y, 1.f, 1.f);
	SetKey(_r, 1, BoneChannel::Y, 3.f, 3.f);
	_r.boneTracks[0].curve.keys[0].interp = CurveInterp::Constant;	// 0..1 stepped
	_r.boneTracks[0].curve.keys[1].interp = CurveInterp::Linear;	// 1..3 linear
	ReverseKeys(_r, AllKeys(_r));
	const RichCurve& _c = _r.boneTracks[0].curve;
	CHECK(Same(Times(_c), { 0.f, 2.f, 3.f }));
	CHECK_NEAR(_c.keys[0].value, 3.f, EPS);
	CHECK(_c.keys[0].interp == CurveInterp::Linear);					// 0..2 was 1..3
	CHECK(_c.keys[1].interp == CurveInterp::Constant);					// 2..3 was 0..1
	CHECK_NEAR(_c.Eval(1.f), 2.f, EPS);
}

TEST(SkeletalEditing_CopyPasteDuplicateDelete)
{
	SkeletalAnimation _a;
	_a.duration = 4.f;
	_a.fps = 10.f;
	SetKey(_a, 1, BoneChannel::X, 1.f, 5.f);
	SetKey(_a, 1, BoneChannel::X, 2.f, 6.f);
	SetColorKey(_a, 2, 1.5f, 0xFF0000FF, true);
	AnimationEvent _e; _e.time = 1.f; _e.name = "Hit";
	_a.events.push_back(_e);

	const std::vector<KeyRef> _all = AllKeys(_a);
	CHECK(_all.size() == 4);
	const Clipboard _clip = Copy(_a, _all);
	CHECK(!_clip.empty && std::fabs(_clip.length - 1.f) < EPS);

	const std::vector<KeyRef> _pasted = Paste(_a, _clip, 3.f);
	CHECK(_pasted.size() == 4);
	CHECK(Same(Times(_a.boneTracks[0].curve), { 1.f, 2.f, 3.f, 4.f }));
	CHECK_NEAR(_a.colorTracks[0].keys[1].time, 3.5f, EPS);
	CHECK(_a.events.size() == 2 && std::fabs(_a.events[1].time - 3.f) < EPS);
	for (const KeyRef& _ref : _pasted) CHECK(TimeOf(_a, _ref) >= 3.f - EPS);
	CHECK(_a.Validate());

	// Duplicate the first bone key: one frame after itself.
	const std::vector<KeyRef> _dup = Duplicate(_a, { { Row::Bone, 0, 0 } });
	CHECK(_dup.size() == 1);
	CHECK_NEAR(TimeOf(_a, _dup[0]), 1.1f, EPS);
	CHECK_NEAR(_a.boneTracks[0].curve.Eval(1.1f), 5.f, EPS);

	DeleteKeys(_a, AllKeys(_a));
	CHECK(_a.boneTracks.empty() && _a.colorTracks.empty() && _a.events.empty());
	CHECK(Paste(_a, Clipboard(), 0.f).empty());
}
