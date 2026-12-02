#pragma once
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// Plugins (like Unreal's): a folder Plugins/<Name>/ at the project root with a <Name>.kplugin, code (Source/Runtime, Source/Editor)
// and assets (Content). KEngine/CMake/Plugins.cmake compiles the plugins that are on into EditorModule.dll and KrampusGame (no
// DLL of their own: the hot reload of the editor reloads them too) and writes, for each one, a file that registers it here.
//
// The code of a plugin can have a module, told when the engine starts and stops:
//
//   class MyPluginModule : public Krampus::PluginModule
//   {
//   public:
//       void OnStartup(Krampus::Engine& _engine) override { ... }
//       void OnShutdown(Krampus::Engine& _engine) override { ... }
//   };
//   KPLUGIN_MODULE(MyPluginModule)        // in a .cpp of Plugins/<Name>/Source/Runtime
//
// Actors, components and widgets of a plugin are ordinary script classes (KACTOR, KCOMPONENT...): nothing else to do.
// Assets: Plugins/<Name>/Content/<Folder>/X is named "Content/<Folder>/_plugin_<Name>/X" (AssetPack::DiskPath), in pickers
// "_plugin_<Name>/X". The editor part (Source/Editor) registers with KEDITOR_PLUGIN (KEngine/Editor/Source/Tools/EditorPlugin.h).

namespace Krampus
{
	class Engine;

	/// <summary>The code of a plugin that runs when the engine starts (after the window and the settings) and stops.</summary>
	class PluginModule
	{
	public:
		virtual ~PluginModule() = default;
		virtual void OnStartup(Engine& _engine) { }
		virtual void OnShutdown(Engine& _engine) { }
	};

	/// <summary>A plugin compiled in this program.</summary>
	struct PluginInfo
	{
		std::string					name;
		std::string					version;
		std::filesystem::path		directory;	// Plugins/<name> (from the project root)
	};

	/// <summary>Where the files of one kind live: a folder on the disk and the prefix that names them ("_internal/", "_plugin_X/").</summary>
	struct ContentRoot
	{
		std::filesystem::path		folder;
		std::string					prefix;
	};

	class PluginManager
	{
	public:
		/// <returns>The plugins compiled in this program, sorted by name.</returns>
		static const std::vector<PluginInfo>& GetPlugins();
		static const PluginInfo* Find(const std::string& _name);
		static bool IsLoaded(const std::string& _name);

		/// <summary>Makes the modules of the plugins and calls their OnStartup (Engine constructor).</summary>
		static void Startup(Engine& _engine);
		/// <summary>Calls OnShutdown of the modules, in the reverse order, and destroys them (Engine::Stop, or the Engine destructor).</summary>
		static void Shutdown(Engine& _engine);

		/// <summary>
		/// The folders of a kind of asset besides Content/<_folder>: the engine's (KEngine/Content/<_folder>, "_internal/") then those of
		/// the plugins (Plugins/<Name>/Content/<_folder>, "_plugin_<Name>/"). What the pickers and the shader list go through.
		/// </summary>
		static std::vector<ContentRoot> ExtraContentRoots(const std::string& _folder);

		/// <returns>"_plugin_<_name>/": how the assets of a plugin are named in a Content folder.</returns>
		static std::string ContentPrefix(const std::string& _name);

		// Registration (generated code and KPLUGIN_MODULE). Static initialization: no logging here.
		static void Register(const char* _name, const char* _version);
		static void RegisterModule(const char* _plugin, std::function<std::unique_ptr<PluginModule>()> _make);
	};

	/// <summary>Made by the file KEngine/CMake/Plugins.cmake generates for each plugin.</summary>
	struct PluginRegistrar
	{
		PluginRegistrar(const char* _name, const char* _version) { PluginManager::Register(_name, _version); }
	};

	template <class T>
	struct PluginModuleRegistrar
	{
		explicit PluginModuleRegistrar(const char* _plugin)
		{
			PluginManager::RegisterModule(_plugin, []() -> std::unique_ptr<PluginModule> { return std::make_unique<T>(); });
		}
	};
}

// KRAMPUS_PLUGIN_NAME is defined by KEngine/CMake/Plugins.cmake for the code of a plugin.
#define KPLUGIN_MODULE(Class) \
	static const ::Krampus::PluginModuleRegistrar<Class> krampusPluginModule_##Class { KRAMPUS_PLUGIN_NAME };
