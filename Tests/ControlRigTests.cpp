#include "TestFramework.h"
#include "Skeletal/ControlRig.h"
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

	// Root -> Upper (60) -> Lower (40), along X.
	std::shared_ptr<SkeletonAsset> Arm()
	{
		auto _s = std::make_shared<SkeletonAsset>();
		const int _root = _s->AddBone("Root", -1, {});
		const int _upper = _s->AddBone("Upper", _root, At(0, 0), 60.f);
		_s->AddBone("Lower", _upper, At(60, 0), 40.f);
		return _s;
	}

	struct Builder
	{
		ControlRigAsset rig;
		Builder() { rig.skeleton = "Arm"; }
		std::uint32_t Node(const char* _type, std::vector<std::pair<std::string, std::string>> _values = {})
		{
			GraphNode& _n = rig.graph.AddNode(_type, {});
			_n.values = std::move(_values);
			return _n.id;
		}
		void Link(std::uint32_t _a, const char* _out, std::uint32_t _b, const char* _in) { rig.graph.links.push_back({ _a, _out, _b, _in }); }
		RigControl& Control(const char* _name, ControlType _type, const char* _parent = "")
		{
			RigControl& _c = rig.controls.emplace_back();
			_c.name = _name;
			_c.type = _type;
			_c.parent = _parent;
			return _c;
		}
	};

	struct Running
	{
		std::shared_ptr<const SkeletonAsset> skeleton;
		ControlRigInstance rig;
		SkeletonInstance pose;
		Running(const ControlRigAsset& _rig, std::shared_ptr<const SkeletonAsset> _skeleton = Arm()) : skeleton(_skeleton)
		{
			rig.SetAsset(std::make_shared<ControlRigAsset>(_rig), skeleton);
			pose.SetAsset(skeleton);
		}
		void Update() { rig.Advance(1.f / 60.f); pose.UpdateWorld({}, &rig); }
		FVector2 Tip(int _bone) const { return pose.GetWorld()[_bone].Apply(FVector2(skeleton->bones[_bone].length, 0.f)); }
	};
}

TEST(ControlRig_ControlDrivesTwoBoneIK)
{
	Builder _b;
	_b.Control("Hand", ControlType::Position).transform = At(70, 30);
	const std::uint32_t _solve = _b.Node("Forward Solve"), _ik = _b.Node("Two Bone IK", { { "Bone", "bone:Upper" }, { "Child", "bone:Lower" } }),
		_get = _b.Node("Get Position", { { "Element", "control:Hand" } });
	_b.Link(_solve, "Then", _ik, "In");
	_b.Link(_get, "Position", _ik, "Target");
	Running _r(_b.rig);
	CHECK(_r.rig.IsReady() && _r.rig.Problems().empty());
	_r.Update();
	CHECK(Distance(_r.Tip(2), FVector2(70.f, 30.f)) < 0.01f);
	CHECK(_r.pose.GetPose()[1].rotation == 0.f);		// the input pose is left alone

	// Moved by code: the next frame follows.
	CHECK(_r.rig.SetControlTransform(0, At(20, -50, 45)));
	CHECK(_r.rig.GetControlTransform(0).rotation == 0.f);		// a Position control keeps no rotation
	_r.Update();
	CHECK(Distance(_r.Tip(2), FVector2(20.f, -50.f)) < 0.01f);
	CHECK(Distance(_r.rig.GetControlGlobal(0).Origin(), FVector2(20.f, -50.f)) < 1e-4f);

	// The actor's transform moves the controls with the character.
	_r.pose.UpdateWorld(Affine2D::Translation(FVector2(100.f, 0.f)), &_r.rig);
	CHECK(Distance(_r.Tip(2), FVector2(120.f, -50.f)) < 0.01f);
}

TEST(ControlRig_SetTransformWeightAndSpaces)
{
	Builder _b;
	const std::uint32_t _solve = _b.Node("Forward Solve"),
		_set = _b.Node("Set Rotation", { { "Element", "bone:Upper" }, { "Rotation", "90" }, { "Local", "1" }, { "Weight", "0.5" } }),
		_pos = _b.Node("Set Position", { { "Element", "bone:Lower" }, { "Position", "0 100" } });		// global
	_b.Link(_solve, "Then", _set, "In");
	_b.Link(_set, "Then", _pos, "In");
	Running _r(_b.rig);
	_r.Update();
	CHECK(std::abs(_r.pose.GetSolvedPose()[1].rotation - 45.f) < 1e-3f);
	CHECK(Distance(_r.pose.GetWorld()[2].Origin(), FVector2(0.f, 100.f)) < 1e-3f);
}

TEST(ControlRig_VariablesSetupAndBranch)
{
	Builder _b;
	RigVariable _v;
	_v.name = "Angle";
	_v.type = PinType::Float;
	_b.rig.variables.push_back(_v);
	_b.Control("Enabled", ControlType::Bool).value = 1.f;
	// Setup: Angle = 5. Forward Solve: if Enabled { Angle = Angle + 1 } ; Upper rotation = Angle.
	const std::uint32_t _setup = _b.Node("Setup"), _init = _b.Node("Set Float Variable", { { "Variable", "Angle" }, { "Value", "5" } });
	_b.Link(_setup, "Then", _init, "In");
	const std::uint32_t _solve = _b.Node("Forward Solve"), _seq = _b.Node("Sequence"), _branch = _b.Node("Branch"),
		_enabled = _b.Node("Get Control Bool", { { "Control", "control:Enabled" } }),
		_get = _b.Node("Get Float Variable", { { "Variable", "Angle" } }), _add = _b.Node("Add", { { "B", "1" } }),
		_inc = _b.Node("Set Float Variable", { { "Variable", "Angle" } }),
		_get2 = _b.Node("Get Float Variable", { { "Variable", "Angle" } }),
		_rot = _b.Node("Set Rotation", { { "Element", "bone:Upper" }, { "Local", "1" } });
	_b.Link(_solve, "Then", _seq, "In");
	_b.Link(_seq, "A", _branch, "In");
	_b.Link(_enabled, "Value", _branch, "Condition");
	_b.Link(_branch, "True", _inc, "In");
	_b.Link(_get, "Value", _add, "A");
	_b.Link(_add, "Result", _inc, "Value");
	_b.Link(_seq, "B", _rot, "In");
	_b.Link(_get2, "Value", _rot, "Rotation");
	Running _r(_b.rig);
	CHECK(_r.rig.IsReady());
	_r.Update();
	_r.Update();
	CHECK(std::abs(_r.pose.GetSolvedPose()[1].rotation - 7.f) < 1e-4f);		// 5, +1, +1: Setup ran once
	_r.pose.UpdateWorld({}, &_r.rig);		// solved again in the same frame (Draw after Tick): same pose
	CHECK(std::abs(_r.pose.GetSolvedPose()[1].rotation - 7.f) < 1e-4f);
	CHECK(_r.rig.SetControlValue(0, 0.f));
	_r.Update();
	CHECK(std::abs(_r.pose.GetSolvedPose()[1].rotation - 7.f) < 1e-4f);		// branch off
	_r.rig.Reset();
	CHECK(_r.rig.SetControlValue(0, 1.f));
	_r.Update();
	CHECK(std::abs(_r.pose.GetSolvedPose()[1].rotation - 6.f) < 1e-4f);		// Setup again after Reset
}

TEST(ControlRig_ControlsInBoneSpaceAndNulls)
{
	Builder _b;
	RigControl& _c = _b.Control("Wrist", ControlType::Transform, "bone:Lower");
	_c.offset = At(40, 0);		// at the tip of Lower
	RigNull _n;
	_n.name = "Pivot";
	_n.offset = At(10, 10);
	_b.rig.nulls.push_back(_n);
	const std::uint32_t _solve = _b.Node("Forward Solve"), _copy = _b.Node("Copy Transform", { { "From", "control:Wrist" }, { "To", "null:Pivot" } });
	_b.Link(_solve, "Then", _copy, "In");
	Running _r(_b.rig);
	CHECK(_r.rig.IsReady());
	_r.pose.GetPose()[1].rotation = 90.f;		// the animation turns the arm: the control follows its bone
	_r.Update();
	CHECK(Distance(_r.rig.GetControlGlobal(0).Origin(), FVector2(0.f, 100.f)) < 1e-3f);
	CHECK(Distance(_r.rig.GetNullGlobal(0).Origin(), FVector2(0.f, 100.f)) < 1e-3f);

	// Placing the control in the level gives the value in its own space.
	Affine2D _wanted = Affine2D::Translation(FVector2(10.f, 110.f));
	CHECK(_r.rig.SetControlGlobal(0, _wanted));
	_r.Update();
	CHECK(Distance(_r.rig.GetControlGlobal(0).Origin(), FVector2(10.f, 110.f)) < 1e-3f);
}

TEST(ControlRig_ProblemsStopTheRig)
{
	{
		Builder _b;		// a control where a bone is needed
		_b.Control("Hand", ControlType::Position);
		_b.Node("Forward Solve");
		_b.Node("One Bone IK", { { "Bone", "control:Hand" } });
		Running _r(_b.rig);
		CHECK(!_r.rig.IsReady() && !_r.rig.Problems().empty());
		_r.Update();
		CHECK(_r.pose.GetSolvedPose()[1].rotation == 0.f);
	}
	{
		Builder _b;		// a bone the skeleton does not have
		_b.Node("Get Position", { { "Element", "bone:Tail" } });
		Running _r(_b.rig);
		CHECK(!_r.rig.IsReady());
	}
	{
		Builder _b;		// a variable of another type
		RigVariable _v;
		_v.name = "On";
		_v.type = PinType::Bool;
		_b.rig.variables.push_back(_v);
		_b.Node("Get Float Variable", { { "Variable", "On" } });
		Running _r(_b.rig);
		CHECK(!_r.rig.IsReady());
	}
	{
		Builder _b;		// parent loop
		_b.Control("A", ControlType::Transform, "control:B");
		_b.Control("B", ControlType::Transform, "control:A");
		CHECK(!_b.rig.Validate(Arm().get()).empty());
		Running _r(_b.rig);
		CHECK(!_r.rig.IsReady());
	}
	{
		Builder _b;		// run-time problem: reported once, the rest still runs
		const std::uint32_t _solve = _b.Node("Forward Solve"), _two = _b.Node("Two Bone IK", { { "Bone", "bone:Root" }, { "Child", "bone:Lower" } });
		_b.Link(_solve, "Then", _two, "In");
		Running _r(_b.rig);
		CHECK(_r.rig.IsReady());
		_r.Update();
		_r.Update();
		CHECK(_r.rig.Problems().size() == 1);
	}
}

TEST(ControlRig_FileRoundTrip)
{
	Builder _b;
	RigControl& _c = _b.Control("Grip", ControlType::Float, "bone:Lower");
	_c.limited = true;
	_c.minValue = 0.f;
	_c.maxValue = 2.f;
	_c.value = 0.5f;
	_c.shape = ControlShape::Diamond;
	_c.color = 0x10ABCDFF;
	_c.category = "Hand";
	RigNull _n;
	_n.name = "Pivot";
	_n.parent = "control:Grip";
	_n.offset = At(1.5f, -2.f, 30.f);
	_b.rig.nulls.push_back(_n);
	RigVariable _v;
	_v.name = "Aim";
	_v.type = PinType::Vector;
	_v.value.v = FVector2(3.f, 4.f);
	_b.rig.variables.push_back(_v);
	const std::uint32_t _solve = _b.Node("Forward Solve"), _aim = _b.Node("Aim", { { "Element", "bone:Upper" } });
	_b.Link(_solve, "Then", _aim, "In");
	const std::string _text = _b.rig.Encode();

	ControlRigAsset _back;
	std::vector<std::string> _errors;
	CHECK(ControlRigAsset::Decode(_text, _back, &_errors));
	CHECK(_errors.empty());
	CHECK(_back.Encode() == _text);
	CHECK(_back.controls[0].shape == ControlShape::Diamond && _back.controls[0].color == 0x10ABCDFF && _back.controls[0].category == "Hand");
	CHECK(_back.variables[0].value.v.y == 4.f && _back.nulls[0].offset.rotation == 30.f);

	CHECK(!ControlRigAsset::Decode("skeleton = Arm\n", _back));		// no version
	CHECK(!ControlRigAsset::Decode("version = 1\nskeleton = Arm\ncontrol = X | 99 | | 0 0 0 1 1 0 | 0 0 0 1 1 0 | 0 0 1 0 | 0 0 | 0 12 FFFFFFFF | 1 0 | \n", _back));
	CHECK(!ControlRigAsset::Decode("version = 1\nskeleton = Arm\nvariable = X | Element | 0\n", _back));
	CHECK(!ControlRigAsset::Decode("version = 1\nskeleton = Arm\nwhat = 1\n", _back));
}

TEST(ControlRig_ChainIKAndConstraints)
{
	auto _s = std::make_shared<SkeletonAsset>();
	const int _root = _s->AddBone("Root", -1, {});
	int _parent = _root;
	for (int _i = 0; _i < 4; ++_i) _parent = _s->AddBone("B" + std::to_string(_i), _parent, At(_i == 0 ? 0.f : 50.f, 0), 50.f);
	Builder _b;
	_b.Control("Target", ControlType::Position).transform = At(100, 100);
	const std::uint32_t _solve = _b.Node("Forward Solve"), _ik = _b.Node("FABRIK IK", { { "Start", "bone:B0" }, { "End", "bone:B3" }, { "Iterations", "50" } }),
		_get = _b.Node("Get Position", { { "Element", "control:Target" } }),
		_limit = _b.Node("Limit Rotation", { { "Bone", "bone:B0" }, { "Min", "-5" }, { "Max", "5" } });
	_b.Link(_solve, "Then", _ik, "In");
	_b.Link(_get, "Position", _ik, "Target");
	_b.Link(_ik, "Then", _limit, "In");
	Running _r(_b.rig, _s);
	CHECK(_r.rig.IsReady());
	_r.rig.Advance(0.25f - 1.f / 60.f);
	_r.Update();
	const float _r0 = _r.pose.GetSolvedPose()[1].rotation;
	CHECK(_r0 >= -5.f - 1e-4f && _r0 <= 5.f + 1e-4f);		// FABRIK bent B0 by more, then the limit node clamped it
	CHECK(std::abs(_r.rig.GetTime() - 0.25f) < 1e-6f);
}

#include "Components/SkeletalComponent.h"
#include "Actors/EmptyActor.h"
#include "GameFramework/Level.h"
#include "Core/ContentPath.h"
#include <filesystem>

TEST(ControlRig_RunsOnTheComponent)
{
	struct TestLevel : Level { TestLevel() : Level(nullptr) {} };
	const std::filesystem::path _folder = ContentPath::Root() / "_ControlRigTests";
	struct Cleanup { std::filesystem::path folder; ~Cleanup() { std::error_code _e; std::filesystem::remove_all(folder, _e); } } _cleanup{ _folder };
	CHECK(SkeletonAsset::Save("_ControlRigTests/Arm", *Arm()));
	Builder _b;
	_b.rig.skeleton = "_ControlRigTests/Arm";
	_b.Control("Hand", ControlType::Position).transform = At(70, 30);
	_b.Control("Reach", ControlType::Float).value = 1.f;
	const std::uint32_t _solve = _b.Node("Forward Solve"), _ik = _b.Node("Two Bone IK", { { "Bone", "bone:Upper" }, { "Child", "bone:Lower" } }),
		_get = _b.Node("Get Position", { { "Element", "control:Hand" } }), _weight = _b.Node("Get Control Value", { { "Control", "control:Reach" } });
	_b.Link(_solve, "Then", _ik, "In");
	_b.Link(_get, "Position", _ik, "Target");
	_b.Link(_weight, "Value", _ik, "Weight");
	CHECK(ControlRigAsset::Save("_ControlRigTests/ArmRig", _b.rig));

	CHECK(ContentPath::AssetNameOf(ContentPath::Root() / "_ControlRigTests/ArmRig.krig") == "_ControlRigTests/ArmRig");	// the Content browser's name

	TestLevel _level;
	Actor* _hero = _level.SpawnActor<EmptyActor>();
	_hero->SetPosition(FVector2(1000.f, 500.f));
	SkeletalComponent* _c = _hero->AddComponent<SkeletalComponent>();
	_c->SetSkeleton("_ControlRigTests/Arm");
	_c->SetControlRig("_ControlRigTests/ArmRig");
	CHECK(_c->HasControlRig());
	_c->Tick(1.f / 60.f);
	const auto _tip = [&] { return _c->GetBoneWorldMatrix(2).Apply(FVector2(40.f, 0.f)); };
	CHECK(Distance(_tip(), FVector2(1070.f, 530.f)) < 0.01f);		// controls live in the character's space

	// The rig file saved again (the editor's Keep as default): reloaded, and still runs (a save decodes the skeleton again too).
	_b.rig.controls[0].transform = At(60, -40);
	CHECK(ControlRigAsset::Save("_ControlRigTests/ArmRig", _b.rig));
	CHECK(_c->HasControlRig());
	_c->Tick(1.f / 60.f);
	CHECK(Distance(_tip(), FVector2(1060.f, 460.f)) < 0.01f);

	CHECK(_c->SetControlPosition("Hand", FVector2(1020.f, 450.f)));	// a point of the level
	_c->Tick(1.f / 60.f);
	CHECK(Distance(_tip(), FVector2(1020.f, 450.f)) < 0.01f);
	CHECK(_c->SetControlValue("Reach", 0.f));		// IK off: the arm back to its pose
	_c->Tick(1.f / 60.f);
	CHECK(Distance(_tip(), FVector2(1100.f, 500.f)) < 0.01f);
	CHECK(!_c->SetControlValue("Hand", 1.f) && !_c->SetControlValue("Missing", 1.f));

	// A rig for another skeleton is not used.
	Builder _other;
	_other.rig.skeleton = "SomethingElse";
	CHECK(ControlRigAsset::Save("_ControlRigTests/Other", _other.rig));
	_c->SetControlRig("_ControlRigTests/Other");
	CHECK(!_c->HasControlRig());
}
