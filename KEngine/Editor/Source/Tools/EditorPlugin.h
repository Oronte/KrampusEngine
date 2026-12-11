#pragma once
#include "EditorContext.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

// The editor part of a plugin (Plugins/<Name>/Source/Editor, compiled in EditorModule.dll only, never in the game):
//
//   class MyPluginEditor : public Krampus::EditorPlugin
//   {
//   public:
//       void DrawMenu(Krampus::EditorContext& _context) override { ImGui::MenuItem("My Tool", nullptr, &open); }   // in Tools
//       void DrawWindows(Krampus::EditorContext& _context) override { if (open) { ImGui::Begin("My Tool", &open); ...; ImGui::End(); } }
//       bool open = false;
//   };
//   KEDITOR_PLUGIN(MyPluginEditor)
//
// Tools under a component in the Inspector (preview, live values...): InspectorTools::Register (InspectorTools.h) in OnStartup.
//
// Made when the editor starts (and after each hot reload), destroyed when it stops. See also PluginManager.h (runtime part).

namespace Krampus
{
	/// <summary>A command of the palette (Ctrl+K), shown in the group of its plugin.</summary>
	struct PluginCommand
	{
		std::string					name;
		std::function<void()>		run;
	};

	class EditorPlugin
	{
	public:
		virtual ~EditorPlugin() = default;

		/// <summary>The editor started (ImGui is ready).</summary>
		virtual void OnStartup(EditorContext& _context) { }
		/// <summary>The editor stops (quit or hot reload): save what must be kept.</summary>
		virtual void OnShutdown(EditorContext& _context) { }
		/// <summary>Items of the Tools menu, under the name of the plugin (ImGui::MenuItem...).</summary>
		virtual void DrawMenu(EditorContext& _context) { }
		/// <summary>Every frame, after the panels of the editor: the windows of the plugin.</summary>
		virtual void DrawWindows(EditorContext& _context) { }
		/// <summary>Commands added to the palette (Ctrl+K), rebuilt each frame it is open.</summary>
		virtual void AddCommands(EditorContext& _context, std::vector<PluginCommand>& _commands) { }

		/// <summary>The plugin it belongs to (set when it is made).</summary>
		const std::string& GetPluginName() const { return pluginName; }

	private:
		friend void StartEditorPlugins(EditorContext& _context);
		std::string		pluginName;
	};

	/// <summary>Registration (KEDITOR_PLUGIN). Static initialization: no logging here.</summary>
	void RegisterEditorPlugin(const char* _plugin, std::function<std::unique_ptr<EditorPlugin>()> _make);

	template <class T>
	struct EditorPluginRegistrar
	{
		explicit EditorPluginRegistrar(const char* _plugin)
		{
			RegisterEditorPlugin(_plugin, []() -> std::unique_ptr<EditorPlugin> { return std::make_unique<T>(); });
		}
	};

	// Called by the EditorLayer (EditorPlugin.cpp).
	void StartEditorPlugins(EditorContext& _context);
	void StopEditorPlugins(EditorContext& _context);
	void DrawEditorPluginWindows(EditorContext& _context);
	/// <summary>The plugins' items of the Tools menu (nothing when no plugin has any).</summary>
	void DrawEditorPluginMenus(EditorContext& _context);
	/// <summary>Calls _add(plugin name, command) for every command of the plugins (Command palette).</summary>
	void ForEachEditorPluginCommand(EditorContext& _context, const std::function<void(const std::string&, PluginCommand&)>& _add);

	/// <summary>Tools > Plugins: the plugins of Plugins/, turn them on or off, make a new one (PluginsWindow.cpp).</summary>
	void OpenPluginsWindow();
	void DrawPluginsWindow(EditorContext& _context);
}

// KRAMPUS_PLUGIN_NAME is defined by KEngine/CMake/Plugins.cmake for the code of a plugin.
#define KEDITOR_PLUGIN(Class) \
	static const ::Krampus::EditorPluginRegistrar<Class> krampusEditorPlugin_##Class { KRAMPUS_PLUGIN_NAME };
