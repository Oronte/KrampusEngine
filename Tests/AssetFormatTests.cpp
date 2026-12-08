#include "TestFramework.h"
#include "Graphics/Resources/AnimationAsset.h"

using namespace Krampus;

TEST(AnimationAsset_EncodeDecode)
{
	AnimationAsset _asset;
	_asset.texture = "Characters/Hero.png";
	_asset.startAnimation = "Run";
	AnimationClip _clip;
	_clip.name = "Run";
	_clip.frameCount = 6;
	_clip.frameSize = FVector2(32.f, 48.f);
	_asset.clips = { _clip };

	AnimationAsset _read;
	CHECK(AnimationAsset::Decode(_asset.Encode(), _read));
	CHECK(_read.texture == "Characters/Hero.png");
	CHECK(_read.startAnimation == "Run");
	CHECK(_read.clips.size() == 1);
	CHECK(_read.clips[0].name == "Run");
	CHECK(_read.clips[0].frameCount == 6);
	CHECK_NEAR(_read.clips[0].frameSize.y, 48.f, 1e-4f);
}

TEST(AnimationGraphAsset_EncodeDecode)
{
	AnimationGraphAsset _asset;
	_asset.animation = "Characters/Hero";
	_asset.graph.parameters.push_back({ "Speed", static_cast<int>(AnimationParameterType::Float), 0.f });
	AnimationTransition _transition;
	_transition.from = "Idle";
	_transition.to = "Run";
	_transition.conditions.push_back({ "Speed", static_cast<int>(AnimationTest::Greater), 10.f });
	_asset.graph.transitions.push_back(_transition);
	_asset.graph.positions["Idle"] = FVector2(5.f, 6.f);

	AnimationGraphAsset _read;
	CHECK(AnimationGraphAsset::Decode(_asset.Encode(), _read));
	CHECK(_read.animation == "Characters/Hero");
	CHECK(_read.graph.parameters.size() == 1);
	CHECK(_read.graph.transitions.size() == 1);
	CHECK(_read.graph.transitions[0].to == "Run");
	CHECK(_read.graph.transitions[0].conditions.size() == 1);
	CHECK_NEAR(_read.graph.positions["Idle"].y, 6.f, 1e-4f);
}
