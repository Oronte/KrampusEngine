#pragma once
// The project file (<Name>.kproject at the project root), like Unreal's .uproject: double-click it to open the project in the editor.
// Host only (Krampus Engine.exe): it does not link the engine.
#include <filesystem>
#include <string>

namespace ProjectFile
{
	inline constexpr const char*	EXTENSION		= ".kproject";
	inline constexpr const char*	ENGINE_VERSION	= "1.1";

	struct Project
	{
		std::filesystem::path	file;		// empty when the folder has no project file and none could be written
		std::string				name;
	};

	/// <summary>The .kproject given on the command line ("Krampus Engine.exe" "C:/.../Game.kproject"), or an empty path.</summary>
	std::filesystem::path FromCommandLine();

	/// <summary>
	/// The project of the folder _root: its .kproject, or a new one named after [ShipSettings] gameName (else the folder name)
	/// when there is none.
	/// </summary>
	Project FindOrCreate(const std::filesystem::path& _root);

	/// <summary>Reads "name = ..." of a .kproject (the file name without extension when missing).</summary>
	std::string ReadName(const std::filesystem::path& _file);

	/// <summary>
	/// Makes Windows open .kproject files with this exe (current user only, HKCU\Software\Classes): double-click = open in the
	/// editor; right-click = Launch Game, Generate Visual Studio Files. Written only when it changed (another exe registered last).
	/// </summary>
	void RegisterFileType(const std::filesystem::path& _editorExe);

	/// <summary>
	/// Runs a right-click action (--launch-game / --generate "<file>.kproject") instead of the editor.
	/// </summary>
	/// <returns>True when the command line asked for one (the host then quits).</returns>
	bool RunShellAction(const std::filesystem::path& _editorDirectory);
}
