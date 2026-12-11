#include "EditorLayer.h"
#include "EditorPanels.h"
#include "EditorSettings.h"
#include "EditorTools.h"
#include "EditorPlugin.h"
#include "GameplayTagWidgets.h"
#include "PluginFiles.h"
#include "SettingsPages.h"
#include "Shortcuts.h"
#include "EditorTheme.h"
#include "EditorWidgets.h"
#include "../ProjectFile.h"
#include "Plugins/PluginManager.h"
#include <imgui.h>
#include <fstream>
#include "Reflection/Reflection.h"

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

using namespace Krampus;

namespace
{
	// What a page shows: the properties of a settings section (with Reset / Save / Reload under them), and / or its own widgets.
	struct PageContent
	{
		SettingsSection*		section		= nullptr;
		const char*				description	= "";		// pages without a section
		std::function<void()>	extra;
		bool					ownButtons	= false;	// the page saves by itself (Colors)
	};

	struct SettingsWindowState
	{
		char	projectSearch[64]	= "";
		char	editorSearch[64]	= "";
	} state;

	std::string Lower(std::string _text)
	{
		std::transform(_text.begin(), _text.end(), _text.begin(), [](const unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		return _text;
	}

	bool Matches(const std::string& _text, const std::string& _lowerSearch)
	{
		return Lower(_text).find(_lowerSearch) != std::string::npos;
	}

	/// <summary>
	/// The search of a settings window: every setting of every page whose name, C++ name, category, description or keywords have the
	/// text, grouped by page; a click opens the page. Pages without settings of their own (Shortcuts, Colors) are found by title.
	/// </summary>
	/// <returns>The page to open, or nullptr.</returns>
	const char* DrawSearchResults(const PageContent* _contents, const char* const* _titles, const size_t& _count, const std::string& _search)
	{
		const char* _chosen = nullptr;
		bool _any = false;
		for (size_t _i = 0; _i < _count; ++_i)
		{
			const PageContent& _content = _contents[_i];
			std::vector<const PropertyInfo*> _found;
			if (_content.section)
				if (const ClassInfo* _class = ClassRegistry::Find(_content.section->ClassName()))
					for (const PropertyInfo* _property : _class->GetProperties())
						if (Matches(Reflection::DisplayNameOf(*_property), _search) || Matches(_property->name, _search) || Matches(_property->category, _search)
							|| Matches(_property->tooltip, _search) || Matches(_property->keywords, _search))
							_found.push_back(_property);
			const bool _pageMatch = Matches(_titles[_i], _search) || Matches(_content.section ? _content.section->Description() : _content.description, _search);
			if (_found.empty() && !_pageMatch) continue;

			_any = true;
			ImGui::PushID(static_cast<int>(_i));
			ImGui::SeparatorText(_titles[_i]);
			if (_found.empty())
			{
				if (ImGui::Selectable("Open the page")) _chosen = _titles[_i];
				EditorUI::Tooltip("Shows this page.");
			}
			for (const PropertyInfo* _property : _found)
			{
				const std::string _label = Reflection::DisplayNameOf(*_property) + (_property->category.empty() ? "" : "    (" + _property->category + ")");
				if (ImGui::Selectable(_label.c_str())) _chosen = _titles[_i];
				EditorUI::Tooltip(_property->tooltip.empty() ? "Shows the page of this setting." : _property->tooltip.c_str());
			}
			ImGui::PopID();
		}
		if (!_any) ImGui::TextDisabled("No setting matches");
		return _chosen;
	}

	SettingsSection* FindSection(Engine& _engine, const char* _title)
	{
		for (SettingsSection* _section : _engine.GetSettings().GetSections())
			if (std::string_view(_section->Title()) == _title) return _section;
		assert(false && "SettingsWindow: unknown engine settings section");
		return nullptr;
	}

	// The .kproject, read only: what it says, line by line (the editor writes it, the host reads it at start).
	void DrawProjectFile()
	{
		const std::filesystem::path _file = PluginFiles::ProjectFile();
		ImGui::Text("Engine version: %s", ProjectFile::ENGINE_VERSION);
		ImGui::Text("Project folder: %s", std::filesystem::current_path().generic_string().c_str());
		if (_file.empty())
		{
			EditorUI::Status(NotifyType::Warning, "No .kproject at the project root.");
			return;
		}
		ImGui::Text("Project file: %s", _file.filename().string().c_str());
		ImGui::SeparatorText("Project file");
		if (!ImGui::BeginTable("##kproject", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) return;
		std::ifstream _in(_file);
		for (std::string _line; std::getline(_in, _line);)
		{
			const size_t _equal = _line.find('=');
			if (_line.empty() || _line[0] == '#' || _equal == std::string::npos) continue;
			const auto _trim = [](std::string _text) { _text.erase(0, _text.find_first_not_of(" \t")); _text.erase(_text.find_last_not_of(" \t\r") + 1); return _text; };
			ImGui::TableNextRow();
			ImGui::TableNextColumn(); ImGui::TextUnformatted(_trim(_line.substr(0, _equal)).c_str());
			ImGui::TableNextColumn(); ImGui::TextDisabled("%s", _trim(_line.substr(_equal + 1)).c_str());
		}
		ImGui::EndTable();
		ImGui::TextDisabled("Read only: plugins are turned on or off in the Plugin Manager.");
	}
}

void EditorLayer::SaveSettings()
{
	const bool _engine = context.engine->GetSettings().Save();
	const bool _editor = EngineSettings::SaveSections(EditorSettings::GetPath(), { &editorSettings, &viewportSettings, &outlinerSettings, &inspectorSettings, &consoleSettings }) && EditorTheme::Save();
	if (_engine && _editor)
	{
		settingsDirty = false;
		LOG_MSG("Settings: saved");
	}
	else
	{
		LOG_ERROR("Settings: could not be saved");
	}
}

// The two settings windows, like Unreal's: Project Settings (the game: Settings/EngineSettings.cfg, the .kproject, the open scene) and
// Editor Preferences (this editor: Settings/Editor/). Pages on the left (SettingsPages.h), the page on the right. A change is applied
// at once; Save writes it to the files, and closing a window with unsaved changes saves them.
void EditorLayer::DrawSettingsWindow()
{
	if (!context.projectSettings.open && !context.editorPreferences.open) return;
	Engine& _engine = *context.engine;

	const PageContent PROJECT[] =
	{
		{ nullptr, "The project: its .kproject at the root and the engine it was made with.", []() { DrawProjectFile(); } },
		{ FindSection(_engine, "Window") },
		{ FindSection(_engine, "Physics") },
		{ FindSection(_engine, "Time") },
		{ FindSection(_engine, "Audio") },
		{ FindSection(_engine, "Input"), "", []()
			{
				ImGui::Spacing();
				if (ImGui::Button("Open Input Mapping Editor")) OpenInputMappingEditor();
				EditorUI::Tooltip("The input actions and mapping contexts of the game (Content/Input).");
			} },
		{ FindSection(_engine, "Network") },
		{ nullptr, "The hierarchical tags of the game (Settings/GameplayTags.cfg, packed with the game).", []()
			{
				if (ImGui::Button("Open Gameplay Tags")) OpenGameplayTagsWindow();
				EditorUI::Tooltip("Add, rename and organize the tags.");
			} },
		{ FindSection(_engine, "Logger"), "", [this]()
			{
				ImGui::Spacing();
				ImGui::SeparatorText("Log file");
				if (ImGui::Button("Open Saved/Logs/log.txt"))
					ShellExecuteW(nullptr, L"open", std::filesystem::absolute("Saved/Logs/log.txt").c_str(), nullptr, nullptr, SW_SHOWNORMAL);
				EditorUI::Tooltip("The log of this editor session, in the program that opens .txt files.");
				ImGui::SameLine();
				if (ImGui::Button("Clear Console")) ClearConsole();
				EditorUI::Tooltip("Empties the Console panel (the log file is kept).");
			} },
		{ FindSection(_engine, "Ship"), "", [this]()
			{
				ImGui::Spacing();
				std::error_code _relativeError;
				std::filesystem::path _sceneName = context.scenePath.empty() ? std::filesystem::path() : std::filesystem::relative(context.scenePath, SCENES_DIRECTORY, _relativeError);
				if (_relativeError || _sceneName.empty() || *_sceneName.begin() == "..") _sceneName = context.scenePath.stem();
				_sceneName.replace_extension();
				const std::string _openScene = _sceneName.generic_string();
				ImGui::BeginDisabled(_openScene.empty());
				if (ImGui::Button(("Use the open scene (" + (_openScene.empty() ? std::string("save it first") : _openScene) + ") as start scene").c_str()))
				{
					context.engine->GetSettings().ship.startScene = _openScene;
					settingsDirty = true;
					LOG_MSG("Settings: start scene is now " + _openScene);
				}
				ImGui::EndDisabled();
				EditorUI::Tooltip("The packaged game starts on this scene.");
			} },
		{ nullptr, "Settings of the open scene. They are saved in the scene file (File > Save Scene), not with the other settings.", [this]()
			{
				Level* _level = context.GetLevel();
				if (!_level) { ImGui::TextDisabled("No scene open"); return; }
				ImGui::Text("Scene: %s", context.scenePath.empty() ? "not saved yet" : context.scenePath.stem().string().c_str());
				const Color _color = _level->GetBackgroundColor();
				float _components[4] = { _color.r / 255.f, _color.g / 255.f, _color.b / 255.f, _color.a / 255.f };
				if (ImGui::ColorEdit4("backgroundColor", _components))
				{
					context.history.Record(context, "Edit backgroundColor", "level.backgroundColor");
					const Color _new(
						static_cast<std::uint8_t>(_components[0] * 255.f + 0.5f), static_cast<std::uint8_t>(_components[1] * 255.f + 0.5f),
						static_cast<std::uint8_t>(_components[2] * 255.f + 0.5f), static_cast<std::uint8_t>(_components[3] * 255.f + 0.5f));
					_level->SetBackgroundColor(_new);
					LOG(VerbosityType::Verbose, "Level: backgroundColor = rgba(" + std::to_string(_new.r) + ", " + std::to_string(_new.g) + ", " + std::to_string(_new.b) + ", " + std::to_string(_new.a) + ")");
				}
				EditorUI::Tooltip("Color behind everything of this scene (where nothing is drawn).");
				ImGui::SameLine();
				if (ImGui::Button("Reset"))
				{
					context.history.Record(context, "Reset backgroundColor");
					_level->SetBackgroundColor(Color::Black());
				}
				EditorUI::Tooltip("Back to black.");
			} },
		{ nullptr, "The plugins of Plugins/: compiled in the editor and the game when turned on (a rebuild is needed).", []()
			{
				if (ImGui::Button("Open Plugin Manager")) OpenPluginsWindow();
				EditorUI::Tooltip("Turn plugins on or off, make a new one.");
				ImGui::SeparatorText("Compiled in");
				for (const PluginInfo& _plugin : PluginManager::GetPlugins()) ImGui::Text("%s  %s", _plugin.name.c_str(), _plugin.version.c_str());
				if (PluginManager::GetPlugins().empty()) ImGui::TextDisabled("No plugin");
			} },
	};
	const PageContent EDITOR[] =
	{
		{ &editorSettings },
		{ &viewportSettings },
		{ &outlinerSettings },
		{ &inspectorSettings },
		{ &consoleSettings },
		{ nullptr, "", []() { Shortcuts::DrawSettingsPage(); } },
		{ nullptr, "", [this]()
			{
				ImGui::BeginDisabled(!settingsDirty);
				if (ImGui::Button("Save")) SaveSettings();
				ImGui::EndDisabled();
				EditorUI::Tooltip("Writes the colors to Settings/Editor/Theme.cfg.");
				ImGui::SameLine();
				if (ImGui::Button("Reload from file")) EditorTheme::Load();
				EditorUI::Tooltip("Takes back the colors saved in Settings/Editor/Theme.cfg.");
				ImGui::SameLine();
				if (settingsDirty) EditorUI::Status(NotifyType::Warning, "unsaved changes");
				else ImGui::TextDisabled("saved");
				if (EditorTheme::DrawSettingsPage()) settingsDirty = true;
			}, true },
	};
	static_assert(std::size(PROJECT) == std::size(SettingsPages::PROJECT) && std::size(EDITOR) == std::size(SettingsPages::EDITOR),
		"SettingsWindow: one content per page of SettingsPages.h");

	const auto _window = [&](const char* _name, EditorContext::SettingsView& _view, const PageContent* _contents, const char* const* _titles, const size_t& _count,
		char* _search, const size_t& _searchSize)
	{
		if (!_view.open) return;
		size_t _page = 0;
		for (size_t _i = 0; _i < _count; ++_i)
			if (_view.page == _titles[_i]) _page = _i;
		_view.page = _titles[_page];

		ImGui::SetNextWindowSize(ImVec2(820.f, 520.f), ImGuiCond_FirstUseEver);
		bool _open = true;
		if (ImGui::Begin(_name, &_open))
		{
			ImGui::SetNextItemWidth(-FLT_MIN);
			EditorUI::SearchField("##settingsSearch", "Search a setting...", _search, _searchSize,
				"Finds a setting by its name, its group, its description or other words for it, in every page of this window.");
			if (*_search)
			{
				if (ImGui::BeginChild("##results"))
					if (const char* _page = DrawSearchResults(_contents, _titles, _count, Lower(_search)))
					{
						_view.page = _page;
						_search[0] = 0;
					}
				ImGui::EndChild();
				ImGui::End();
				if (!_open)
				{
					_view.open = false;
					if (settingsDirty) SaveSettings();
				}
				return;
			}

			if (ImGui::BeginChild("##pages", ImVec2(170.f, 0.f), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX))
				for (size_t _i = 0; _i < _count; ++_i)
					if (ImGui::Selectable(_titles[_i], _i == _page)) _view.page = _titles[_i];
			ImGui::EndChild();
			ImGui::SameLine();

			const PageContent& _content = _contents[_page];
			ImGui::BeginGroup();
			ImGui::SeparatorText(_titles[_page]);
			const char* _description = _content.section ? _content.section->Description() : _content.description;
			if (*_description) ImGui::TextWrapped("%s", _description);
			ImGui::Spacing();

			const bool _bar = _content.section && !_content.ownButtons;
			if (ImGui::BeginChild("##values", ImVec2(0.f, _bar ? -ImGui::GetFrameHeightWithSpacing() * 1.4f : 0.f)))
			{
				if (_content.section && DrawObjectProperties(*_content.section)) settingsDirty = true;
				if (_content.extra) _content.extra();
			}
			ImGui::EndChild();

			if (_bar)
			{
				SettingsSection& _section = *_content.section;
				if (ImGui::Button("Reset page to defaults"))
				{
					_section.ResetToDefaults();
					_section.Apply();
					settingsDirty = true;
					LOG_MSG(std::string("Settings: ") + _section.Title() + " back to its defaults");
				}
				EditorUI::Tooltip("Every setting of this page back to its default value (Save to keep it).");
				ImGui::SameLine();
				ImGui::BeginDisabled(!settingsDirty);
				if (ImGui::Button("Save")) SaveSettings();
				ImGui::EndDisabled();
				EditorUI::Tooltip("Writes the project settings and the editor preferences to their files.");
				ImGui::SameLine();
				if (ImGui::Button("Reload from files"))
				{
					context.engine->GetSettings().Load();
					EngineSettings::LoadSections(EditorSettings::GetPath(), { &editorSettings, &viewportSettings, &outlinerSettings, &inspectorSettings, &consoleSettings });
					settingsDirty = false;
				}
				EditorUI::Tooltip("Takes back the values saved in the files (the changes not saved are lost).");
				ImGui::SameLine();
				if (settingsDirty) EditorUI::Status(NotifyType::Warning, "unsaved changes");
				else ImGui::TextDisabled("saved");
			}
			ImGui::EndGroup();
		}
		ImGui::End();

		if (!_open)
		{
			_view.open = false;
			if (settingsDirty) SaveSettings();
		}
	};
	_window("Project Settings", context.projectSettings, PROJECT, SettingsPages::PROJECT, std::size(PROJECT), state.projectSearch, sizeof(state.projectSearch));
	_window("Editor Preferences", context.editorPreferences, EDITOR, SettingsPages::EDITOR, std::size(EDITOR), state.editorSearch, sizeof(state.editorSearch));
}
