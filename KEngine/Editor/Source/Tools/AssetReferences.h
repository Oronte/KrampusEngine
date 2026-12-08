#pragma once
#include "EditorContext.h"
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

// When a file of Content moves or is renamed, what names it (scenes, text assets, the scene being edited) follows.
namespace Krampus::AssetReferences
{
	using Renames = std::vector<std::pair<std::string, std::string>>;	// old name -> new name

	/// <summary>
	/// The names a file was known by, before and after a move: its name with and without extension, from Content and from the folder
	/// of its kind in the old layout ("Hero.png" and "Hero" for Content/Textures/Hero.png). A folder gives those of every file in it.
	/// Call it BEFORE the move (the old files must still exist), with the path each one will have.
	/// </summary>
	Renames NamesOf(const std::filesystem::path& _from, const std::filesystem::path& _to);

	/// <summary>
	/// Replaces every string that is exactly an old name by the new one: in the scenes (.ka7) and the text assets of Content, and in
	/// the scene being edited (reloaded, its unsaved changes kept). Names of actors and classes are left alone.
	/// </summary>
	/// <returns>How many files were changed.</returns>
	int Update(EditorContext& _context, const Renames& _renames);

	/// <summary>Replaces the old names in one string value (exact match). Exposed for the tests.</summary>
	bool ReplaceValue(std::string& _value, const Renames& _renames);
}
