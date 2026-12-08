#include "TestFramework.h"
#include "Core/ObjectAsset.h"
#include "GameFramework/Level.h"
#include "Actors/EmptyActor.h"
#include "Components/ParticleComponent.h"

using namespace Krampus;

namespace
{
	struct TestLevel : Level { TestLevel() : Level(nullptr) {} };
}

TEST(ObjectAsset_ParticleValuesRoundTrip)
{
	TestLevel _level;
	ParticleComponent* _from = _level.SpawnActor<EmptyActor>()->AddComponent<ParticleComponent>();
	_from->Settings().rate = 123.5f;
	_from->Settings().looping = false;
	_from->material.shader = "Effects/Glow";

	const std::string _text = ObjectAsset::Encode(*_from);
	CHECK(ObjectAsset::ClassOf(_text) == "ParticleComponent");

	ParticleComponent* _to = _level.SpawnActor<EmptyActor>()->AddComponent<ParticleComponent>();
	ObjectAsset::Decode(_text, *_to);
	CHECK(_to->Settings().rate == 123.5f);
	CHECK(!_to->Settings().looping);
	CHECK(_to->material.shader == "Effects/Glow");
}

TEST(ObjectAsset_OnlyAndEscapes)
{
	TestLevel _level;
	ParticleComponent* _from = _level.SpawnActor<EmptyActor>()->AddComponent<ParticleComponent>();
	_from->material.shader = "A\\B";
	_from->material.SetParam("tint", "1, 0, 0");

	const std::string _text = ObjectAsset::Encode(*_from, { "shader", "shaderParams" });
	CHECK(ObjectAsset::ValueOf(_text, "shader") == "A\\B");
	CHECK(ObjectAsset::ValueOf(_text, "shaderParams") == "tint=1, 0, 0");
	CHECK(ObjectAsset::ValueOf(_text, "rate").empty());	// not written
	CHECK(ObjectAsset::ValueOf("class = X\nnote = two\\nlines\n", "note") == "two\nlines");
}
