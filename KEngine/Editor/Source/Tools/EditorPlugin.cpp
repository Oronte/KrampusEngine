#include "EditorPlugin.h"
#include <imgui.h>

using namespace Krampus;

namespace
{
	struct EditorPluginEntry
	{
		std::string												plugin;
		std::function<std::unique_ptr<EditorPlugin>()>			make;
	};

	// Function statics: the registrars run during static initialization, in any order.
	std::vector<EditorPluginEntry>& Entries()
	{
		static std::vector<EditorPluginEntry> _entries;
		return _entries;
	}

	struct EditorPluginsState
	{
		std::vector<std::unique_ptr<EditorPlugin>>		running;
	} state;
}

void Krampus::RegisterEditorPlugin(const char* _plugin, std::function<std::unique_ptr<EditorPlugin>()> _make)
{
	Entries().push_back({ _plugin, std::move(_make) });
}

void Krampus::StartEditorPlugins(EditorContext& _context)
{
	if (!state.running.empty()) return;
	for (const EditorPluginEntry& _entry : Entries())
	{
		std::unique_ptr<EditorPlugin> _plugin = _entry.make();
		if (!_plugin) continue;
		_plugin->pluginName = _entry.plugin;
		LOG(VerbosityType::Log, "Plugins: starting the editor part of " + _entry.plugin);
		_plugin->OnStartup(_context);
		state.running.push_back(std::move(_plugin));
	}
}

void Krampus::StopEditorPlugins(EditorContext& _context)
{
	// Destroyed before the module unloads (hot reload): nothing of a plugin may outlive it.
	while (!state.running.empty())
	{
		state.running.back()->OnShutdown(_context);
		state.running.pop_back();
	}
}

void Krampus::DrawEditorPluginWindows(EditorContext& _context)
{
	for (const std::unique_ptr<EditorPlugin>& _plugin : state.running)
	{
		ImGui::PushID(_plugin.get());
		_plugin->DrawWindows(_context);
		ImGui::PopID();
	}
}

void Krampus::DrawEditorPluginMenus(EditorContext& _context)
{
	if (!state.running.empty()) ImGui::Separator();
	for (const std::unique_ptr<EditorPlugin>& _plugin : state.running)
	{
		ImGui::PushID(_plugin.get());
		_plugin->DrawMenu(_context);
		ImGui::PopID();
	}
}

void Krampus::ForEachEditorPluginCommand(EditorContext& _context, const std::function<void(const std::string&, PluginCommand&)>& _add)
{
	for (const std::unique_ptr<EditorPlugin>& _plugin : state.running)
	{
		std::vector<PluginCommand> _commands;
		_plugin->AddCommands(_context, _commands);
		for (PluginCommand& _command : _commands) _add(_plugin->GetPluginName(), _command);
	}
}
