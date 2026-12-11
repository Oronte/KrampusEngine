#pragma once
#include "EditorContext.h"

// Builds: Compile, Package (Ship), and the Visual Studio solution (Compile.cpp, VisualStudio.cpp).
namespace Krampus
{
	// Compile button (Compile.cpp): builds EditorModule in the background, messages go to the Console.
	void StartCompile();

	/// <summary>
	/// Asks where to write the game (a folder picker, Settings > Ship > packageFolder), then builds the engine and the game in Ship
	/// mode and gathers the game to give away (launcher, Binaries, Content) in GetPackageDirectory(). Same background build as Compile.
	/// </summary>
	void StartShip(EditorContext& _context);
	bool IsShipping();	// the build in progress is a package
	/// <returns>Where the package goes: <packageFolder, or Binaries/windows-x64/Ship/Package>/<gameName> (KEngine/CMake/Package.cmake does the same).</returns>
	std::filesystem::path GetPackageDirectory(const EditorContext& _context);
	bool IsCompiling();
	/// <returns>The errors of the last build if it failed (0 when the compiler gave no error line), -1 when it did not fail.</returns>
	int FailedBuildErrors();
	void PumpCompile();	// every frame
	/// <returns>The raw outputs of the last builds (Saved/Logs/Build), newest first: what the Error List reads.</returns>
	std::vector<std::filesystem::path> BuildLogs();

	// Visual Studio (VisualStudio.cpp): the solution is how the game is compiled; the editor then reloads it by itself.

	/// <summary>
	/// Opens the solution in Visual Studio (generated, or updated with the newest scripts, by CMake first) and, if given, a source file of it.
	/// </summary>
	void OpenSolution(const std::filesystem::path& _file = { }, int _line = 0);

	/// <summary>
	/// Adds to the solution the scripts created since it was generated, and with _force drops the deleted ones (does not wait; does nothing if there is no solution yet).
	/// </summary>
	void RefreshSolution(const bool& _force = false);

	/// <summary>
	/// Runs CMake (and waits) if scripts were added or removed since the solution was generated, so that the next build sees them.
	/// </summary>
	void PrepareSolutionForBuild();
}
