#include "TestFramework.h"
#include "AssetUsage.h"
#include "Core/ContentPath.h"

using namespace Krampus;

TEST(AssetUsage_HasNameWholeOnly)
{
	CHECK(ContentPath::HasName("texture = Hero.png\n", "Hero.png"));
	CHECK(ContentPath::HasName("a, Hero.png", "Hero.png"));
	CHECK(!ContentPath::HasName("SuperHero.png", "Hero.png"));
	CHECK(!ContentPath::HasName("Hero.png2", "Hero.png"));
	CHECK(!ContentPath::HasName("Chars/Hero.png", "Hero.png"));	// another file: its folder is part of its name
	CHECK(!ContentPath::HasName("anything", ""));
}

TEST(AssetUsage_LinkAndUnused)
{
	const std::vector<std::pair<std::string, std::string>> _assets = {
		{ "Hero.png", "Content/Textures/Hero.png" }, { "Unused.png", "Content/Textures/Unused.png" },
		{ "Walk", "Content/Animations/Walk.kanim" }, { "Level1", "Content/Scenes/Level1.ka7" } };
	const std::vector<AssetUsage::Source> _sources = {
		{ "Content/Scenes/Level1.ka7", "Walk\nLevel1\n" },					// itself: not a use
		{ "Content/Animations/Walk.kanim", "texture = Hero.png\n" },
		{ "Settings/EngineSettings.cfg", "startScene = Level1\n" } };
	const AssetUsage::Graph _graph = AssetUsage::Link(_assets, _sources);

	CHECK(_graph.uses.at("Content/Scenes/Level1.ka7") == std::vector<std::string>{ "Content/Animations/Walk.kanim" });
	CHECK(_graph.usedBy.at("Content/Textures/Hero.png") == std::vector<std::string>{ "Content/Animations/Walk.kanim" });
	CHECK(_graph.usedBy.at("Content/Scenes/Level1.ka7") == std::vector<std::string>{ "Settings/EngineSettings.cfg" });
	CHECK(AssetUsage::Unused(_graph) == std::vector<std::string>{ "Content/Textures/Unused.png" });
}

TEST(AssetUsage_Literals)
{
	const std::string _code = "// \"Commented.png\"\nauto t = Load(\"Textures/Hero.png\"); char q = '\"'; Play(\"a\\\"b\");\n";
	CHECK(AssetUsage::Literals(_code) == "Textures/Hero.png\na\"b\n");
}
