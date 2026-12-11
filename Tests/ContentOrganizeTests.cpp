#include "TestFramework.h"
#include "ContentOrganize.h"

using namespace Krampus;
using namespace Krampus::ContentInternal;

TEST(ContentOrganize_BatchRename)
{
	BatchRenameRule _rule;
	_rule.find = "old";
	_rule.replace = "new";
	_rule.prefix = "T_";
	_rule.number = true;
	_rule.start = 9;
	const std::vector<std::string> _names = BatchRename({ "old_oldA", "B" }, _rule);
	CHECK(_names.size() == 2);
	CHECK(_names[0] == "T_new_newA_09");
	CHECK(_names[1] == "T_B_10");

	BatchRenameRule _grow;	// a replacement that contains what it replaces does not loop
	_grow.find = "a";
	_grow.replace = "aa";
	CHECK(BatchRename({ "aba" }, _grow)[0] == "aabaa");

	CHECK(NameError("Hero").empty());
	CHECK(!NameError("").empty());
	CHECK(!NameError("a:b").empty());
	CHECK(!NameError("Hero.").empty());
}

TEST(ContentOrganize_Collections)
{
	std::vector<Collection> _collections = { { "Enemies", { "Content/Enemies/Bat.png", "Content/Enemies/Rat.kshape" } }, { "Empty", { } } };
	const std::vector<Collection> _read = DecodeCollections(EncodeCollections(_collections));
	CHECK(_read.size() == 2);
	CHECK(_read[0].name == "Enemies");
	CHECK(_read[0].items.size() == 2);
	CHECK(_read[0].items[1] == "Content/Enemies/Rat.kshape");
	CHECK(_read[1].name == "Empty" && _read[1].items.empty());
	CHECK(DecodeCollections("item = lost\n[Collection]\r\nname = A\r\nitem = x\r\n")[0].items[0] == "x");	// CRLF, item before any section

	std::vector<std::string> _items = { "Content/Enemies/Bat.png", "Content/EnemiesOld/Rat.png", "Content/Other.png" };
	CHECK(FollowMove(_items, "Content/Enemies", "Content/Monsters"));
	CHECK(_items[0] == "Content/Monsters/Bat.png");
	CHECK(_items[1] == "Content/EnemiesOld/Rat.png");	// a folder whose name only starts the same does not follow
	CHECK(FollowMove(_items, "Content/Other.png", "Content/A/Other.png"));
	CHECK(_items[2] == "Content/A/Other.png");
	CHECK(!FollowMove(_items, "Content/Nothing", "Content/X"));
}
