#include "TestFramework.h"
#include "Core/Settings.h"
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

// Inspector metadata (decision I1, option B): names shown, and what the builder keeps.
TEST(Reflection_ReadableName)
{
	CHECK(Reflection::ReadableName("gravityScale") == "Gravity Scale");
	CHECK(Reflection::ReadableName("useCCD") == "Use CCD");
	CHECK(Reflection::ReadableName("CCDEnabled") == "CCD Enabled");
	CHECK(Reflection::ReadableName("max_speed") == "Max Speed");
	CHECK(Reflection::ReadableName("is2D") == "Is 2D");
	CHECK(Reflection::ReadableName("speed") == "Speed");
	CHECK(Reflection::ReadableName("name_") == "Name");
	CHECK(Reflection::ReadableName("") == "");
}

namespace
{
	struct MetadataTestObject : SettingsSection
	{
		const char* Title() const override { return "Test"; }
		float	damping	= 1.f;
		bool	dynamic	= true;
	};
}

TEST(Reflection_InspectorMetadata)
{
	ClassInfo& _class = ClassRegistry::FindOrAdd("MetadataTestObject");
	_class.AddProperty<MetadataTestObject, float>("damping", &MetadataTestObject::damping, 0.f, 10.f)
		.Tooltip("Test property.").Category("Body/Damping").Unit("s").DisplayName("Linear Damping").Step(0.05f).Precision(2).Widget(PropertyWidget::Drag).Order(-1).Icon("Rotate")
		.EditIf<MetadataTestObject>([](MetadataTestObject& _o) { return _o.dynamic; })
		.Validate<MetadataTestObject>([](MetadataTestObject& _o) { return _o.damping > 5.f ? PropertyCheck{ "Very high", true } : PropertyCheck{ }; });
	const PropertyInfo* _property = _class.FindOwnProperty("damping");
	CHECK(_property != nullptr);
	if (!_property) return;
	CHECK(Reflection::DisplayNameOf(*_property) == "Linear Damping");
	CHECK(_property->category == "Body/Damping" && _property->unit == "s" && _property->precision == 2 && _property->order == -1);
	CHECK(_property->step == 0.05f && _property->widget == PropertyWidget::Drag && _property->icon == "Rotate");

	MetadataTestObject _object;
	CHECK(_property->editable(&_object));
	_object.dynamic = false;
	CHECK(!_property->editable(&_object));
	CHECK(_property->validate(&_object).text.empty());
	_object.damping = 8.f;
	const PropertyCheck _check = _property->validate(&_object);
	CHECK(_check.text == "Very high" && _check.warning);
	CHECK(std::get<float>(_property->get(&_object)) == 8.f);	// validation never changes the value
}

// A class whose properties are grouped has every one of them in a group (else some would sit alone at the top), and the units
// and icons it names are real (RegisterCategories asserts the property names).
TEST(Reflection_CategoriesAreComplete)
{
	int _grouped = 0;
	for (const ClassInfo* _class : ClassRegistry::GetAllClasses())
	{
		if (_class->HasDeclarers()) continue;
		const std::vector<PropertyInfo>& _properties = _class->GetOwnProperties();
		const bool _any = std::any_of(_properties.begin(), _properties.end(), [](const PropertyInfo& _p) { return !_p.category.empty(); });
		if (!_any || _class->name.ends_with("Settings")) continue;	// settings sections are grouped by their own KMETA
		++_grouped;
		for (const PropertyInfo& _property : _properties)
		{
			if (_property.category.empty()) std::printf("    no category: %s.%s\n", _class->name.c_str(), _property.name.c_str());
			CHECK(!_property.category.empty());
		}
	}
	CHECK(_grouped >= 25);

	const ClassInfo* _hinge = ClassRegistry::Find("HingeJointComponent");
	CHECK(_hinge != nullptr);
	if (!_hinge) return;
	for (const PropertyInfo& _property : _hinge->GetOwnProperties())
		if (_property.name == "lowerAngle") CHECK(_property.unit == "deg" && _property.category == "Limits" && _property.editable);
}

// Add Component (decision I2): every engine component has a group and a sentence; other classes fall in a group by where they are declared.
TEST(Reflection_ComponentClassesArePresented)
{
	std::vector<ClassInfo*> _classes = ClassRegistry::GetComponentClasses();
	const std::vector<ClassInfo*> _widgets = ClassRegistry::GetWidgetComponentClasses();
	_classes.insert(_classes.end(), _widgets.begin(), _widgets.end());
	int _engine = 0;
	for (const ClassInfo* _class : _classes)
	{
		if (!_class->sourceFile.empty() && _class->sourceFile.find("/KEngine/") == std::string::npos) continue;	// scripts, plugins
		++_engine;
		if (_class->category.empty() || _class->description.empty()) std::printf("    not presented: %s\n", _class->name.c_str());
		CHECK(!_class->category.empty() && !_class->description.empty());
	}
	CHECK(_engine >= 40);

	ClassInfo _plugin, _script, _other;
	_plugin.sourceFile = "C:/Game/Plugins/JuicyUI/Source/Runtime/JuicyFx.h";
	_script.sourceFile = "C:/Game/Content/Scripts/Spinner.h";
	CHECK(Reflection::CategoryOf(_plugin) == "Plugins");
	CHECK(Reflection::CategoryOf(_script) == "Gameplay");
	CHECK(Reflection::CategoryOf(_other) == "Other");
	_script.category = "Physics";
	CHECK(Reflection::CategoryOf(_script) == "Physics");
}
