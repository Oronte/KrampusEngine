#include "TestFramework.h"
#include "Utilities/System/FuzzySearch.h"

using namespace Krampus;

// Letters in order match, case ignored; a missing letter (or one out of order) does not.
TEST(FuzzySearch_LettersInOrder)
{
	CHECK(FuzzyScore("cmp", "Compile") >= 0);
	CHECK(FuzzyScore("COMPILE", "Compile") >= 0);
	CHECK(FuzzyScore("xyz", "Compile") == -1);
	CHECK(FuzzyScore("pmc", "Compile") == -1);
	CHECK(FuzzyScore("compiles", "Compile") == -1);
	CHECK(FuzzyScore("", "Compile") == 0);
}

// The better match comes first: a prefix, word starts, letters side by side.
TEST(FuzzySearch_Ranking)
{
	CHECK(FuzzyScore("sav", "Save Scene") > FuzzyScore("sav", "Unsaved changes"));
	CHECK(FuzzyScore("ss", "Save Scene") > FuzzyScore("ss", "Class Settings"));		// two word starts
	CHECK(FuzzyScore("ss", "SaveScene") > FuzzyScore("ss", "Assets"));				// camel case counts as a word start
	CHECK(FuzzyScore("play", "Play / Stop") > FuzzyScore("play", "Replay last"));
	CHECK(FuzzyScore("comp", "Compile") > FuzzyScore("comp", "Curve Component"));
}
