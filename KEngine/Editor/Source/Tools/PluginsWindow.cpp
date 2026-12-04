#include "EditorPlugin.h"
#include "EditorBuild.h"
#include "PluginFiles.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "Plugins/PluginManager.h"
#include <imgui.h>

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

using namespace Krampus;

// Tools > Plugins: the plugins of Plugins/ (KEngine/CMake/Plugins.cmake), on or off for the next Compile, and "New Plugin".
// A plugin is compiled in the editor module: turning one on or off takes a Compile (CMake runs first, then the hot reload).

namespace
{
	struct PluginsWindowState
	{
		bool								open			= false;
		std::vector<PluginDescriptor>		plugins;
		std::vector<bool>					enabled;		// for the next build, same order as plugins
		float								refreshTimer	= 0.f;
		bool								newPopup		= false;
		char								newName[64]		= "";
		char								newDescription[256] = "";
		bool								newWithEditor	= true;
		std::string							message;		// result of the last action, under the list
	} state;

	void Refresh()
	{
		state.plugins = PluginFiles::FindAll();
		state.enabled.clear();
		for (const PluginDescriptor& _plugin : state.plugins) state.enabled.push_back(PluginFiles::IsEnabled(_plugin));
		state.refreshTimer = 0.f;
	}

	void OpenFolder(const std::filesystem::path& _folder)
	{
		std::error_code _error;
		std::filesystem::create_directories(_folder, _error);
		const std::wstring _path = std::filesystem::absolute(_folder, _error).wstring();
		ShellExecuteW(nullptr, L"open", _path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
	}

	void DrawNewPluginPopup()
	{
		if (state.newPopup)
		{
			ImGui::OpenPopup("New Plugin");
			state.newPopup = false;
		}
		ImGui::SetNextWindowSize(ImVec2(440.f, 0.f), ImGuiCond_Appearing);
		if (!ImGui::BeginPopupModal("New Plugin", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

		if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
		ImGui::InputText("Name", state.newName, sizeof(state.newName));
		EditorUI::Tooltip("Folder Plugins/<Name>, and the start of its class names: letters, digits and _ only.");
		ImGui::InputText("Description", state.newDescription, sizeof(state.newDescription));
		EditorUI::Tooltip("One line shown in Tools > Plugins (the description of the .kplugin file).");
		ImGui::Checkbox("Editor code", &state.newWithEditor);
		EditorUI::Tooltip("Also make Source/Editor: code compiled in the editor only (a menu item in Tools and a window).");

		const std::string _problem = PluginFiles::CheckNewName(state.newName);
		if (!_problem.empty()) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "%s", _problem.c_str());

		ImGui::BeginDisabled(!_problem.empty());
		if (ImGui::Button("Create"))
		{
			const std::string _error = PluginFiles::Create(state.newName, state.newDescription, state.newWithEditor);
			if (_error.empty())
			{
				state.message = "Plugin " + std::string(state.newName) + " made in Plugins/" + state.newName + ". Press Compile to load it.";
				LOG_MSG("Plugins: " + state.message);
				state.newName[0] = '\0';
				state.newDescription[0] = '\0';
				ImGui::CloseCurrentPopup();
			}
			else
			{
				state.message = _error;
				LOG_ERROR("Plugins: " + _error);
			}
			Refresh();
		}
		ImGui::EndDisabled();
		EditorUI::Tooltip("Writes the .kplugin, a runtime module, the editor code if asked, and turns the plugin on in the .kproject.");
		ImGui::SameLine();
		if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
}

void Krampus::OpenPluginsWindow()
{
	state.open = true;
	Refresh();
}

void Krampus::DrawPluginsWindow(EditorContext& _context)
{
	if (!state.open) return;

	// The files can change outside the editor (a plugin copied in Plugins/, the .kproject edited by hand).
	state.refreshTimer += ImGui::GetIO().DeltaTime;
	if (state.refreshTimer > 2.f) Refresh();

	ImGui::SetNextWindowSize(ImVec2(720.f, 420.f), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Plugins", &state.open))
	{
		ImGui::End();
		return;
	}

	if (ImGui::Button("New Plugin...")) state.newPopup = true;
	EditorUI::Tooltip("Makes a plugin in Plugins/<Name> with a runtime module (and editor code if asked), ready to Compile.");
	ImGui::SameLine();
	if (ImGui::Button("Open Plugins Folder")) OpenFolder(PluginFiles::PLUGINS_DIRECTORY);
	EditorUI::Tooltip("Opens Plugins/ in the Explorer: a plugin copied there shows up here.");
	ImGui::SameLine();
	if (ImGui::Button("Refresh")) Refresh();
	EditorUI::Tooltip("Reads Plugins/ and the .kproject again (done by itself every 2 seconds).");

	const std::filesystem::path _project = PluginFiles::ProjectFile();
	if (_project.empty())
		ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "No .kproject at the root: plugins follow their enabledByDefault and cannot be turned on or off here.");

	ImGui::Separator();
	bool _pending = false;
	if (state.plugins.empty())
	{
		ImGui::TextDisabled("No plugin in Plugins/. New Plugin... makes one; a plugin is a folder Plugins/<Name> with a <Name>.kplugin file.");
	}
	else if (ImGui::BeginTable("##plugins", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY,
		ImVec2(0.f, -ImGui::GetFrameHeightWithSpacing() * 2.f)))
	{
		ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("Plugin", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn("Version", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableHeadersRow();

		for (size_t _i = 0; _i < state.plugins.size(); ++_i)
		{
			const PluginDescriptor& _plugin = state.plugins[_i];
			const bool _loaded = PluginManager::IsLoaded(_plugin.name);
			const bool _on = state.enabled[_i];
			if (_on != _loaded) _pending = true;

			ImGui::PushID(_plugin.name.c_str());
			ImGui::TableNextRow();

			ImGui::TableNextColumn();
			bool _checked = _on;
			ImGui::BeginDisabled(_project.empty());
			if (ImGui::Checkbox("##on", &_checked))
			{
				if (PluginFiles::SetEnabled(_plugin, _checked))
				{
					state.enabled[_i] = _checked;
					LOG(VerbosityType::Log, "Plugins: " + _plugin.name + (_checked ? " on" : " off") + " for the next Compile (" + _project.generic_string() + ")");
				}
				else
					LOG_ERROR("Plugins: cannot write " + _project.generic_string());
			}
			ImGui::EndDisabled();
			EditorUI::Tooltip("On: compiled in the editor and in the game at the next Compile (saved in the .kproject). Turning off a plugin "
				"whose classes a scene uses leaves those actors or components out of the scene when it loads.");

			ImGui::TableNextColumn();
			ImGui::TextUnformatted(_plugin.friendlyName.c_str());
			if (_plugin.friendlyName != _plugin.name)
			{
				ImGui::SameLine();
				ImGui::TextDisabled("(%s)", _plugin.name.c_str());
			}
			if (!_plugin.author.empty())
			{
				ImGui::SameLine();
				ImGui::TextDisabled("by %s", _plugin.author.c_str());
			}
			if (!_plugin.description.empty()) ImGui::TextWrapped("%s", _plugin.description.c_str());

			ImGui::TableNextColumn();
			ImGui::TextUnformatted(_plugin.version.c_str());

			ImGui::TableNextColumn();
			if (_loaded && _on)			ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleMessage), "Loaded");
			else if (!_loaded && !_on)	ImGui::TextDisabled("Off");
			else						ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), _on ? "On after Compile" : "Off after Compile");

			ImGui::TableNextColumn();
			if (ImGui::SmallButton("Folder")) OpenFolder(_plugin.directory);
			EditorUI::Tooltip("Opens the folder of the plugin in the Explorer (Source/Runtime, Source/Editor, Content).");

			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	if (_pending)
	{
		ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "Plugins changed: Compile to apply (CMake runs first, then the editor reloads).");
		ImGui::SameLine();
		ImGui::BeginDisabled(IsCompiling());
		if (ImGui::Button("Compile")) StartCompile();
		ImGui::EndDisabled();
		EditorUI::Tooltip("Builds the editor module with the plugins that are on, then hot reloads it (same as the Compile button).");
	}
	if (!state.message.empty()) ImGui::TextWrapped("%s", state.message.c_str());

	DrawNewPluginPopup();
	ImGui::End();
}
