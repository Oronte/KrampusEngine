#include "TestFramework.h"
#include "Reflection/Reflection.h"
#include "GameFramework/Level.h"
#include "Actors/EmptyActor.h"
#include "Components/ParticleComponent.h"
#include "InspectorMultiEdit.h"

using namespace Krampus;

namespace
{
	struct TestLevel : Level { TestLevel() : Level(nullptr) {} };
}

// The defaults are the values of the first object just after its Construct: an edit made afterwards does not change them.
TEST(ClassDefaults_KeptFromTheFirstObjectMade)
{
	TestLevel _level;
	ParticleComponent* _first = _level.SpawnActor<EmptyActor>()->AddComponent<ParticleComponent>();
	const std::string _class = _first->ClassName();
	const auto* _defaults = ClassDefaults::Find(_class);
	CHECK(_defaults != nullptr);
	if (!_defaults) return;

	const ClassInfo* _info = ClassRegistry::Find(_class);
	CHECK(_info != nullptr);
	if (!_info) return;
	const PropertyInfo* _edited = nullptr;
	for (const PropertyInfo* _property : _info->GetProperties())
		if (_property->type == PropertyType::Float && !_property->readOnly) { _edited = _property; break; }
	CHECK(_edited != nullptr);
	if (!_edited) return;
	_edited->set(_first, PropertyValue(std::get<float>(_edited->get(_first)) + 7.f));

	// A second untouched object has exactly the kept values; the edited first one differs on the edited property.
	ParticleComponent* _fresh = _level.SpawnActor<EmptyActor>()->AddComponent<ParticleComponent>();
	for (const PropertyInfo* _property : _info->GetProperties())
	{
		if (_property->IsReference()) continue;
		const auto _found = _defaults->find(_property->name);
		CHECK(_found != _defaults->end());
		if (_found != _defaults->end()) CHECK(InspectorMultiEdit::SameValue(_found->second, _property->get(_fresh)));
	}
	CHECK(!InspectorMultiEdit::SameValue(_defaults->at(_edited->name), _edited->get(_first)));
}
