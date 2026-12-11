#include "EditorContext.h"
#include "EditorScene.h"
#include "EditorBuild.h"
#include "EditorTools.h"
#include "EditorPanels.h"
#include "EditorSettings.h"
#include "EditorPlugin.h"
#include "PluginFiles.h"
#include "SettingsPages.h"
#include "../ProjectFile.h"
#include <box2d/base.h>
#include "Plugins/PluginManager.h"
#include "EditorWidgets.h"
#include "Scene/Scene.h"
#include "Managers/LevelManager.h"
#include "Shortcuts.h"
#include "EditorTheme.h"
#include "EditorIcons.h"
#include "GameplayTagWidgets.h"
#include "EditorCommands.h"
#include "GameFramework/Level.h"
#include "Actors/Actor.h"
#include "UI/Widgets/Widget.h"
#include "Graphics/Particles/ParticleEmitter.h"
#include "Navigation/NavigationSystem.h"
#include <imgui.h>
#include <unordered_set>
#include <imgui_internal.h>

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

using namespace Krampus;

namespace
{
	// The repository of the engine (git remote "origin"), public, issues open.
	constexpr const char* REPOSITORY_URL = "https://github.com/Oronte/KrampusEngine";
	constexpr const char* ISSUES_URL = "https://github.com/Oronte/KrampusEngine/issues/new";

	bool aboutRequested = false;	// Help > About: the window opens outside the menu (a popup of the menu would close with it)

	void OpenUrl(const char* _url)
	{
		ShellExecuteA(nullptr, "open", _url, nullptr, nullptr, SW_SHOWNORMAL);
	}

	/// <summary>A docked panel of the editor: always open, the item brings it to the front.</summary>
	void PanelItem(const char* _name)
	{
		if (ImGui::MenuItem(_name)) ImGui::SetWindowFocus(_name);
		EditorUI::Tooltip("Brings this panel to the front.");
	}

	// Every window of the editor, by group. Panels are docked and always open (the item brings them to the front); the others are
	// commands (EditorCommands.cpp), checked while open, which open the window or bring it to the front.
	enum class WindowKind { Panel, Command, Settings };
	struct WindowEntry { const char* group; const char* name; WindowKind kind; };
	constexpr WindowEntry EDITOR_WINDOWS[] =
	{
		{ "Scene Editing", "Viewport", WindowKind::Panel }, { "Scene Editing", "Hierarchy", WindowKind::Panel },
		{ "Scene Editing", "Inspector", WindowKind::Panel }, { "Scene Editing", "Content", WindowKind::Panel },
		{ "Asset Editors", "Sprite Editor", WindowKind::Command }, { "Asset Editors", "Animation Editor", WindowKind::Command },
		{ "Asset Editors", "Animation Graph", WindowKind::Command }, { "Asset Editors", "Shape Editor", WindowKind::Command },
		{ "Asset Editors", "Curve Editor", WindowKind::Command }, { "Asset Editors", "Shader Editor", WindowKind::Command },
		{ "Gameplay", "Input Mapping Editor", WindowKind::Command }, { "Gameplay", "Gameplay Tags", WindowKind::Command },
		{ "Gameplay", "Network", WindowKind::Command },
		{ "Debugging", "Console", WindowKind::Panel }, { "Debugging", "Profiler", WindowKind::Command },
		{ "Debugging", "Input Debugger", WindowKind::Command }, { "Debugging", "History", WindowKind::Command },
		{ "Configuration", "Project Settings", WindowKind::Settings }, { "Configuration", "Editor Preferences", WindowKind::Settings },
		{ "Configuration", "Plugins", WindowKind::Command },
	};

	struct WindowMenuState { char search[64] = ""; } windowMenu;

	bool Contains(const char* _text, const std::string& _lowerSearch)
	{
		std::string _lower = _text;
		std::transform(_lower.begin(), _lower.end(), _lower.begin(), [](const unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		return _lower.find(_lowerSearch) != std::string::npos;
	}

	void DrawWindowMenu(EditorContext& _context)
	{
		if (ImGui::IsWindowAppearing()) { windowMenu.search[0] = 0; ImGui::SetKeyboardFocusHere(); }
		ImGui::SetNextItemWidth(240.f);
		EditorUI::SearchField("##windowSearch", "Search a window...", windowMenu.search, sizeof(windowMenu.search),
			"Type a part of a window name or of its group (\"debug\", \"asset\").");
		std::string _search = windowMenu.search;
		std::transform(_search.begin(), _search.end(), _search.begin(), [](const unsigned char _c) { return static_cast<char>(std::tolower(_c)); });

		const char* _group = nullptr;
		bool _any = false;
		for (const WindowEntry& _entry : EDITOR_WINDOWS)
		{
			if (!_search.empty() && !Contains(_entry.name, _search) && !Contains(_entry.group, _search)) continue;
			_any = true;
			if (!_group || std::string_view(_group) != _entry.group) ImGui::SeparatorText(_group = _entry.group);
			switch (_entry.kind)
			{
			case WindowKind::Panel:		PanelItem(_entry.name); break;
			case WindowKind::Command:	Commands::MenuItem(_entry.name, _context); break;
			case WindowKind::Settings:
			{
				const bool _project = std::string_view(_entry.name) == "Project Settings";
				if (ImGui::MenuItem(_entry.name, nullptr, (_project ? _context.projectSettings : _context.editorPreferences).open)) _context.OpenSettings(_project);
				EditorUI::Tooltip(_project ? "The settings of the game: display, physics, input, network, startup, packaging..."
					: "How this editor looks and behaves for you: scale, animations, Viewport, Outliner, shortcuts, colors.");
				break;
			}
			}
		}
		if (!_any) ImGui::TextDisabled("No window named like that");

		if (_search.empty())
		{
			ImGui::SeparatorText("Layout");
			if (ImGui::MenuItem("Reset Layout")) _context.resetLayoutRequested = true;
			EditorUI::Tooltip("Puts the panels back where they are on the first run (Hierarchy left, Inspector right, Console and Content at the bottom). Open tool windows stay open, floating.");
		}
	}

	/// <summary>Opens a folder of the project in Windows Explorer; greyed while it does not exist yet.</summary>
	void FolderItem(const char* _label, const char* _folder, const char* _tooltip)
	{
		std::error_code _error;
		const bool _exists = std::filesystem::is_directory(_folder, _error);
		if (ImGui::MenuItem(_label, nullptr, false, _exists))
			ShellExecuteW(nullptr, L"open", std::filesystem::absolute(_folder).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		EditorUI::Tooltip(_exists ? _tooltip : "This folder does not exist yet.");
	}
}

Level* EditorContext::GetLevel() const
{
	return engine->GetLevelManager()->GetCurrentLevel<Level>();
}

sf::View EditorContext::GetCameraView(const sf::Vector2f& _windowSize) const
{
	const float _zoom = std::max(cameraZoom, 0.01f);
	return sf::View(sf::Vector2f(cameraCenter.x, cameraCenter.y), sf::Vector2f(_windowSize.x / _zoom, _windowSize.y / _zoom));
}

void EditorContext::Select(Actor* _actor)
{
	selection.clear();
	if (_actor) selection.push_back(_actor);
	selected = _actor;
	if (_actor) selectedWidget = nullptr;
}

void EditorContext::ToggleSelected(Actor* _actor)
{
	if (!_actor) return;
	if (IsSelected(_actor))
	{
		std::erase(selection, _actor);
		if (selected == _actor) selected = selection.empty() ? nullptr : selection.back();
		return;
	}
	AddToSelection(_actor);
}

void EditorContext::AddToSelection(Actor* _actor)
{
	if (!_actor) return;
	if (!IsSelected(_actor)) selection.push_back(_actor);
	selected = _actor;
	selectedWidget = nullptr;
}

bool EditorContext::IsSelected(const Actor* _actor) const
{
	return _actor && std::find(selection.begin(), selection.end(), _actor) != selection.end();
}

std::vector<Actor*> EditorContext::SelectedRoots() const
{
	std::vector<Actor*> _roots;
	Level* _level = GetLevel();
	if (!_level) return _roots;
	for (const std::unique_ptr<Actor>& _actor : _level->GetActorManager().GetActors())
	{
		if (!IsSelected(_actor.get())) continue;
		bool _insideSelected = false;
		for (Actor* _above = _actor->GetParent(); _above && !_insideSelected; _above = _above->GetParent())
			_insideSelected = IsSelected(_above);
		if (!_insideSelected) _roots.push_back(_actor.get());
	}
	return _roots;
}

void EditorContext::SyncSelection()
{
	if (!selected) { selection.clear(); return; }
	if (!IsSelected(selected)) selection = { selected };	// set directly by some code: only it
	if (selection.size() < 2) return;

	// Forget the actors that are gone (deleted, or another scene).
	Level* _level = GetLevel();
	std::unordered_set<const Actor*> _alive;
	if (_level)
		for (const std::unique_ptr<Actor>& _actor : _level->GetActorManager().GetActors())
			if (!_actor->IsPendingDestroy()) _alive.insert(_actor.get());
	std::erase_if(selection, [&](const Actor* _actor) { return !_alive.contains(_actor); });
	if (!IsSelected(selected)) selected = selection.empty() ? nullptr : selection.back();
}

void Krampus::NewScene(EditorContext& _context)
{
	OpenScene(_context, std::filesystem::path());
}

void Krampus::RequestOpenScene(EditorContext& _context, const std::filesystem::path& _path)
{
	if (_context.SceneDirty())
	{
		_context.pendingScene = _path;
		_context.askUnsaved = true;
		return;
	}
	OpenScene(_context, _path);
}

void Krampus::OpenScene(EditorContext& _context, const std::filesystem::path& _path)
{
	_context.history.Clear();	// the steps of another scene do not apply
	_context.sceneChanges = _context.savedChanges = 0;
	LOG(VerbosityType::Log, _path.empty() ? std::string("Editor: new scene") : "Editor: opening scene " + _path.generic_string());
	// The level is swapped at the start of the next frame, so this is safe to call from a panel.
	SceneLevel* _level = _context.engine->GetLevelManager()->SetLevel<SceneLevel>();
	_level->SetScenePath(_path);
	if (_path.empty() && _context.settings && !_context.settings->newSceneTemplate.empty())	// a new scene starts as a copy of the template
	{
		const std::filesystem::path _template = Scene::Resolve(_context.settings->newSceneTemplate);
		if (std::filesystem::exists(_template))
			_level->SetTemplatePath(_template);
		else
			LOG_WARNING("Editor: new scene template '" + _context.settings->newSceneTemplate + "' not found in Content/Scenes (Settings > Editor): empty scene");
	}
	_context.scenePath = _path;
	_context.Select(nullptr);	// the whole selection: the level is replaced
	_context.selectedWidget = nullptr;

	// Opening a scene ends Play mode: the new level starts frozen.
	_context.playing = false;
	_context.hasSnapshot = false;
	_context.engine->SetLevelPaused(true);
}

bool Krampus::SaveScene(EditorContext& _context, const std::filesystem::path& _path)
{
	// While playing, the level holds what the game did (spawned actors, moved things): that is not the scene.
	if (_context.playing)
	{
		LOG_WARNING("Editor: stop Play before saving the scene (what the game changed while playing is not part of the scene)");
		return false;
	}

	Level* _level = _context.GetLevel();
	LOG(VerbosityType::Log, "Editor: saving scene to " + _path.generic_string());
	if (!_level || !Scene::Save(*_level, _path))
	{
		Notify("Could not save " + _path.filename().string(), NotifyType::Error);
		return false;
	}

	_context.scenePath = _path;
	_context.savedChanges = _context.sceneChanges;
	Notify("Scene saved: " + _path.stem().string(), NotifyType::Success);
	return true;
}

void Krampus::DrawMainMenuBar(EditorContext& _context, const std::function<void()>& _viewMenu, const std::function<void()>& _actorMenu)
{
	// The scene being edited is the one the level was made from (the game opens its first scene by itself).
	if (!_context.playing)
		if (const SceneLevel* _sceneLevel = Cast<SceneLevel>(_context.GetLevel()))
			if (_sceneLevel->GetScenePath() != _context.scenePath && _sceneLevel->GetScenePath() != PLAY_SNAPSHOT_PATH && _sceneLevel->GetScenePath() != RELOAD_BACKUP_PATH && _sceneLevel->GetScenePath() != AUTOSAVE_PATH && _sceneLevel->GetScenePath().parent_path() != EditHistory::Directory() && !_sceneLevel->GetScenePath().empty())
				_context.scenePath = _sceneLevel->GetScenePath();

	static char _saveAsName[128] = "";

	PumpCompile();

	// While the game runs the menu bar takes the Play color (darkened): the editor is not editing the scene then.
	const ImVec4 _playColor = EditorTheme::Get(EditorTheme::Custom::PlayMode);
	ImGui::PushStyleColor(ImGuiCol_MenuBarBg, _context.playing ? ImVec4(_playColor.x * 0.35f, _playColor.y * 0.35f, _playColor.z * 0.35f, 1.f) : ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
	if (ImGui::BeginMainMenuBar())
	{
		if (ImGui::BeginMenu("File"))
		{
			const std::filesystem::path _project = PluginFiles::ProjectFile();
			ImGui::TextDisabled("Project: %s", _project.empty() ? "none" : _project.stem().string().c_str());
			EditorUI::Tooltip(_project.empty() ? "No .kproject at the project root." : _project.generic_string().c_str());

			ImGui::SeparatorText("Scene");
			Commands::MenuItem("New Scene", _context);
			if (ImGui::BeginMenu("Open Scene"))
			{
				std::error_code _error;
				bool _any = false;
				for (const auto& _entry : std::filesystem::directory_iterator(SCENES_DIRECTORY, _error))
				{
					if (_entry.path().extension() != Scene::EXTENSION) continue;
					_any = true;
					if (ImGui::MenuItem(_entry.path().stem().string().c_str()))
						RequestOpenScene(_context, _entry.path());
				}
				if (!_any) ImGui::TextDisabled("No scene in Content/Scenes");
				ImGui::EndMenu();
			}
			const std::vector<std::filesystem::path> _recent = RecentScenes();
			if (ImGui::BeginMenu("Recent Scenes", !_recent.empty()))
			{
				for (const std::filesystem::path& _scene : _recent)
				{
					if (ImGui::MenuItem(_scene.stem().string().c_str(), nullptr, _scene == _context.scenePath))
						RequestOpenScene(_context, _scene);
					EditorUI::Tooltip(_scene.generic_string().c_str());
				}
				ImGui::Separator();
				if (ImGui::MenuItem("Clear Recent Scenes")) ClearRecentScenes();
				EditorUI::Tooltip("Empties this list (the scenes are not touched).");
				ImGui::EndMenu();
			}
			EditorUI::Tooltip("The last scenes you worked on, newest first.");
			Commands::MenuItem("Save Scene", _context);
			Commands::MenuItem("Save Scene As", _context);
			if (_context.playing) ImGui::TextDisabled("Stop Play to save the scene");

			ImGui::Separator();
			Commands::MenuItem("Exit", _context);
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Edit"))
		{
			ImGui::SeparatorText("History");
			for (const char* _id : { "Undo", "Redo", "History" }) Commands::MenuItem(_id, _context);
			ImGui::SeparatorText("Clipboard");
			for (const char* _id : { "Copy", "Paste", "Duplicate", "Delete Selection" }) Commands::MenuItem(_id, _context);
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Window"))
		{
			DrawWindowMenu(_context);
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Tools"))
		{
			ImGui::SeparatorText("Animation");
			for (const char* _id : { "Animation Editor", "Animation Graph", "Curve Editor" }) Commands::MenuItem(_id, _context);
			ImGui::SeparatorText("Rendering");
			for (const char* _id : { "Sprite Editor", "Shader Editor" }) Commands::MenuItem(_id, _context);
			ImGui::SeparatorText("Physics");
			Commands::MenuItem("Shape Editor", _context);
			ImGui::SeparatorText("Gameplay");
			for (const char* _id : { "Input Mapping Editor", "Gameplay Tags" }) Commands::MenuItem(_id, _context);
			ImGui::SeparatorText("Networking");
			Commands::MenuItem("Network", _context);
			ImGui::SeparatorText("Development");
			for (const char* _id : { "Open Solution", "Command Palette" }) Commands::MenuItem(_id, _context);
			DrawEditorPluginMenus(_context);	// items of the plugins' editor code (Plugins/<Name>/Source/Editor)
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("View"))
		{
			_viewMenu();
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Actor"))
		{
			_actorMenu();
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Assets"))
		{
			DrawAssetsMenu(_context);
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Build"))
		{
			ImGui::SeparatorText("Compilation");
			for (const char* _id : { "Compile", "Open Solution" }) Commands::MenuItem(_id, _context);
			ImGui::SeparatorText("Packaging");
			for (const char* _id : { "Package Game", "Open Package Folder" }) Commands::MenuItem(_id, _context);
			ImGui::SeparatorText("Build Output");
			if (IsCompiling())
			{
				EditorUI::Spinner();
				ImGui::SameLine(0.f, 6.f);
				ImGui::TextUnformatted(Commands::Find("Compile")->label(_context).c_str());
			}
			else if (FailedBuildErrors() >= 0) EditorUI::Status(NotifyType::Error, "Last build failed (%d errors)", FailedBuildErrors());
			else ImGui::TextDisabled("No failed build");
			PanelItem("Console");
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Debug"))
		{
			ImGui::SeparatorText("Play Mode");
			for (const char* _id : { "Play / Stop", "Pause / Resume", "Next Frame" }) Commands::MenuItem(_id, _context);
			ImGui::SeparatorText("Debugging");
			PanelItem("Console");
			for (const char* _id : { "Profiler", "Input Debugger", "Network" }) Commands::MenuItem(_id, _context);
			ImGui::SeparatorText("Visualization");
			Commands::MenuItem("Show Navigation", _context);
			ImGui::SeparatorText("Diagnostics");
			FolderItem("Open Logs Folder", "Saved/Logs", "The log files of the editor and the game (Saved/Logs).");
			FolderItem("Open Crash Reports Folder", "Saved/Crashes", "One folder per crash of the editor (Saved/Crashes).");
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Help"))
		{
			if (ImGui::MenuItem("Keyboard Shortcuts")) _context.OpenSettings(false, "Shortcuts");
			EditorUI::Tooltip("Every shortcut of the editor, and where to change them (Settings > Shortcuts).");
			Commands::MenuItem("Command Palette", _context);
			ImGui::SeparatorText("Online");
			if (ImGui::MenuItem("GitHub Repository")) OpenUrl(REPOSITORY_URL);
			EditorUI::Tooltip("The source of KrampusEngine on GitHub (opens the browser).");
			if (ImGui::MenuItem("Report an Issue")) OpenUrl(ISSUES_URL);
			EditorUI::Tooltip("A new issue on the GitHub repository (opens the browser).");
			ImGui::SeparatorText("Diagnostics");
			FolderItem("Crash Reports", "Saved/Crashes", "One folder per crash of the editor (Saved/Crashes): attach it to an issue.");
			Commands::MenuItem("Bug Report", _context);
			ImGui::Separator();
			if (ImGui::MenuItem("About KrampusEngine")) aboutRequested = true;
			EditorUI::Tooltip("Versions of the engine and of its libraries.");
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Settings"))
		{
			// Every page of the two windows (SettingsPages.h): the window opens on it.
			ImGui::SeparatorText("Project Settings");
			for (const char* _page : SettingsPages::PROJECT)
				if (ImGui::MenuItem(_page)) _context.OpenSettings(true, _page);
			ImGui::SeparatorText("Editor Preferences");
			for (const char* _page : SettingsPages::EDITOR)
				if (ImGui::MenuItem(_page)) _context.OpenSettings(false, _page);
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Plugins"))
		{
			Commands::MenuItem("Plugins", _context);
			ImGui::SeparatorText("Loaded");
			const std::vector<PluginInfo>& _plugins = PluginManager::GetPlugins();
			for (const PluginInfo& _plugin : _plugins) ImGui::TextDisabled("%s  %s", _plugin.name.c_str(), _plugin.version.c_str());
			if (_plugins.empty()) ImGui::TextDisabled("No plugin compiled in");
			DrawEditorPluginMenus(_context);
			ImGui::EndMenu();
		}

		// One Play / Stop button, centered: green to start, Play color to stop.
		{
			const std::string _play = Icons::Label(Icons::Play, "Play");
			const std::string _stop = Icons::Label(Icons::Stop, "Stop");
			const float _width = std::max(ImGui::CalcTextSize(_play.c_str()).x, ImGui::CalcTextSize(_stop.c_str()).x) + ImGui::GetStyle().FramePadding.x * 4.f;
			ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX() + 16.f, (ImGui::GetWindowWidth() - _width) * 0.5f));

			const ImVec4 _color = _context.playing ? _playColor : EditorTheme::Get(EditorTheme::Custom::PlayButton);
			ImGui::PushStyleColor(ImGuiCol_Button, _color);
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(std::min(1.f, _color.x * 1.15f), std::min(1.f, _color.y * 1.15f), std::min(1.f, _color.z * 1.15f), 1.f));
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(_color.x * 0.85f, _color.y * 0.85f, _color.z * 0.85f, 1.f));
			ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 255, 255, 255));
			Commands::Button("Play / Stop", _context, _context.playing ? _stop.c_str() : _play.c_str(), ImVec2(_width, 0.f));
			ImGui::PopStyleColor(4);

			// Pause and Next Frame, only in Play (after Play: the centered button does not move).
			if (_context.playing)
			{
				const bool _paused = _context.engine->IsGamePaused();
				ImGui::SameLine();
				if (_paused) ImGui::PushStyleColor(ImGuiCol_Button, _playColor);
				Commands::Button("Pause / Resume", _context, Icons::Label(Icons::Pause, _paused ? "Resume" : "Pause").c_str());
				if (_paused) ImGui::PopStyleColor();
				ImGui::SameLine();
				Commands::Button("Next Frame", _context, Icons::Label(Icons::NextFrame, "Next Frame").c_str());
			}
		}

		const std::string _title = _context.scenePath.empty() ? "Untitled scene" : _context.scenePath.stem().string();
		ImGui::SameLine(0.f, 24.f);
		ImGui::TextDisabled("%s%s", _title.c_str(), _context.SceneDirty() ? " *" : "");
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s%s", _context.scenePath.empty() ? "Not saved yet (File > Save Scene As)" : _context.scenePath.generic_string().c_str(), _context.SceneDirty() ? "\nUnsaved changes" : "");

		ImGui::SameLine(0.f, 8.f);
		Commands::Button("Save Scene", _context, Icons::Label(Icons::Save, "Save").c_str());

		// Right: Compile (its label says a build is running or how the last one failed) and the other builds behind the arrow.
		const EditorCommand* _compile = Commands::Find("Compile");
		const std::string _compileLabel = Icons::Label(Icons::Compile, _compile->label(_context));
		const ImGuiStyle& _style = ImGui::GetStyle();
		const float _compileWidth = std::max(100.f, ImGui::CalcTextSize(_compileLabel.c_str()).x + _style.FramePadding.x * 2.f);
		const float _right = _compileWidth + _style.ItemSpacing.x + ImGui::GetFrameHeight() + _style.WindowPadding.x;
		ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 16.f, ImGui::GetWindowWidth() - _right));
		const bool _failed = FailedBuildErrors() >= 0 && !IsCompiling();
		if (_failed) ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Get(EditorTheme::Custom::ConsoleError));
		Commands::Button("Compile", _context, _compileLabel.c_str(), ImVec2(_compileWidth, 0.f));
		if (_failed) ImGui::PopStyleColor();
		ImGui::SameLine();
		if (ImGui::ArrowButton("##BuildMenu", ImGuiDir_Down)) ImGui::OpenPopup("##BuildMenuPopup");
		EditorUI::Tooltip("More builds: Error List, Package Game, Open Package Folder, Open Solution.");
		if (ImGui::BeginPopup("##BuildMenuPopup"))
		{
			Commands::MenuItem("Error List", _context);
			Commands::MenuItem("Package Game", _context);
			Commands::MenuItem("Open Package Folder", _context);
			ImGui::Separator();
			Commands::MenuItem("Open Solution", _context);
			ImGui::EndPopup();
		}
		ImGui::EndMainMenuBar();
	}
	ImGui::PopStyleColor();

	// The Save Scene key itself is a command (EditorCommands.cpp), which cannot run in Play: say why here.
	if (_context.playing && Shortcuts::Pressed("Save Scene") && !CurveEditorFocused() && !InputMappingEditorFocused())
		LOG_WARNING("Editor: stop Play before saving the scene");

	if (std::exchange(aboutRequested, false)) ImGui::OpenPopup("About KrampusEngine");
	if (ImGui::BeginPopupModal("About KrampusEngine", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		const std::filesystem::path _project = PluginFiles::ProjectFile();
		ImGui::Text("Krampus Engine %s", ProjectFile::ENGINE_VERSION);
		ImGui::TextDisabled("2D engine and editor, C++20, Windows");
		ImGui::Separator();
		ImGui::Text("Project: %s", _project.empty() ? "none" : _project.stem().string().c_str());
#if defined(SHIP)
		ImGui::Text("Build: Ship");
#elif defined(DEBUG)
		ImGui::Text("Build: Debug");
#else
		ImGui::Text("Build: Release");
#endif
		ImGui::SeparatorText("Libraries");
		const b2Version _box2d = b2GetVersion();
		ImGui::Text("SFML %d.%d.%d", SFML_VERSION_MAJOR, SFML_VERSION_MINOR, SFML_VERSION_PATCH);
		ImGui::Text("Box2D %d.%d.%d", _box2d.major, _box2d.minor, _box2d.revision);
		ImGui::Text("Dear ImGui %s", IMGUI_VERSION);
		ImGui::Text("Steamworks SDK");
		ImGui::Separator();
		if (ImGui::Button("GitHub Repository")) OpenUrl(REPOSITORY_URL);
		EditorUI::Tooltip(REPOSITORY_URL);
		ImGui::SameLine();
		if (ImGui::Button("Close") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}

	if (_context.saveAsRequested)
	{
		_context.saveAsRequested = false;
		ImGui::OpenPopup("Save Scene As");
	}

	if (ImGui::BeginPopupModal("Save Scene As", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::InputText("Name", _saveAsName, sizeof(_saveAsName));
		EditorUI::Tooltip("Name of the scene file (Content/Scenes/<name>.ka7).");
		ImGui::TextDisabled("Saved in Content/Scenes as <name>.ka7");

		// A plain file name: no folder, no character Windows refuses, nothing that ends in a dot or a space.
		const std::string _name = _saveAsName;
		const bool _valid = !_name.empty() && _name.find_first_of("\\/:*?\"<>|") == std::string::npos && _name.back() != '.' && _name.back() != ' '
			&& _name.front() != ' ' && _name != "." && _name != "..";
		const std::filesystem::path _target = SCENES_DIRECTORY / (_name + Scene::EXTENSION);
		std::error_code _error;
		const bool _exists = _valid && std::filesystem::exists(_target, _error) && _target != _context.scenePath;
		if (!_name.empty() && !_valid) EditorUI::Status(NotifyType::Error, "A file name cannot contain \\ / : * ? \" < > |");
		if (_exists) EditorUI::Status(NotifyType::Warning, "A scene named \"%s\" exists: it will be replaced", _name.c_str());

		ImGui::BeginDisabled(!_valid);
		if (ImGui::Button(_exists ? "Replace" : "Save"))
		{
			SaveScene(_context, _target);
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Cancel"))
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}

	// ---- Unsaved changes: before another scene replaces this one, and before the editor closes.
	if (_context.askUnsaved)
	{
		ImGui::OpenPopup("Unsaved scene");
		_context.askUnsaved = false;
	}
	if (_context.askQuit)
	{
		ImGui::OpenPopup("Quit the editor");
		_context.askQuit = false;
	}
	if (_context.quitAsked && !_context.askQuit && !ImGui::IsPopupOpen("Quit the editor"))
		_context.quitAsked = false;	// answered (Cancel): the next close asks again
	const std::string _sceneName = _context.scenePath.empty() ? std::string("The new scene") : "\"" + _context.scenePath.stem().string() + "\"";
	if (ImGui::BeginPopupModal("Unsaved scene", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::Text("%s has changes that are not saved.", _sceneName.c_str());
		ImGui::BeginDisabled(_context.scenePath.empty() || _context.playing);
		if (ImGui::Button("Save") && SaveScene(_context, _context.scenePath))
		{
			OpenScene(_context, _context.pendingScene);
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Don't save"))
		{
			OpenScene(_context, _context.pendingScene);
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
		if (_context.scenePath.empty()) ImGui::TextDisabled("Never saved: use File > Save Scene As first to keep it");
		if (_context.playing) ImGui::TextDisabled("Stop Play to save it");
		ImGui::EndPopup();
	}
	if (ImGui::BeginPopupModal("Quit the editor", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::Text("%s has changes that are not saved.", _sceneName.c_str());
		ImGui::BeginDisabled(_context.scenePath.empty() || _context.playing);
		if (ImGui::Button("Save and quit") && SaveScene(_context, _context.scenePath))
		{
			_context.engine->QuitGame();
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Quit without saving"))
		{
			_context.savedChanges = _context.sceneChanges;	// asked once
			_context.engine->QuitGame();
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
		if (IsCompiling()) EditorUI::Status(NotifyType::Warning, "A build is running: it goes on without the editor");
		ImGui::EndPopup();
	}
}

void Krampus::DrawStatusBar(EditorContext& _context)
{
	// A bar under the dock space (ImGui side bar), like the one of Visual Studio: what is going on at a glance.
	const ImGuiWindowFlags _flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;
	const bool _open = ImGui::BeginViewportSideBar("##StatusBar", ImGui::GetMainViewport(), ImGuiDir_Down, ImGui::GetFrameHeight(), _flags);
	if (_open && ImGui::BeginMenuBar())
	{
		const ImVec4 _warning = EditorTheme::Get(EditorTheme::Custom::ConsoleWarning);
		const auto _separator = []() { ImGui::SameLine(0.f, 12.f); ImGui::TextDisabled("|"); ImGui::SameLine(0.f, 12.f); };

		DrawContentDrawerButton();
		_separator();

		// Mode
		if (_context.playing) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::PlayMode), "Playing");
		else ImGui::TextUnformatted("Editing");
		_separator();

		// Scene and its unsaved changes
		ImGui::TextUnformatted(_context.scenePath.empty() ? "Untitled scene" : _context.scenePath.stem().string().c_str());
		ImGui::SameLine();
		if (_context.SceneDirty()) ImGui::TextColored(_warning, "(unsaved: %s)", Shortcuts::Text("Save Scene").c_str());
		else ImGui::TextDisabled("(saved)");
		_separator();

		// Selection and how many actors
		Level* _level = _context.GetLevel();
		if (_context.selection.size() > 1) ImGui::Text("Selected: %s + %d more", _context.selected->GetName().c_str(), static_cast<int>(_context.selection.size()) - 1);
		else if (_context.selected) ImGui::Text("Selected: %s", _context.selected->GetName().c_str());
		else if (_context.selectedWidget) ImGui::Text("Selected: %s (HUD)", _context.selectedWidget->GetName().c_str());
		else ImGui::TextDisabled("Nothing selected");
		if (_level)
		{
			_separator();
			ImGui::TextDisabled("%d actor(s)", static_cast<int>(_level->GetActorManager().GetActors().size()));
			_separator();
			ImGui::TextDisabled("%d particle(s)", ParticleEmitter::GetTotalAlive());
		}

		// Right side: build, then frame rate
		const std::string _build = IsCompiling() ? (IsShipping() ? "Packaging..." : "Compiling...") : "";
		char _fps[32];
		std::snprintf(_fps, sizeof(_fps), "%.0f FPS", ImGui::GetIO().Framerate);
		const ConsoleIndicator _logs = GetConsoleIndicator();
		const std::string _warnings = std::string(Icons::Warning) + " " + std::to_string(_logs.warnings);
		const std::string _errors = std::string(Icons::Error) + " " + std::to_string(_logs.errors) + (_logs.unseenErrors ? " new" : "");
		const float _indicator = ImGui::CalcTextSize(_warnings.c_str()).x + ImGui::CalcTextSize(_errors.c_str()).x + 40.f;
		const float _right = _indicator + ImGui::CalcTextSize(_fps).x + (_build.empty() ? 0.f : ImGui::CalcTextSize(_build.c_str()).x + ImGui::GetTextLineHeight() + 36.f) + ImGui::GetStyle().WindowPadding.x * 2.f + ImGui::GetStyle().ItemSpacing.x * 2.f;
		ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 20.f, ImGui::GetWindowWidth() - _right));
		if (!_build.empty())
		{
			EditorUI::Spinner();
			ImGui::SameLine(0.f, 6.f);
			ImGui::TextColored(_warning, "%s", _build.c_str());
			ImGui::SameLine(0.f, 30.f);
		}
		// Warnings and errors of the Console: a click shows them there.
		const auto _count = [](const std::string& _text, const ImVec4& _color, bool _lit, const char* _tooltip, const char* _search, float _glow = 0.f)
		{
			if (_glow > 0.f)	// a new error: a soft glow behind the count that fades (once, never a blink)
			{
				ImVec4 _back = _color;
				_back.w = 0.35f * _glow;
				const ImVec2 _at = ImGui::GetCursorScreenPos(), _size = ImGui::CalcTextSize(_text.c_str());
				ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(_at.x - 4.f, _at.y - 1.f), ImVec2(_at.x + _size.x + 4.f, _at.y + _size.y + 1.f), ImGui::GetColorU32(_back), 3.f);
			}
			if (_lit) ImGui::TextColored(_color, "%s", _text.c_str());
			else ImGui::TextDisabled("%s", _text.c_str());
			if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
			EditorUI::Tooltip(_tooltip);
			if (ImGui::IsItemClicked()) ShowConsole(_search);
		};
		_count(_warnings, _warning, _logs.warnings > 0, "Warnings in the Console now (since its last Clear; the oldest lines past Max Lines are dropped). Click: show them.", "level:warning");
		ImGui::SameLine(0.f, 10.f);
		_count(_errors, EditorTheme::Get(EditorTheme::Custom::ConsoleError), _logs.errors > 0,
			"Errors in the Console now (since its last Clear; the oldest lines past Max Lines are dropped). \"new\": some came since the Console last had the focus. Click: show them.", "level:error,fatal", _logs.glow);
		ImGui::SameLine(0.f, 20.f);
		ImGui::TextDisabled("%s", _fps);

		ImGui::EndMenuBar();
	}
	ImGui::End();
}
