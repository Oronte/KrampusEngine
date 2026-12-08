#include "TestFramework.h"
#include "Core/ContentPath.h"

using namespace Krampus;

// Pure path rules only: the tests must not write in the project's Content.
TEST(ContentPath_NameOf)
{
	const std::filesystem::path _root = ContentPath::Root();
	CHECK(ContentPath::NameOf(_root / "Shapes" / "Enemies" / "Bat.kshape", "Shapes") == "Enemies/Bat.kshape");	// old layout: from its folder
	CHECK(ContentPath::NameOf(_root / "Characters" / "Hero.png", "Textures") == "Characters/Hero.png");			// anywhere: from Content
	CHECK(ContentPath::NameOf(_root / "Hero.png", "Textures") == "Hero.png");
}

TEST(ContentPath_EngineAndPluginAssetsStayInTheirFolder)
{
	const std::filesystem::path _root = ContentPath::Root();
	CHECK(ContentPath::Resolve("Textures", "_internal/Default.png") == _root / "Textures" / "_internal/Default.png");
	CHECK(ContentPath::Resolve("Audio", "_plugin_Juicy/Click.wav") == _root / "Audio" / "_plugin_Juicy/Click.wav");
}

TEST(ContentPath_ReplaceNames)
{
	std::string _text = "shape = Bat\nother = BigBat\nlist = Bat, Bat2, Enemies/Bat\n";
	CHECK(ContentPath::ReplaceNames(_text, { { "Bat", "Enemies/Flying/Bat" } }));
	CHECK(_text == "shape = Enemies/Flying/Bat\nother = BigBat\nlist = Enemies/Flying/Bat, Bat2, Enemies/Bat\n");
	CHECK(!ContentPath::ReplaceNames(_text, { { "Nothing", "X" } }));
}
