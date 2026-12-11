#pragma once
#include <string>
#include <vector>

// What organizes the Content without touching the files: the names a batch rename gives, and the collections (lists of assets that
// live in no folder). No ImGui here: EngineTests checks it.
namespace Krampus::ContentInternal
{
	struct BatchRenameRule
	{
		std::string	find;			// replaced everywhere in the name (empty: nothing replaced)
		std::string	replace;
		std::string	prefix;
		std::string	suffix;
		bool		number	= false;	// "_01", "_02"... after the name, in the order of the selection
		int			start	= 1;
		int			digits	= 2;
	};

	/// <returns>The new names (without extension) of _names, in the same order.</returns>
	[[nodiscard]] std::vector<std::string> BatchRename(const std::vector<std::string>& _names, const BatchRenameRule& _rule);

	/// <returns>Why a file or folder cannot have this name (empty, a character Windows refuses, a dot at the end), or "".</returns>
	[[nodiscard]] std::string NameError(const std::string& _name);

	struct Collection
	{
		std::string					name;
		std::vector<std::string>	items;	// paths from the project folder ("Content/Enemies/Bat.png"), in the order they were added
	};

	// The text of Settings/ContentBrowser/Collections.cfg: "[Collection]", "name = X", then one "item = path" per asset.
	[[nodiscard]] std::string EncodeCollections(const std::vector<Collection>& _collections);
	[[nodiscard]] std::vector<Collection> DecodeCollections(const std::string& _text);

	/// <summary>A file or a folder moved from _from to _to: the items that were it, or inside it, follow.</summary>
	/// <returns>True when an item changed.</returns>
	bool FollowMove(std::vector<std::string>& _items, const std::string& _from, const std::string& _to);
}
