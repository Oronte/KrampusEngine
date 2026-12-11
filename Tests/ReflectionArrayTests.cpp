#include "TestFramework.h"
#include "Reflection/Reflection.h"
#include "Scene/Scene.h"
#include "GameFramework/Level.h"
#include "Actors/EmptyActor.h"
#include "Components/Component.h"

using namespace Krampus;

namespace ArrayTests
{
	class ListsComponent : public Component
	{
		KCOMPONENT(ListsComponent, Component)

	public:
		explicit ListsComponent(Actor* _owner) : Component(_owner) { }

		KPROPERTY(std::vector<Float>, speeds) = { 1.5f, 2.f };
		KPROPERTY(std::vector<Bool>, flags);
		KPROPERTY(std::vector<String>, names);
		KPROPERTY(std::vector<FVector2>, points);
		KPROPERTY(std::vector<Color>, colors);
		KPROPERTY(std::vector<Actor*>, waypoints);
	};

	struct TestLevel : Level { TestLevel() : Level(nullptr) {} };

	const PropertyInfo* PropertyOf(const std::string& _name)
	{
		if (const ClassInfo* _class = ClassRegistry::Find("ListsComponent"))
			for (const PropertyInfo* _property : _class->GetProperties())
				if (_property->name == _name) return _property;
		return nullptr;
	}
}

using namespace ArrayTests;

// The text of a list: no element, an empty element, separators and escapes inside elements.
TEST(Reflection_ListTextRoundTrip)
{
	CHECK(Reflection::EncodeList({ }).empty());
	CHECK(Reflection::DecodeList("").empty());
	CHECK(Reflection::DecodeList(Reflection::EncodeList({ "" })).size() == 1);
	const std::vector<std::string> _tricky{ "a;b", "c\\d", "", "e;", "\\;" };
	CHECK(Reflection::DecodeList(Reflection::EncodeList(_tricky)) == _tricky);
	CHECK(Reflection::DecodeList("x;y") == std::vector<std::string>({ "x", "y" }));	// written by hand, without its last ';'
}

// Every element type goes through the property's value (the text a scene saves) and comes back the same.
TEST(Reflection_ArrayPropertiesRoundTrip)
{
	TestLevel _level;
	ListsComponent* _from = _level.SpawnActor<EmptyActor>()->AddComponent<ListsComponent>();
	ListsComponent* _to = _level.SpawnActor<EmptyActor>()->AddComponent<ListsComponent>();
	_from->speeds = { 0.1f, -3.25f, 1e-7f, 123456.789f };
	_from->flags = { true, false, true };
	_from->names = { "Hero", "", "a;b\\c" };
	_from->points = { FVector2(1.5f, -2.f), FVector2(0.f, 0.333333f) };
	_from->colors = { Color(1, 2, 3, 4), Color(255, 0, 128, 255) };

	for (const char* _name : { "speeds", "flags", "names", "points", "colors" })
	{
		const PropertyInfo* _property = PropertyOf(_name);
		CHECK(_property && _property->type == PropertyType::Array);
		if (_property) _property->set(_to, _property->get(_from));
	}
	CHECK(_to->speeds == _from->speeds);
	CHECK(_to->flags == _from->flags);
	CHECK(_to->names == _from->names);
	CHECK(_to->points.size() == 2 && _to->points[1].x == 0.f && _to->points[1].y == 0.333333f && _to->points[0].x == 1.5f);
	CHECK(_to->colors.size() == 2 && _to->colors[1].r == 255 && _to->colors[1].b == 128 && _to->colors[0].a == 4);
	CHECK(PropertyOf("points")->elementType == PropertyType::Vector2);
	CHECK(PropertyOf("waypoints")->elementType == PropertyType::ActorRef && PropertyOf("waypoints")->HasReferences());
}

// An array of actors: set from text, a destroyed actor leaves nullptr in its place (the list keeps its size).
TEST(Reflection_ReferenceArrayForgetsDestroyedActors)
{
	TestLevel _level;
	ListsComponent* _lists = _level.SpawnActor<EmptyActor>()->AddComponent<ListsComponent>();
	Actor* _a = _level.SpawnActor<EmptyActor>();
	Actor* _b = _level.SpawnActor<EmptyActor>();
	const PropertyInfo* _property = PropertyOf("waypoints");
	CHECK(_property != nullptr);
	if (!_property) return;

	_property->set(_lists, PropertyValue(Reflection::EncodeList({ Reflection::EncodeReference(_a), "", Reflection::EncodeReference(_b) })));
	CHECK(_lists->waypoints.size() == 3 && _lists->waypoints[0] == _a && !_lists->waypoints[1] && _lists->waypoints[2] == _b);

	ForgetReferencesTo(&_level, _a);
	CHECK(_lists->waypoints.size() == 3 && !_lists->waypoints[0] && _lists->waypoints[2] == _b);
}

// Copied and pasted with the actors they point to: the pasted list points to the pasted actors (new ids), in order.
TEST(Reflection_ReferenceArraySavedInScenes)
{
	TestLevel _level;
	Actor* _holder = _level.SpawnActor<EmptyActor>();
	ListsComponent* _lists = _holder->AddComponent<ListsComponent>();
	Actor* _a = _level.SpawnActor<EmptyActor>();
	Actor* _b = _level.SpawnActor<EmptyActor>();
	_lists->waypoints = { _b, nullptr, _a };
	_lists->speeds = { 4.f };

	CHECK(Scene::CopyActors({ _holder, _a, _b }, "lists.ka7"));
	const std::vector<Actor*> _pasted = Scene::PasteActors(_level, "lists.ka7");
	CHECK(_pasted.size() == 3);
	if (_pasted.size() != 3) return;
	ListsComponent* _copy = _pasted[0]->GetComponent<ListsComponent>();
	CHECK(_copy != nullptr);
	if (!_copy) return;
	CHECK(_copy->speeds == std::vector<Float>({ 4.f }));
	CHECK(_copy->waypoints.size() == 3 && _copy->waypoints[0] == _pasted[2] && !_copy->waypoints[1] && _copy->waypoints[2] == _pasted[1]);
}
