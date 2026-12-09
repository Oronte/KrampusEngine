#include "TestFramework.h"
#include "InspectorMultiEdit.h"

using namespace Krampus;
using namespace Krampus::InspectorMultiEdit;

TEST(InspectorMultiEdit_SameValue)
{
	CHECK(SameValue(PropertyValue(2.f), PropertyValue(2.f)));
	CHECK(!SameValue(PropertyValue(2.f), PropertyValue(3.f)));
	CHECK(!SameValue(PropertyValue(2), PropertyValue(2.f)));								// another type
	CHECK(SameValue(PropertyValue(FVector2(1.f, 2.f)), PropertyValue(FVector2(1.f, 2.f))));
	CHECK(!SameValue(PropertyValue(FVector2(1.f, 2.f)), PropertyValue(FVector2(1.f, 3.f))));
	CHECK(SameValue(PropertyValue(Color(1, 2, 3, 4)), PropertyValue(Color(1, 2, 3, 4))));
	CHECK(!SameValue(PropertyValue(Color(1, 2, 3, 4)), PropertyValue(Color(1, 2, 3, 5))));
	CHECK(SameValue(PropertyValue(std::string("a")), PropertyValue(std::string("a"))));
	CHECK(AxisDiffers(PropertyValue(FVector2(1.f, 2.f)), PropertyValue(FVector2(1.f, 3.f)), 1));
	CHECK(!AxisDiffers(PropertyValue(FVector2(1.f, 2.f)), PropertyValue(FVector2(1.f, 3.f)), 0));
}

TEST(InspectorMultiEdit_AbsoluteAndRelative)
{
	// Typed: every object gets the value. Dragged: each moves by the same amount.
	CHECK(std::get<float>(EditedValue(10.f, 15.f, 100.f, false)) == 15.f);
	CHECK(std::get<float>(EditedValue(10.f, 15.f, 100.f, true)) == 105.f);
	CHECK(std::get<int>(EditedValue(1, 3, 10, true)) == 12);
	CHECK(std::get<int>(EditedValue(1, 3, 10, false)) == 3);
	CHECK(std::get<float>(EditedValue(0.5f, 0.9f, 0.8f, true, 0.f, 1.f)) == 1.f);		// stays in its limits
}

TEST(InspectorMultiEdit_OnlyWhatChanged)
{
	// x edited: each keeps its own y.
	const FVector2 _typed = std::get<FVector2>(EditedValue(FVector2(1.f, 2.f), FVector2(5.f, 2.f), FVector2(100.f, 200.f), false));
	CHECK(_typed.x == 5.f && _typed.y == 200.f);
	const FVector2 _dragged = std::get<FVector2>(EditedValue(FVector2(1.f, 2.f), FVector2(5.f, 2.f), FVector2(100.f, 200.f), true));
	CHECK(_dragged.x == 104.f && _dragged.y == 200.f);
	const Color _color = std::get<Color>(EditedValue(Color(1, 2, 3, 255), Color(9, 2, 3, 255), Color(50, 60, 70, 80), true));
	CHECK(_color.r == 9 && _color.g == 60 && _color.b == 70 && _color.a == 80);			// a color is set, never added
	CHECK(std::get<std::string>(EditedValue(std::string("a"), std::string("b"), std::string("c"), false)) == "b");
	CHECK(std::get<bool>(EditedValue(false, true, false, true)) == true);
}
