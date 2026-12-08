#include "TestFramework.h"
#include "Graphics/Resources/Animation.h"

using namespace Krampus;

TEST(AnimationClips_PivotRoundTrip)
{
	AnimationClip _withPivot;
	_withPivot.name = "Run";
	_withPivot.pivot = FVector2(0.25f, 1.0f);
	AnimationClip _noPivot;
	_noPivot.name = "Idle";

	const std::vector<AnimationClip> _clips = AnimationClips::Decode(AnimationClips::Encode({ _withPivot, _noPivot }));
	CHECK(_clips.size() == 2);
	CHECK_NEAR(_clips[0].pivot.x, 0.25f, 1e-4f);
	CHECK_NEAR(_clips[0].pivot.y, 1.0f, 1e-4f);
	CHECK(_clips[1].pivot.x < 0.0f);
}

TEST(AnimationClips_OldTextHasNoPivot)
{
	// Written before the pivot existed: 10 values.
	const std::vector<AnimationClip> _clips = AnimationClips::Decode("Walk|4|0.1|0|0|32|32|0|1|4");
	CHECK(_clips.size() == 1);
	CHECK(_clips[0].name == "Walk");
	CHECK(_clips[0].pivot.x < 0.0f);
}
