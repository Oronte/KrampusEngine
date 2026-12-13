#include "TestFramework.h"
#include "Skeletal/Skeleton.h"
#include "Skeletal/SkeletonInstance.h"
#include "Components/SkeletalComponent.h"
#include "Components/SocketAttachmentComponent.h"
#include "Actors/EmptyActor.h"
#include "GameFramework/Level.h"
#include "Core/ContentPath.h"
#include "Scene/Scene.h"
#include <filesystem>

using namespace Krampus;

// Same tolerance as SkeletonTests: lengths are ~100 units, a few float operations per bone.
namespace
{
	constexpr float EPS = 1e-3f;

	BoneTransform T(float _x, float _y, float _rot, float _sx = 1.f, float _sy = 1.f)
	{
		BoneTransform _t;
		_t.position = FVector2(_x, _y);
		_t.rotation = _rot;
		_t.scale = FVector2(_sx, _sy);
		return _t;
	}

	float Distance(const FVector2& _a, const FVector2& _b) { return std::hypot(_a.x - _b.x, _a.y - _b.y); }

	// Root -> Upper (length 100) -> Lower (length 80, at Upper's tip); Target is another child of Root.
	struct Leg
	{
		SkeletonAsset	s;
		int				root = -1, upper = -1, lower = -1, target = -1;

		Leg()
		{
			root = s.AddBone("Root", -1, T(0, 0, 0));
			upper = s.AddBone("Upper", root, T(0, 0, 90), 100.f);
			lower = s.AddBone("Lower", upper, T(100, 0, 0), 80.f);
			target = s.AddBone("Target", root, T(120, 60, 0));
		}

		/// <returns>World matrices after IK, the skeleton placed by _root.</returns>
		std::vector<Affine2D> Solve(const Affine2D& _root = {}, std::vector<BoneTransform>* _localOut = nullptr) const
		{
			std::vector<BoneTransform> _local;
			RestPose(s, _local);
			std::vector<Affine2D> _world(s.bones.size());
			ComputeWorld(s, _local, _world, _root);
			ApplyIK(s, _local, _world, _root);
			if (_localOut) *_localOut = _local;
			return _world;
		}

		FVector2 Tip(const std::vector<Affine2D>& _world) const { return _world[lower].Apply(FVector2(s.bones[lower].length, 0.f)); }
	};
}

TEST(IK_OneBoneAimsAtTarget)
{
	Leg _leg;
	CHECK(_leg.s.AddIk("Aim", _leg.upper, -1, _leg.target) == 0);
	const std::vector<Affine2D> _world = _leg.Solve();
	const FVector2 _axis(_world[_leg.upper].a, _world[_leg.upper].b);
	CHECK_NEAR(std::atan2(_axis.y, _axis.x), std::atan2(60.f, 120.f), 1e-4f);
	CHECK_NEAR(_world[_leg.upper].Origin().x, 0.f, EPS);		// turned in place
}

TEST(IK_TwoBonesReachTheTarget)
{
	Leg _leg;
	_leg.s.AddIk("Leg", _leg.upper, _leg.lower, _leg.target);
	const std::vector<Affine2D> _world = _leg.Solve();
	const FVector2 _target = _world[_leg.target].Origin();
	CHECK_NEAR(Distance(_leg.Tip(_world), _target), 0.f, EPS);
	CHECK_NEAR(Distance(_world[_leg.lower].Origin(), _world[_leg.upper].Origin()), 100.f, EPS);	// lengths kept
}

TEST(IK_BendChoosesTheSideOfTheJoint)
{
	float _side[2] = {};
	for (int _i = 0; _i < 2; ++_i)
	{
		Leg _leg;
		const int _ik = _leg.s.AddIk("Leg", _leg.upper, _leg.lower, _leg.target);
		_leg.s.iks[_ik].bendPositive = _i == 0;
		const std::vector<Affine2D> _world = _leg.Solve();
		CHECK_NEAR(Distance(_leg.Tip(_world), _world[_leg.target].Origin()), 0.f, EPS);
		// Side of the knee relative to the line hip -> target (cross product z).
		const FVector2 _knee = _world[_leg.lower].Origin(), _t = _world[_leg.target].Origin();
		_side[_i] = _t.x * _knee.y - _t.y * _knee.x;
	}
	CHECK(_side[0] > 1.f);		// positive angles: clockwise on screen (Y down)
	CHECK(_side[1] < -1.f);
}

TEST(IK_NewConstraintKeepsTheRestPose)
{
	// The target exactly at the chain's tip, on either side: adding the IK changes nothing (it picks the bend the pose has).
	for (const float _knee : { 40.f, -40.f })
	{
		Leg _leg;
		_leg.s.bones[_leg.lower].rest.rotation = _knee;
		std::vector<BoneTransform> _rest;
		RestPose(_leg.s, _rest);
		std::vector<Affine2D> _before(_leg.s.bones.size());
		ComputeWorld(_leg.s, _rest, _before);
		_leg.s.bones[_leg.target].rest.position = _leg.Tip(_before);
		_leg.s.AddIk("Leg", _leg.upper, _leg.lower, _leg.target);
		std::vector<BoneTransform> _local;
		_leg.Solve({}, &_local);
		CHECK_NEAR(_local[_leg.upper].rotation, 90.f, 1e-2f);
		CHECK_NEAR(_local[_leg.lower].rotation, _knee, 1e-2f);
	}
}

TEST(IK_OutOfReachPointsStraight)
{
	Leg _leg;
	_leg.s.bones[_leg.target].rest.position = FVector2(400.f, -300.f);
	_leg.s.AddIk("Leg", _leg.upper, _leg.lower, _leg.target);
	const std::vector<Affine2D> _world = _leg.Solve();
	const float _wanted = std::atan2(-300.f, 400.f);
	CHECK_NEAR(std::atan2(_world[_leg.upper].b, _world[_leg.upper].a), _wanted, 1e-4f);
	CHECK_NEAR(std::atan2(_world[_leg.lower].b, _world[_leg.lower].a), _wanted, 1e-4f);
	CHECK_NEAR(Distance(_leg.Tip(_world), FVector2(0.f, 0.f)), 180.f, EPS);
}

TEST(IK_MixBlendsWithThePose)
{
	Leg _leg;
	const int _ik = _leg.s.AddIk("Aim", _leg.upper, -1, _leg.target);
	_leg.s.iks[_ik].mix = 0.f;
	std::vector<BoneTransform> _local;
	_leg.Solve({}, &_local);
	CHECK_NEAR(_local[_leg.upper].rotation, 90.f, 1e-4f);		// untouched

	_leg.s.iks[_ik].mix = 0.5f;
	_leg.Solve({}, &_local);
	const float _full = std::atan2(60.f, 120.f) / Affine2D::DEG;
	CHECK_NEAR(_local[_leg.upper].rotation, 90.f + (_full - 90.f) * 0.5f, 1e-3f);
}

TEST(IK_WorksUnderAScaledRotatedRoot)
{
	Leg _leg;
	_leg.s.AddIk("Leg", _leg.upper, _leg.lower, _leg.target);
	const Affine2D _root = Affine2D::FromBone(T(500, -200, 33, 2, 2));
	const std::vector<Affine2D> _world = _leg.Solve(_root);
	CHECK_NEAR(Distance(_leg.Tip(_world), _world[_leg.target].Origin()), 0.f, EPS * 2.f);
}

TEST(IK_RotationStaysNearTheAnimatedValue)
{
	Leg _leg;
	_leg.s.bones[_leg.upper].rest.rotation = 90.f + 720.f;		// two extra turns from an animation
	_leg.s.AddIk("Aim", _leg.upper, -1, _leg.target);
	std::vector<BoneTransform> _local;
	_leg.Solve({}, &_local);
	CHECK_NEAR(_local[_leg.upper].rotation, std::atan2(60.f, 120.f) / Affine2D::DEG + 720.f, 1e-3f);
}

TEST(IK_BrokenChainsAreSkippedAndExplained)
{
	Leg _leg;
	const int _notChild = _leg.s.AddIk("A", _leg.upper, _leg.target, _leg.lower);
	CHECK(!_leg.s.IkProblem(_notChild).empty());		// Target is not a child of Upper
	const int _targetBelow = _leg.s.AddIk("B", _leg.upper, -1, _leg.lower);
	CHECK(!_leg.s.IkProblem(_targetBelow).empty());	// the target would move with the bone
	CHECK(_leg.s.Validate());						// not file errors
	std::vector<BoneTransform> _local;
	_leg.Solve({}, &_local);
	CHECK_NEAR(_local[_leg.upper].rotation, 90.f, 1e-4f);
	CHECK(_leg.s.AddIk("C", 99, -1, _leg.target) < 0);
}

TEST(IK_FollowsStructureChangesAndFiles)
{
	Leg _leg;
	const int _ik = _leg.s.AddIk("Leg", _leg.upper, _leg.lower, _leg.target);
	_leg.s.iks[_ik].mix = 0.75f;
	_leg.s.iks[_ik].bendPositive = false;

	// Reparenting reorders the bones: the constraint follows by bone, not by index.
	std::string _error;
	const int _extra = _leg.s.AddBone("Extra", -1, T(0, 0, 0));
	CHECK(_leg.s.SetParent(_leg.s.FindBone("Root"), _extra, true, &_error));
	const IkConstraintData& _moved = _leg.s.iks[0];
	CHECK(_leg.s.bones[_moved.bones[0]].name == "Upper");
	CHECK(_leg.s.bones[_moved.bones[1]].name == "Lower");
	CHECK(_leg.s.bones[_moved.target].name == "Target");

	SkeletonAsset _back;
	std::vector<std::string> _errors;
	CHECK(SkeletonAsset::Decode(_leg.s.Encode(), _back, &_errors));
	CHECK(_back.iks.size() == 1);
	CHECK(_back.iks[0].name == "Leg");
	CHECK_NEAR(_back.iks[0].mix, 0.75f, 1e-6f);
	CHECK(!_back.iks[0].bendPositive);
	CHECK(_back.bones[_back.iks[0].target].name == "Target");
	CHECK(_back.Encode() == _leg.s.Encode());

	// Removing a bone of the chain removes the constraint.
	CHECK(_leg.s.RemoveBone(_leg.s.FindBone("Lower")));
	CHECK(_leg.s.iks.empty());
}

TEST(IK_InstanceSolvesWithoutChangingThePose)
{
	Leg _leg;
	_leg.s.AddIk("Leg", _leg.upper, _leg.lower, _leg.target);
	SkeletonInstance _instance;
	_instance.SetAsset(std::make_shared<SkeletonAsset>(_leg.s));
	_instance.UpdateWorld(Affine2D());
	CHECK_NEAR(Distance(_leg.Tip(_instance.GetWorld()), _instance.GetWorld()[_leg.target].Origin()), 0.f, EPS);
	CHECK_NEAR(_instance.GetPose()[_leg.upper].rotation, 90.f, 1e-6f);		// the input pose is kept
	CHECK(std::fabs(_instance.GetSolvedPose()[_leg.upper].rotation - 90.f) > 1.f);

	// Moving the target (as the editor or the game does) moves the chain on the next update.
	_instance.GetPose()[_leg.target].position = FVector2(-50.f, 120.f);
	_instance.UpdateWorld(Affine2D());
	CHECK_NEAR(Distance(_leg.Tip(_instance.GetWorld()), FVector2(-50.f, 120.f)), 0.f, EPS);
}

TEST(SocketAttachment_HoldsAnActorOnTheSolvedSocket)
{
	struct TestLevel : Level { TestLevel() : Level(nullptr) {} };
	const std::filesystem::path _folder = ContentPath::Root() / "_SkeletonIKTests";
	struct Cleanup { std::filesystem::path folder; ~Cleanup() { std::error_code _e; std::filesystem::remove_all(folder, _e); } } _cleanup{ _folder };
	Leg _leg;
	_leg.s.AddIk("Leg", _leg.upper, _leg.lower, _leg.target);
	_leg.s.AddSocket("Hand", _leg.lower, T(80, 0, 0));		// at the tip of Lower: where IK puts the target
	CHECK(SkeletonAsset::Save("_SkeletonIKTests/Leg", _leg.s));

	TestLevel _level;
	Actor* _hero = _level.SpawnActor<EmptyActor>();
	_hero->SetPosition(FVector2(1000.f, 500.f));
	SkeletalComponent* _skeletal = _hero->AddComponent<SkeletalComponent>();
	_skeletal->SetSkeleton("_SkeletonIKTests/Leg");
	CHECK(_skeletal->GetAsset() != nullptr);
	Actor* _sword = _level.SpawnActor<EmptyActor>();
	SocketAttachmentComponent* _hold = _sword->AddComponent<SocketAttachmentComponent>();
	_hold->Attach(_hero, "Hand");
	CHECK_NEAR(_sword->GetPosition().x, 1120.f, EPS);		// target (120, 60) from the actor: IK solved, then the socket
	CHECK_NEAR(_sword->GetPosition().y, 560.f, EPS);

	// The game moves the target (C++): the sword follows on the character's next Tick, whatever the order of the actors.
	const int _target = _skeletal->FindBone("Target");
	_skeletal->Tick(0.f);
	_skeletal->GetPose()[_target].position = FVector2(-50.f, 120.f);
	_skeletal->onPoseUpdated.Broadcast();			// nothing moved yet: the sword stays
	CHECK_NEAR(_sword->GetPosition().x, 1120.f, EPS);
	_skeletal->UpdateWorld();
	_skeletal->onPoseUpdated.Broadcast();			// what Tick does after UpdateAnimation (which would rebuild the pose here)
	CHECK_NEAR(_sword->GetPosition().x, 950.f, EPS);
	CHECK_NEAR(_sword->GetPosition().y, 620.f, EPS);

	_hold->Attach(_hero, "Missing");				// a wrong name: a warning, the sword stays where it is
	CHECK_NEAR(_sword->GetPosition().x, 950.f, EPS);
	_hold->Detach();
	_skeletal->GetPose()[_target].position = FVector2(120.f, 60.f);
	_skeletal->UpdateWorld();
	_skeletal->onPoseUpdated.Broadcast();
	CHECK_NEAR(_sword->GetPosition().x, 950.f, EPS);
}

TEST(SkeletalComponent_SkeletonSurvivesASceneFile)
{
	struct TestLevel : Level { TestLevel() : Level(nullptr) {} };
	const std::filesystem::path _folder = ContentPath::Root() / "_SkeletonSceneTests";
	struct Cleanup { std::filesystem::path folder; ~Cleanup() { std::error_code _e; std::filesystem::remove_all(folder, _e); } } _cleanup{ _folder };
	Leg _leg;
	CHECK(SkeletonAsset::Save("_SkeletonSceneTests/Leg", _leg.s));
	{
		TestLevel _level;
		SkeletalComponent* _c = _level.SpawnActor<EmptyActor>()->AddComponent<SkeletalComponent>();
		_c->SetSkeleton("_SkeletonSceneTests/Leg");
		_c->animation = "_SkeletonSceneTests/Idle";
		CHECK(Scene::Save(_level, "skeletal.ka7", true));
	}
	TestLevel _loaded;
	CHECK(Scene::Load(_loaded, "skeletal.ka7"));
	const auto& _actors = _loaded.GetActorManager().GetActors();
	CHECK(_actors.size() == 1);
	if (_actors.size() != 1) return;
	SkeletalComponent* _c = _actors[0]->GetComponent<SkeletalComponent>();
	CHECK(_c != nullptr);
	if (!_c) return;
	CHECK(_c->skeleton == "_SkeletonSceneTests/Leg");
	CHECK(_c->animation == "_SkeletonSceneTests/Idle");
	CHECK(_c->GetAsset() != nullptr);
}
