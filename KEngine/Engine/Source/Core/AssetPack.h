#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <istream>
#include <string>
#include <vector>

// The assets of a game (Content/) stored in ONE file, <Game>/Content/<Game>.pak in a package (like the Paks of an Unreal game).
//
//   pack (count, index, data) | footer
//
// The packaging tool (KEngine/Ship/Tools/PackTool.cpp) writes it, the game mounts it at start (KEngine/Ship/Source/Main.cpp), and every loader of the
// engine asks AssetPack for the bytes of a file before looking on the disk. Without a mounted pack (the editor, a Debug or
// Release build) nothing changes: the files are read from the disk as always.
//
// This file uses nothing but the standard library, so that the packaging tool can use it too.

namespace Krampus
{

	class AssetPack
	{
	public:
		/// <summary>
		/// Looks for a pack at the end of a file (normally the exe itself) and loads it in memory.
		/// </summary>
		/// <returns>False if the file has no pack.</returns>
		static bool Mount(const std::filesystem::path& _exe);

		static bool IsMounted();

		/// <summary>
		/// The bytes of a packed file ("Content/Textures/Player.png", any slashes, any case). The pointer stays valid until the end of the
		/// program: SFML fonts and music that read from memory can keep it.
		/// </summary>
		/// <returns>False if the file is not in the pack (or there is no pack).</returns>
		static bool Find(const std::string& _path, const std::uint8_t*& _data, std::size_t& _size);

		/// <returns>True if the file is in the pack, or on the disk.</returns>
		static bool Exists(const std::filesystem::path& _path);

		/// <summary>
		/// The whole file, from the pack or else from the disk.
		/// </summary>
		static bool ReadAll(const std::filesystem::path& _path, std::vector<std::uint8_t>& _out);

		/// <summary>
		/// A stream on the file (binary), from the pack or else from the disk. nullptr if it does not exist.
		/// </summary>
		static std::unique_ptr<std::istream> OpenStream(const std::filesystem::path& _path);

		/// <summary>
		/// Writes a pak file: every file of _projectRoot/Content, except what a game does not need
		/// (Editor, Logs, Scripts, Screenshots, Saves, TODO.txt, *.pdb), the assets of the engine (KEngine/Content, packed as Content/<Folder>/_internal/...) and the .cfg files at the top
		/// of _projectRoot/Settings (not its Editor folder). Used by the packaging tool.
		/// </summary>
		/// <param name="_report">What was packed, or why it failed.</param>
		/// <param name="_plugins">Plugins compiled in the game: Plugins/<Name>/Content/<Folder>/X is packed as Content/<Folder>/_plugin_<Name>/X.</param>
		static bool BuildPak(const std::filesystem::path& _projectRoot, const std::filesystem::path& _outPak, std::string& _report,
			const std::vector<std::string>& _plugins = { });

		/// <summary>"Content\Scenes/Main.KA7" becomes "content/scenes/main.ka7".</summary>
		static std::string Normalize(const std::filesystem::path& _path);

		/// <summary>Folder of the engine's own assets, from the project root.</summary>
		static constexpr const char* ENGINE_CONTENT = "KEngine/Content";

		/// <summary>
		/// The file on the disk for a Content path. "Content/<Folder>/_internal/<File>" names an asset of the engine (Default.png,
		/// DefaultFont, the built-in shaders...): it lives in KEngine/Content/<Folder>/<File>, so Content/ holds only the game.
		/// "Content/<Folder>/_plugin_<Plugin>/<File>" names an asset of a plugin: Plugins/<Plugin>/Content/<Folder>/<File>.
		/// A pak stores both under their Content name. Any other path comes back as it is.
		/// </summary>
		static std::filesystem::path DiskPath(const std::filesystem::path& _path);

		/// <summary>Folder of the plugins, from the project root (Plugins/<Name>/Content holds the assets of a plugin).</summary>
		static constexpr const char* PLUGINS_FOLDER = "Plugins";

		/// <summary>The folder name that marks the assets of a plugin in a Content path: Content/Textures/_plugin_<Name>/X.</summary>
		static constexpr const char* PLUGIN_PREFIX = "_plugin_";
	};
}
