#include "TestFramework.h"
#include "Reflection/Reflection.h"

using namespace Krampus;

// The Inspector shows a tooltip for every property of the engine's classes (CLAUDE.md: tooltip required).
TEST(Reflection_EveryEnginePropertyHasATooltip)
{
	int _properties = 0;
	for (const ClassInfo* _class : ClassRegistry::GetAllClasses())
	{
		if (_class->HasDeclarers()) continue;	// script classes: KTOOLTIP
		for (const PropertyInfo& _property : _class->GetOwnProperties())
		{
			++_properties;
			if (_property.tooltip.empty()) std::printf("    no tooltip: %s.%s\n", _class->name.c_str(), _property.name.c_str());
			CHECK(!_property.tooltip.empty());
		}
	}
	CHECK(_properties > 600);
}

TEST(Reflection_HelperTooltipOverridden)
{
	const ClassInfo* _rope = ClassRegistry::Find("RopeComponent");
	CHECK(_rope != nullptr);
	if (!_rope) return;
	for (const PropertyInfo& _property : _rope->GetOwnProperties())
		if (_property.name == "useDebug") CHECK(_property.tooltip.rfind("Draws the ends", 0) == 0);
}
