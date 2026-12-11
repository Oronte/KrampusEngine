#pragma once
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Krampus
{

	/// <summary>
	/// Where an asset lives. An asset may be anywhere in Content/: its name is its path from Content ("Characters/Hero.png",
	/// "Enemies/Bat" for a .kshape). The old layout, one folder per kind (Content/Textures, Content/Shapes...), still works:
	/// a name is looked for in that folder first, so "Hero.png" still finds Content/Textures/Hero.png. The assets of the engine
	/// ("_internal/...") and of the plugins ("_plugin_<Name>/...") are always in the folder of their kind.
	/// </summary>
	namespace ContentPath
	{
		/// <summary>
		/// The file of an asset: Content/_folder/_file when it exists (old layout), else Content/_file when it exists. A file that
		/// does not exist yet goes in Content/_folder while that folder exists, else in Content/_file.
		/// </summary>
		/// <param name="_folder">The folder of the kind in the old layout: "Textures", "Shapes", "Curves"...</param>
		/// <param name="_file">The name of the asset, with its extension.</param>
		std::filesystem::path Resolve(const std::string& _folder, const std::string& _file);

		/// <summary>The name of a file of Content (with its extension): relative to Content/_folder when it is inside, else to Content.</summary>
		std::string NameOf(const std::filesystem::path& _file, const std::string& _folder);

		/// <summary>
		/// The names (NameOf, with their extension) of every file of Content that has one of _extensions (lower case, with the dot),
		/// then those of the engine ("_internal/...") and of the plugins ("_plugin_<Name>/...") in their _folder. Sorted.
		/// shortcut: walks the disk (the editor); a packaged game names its assets instead of listing them.
		/// </summary>
		std::vector<std::string> List(const std::string& _folder, const std::vector<std::string>& _extensions);

		/// <summary>
		/// Replaces each old name by the new one in the text of an asset file: a whole name only ("Bat" in "shape = Bat", not in
		/// "BigBat" or "Bat2"). Used when a file of Content moves.
		/// </summary>
		/// <returns>True when something was replaced.</returns>
		bool ReplaceNames(std::string& _text, const std::vector<std::pair<std::string, std::string>>& _renames);

		/// <returns>True when _text has _name as a whole name (the same rule as ReplaceNames): what names an asset.</returns>
		bool HasName(std::string_view _text, std::string_view _name);

		/// <summary>A kind of asset file: its extension, its folder in the old layout, whether its name keeps the extension, what it is.</summary>
		struct Kind
		{
			const char*	extension;
			const char*	folder;
			bool		keepsExtension;
			const char*	label;
		};

		/// <returns>The kind of a file from its extension (any case), or nullptr (a script, an unknown file).</returns>
		const Kind* KindOf(const std::filesystem::path& _file);

		/// <returns>The extensions of the kinds of a folder of the old layout ("Textures": ".png", ".jpg"...): the one list of them.</returns>
		std::vector<std::string> ExtensionsOf(const std::string& _folder);

		/// <returns>The name an asset is used by: NameOf, without the extension for the kinds that do not keep it.</returns>
		std::string AssetNameOf(const std::filesystem::path& _file);

		/// <summary>Content, as the engine names it (CONTENT_PATH without its last slash).</summary>
		std::filesystem::path Root();
	}

}
