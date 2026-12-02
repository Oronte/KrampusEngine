#include "PluginManager.h"
#include "Core/AssetPack.h"
#include "Utilities/Debug/Logger.h"

using namespace Krampus;

namespace
{
	struct ModuleEntry
	{
		std::string											plugin;
		std::function<std::unique_ptr<PluginModule>()>		make;
	};

	// Function statics: the registrars run during static initialization, in any order.
	std::vector<PluginInfo>& Plugins()
	{
		static std::vector<PluginInfo> _plugins;
		return _plugins;
	}

	std::vector<ModuleEntry>& ModuleEntries()
	{
		static std::vector<ModuleEntry> _entries;
		return _entries;
	}

	std::vector<std::pair<std::string, std::unique_ptr<PluginModule>>>& Running()
	{
		static std::vector<std::pair<std::string, std::unique_ptr<PluginModule>>> _running;
		return _running;
	}
}

void PluginManager::Register(const char* _name, const char* _version)
{
	std::vector<PluginInfo>& _plugins = Plugins();
	for (const PluginInfo& _plugin : _plugins)
		if (_plugin.name == _name) return;
	_plugins.push_back({ _name, _version, std::filesystem::path(AssetPack::PLUGINS_FOLDER) / _name });
	std::sort(_plugins.begin(), _plugins.end(), [](const PluginInfo& _a, const PluginInfo& _b) { return _a.name < _b.name; });
}

void PluginManager::RegisterModule(const char* _plugin, std::function<std::unique_ptr<PluginModule>()> _make)
{
	ModuleEntries().push_back({ _plugin, std::move(_make) });
}

const std::vector<PluginInfo>& PluginManager::GetPlugins()
{
	return Plugins();
}

const PluginInfo* PluginManager::Find(const std::string& _name)
{
	for (const PluginInfo& _plugin : Plugins())
		if (_plugin.name == _name) return &_plugin;
	return nullptr;
}

bool PluginManager::IsLoaded(const std::string& _name)
{
	return Find(_name) != nullptr;
}

void PluginManager::Startup(Engine& _engine)
{
	if (!Running().empty()) return;

	std::string _names;
	for (const PluginInfo& _plugin : Plugins())
		_names += (_names.empty() ? "" : ", ") + _plugin.name + " " + _plugin.version;
	if (!_names.empty()) LOG_MSG("Plugins: " + _names);

	for (const ModuleEntry& _entry : ModuleEntries())
	{
		std::unique_ptr<PluginModule> _module = _entry.make();
		if (!_module) continue;
		LOG(VerbosityType::Log, "Plugins: starting the module of " + _entry.plugin);
		_module->OnStartup(_engine);
		Running().emplace_back(_entry.plugin, std::move(_module));
	}
}

void PluginManager::Shutdown(Engine& _engine)
{
	auto& _running = Running();
	while (!_running.empty())
	{
		LOG(VerbosityType::Log, "Plugins: stopping the module of " + _running.back().first);
		_running.back().second->OnShutdown(_engine);
		_running.pop_back();
	}
}

std::string PluginManager::ContentPrefix(const std::string& _name)
{
	return std::string(AssetPack::PLUGIN_PREFIX) + _name + "/";
}

std::vector<ContentRoot> PluginManager::ExtraContentRoots(const std::string& _folder)
{
	std::vector<ContentRoot> _roots;
	_roots.push_back({ std::filesystem::path(AssetPack::ENGINE_CONTENT) / _folder, "_internal/" });
	for (const PluginInfo& _plugin : Plugins())
		_roots.push_back({ _plugin.directory / "Content" / _folder, ContentPrefix(_plugin.name) });
	return _roots;
}
