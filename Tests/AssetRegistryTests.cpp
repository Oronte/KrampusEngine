#include "TestFramework.h"
#include "AssetRegistry.h"
#include <fstream>

using namespace Krampus;
namespace fs = std::filesystem;

namespace
{
	void WriteText(const fs::path& _file, const std::string& _text)
	{
		fs::create_directories(_file.parent_path());
		std::ofstream(_file, std::ios::binary) << _text;
	}

	AssetRecord Rec(std::string _path, std::uintmax_t _size, std::int64_t _date)
	{
		AssetRecord _r;
		_r.path = std::move(_path);
		_r.name = fs::path(_r.path).filename().string();
		_r.lowerName = _r.name;
		_r.extension = fs::path(_r.path).extension().string();
		_r.size = _size;
		_r.modified = _date;
		return _r;
	}
}

TEST(AssetRegistry_ScanChildrenRefresh)
{
	const fs::path _root = "RegistryContent";
	fs::remove_all(_root);
	WriteText(_root / "Textures/Hero.png", "abc");
	WriteText(_root / "a.kcurve", "x");
	fs::create_directories(_root / "Empty");

	AssetRegistry _registry(_root);
	_registry.ScanAll();
	CHECK(_registry.IsReady());
	CHECK(_registry.Find(_root / "Textures/Hero.png") != nullptr);
	CHECK(_registry.Find(_root / "Textures/Hero.png")->size == 3);

	const auto _children = _registry.ChildrenOf(_root);
	CHECK(_children.size() == 3);
	CHECK(_children[0]->folder);	// folders first
	CHECK(_children[2]->name == "a.kcurve");

	// An outside tool adds a file in a new folder, then deletes a folder.
	WriteText(_root / "New/Deep/b.png", "1234");
	_registry.Refresh(_root / "New/Deep/b.png");
	CHECK(_registry.Find(_root / "New") != nullptr);
	CHECK(_registry.ChildrenOf(_root / "New/Deep").size() == 1);

	const std::uint64_t _version = _registry.Version();
	fs::remove_all(_root / "Textures");
	_registry.Refresh(_root / "Textures");
	CHECK(_registry.Find(_root / "Textures/Hero.png") == nullptr);
	CHECK(_registry.Version() != _version);
	CHECK(_registry.ChildrenOf(_root).size() == 3);	// Empty, New, a.kcurve

	// The snapshot gives back the files.
	CHECK(_registry.SaveSnapshot("registry.snapshot"));
	const auto _snapshot = AssetRegistry::LoadSnapshot("registry.snapshot");
	CHECK(_snapshot.has_value());
	CHECK(_snapshot->size() == 2);
	fs::remove_all(_root);
}

TEST(AssetRegistry_FindMoves)
{
	// Moved (same name and size), renamed (same size and date), and one with two equal candidates.
	const std::vector<AssetRecord> _missing = { Rec("Content/Hero.png", 10, 5), Rec("Content/Old.kcurve", 20, 7), Rec("Content/Tile.png", 30, 9) };
	const std::vector<AssetRecord> _added = { Rec("Content/Chars/Hero.png", 10, 99), Rec("Content/New.kcurve", 20, 7),
		Rec("Content/A/Tile.png", 30, 1), Rec("Content/B/Tile.png", 30, 2) };
	const AssetMoveMatch _match = FindMoves(_missing, _added);
	CHECK(_match.moves.size() == 2);
	CHECK(_match.moves[0].from == "Content/Hero.png" && _match.moves[0].to == "Content/Chars/Hero.png");
	CHECK(_match.moves[1].from == "Content/Old.kcurve" && _match.moves[1].to == "Content/New.kcurve");
	CHECK(_match.ambiguous.size() == 1);
	CHECK(_match.ambiguous[0].second.size() == 2);

	// A file deleted with nothing like it: no move.
	CHECK(FindMoves({ Rec("Content/Gone.png", 4, 4) }, { Rec("Content/Other.kanim", 8, 8) }).moves.empty());
}

TEST(AssetRegistry_FilesUnder)
{
	const fs::path _root = "RegistryUnder";
	fs::remove_all(_root);
	WriteText(_root / "A/x.png", "1");
	WriteText(_root / "A/B/y.png", "2");
	WriteText(_root / "z.png", "3");
	AssetRegistry _registry(_root);
	_registry.ScanAll();
	CHECK(_registry.FilesUnder(_root / "A").size() == 2);
	CHECK(_registry.FilesUnder(_root / "z.png").size() == 1);
	CHECK(_registry.FilesUnder(_root / "missing").empty());
	fs::remove_all(_root);
}
