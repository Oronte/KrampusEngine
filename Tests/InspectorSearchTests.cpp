#include "TestFramework.h"
#include "InspectorSearch.h"

using namespace Krampus;

namespace
{
	int Find(const char* _search, const char* _name, const char* _cpp, const char* _tags = "", const char* _tooltip = "", const char* _context = "Physics Component PhysicsComponent")
	{
		return InspectorSearch::Score(InspectorSearch::Words(_search), _name, _cpp, _tags, _tooltip, _context);
	}
}

TEST(InspectorSearch_Words)
{
	const std::vector<std::string> _words = InspectorSearch::Words("  Physics   GRAVITY ");
	CHECK(_words.size() == 2 && _words[0] == "physics" && _words[1] == "gravity");
	CHECK(InspectorSearch::Words("").empty());
}

TEST(InspectorSearch_FindsProperties)
{
	CHECK(Find("gravity", "Gravity Scale", "gravityScale") > 0);					// exact word
	CHECK(Find("grav", "Gravity Scale", "gravityScale") > 0);						// partial
	CHECK(Find("GRAVITY", "Gravity Scale", "gravityScale") > 0);					// case
	CHECK(Find("grvty", "Gravity Scale", "gravityScale") > 0);						// a letter forgotten
	CHECK(Find("physics gravity", "Gravity Scale", "gravityScale") > 0);			// component + property
	CHECK(Find("damping", "Linear Damping", "linearDamping", "Movement") > 0);
	CHECK(Find("movement", "Linear Damping", "linearDamping", "Movement") > 0);	// by category
	CHECK(Find("rigidbody", "Mass", "mass", "Mass", "", "Physics Component PhysicsComponent rigidbody") > 0);
	CHECK(Find("bounce", "Restitution", "restitution", "Material", "How much it bounces back") > 0);	// a word of the help
	CHECK(Find("", "Mass", "mass") == 0);											// no search: everything
}

TEST(InspectorSearch_RejectsWhatDoesNotMatch)
{
	CHECK(Find("volume", "Gravity Scale", "gravityScale") < 0);
	CHECK(Find("sprite gravity", "Gravity Scale", "gravityScale") < 0);			// every word must be found
	CHECK(Find("gy", "Angular Velocity", "angularVelocity") < 0);					// scattered letters are not a match
	CHECK(Find("zz", "Mass", "mass", "Mass", "zz") < 0);								// too short to search the help
	CHECK(Find("gravity", "Gravity Scale", "gravityScale") > Find("gravity", "Mass", "mass", "", "Pulled by gravity"));	// the name counts more
}
