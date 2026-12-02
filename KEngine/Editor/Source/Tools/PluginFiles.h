#pragma once
#include <filesystem>
#include <string>
#include <vector>

// The files of the plugins on the disk, for the editor (Tools > Plugins): Plugins/<Name>/<Name>.kplugin and the lines
// "enabledPlugins = A;B" / "disabledPlugins = C" of the project's .kproject. KEngine/CMake/Plugins.cmake reads the same files with
// the same rule (named in enabledPlugins: on; in disabledPlugins: off; else the plugin's enabledByDefault).
// What is compiled in the running editor is PluginManager::GetPlugins() (KEngine/Engine/Source/Plugins/PluginManager.h).

namespace Krampus
{
	struct PluginDescriptor
	{
		std::string					name;				// = the folder name and the file name
		std::string					friendlyName;
		std::string					version				= "1.0";
		std::string					author;
		std::string					description;
		bool						enabledByDefault	= false;
		std::filesystem::path		directory;			// Plugins/<name>
	};

	namespace PluginFiles
	{
		inline const std::filesystem::path	PLUGINS_DIRECTORY	= "Plugins";
		/// <summary>The list of the plugins CMake compiled (written by KEngine/CMake/Plugins.cmake at each configure).</summary>
		inline const std::filesystem::path	BUILT_LIST			= "Intermediate/Plugins/EnabledPlugins.txt";

		/// <returns>Every Plugins/<Name>/<Name>.kplugin, sorted by name.</returns>
		std::vector<PluginDescriptor> FindAll();

		/// <returns>The .kproject of the project root (the first by name), empty when there is none.</returns>
		std::filesystem::path ProjectFile();

		/// <returns>On or off for the next build (the .kproject, else enabledByDefault).</returns>
		bool IsEnabled(const PluginDescriptor& _plugin);

		/// <summary>Writes the choice in the .kproject (enabledPlugins / disabledPlugins). False when it cannot be written.</summary>
		bool SetEnabled(const PluginDescriptor& _plugin, const bool& _enabled);

		/// <returns>True when the Visual Studio projects do not match the plugins: a plugin turned on or off, or a source file of a
		/// plugin added or removed since CMake ran. The build must run CMake first (PrepareSolutionForBuild).</returns>
		bool SolutionOutOfDate();

		/// <returns>"" when _name can be the name of a new plugin, else why not.</returns>
		std::string CheckNewName(const std::string& _name);

		/// <summary>
		/// Makes Plugins/<_name>: the .kplugin, a runtime module (Source/Runtime), an editor part with a window (Source/Editor) when
		/// _withEditor, and Content/. Turns it on in the .kproject.
		/// </summary>
		/// <returns>"" when done, else what went wrong.</returns>
		std::string Create(const std::string& _name, const std::string& _description, const bool& _withEditor);
	}
}
