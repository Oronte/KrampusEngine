#include "TestFramework.h"
#include "InspectorValues.h"

using namespace Krampus;

namespace
{
	bool Is(const char* _text, const double _expected)
	{
		const auto _value = InspectorValues::Evaluate(_text);
		return _value && std::abs(*_value - _expected) < 1e-9;
	}
}

TEST(InspectorValues_Evaluate)
{
	CHECK(Is("42", 42.0));
	CHECK(Is("  -3.5 ", -3.5));
	CHECK(Is("1,5", 1.5));										// a comma is a decimal point
	CHECK(Is("256/2", 128.0));
	CHECK(Is("10*3 + 4", 34.0));								// * before +
	CHECK(Is("2+3*4-1", 13.0));
	CHECK(Is("-(1+2)*3", -9.0));
	CHECK(Is("((2))", 2.0));
	CHECK(Is("10 - 2 - 3", 5.0));								// left to right
	CHECK(Is("8 / 2 / 2", 2.0));
	CHECK(Is("--4", 4.0));
	CHECK(Is(".5", 0.5));
}

TEST(InspectorValues_EvaluateRejects)
{
	CHECK(!InspectorValues::Evaluate(""));
	CHECK(!InspectorValues::Evaluate("abc"));
	CHECK(!InspectorValues::Evaluate("1/0"));					// not a number
	CHECK(!InspectorValues::Evaluate("(1+2"));
	CHECK(!InspectorValues::Evaluate("1+"));
	CHECK(!InspectorValues::Evaluate("1.2.3"));
	CHECK(!InspectorValues::Evaluate("2 3"));
}

TEST(InspectorValues_HexColor)
{
	const auto _orange = InspectorValues::ParseHexColor("#FF8800");
	CHECK(_orange && _orange->r == 255 && _orange->g == 136 && _orange->b == 0 && _orange->a == 255);
	const auto _clear = InspectorValues::ParseHexColor(" 00ff0080 ");
	CHECK(_clear && _clear->g == 255 && _clear->a == 128);
	CHECK(!InspectorValues::ParseHexColor("#FF88"));
	CHECK(!InspectorValues::ParseHexColor("#GG8800"));
	CHECK(InspectorValues::HexOfColor({ 255, 136, 0, 128 }) == "#FF880080");
}
