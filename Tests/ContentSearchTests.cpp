#include "TestFramework.h"
#include "ContentSearch.h"

using namespace Krampus;

namespace
{
	AssetRecord File(const std::string& _path)
	{
		AssetRecord _r;
		_r.path = _path;
		_r.name = std::filesystem::path(_path).filename().string();
		_r.lowerName = _r.name;
		std::transform(_r.lowerName.begin(), _r.lowerName.end(), _r.lowerName.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		_r.extension = std::filesystem::path(_r.lowerName).extension().string();
		return _r;
	}

	bool Match(const char* _query, const std::string& _path, const char* _id = "Texture", const char* _label = "Texture")
	{
		ContentQuery _q;
		_q.Parse(_query);
		return _q.Matches(File(_path), _id, _label);
	}
}

TEST(ContentSearch_Fuzzy)
{
	CHECK(FuzzyMatch("hero_walk.png", "hro"));
	CHECK(FuzzyMatch("player.kanim", "plyr"));
	CHECK(!FuzzyMatch("hero.png", "oh"));
	CHECK(Match("hro", "Content/Hero.png"));
	CHECK(Match("HERO walk", "Content/Hero_Walk.png"));
	CHECK(!Match("\"hro\"", "Content/Hero.png"));	// quoted: exact text
	CHECK(Match("\"ro_w\"", "Content/Hero_Walk.png"));
}

TEST(ContentSearch_Fields)
{
	CHECK(Match("type:tex", "Content/Hero.png"));
	CHECK(!Match("type:audio", "Content/Hero.png"));
	CHECK(Match("type:\"input action\"", "Content/Jump.kinputaction", "InputAction", "Input Action"));
	CHECK(Match("ext:png", "Content/Hero.png"));
	CHECK(Match("ext:.jpg,png", "Content/Hero.png"));
	CHECK(!Match("ext:jpg", "Content/Hero.png"));
	CHECK(Match("path:characters", "Content/Characters/Hero.png"));
	CHECK(Match("-type:folder", "Content/Hero.png"));
	CHECK(!Match("-old", "Content/Hero_Old.png"));
	CHECK(Match("-old", "Content/Hero_Loud.png"));	// a negation is not fuzzy
	CHECK(Match("hero,tile", "Content/Tile.png"));
}

TEST(ContentSearch_Errors)
{
	ContentQuery _q;
	_q.Parse("size:big hero");
	CHECK(!_q.Error().empty());
	CHECK(!_q.Matches(File("Content/hero.png"), "Texture", "Texture"));
	_q.Parse("   ");
	CHECK(_q.Empty());
	CHECK(_q.Matches(File("Content/hero.png"), "Texture", "Texture"));
}
