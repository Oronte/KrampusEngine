#include "TestFramework.h"
#include "Skeletal/Skeleton.h"

using namespace Krampus;

// Tolerances: values are a few hundred units at most, built from a handful of float multiplies; 1e-3 units / 1e-3 degrees
// is far above float error there (~1e-5) and far below anything visible.
namespace
{
	constexpr float EPS = 1e-3f;

	bool Near(const Affine2D& _x, const Affine2D& _y, float _eps = EPS)
	{
		return std::fabs(_x.a - _y.a) <= _eps && std::fabs(_x.b - _y.b) <= _eps && std::fabs(_x.c - _y.c) <= _eps
			&& std::fabs(_x.d - _y.d) <= _eps && std::fabs(_x.tx - _y.tx) <= _eps && std::fabs(_x.ty - _y.ty) <= _eps;
	}

	BoneTransform T(float _x, float _y, float _rot, float _sx = 1.f, float _sy = 1.f, float _shear = 0.f)
	{
		BoneTransform _t;
		_t.position = FVector2(_x, _y);
		_t.rotation = _rot;
		_t.scale = FVector2(_sx, _sy);
		_t.shear = _shear;
		return _t;
	}

	// Root -> Arm (length 100) -> Hand, with a socket on Hand.
	SkeletonAsset Arm()
	{
		SkeletonAsset _s;
		const int _root = _s.AddBone("Root", -1, T(0, 0, 0));
		const int _arm = _s.AddBone("Arm", _root, T(10, 0, 90), 100.f);
		const int _hand = _s.AddBone("Hand", _arm, T(100, 0, -90));
		_s.AddSocket("Weapon", _hand, T(5, 0, 0));
		return _s;
	}
}

// ---- Affine2D

TEST(Affine2D_ComposeAndInverse)
{
	const Affine2D _m = Affine2D::FromBone(T(3, -4, 37, 2, -0.5f, 12));
	Affine2D _inv;
	CHECK(_m.Inverse(_inv));
	CHECK(Near(_m * _inv, Affine2D()));
	CHECK(Near(_inv * _m, Affine2D()));
	const FVector2 _p(7.f, 11.f);
	const FVector2 _back = _inv.Apply(_m.Apply(_p));
	CHECK_NEAR(_back.x, 7.f, EPS);
	CHECK_NEAR(_back.y, 11.f, EPS);
}

TEST(Affine2D_FlatMatrixHasNoInverse)
{
	Affine2D _inv;
	CHECK(!Affine2D::FromBone(T(0, 0, 0, 0, 1)).Inverse(_inv));
}

TEST(Affine2D_DecomposeIsExact)
{
	// Negative and non-uniform scales, shear, rotations past 180: the matrix rebuilt from the decomposition is the same.
	for (const BoneTransform& _t : { T(1, 2, 30, 2, 3, 0), T(0, 0, 200, -1, 1, 0), T(5, 5, -45, 1, -2, 25), T(0, 0, 90, 0.5f, 4, -60) })
	{
		const Affine2D _m = Affine2D::FromBone(_t);
		CHECK(Near(Affine2D::FromBone(_m.Decompose()), _m));
	}
}

TEST(Affine2D_RotatedNonUniformParentGivesShear)
{
	// A parent scaled (2, 1) and a child turned 45: the child's world axes are no longer perpendicular. TRS alone cannot say it.
	const Affine2D _world = Affine2D::FromBone(T(0, 0, 0, 2, 1)) * Affine2D::FromBone(T(0, 0, 45));
	const FVector2 _x = _world.ApplyVector(FVector2(1, 0)), _y = _world.ApplyVector(FVector2(0, 1));
	CHECK(std::fabs(_x.Dot(_y)) > 0.5f);
	const BoneTransform _t = _world.Decompose();
	CHECK(std::fabs(_t.shear) > 1.f);
	CHECK(Near(Affine2D::FromBone(_t), _world));
}

// ---- Forward kinematics

TEST(Skeleton_ForwardKinematics)
{
	const SkeletonAsset _s = Arm();
	std::vector<BoneTransform> _pose;
	RestPose(_s, _pose);
	std::vector<Affine2D> _world(_s.bones.size());
	ComputeWorld(_s, _pose, _world);

	// Arm at (10, 0) turned 90: its tip (100 along X) is at (10, 100). Hand sits there, back at 0 degrees.
	CHECK_NEAR(_world[2].tx, 10.f, EPS);
	CHECK_NEAR(_world[2].ty, 100.f, EPS);
	CHECK(Near(_world[2], Affine2D::Translation(FVector2(10, 100))));

	const Affine2D _socket = SocketWorld(_s, 0, _world);
	CHECK_NEAR(_socket.tx, 15.f, EPS);
	CHECK_NEAR(_socket.ty, 100.f, EPS);

	// Turning the root moves everything below it.
	_pose[0].rotation = 90.f;
	ComputeWorld(_s, _pose, _world);
	CHECK_NEAR(_world[2].tx, -100.f, EPS);
	CHECK_NEAR(_world[2].ty, 10.f, EPS);
}

TEST(Skeleton_RootTransformPlacesEverything)
{
	const SkeletonAsset _s = Arm();
	std::vector<BoneTransform> _pose;
	RestPose(_s, _pose);
	std::vector<Affine2D> _world(_s.bones.size()), _placed(_s.bones.size());
	ComputeWorld(_s, _pose, _world);
	const Affine2D _root = Affine2D::FromBone(T(500, 300, 0, -1, 1));	// mirrored character
	ComputeWorld(_s, _pose, _placed, _root);
	for (size_t _i = 0; _i < _world.size(); ++_i) CHECK(Near(_placed[_i], _root * _world[_i]));
}

TEST(Skeleton_InheritModes)
{
	SkeletonAsset _s;
	const int _parent = _s.AddBone("Parent", -1, T(0, 0, 30, 2, 3));
	const int _child = _s.AddBone("Child", _parent, T(10, 0, 0));
	std::vector<BoneTransform> _pose;
	std::vector<Affine2D> _world(2);

	const auto _eval = [&](BoneInherit _mode)
	{
		_s.bones[_child].inherit = _mode;
		RestPose(_s, _pose);
		ComputeWorld(_s, _pose, _world);
		return _world[_child];
	};

	// The origin always follows the whole parent.
	const FVector2 _origin = Affine2D::FromBone(T(0, 0, 30, 2, 3)).Apply(FVector2(10, 0));
	for (const BoneInherit _mode : { BoneInherit::Full, BoneInherit::NoRotationOrReflection, BoneInherit::NoScale, BoneInherit::NoScaleOrReflection, BoneInherit::TranslationOnly })
	{
		const Affine2D _w = _eval(_mode);
		CHECK_NEAR(_w.tx, _origin.x, EPS);
		CHECK_NEAR(_w.ty, _origin.y, EPS);
	}

	CHECK(Near(_eval(BoneInherit::TranslationOnly), Affine2D::Translation(_origin)));

	const BoneTransform _noScale = _eval(BoneInherit::NoScale).Decompose();
	CHECK_NEAR(_noScale.rotation, 30.f, EPS);
	CHECK_NEAR(_noScale.scale.x, 1.f, EPS);
	CHECK_NEAR(_noScale.scale.y, 1.f, EPS);

	const BoneTransform _noRot = _eval(BoneInherit::NoRotationOrReflection).Decompose();
	CHECK_NEAR(_noRot.rotation, 0.f, EPS);
	CHECK_NEAR(_noRot.scale.x, 2.f, EPS);
	CHECK_NEAR(_noRot.scale.y, 3.f, EPS);

	// A mirrored parent: NoScale keeps the mirror, NoScaleOrReflection drops it.
	_s.bones[_parent].rest = T(0, 0, 0, 2, -2);
	CHECK(_eval(BoneInherit::NoScale).Determinant() < 0.f);
	CHECK(_eval(BoneInherit::NoScaleOrReflection).Determinant() > 0.f);
	CHECK(_eval(BoneInherit::NoRotationOrReflection).Determinant() > 0.f);
}

TEST(Skeleton_DeepHierarchyIsDeterministic)
{
	SkeletonAsset _s;
	int _parent = -1;
	for (int _i = 0; _i < 100; ++_i) _parent = _s.AddBone("B", _parent, T(10, 0, 3.6f, 1.001f, 0.999f), 10.f);
	CHECK(_s.Validate());
	std::vector<BoneTransform> _pose;
	RestPose(_s, _pose);
	std::vector<Affine2D> _a(100), _b(100);
	ComputeWorld(_s, _pose, _a);
	ComputeWorld(_s, _pose, _b);
	for (int _i = 0; _i < 100; ++_i) CHECK(_a[_i].a == _b[_i].a && _a[_i].tx == _b[_i].tx && _a[_i].ty == _b[_i].ty);	// same inputs, same bits
	CHECK(_a[99].IsFinite());
}

// ---- Structure

TEST(Skeleton_NamesAreUnique)
{
	SkeletonAsset _s;
	CHECK(_s.bones.empty());
	const int _a = _s.AddBone("Arm", -1, {});
	const int _b = _s.AddBone("Arm", -1, {});
	const int _c = _s.AddBone("", -1, {});
	CHECK(_s.bones[_a].name == "Arm");
	CHECK(_s.bones[_b].name == "Arm_2");
	CHECK(_s.bones[_c].name == "Bone");
	CHECK(!_s.RenameBone(_b, "Arm"));
	CHECK(!_s.RenameBone(_b, "   "));
	CHECK(_s.RenameBone(_b, "Leg|L"));
	CHECK(_s.bones[_b].name == "Leg_L");
	CHECK(_s.AddBone("Bad", 7, {}) == -1);
	BoneTransform _nan;
	_nan.rotation = std::nanf("");
	CHECK(_s.AddBone("Nan", -1, _nan) == -1);
}

TEST(Skeleton_CyclesAreRefused)
{
	SkeletonAsset _s = Arm();
	std::string _error;
	CHECK(!_s.SetParent(_s.FindBone("Root"), _s.FindBone("Hand"), false, &_error));
	CHECK(!_error.empty());
	CHECK(!_s.SetParent(_s.FindBone("Arm"), _s.FindBone("Arm"), false));
	CHECK(_s.Validate());
}

TEST(Skeleton_ReparentKeepsWorldAndOrder)
{
	SkeletonAsset _s = Arm();
	const int _extra = _s.AddBone("Extra", -1, T(50, 50, 10, 2, 1));	// after Hand
	std::vector<BoneTransform> _pose;
	std::vector<Affine2D> _before(_s.bones.size()), _after(_s.bones.size());
	RestPose(_s, _pose);
	ComputeWorld(_s, _pose, _before);
	const Affine2D _handWorld = _before[_s.FindBone("Hand")];
	const std::uint32_t _handId = _s.bones[_s.FindBone("Hand")].id;

	// Hand under Extra: Extra comes after Hand, so the order has to change.
	CHECK(_s.SetParent(_s.FindBone("Hand"), _extra, true));
	CHECK(_s.Validate());
	const int _hand = _s.FindBoneById(_handId);
	CHECK(_s.bones[_hand].parent == _s.FindBone("Extra"));
	CHECK(_s.sockets[0].bone == _hand);		// the socket followed its bone
	RestPose(_s, _pose);
	ComputeWorld(_s, _pose, _after);
	CHECK(Near(_after[_hand], _handWorld));

	// The bind pose kept its world placement too.
	BindPose(_s, _pose);
	ComputeWorld(_s, _pose, _after);
	CHECK(Near(_after[_hand], _handWorld));
}

TEST(Skeleton_RemoveTakesDescendantsAndSockets)
{
	SkeletonAsset _s = Arm();
	_s.AddBone("Head", 0, {});
	CHECK(_s.RemoveBone(_s.FindBone("Arm")));
	CHECK(_s.bones.size() == 2);
	CHECK(_s.FindBone("Hand") == -1);
	CHECK(_s.sockets.empty());
	CHECK(_s.bones[_s.FindBone("Head")].parent == _s.FindBone("Root"));
	CHECK(_s.Validate());
}

TEST(Skeleton_BindPoseIsExplicit)
{
	SkeletonAsset _s = Arm();
	_s.bones[1].rest.rotation = 45.f;
	CHECK_NEAR(_s.bones[1].bind.rotation, 90.f, EPS);	// editing the rest pose leaves the bind pose alone
	_s.SaveBindPose();
	CHECK_NEAR(_s.bones[1].bind.rotation, 45.f, EPS);
	_s.bones[1].rest.rotation = 0.f;
	_s.RestoreBindPose();
	CHECK_NEAR(_s.bones[1].rest.rotation, 45.f, EPS);
}

// ---- Files

TEST(Skeleton_EncodeDecodeRoundTrip)
{
	SkeletonAsset _s = Arm();
	_s.bones[1].inherit = BoneInherit::NoScale;
	_s.bones[1].rest = T(1.25f, -3.5f, 720.f, -1.f, 0.333333f, 12.5f);	// two whole turns must survive
	_s.bones[2].color = 0xFF8800FF;

	SkeletonAsset _read;
	std::vector<std::string> _errors;
	CHECK(SkeletonAsset::Decode(_s.Encode(), _read, &_errors));
	CHECK(_errors.empty());
	CHECK(_read.bones.size() == 3 && _read.sockets.size() == 1);
	CHECK(_read.nextId == _s.nextId);
	for (size_t _i = 0; _i < _s.bones.size() && _i < _read.bones.size(); ++_i)
	{
		CHECK(_read.bones[_i].id == _s.bones[_i].id);
		CHECK(_read.bones[_i].name == _s.bones[_i].name);
		CHECK(_read.bones[_i].parent == _s.bones[_i].parent);
		CHECK(_read.bones[_i].inherit == _s.bones[_i].inherit);
		CHECK(_read.bones[_i].color == _s.bones[_i].color);
		CHECK(_read.bones[_i].rest.rotation == _s.bones[_i].rest.rotation);	// shortest float text reads back bit-exact
		CHECK(_read.bones[_i].rest.scale.y == _s.bones[_i].rest.scale.y);
	}
	CHECK(_read.sockets[0].name == "Weapon" && _read.sockets[0].bone == 2);
}

TEST(Skeleton_DecodeSortsParentsFirst)
{
	// Child written before its parent.
	const char* _text = "version = 1\nbone = 2 | Child | 1 | 0 0 0 1 1 0 | 0 0 0 1 1 0 | 0 | 0 | FFFFFFFF\nbone = 1 | Root | 0 | 0 0 0 1 1 0 | 0 0 0 1 1 0 | 0 | 0 | FFFFFFFF\n";
	SkeletonAsset _read;
	CHECK(SkeletonAsset::Decode(_text, _read));
	CHECK(_read.bones.size() == 2 && _read.bones[0].name == "Root" && _read.bones[1].parent == 0);
	CHECK(_read.nextId == 3);
}

TEST(Skeleton_DecodeRefusesBrokenFiles)
{
	const char* _bone = " | 0 0 0 1 1 0 | 0 0 0 1 1 0 | 0 | 0 | FFFFFFFF\n";
	const std::string _cycle = std::string("bone = 1 | A | 2") + _bone + "bone = 2 | B | 1" + _bone;
	const std::string _missingParent = std::string("bone = 1 | A | 9") + _bone;
	const std::string _duplicate = std::string("bone = 1 | A | 0") + _bone + "bone = 1 | B | 0" + _bone;
	const std::string _nan = "bone = 1 | A | 0 | 0 nan 0 1 1 0 | 0 0 0 1 1 0 | 0 | 0 | FFFFFFFF\n";
	const std::string _newer = "version = 99\n";
	for (const std::string& _text : { _cycle, _missingParent, _duplicate, _nan, _newer })
	{
		SkeletonAsset _read;
		_read.AddBone("Old", -1, {});
		std::vector<std::string> _errors;
		CHECK(!SkeletonAsset::Decode(_text, _read, &_errors));
		CHECK(!_errors.empty());
		CHECK(_read.bones.empty());		// nothing half read
	}
}
