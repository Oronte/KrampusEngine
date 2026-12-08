#include "EditorLayer.h"
#include "EditorScene.h"
#include "EditorBuild.h"
#include "EditorPanels.h"
#include "EditorTools.h"
#include "Layers/ScreenSpace.h"
#include "EditorThumbnails.h"
#include "Shortcuts.h"
#include "EditorTheme.h"
#include "FileDrop.h"
#include "GameplayTagWidgets.h"
#include "EditorPlugin.h"
#include "SpriteTools.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <imgui-SFML.h>
#include "GameFramework/Level.h"
#include "Components/CameraComponent.h"
#include "Components/PhysicsComponent.h"
#include "Components/SpriteComponent.h"
#include "Components/BillboardComponent.h"
#include "Navigation/NavigationSystem.h"
#include "Graphics/Shaders/ShaderLibrary.h"
#include "Managers/TextureManager.h"
#include "Utilities/Debug/Debug.h"
#include "Utilities/Debug/Profiler.h"
#include <unordered_set>
#include "Utilities/Math/Polygon2D.h"
#include "Actors/Actor.h"
#include "UI/Widgets/Widget.h"
#include "Graphics/Shapes/ShapeAssets.h"

using namespace Krampus;


void EditorLayer::OnAttach()
{
	LOG_MSG("Editor: starting");
	MoveOldEditorFiles();	// first: everything below reads its file in Settings/Editor
	Shortcuts::Initialize();
	context.history.Clear();	// files of a previous session
	EngineSettings::LoadSections(EditorSettings::GetPath(), { &editorSettings, &viewportSettings });
	std::filesystem::create_directories(std::filesystem::path(iniPath).parent_path());
	ShapeAssets::CreateStarterShapes();	// a first project gets a few shapes for the "polygon" properties

	initialized = ImGui::SFML::Init(window.GetRenderWindow());
	imguiFocus = window.GetRenderWindow().hasFocus();	// what ImGui-SFML read in Init
	if (!initialized)
	{
		LOG_ERROR("Editor: ImGui-SFML failed to initialize");
		Close();
		return;
	}

	FileDrop::Install(reinterpret_cast<void*>(window.GetRenderWindow().getNativeHandle()));	// files dropped from the Explorer go to Content

	ImGuiIO& _io = ImGui::GetIO();
	_io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
	_io.ConfigDragClickToInputText = true;	// a click on a drag field types the value
	_io.IniFilename = iniPath.c_str();
	EditorTheme::Load();

	context.engine->SetLevelPaused(true); // edit mode: the level is shown but not running until Play
	Logger::collectEntries = true;
	StartEditorPlugins(context);	// last: ImGui and the settings are ready
}

void EditorLayer::RestoreSession()
{
	Krampus::RestoreSession(context);
}

void EditorLayer::OnDetach()
{
	LOG_MSG(std::string("Editor: stopping") + (IsHotReloading() ? " (hot reload)" : ""));
	FileDrop::Uninstall();	// first: Windows must not call into this module once it is unloaded
	StopEditorPlugins(context);	// while ImGui still exists: a plugin may save its window state
	Debug::displayScale = 1.f;
	if (IsHotReloading()) SaveSettings();	// the settings changed and not saved yet survive a rebuild
	SaveAnimationEditorChanges();
	SaveAnimationGraphChanges();	// saved when the mouse is released: only a change made this very frame is left
	SaveObjectAssetChanges();
	if (IsHotReloading()) SaveShapeEditorChanges();
	if (IsHotReloading()) SaveCurveEditorChanges();
	if (IsHotReloading()) SaveInputMappingChanges();
	if (IsHotReloading()) SaveShaderEditorChanges();
	if (IsHotReloading()) SaveSession(context);
	else DeleteAutoSave();	// a normal exit: nothing to recover next time
	ClearThumbnails();
	SpriteTools::Clear();	// its masks are GPU textures: freed before the module goes
	if (Level* _level = context.GetLevel()) _level->GetCameraManager().ClearViewOverride();
	Logger::collectEntries = false;
	context.engine->SetLevelPaused(false);
	window.ResetMouseViewport();
	if (initialized)
		ImGui::SFML::Shutdown();
	initialized = false;
}

// The scene is looked at through the editor's own camera while it is not playing; Play gives the view back to the cameras of the scene.
// Set every frame because each level (new scene, Undo, Stop) has its own camera manager.
void EditorLayer::OnUpdate(const Float& _deltaTime)
{
	// Next Frame: the level has run its one frame (LevelLayer is under this layer), pause again before anything else.
	if (context.stepFrame)
	{
		context.stepFrame = false;
		context.engine->SetGamePaused(true);
	}

	Level* _level = context.GetLevel();
	if (!_level) return;

	const sf::Vector2f _windowSize(window.GetRenderWindow().getSize());
	if (!context.cameraReady && _windowSize.x > 0.f)
	{
		context.cameraCenter = FVector2(_windowSize.x * 0.5f, _windowSize.y * 0.5f);	// where the old default camera was
		context.cameraReady = true;
	}

	if (context.playing) _level->GetCameraManager().ClearViewOverride();
	else _level->GetCameraManager().SetViewOverride(context.GetCameraView(_windowSize));
}

Bool EditorLayer::OnEvent(const sf::Event& _event)
{
	if (!initialized) return false;

	// Closing with unsaved changes: the editor asks first (EditorMenu.cpp). The event is kept from the engine, which would quit.
	// A second close request while the question is shown (X clicked again, Alt+F4) is taken as "quit": the editor must always close.
	if (_event.is<sf::Event::Closed>() && context.SceneDirty() && !context.quitAsked)
	{
		context.askQuit = true;
		context.quitAsked = true;
		return true;
	}

	ImGui::SFML::ProcessEvent(window.GetRenderWindow(), _event);
	if (_event.is<sf::Event::FocusGained>()) imguiFocus = true;
	if (_event.is<sf::Event::FocusLost>()) imguiFocus = false;

	const ImGuiIO& _io = ImGui::GetIO();
	if (_event.is<sf::Event::MouseButtonPressed>() || _event.is<sf::Event::MouseButtonReleased>() ||
		_event.is<sf::Event::MouseMoved>() || _event.is<sf::Event::MouseWheelScrolled>())
		return _io.WantCaptureMouse && !viewportHovered; // the game gets the mouse while it is over the Viewport picture

	if (_event.is<sf::Event::KeyPressed>() || _event.is<sf::Event::KeyReleased>() || _event.is<sf::Event::TextEntered>())
		return _io.WantCaptureKeyboard;

	return false;
}

void EditorLayer::OnRender(Window& _window)
{
	if (!initialized) return;
	PROFILE_SCOPE("Editor");

	sf::RenderWindow& _renderWindow = _window.GetRenderWindow();
	const sf::Vector2u _size = _renderWindow.getSize();
	if (_size.x == 0 || _size.y == 0) return;

	// Grab the finished game picture (everything pushed below this layer), then replace the window content by the editor.
	if (viewportTexture.getSize() != _size && !viewportTexture.resize(_size))
		return;
	viewportTexture.update(_renderWindow);

	const sf::View _gameView = _renderWindow.getView();
	UseScreenView(_window);
	{
		const ImVec4 _background = EditorTheme::Get(EditorTheme::Custom::Background);
		_renderWindow.clear(sf::Color(static_cast<std::uint8_t>(_background.x * 255.f), static_cast<std::uint8_t>(_background.y * 255.f), static_cast<std::uint8_t>(_background.z * 255.f)));
	}

	// Font and sizes made again for a new interface scale (once the slider is let go: making the font takes a moment).
	if (appliedUiScale != editorSettings.uiScale && (appliedUiScale == 0.f || !ImGui::IsMouseDown(ImGuiMouseButton_Left)))
	{
		appliedUiScale = editorSettings.uiScale;
		EditorTheme::LoadFonts(appliedUiScale);
		EditorTheme::ApplyStyle(appliedUiScale);
	}
	// ImGui-SFML reads the mouse only while it believes the window has the focus, learnt at Init and from focus events. Opened from
	// a .kproject (Explorer), the window is often made active without any focus event reaching it: the editor ignored the mouse.
	if (const bool _focus = _renderWindow.hasFocus(); _focus != imguiFocus)
	{
		if (_focus) ImGui::SFML::ProcessEvent(_renderWindow, sf::Event::FocusGained{ });
		else ImGui::SFML::ProcessEvent(_renderWindow, sf::Event::FocusLost{ });
		imguiFocus = _focus;
	}
	ImGui::SFML::Update(_renderWindow, clock.restart());
	context.history.Update(context);	// finishes an undo that swapped the scene
	context.SyncSelection();
	ShaderLibrary::CheckChanges();		// a shader file changed by another program is compiled again
	HandleShortcuts();

	DrawMainMenuBar(context);
	UpdateSceneSafety(context, reinterpret_cast<void*>(_renderWindow.getNativeHandle()), editorSettings.autoSaveMinutes, editorSettings.reopenLastScene);	// after the menu: it may open a scene
	DrawStatusBar(context);	// before the dock space: it takes the bottom of the window
	DrawSettingsWindow();
	const ImGuiID _dockspace = ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport());
	BuildDefaultLayout(_dockspace);

	DrawViewport();
	DrawConsole();
	DrawHierarchyPanel(context);
	DrawInspectorPanel(context);
	DrawContentPanel(context);
	DrawAnimationEditor(context);
	DrawAnimationGraph(context);
	DrawObjectAssetEditors(context);
	DrawShaderEditor(context);
	DrawNetworkWindow(context);
	DrawGameplayTagsWindow(context);
	DrawCommandPalette(context);
	DrawProfiler(context);
	DrawHistoryWindow(context);
	DrawSpriteEditor(context);
	DrawShapeEditor(context);
	DrawCurveEditor(context);
	DrawInputMappingEditor(context);
	DrawInputDebugger(context);
	DrawPluginsWindow(context);
	DrawEditorPluginWindows(context);	// the windows of the plugins (Plugins/<Name>/Source/Editor)
	DrawNotifications();	// last: over every window

	ImGui::SFML::Render(_renderWindow);

	// Mouse::GetPosition maps through the current view: give back the game one, not the pixel view of the editor.
	_renderWindow.setView(_gameView);
}

// First run only (no saved imgui.ini): Hierarchy left, Inspector right, Console and Content at the bottom, Viewport in the middle.
void EditorLayer::BuildDefaultLayout(unsigned int _dockspace)
{
	if (layoutChecked) return;
	layoutChecked = true;

	const ImGuiDockNode* _node = ImGui::DockBuilderGetNode(_dockspace);
	if (_node && (!_node->IsLeafNode() || _node->Windows.Size > 0)) return;

	ImGui::DockBuilderRemoveNode(_dockspace);
	ImGui::DockBuilderAddNode(_dockspace, ImGuiDockNodeFlags_DockSpace);
	ImGui::DockBuilderSetNodeSize(_dockspace, ImGui::GetMainViewport()->WorkSize);

	ImGuiID _center = _dockspace;
	const ImGuiID _left = ImGui::DockBuilderSplitNode(_center, ImGuiDir_Left, 0.18f, nullptr, &_center);
	const ImGuiID _right = ImGui::DockBuilderSplitNode(_center, ImGuiDir_Right, 0.24f, nullptr, &_center);
	const ImGuiID _bottom = ImGui::DockBuilderSplitNode(_center, ImGuiDir_Down, 0.28f, nullptr, &_center);

	ImGui::DockBuilderDockWindow("Hierarchy", _left);
	ImGui::DockBuilderDockWindow("Inspector", _right);
	ImGui::DockBuilderDockWindow("Console", _bottom);
	ImGui::DockBuilderDockWindow("Content", _bottom);
	ImGui::DockBuilderDockWindow("Viewport", _center);
	ImGui::DockBuilderFinish(_dockspace);
}



// Shortcuts that work anywhere in the editor. The others are checked where they apply (menu, Viewport, Content).
void EditorLayer::HandleShortcuts()
{
	// The Curve Editor has its own undo, copy and paste while it has the focus.
	const bool _sceneKeys = !CurveEditorFocused() && !InputMappingEditorFocused();
	if (_sceneKeys && Shortcuts::Pressed("Undo"))
		context.history.Undo(context);
	if (_sceneKeys && (Shortcuts::Pressed("Redo") || Shortcuts::Pressed("Redo (second key)")))
		context.history.Redo(context);

	if (Shortcuts::Pressed("Play / Stop"))
	{
		if (context.playing) Stop(context);
		else Play(context);
	}
	if (Shortcuts::Pressed("Pause / Resume"))
		TogglePause(context);
	if (Shortcuts::Pressed("Next Frame"))
		StepFrame(context);
	if (Shortcuts::Pressed("History"))
		OpenHistoryWindow();
	if (Shortcuts::Pressed("Compile") && !IsCompiling())
		StartCompile();
	if (Shortcuts::Pressed("Open Solution"))
		OpenSolution();
	if (Shortcuts::Pressed("Package Game") && !IsCompiling())
		StartShip(context);

	if (_sceneKeys && Shortcuts::Pressed("Copy")) CopySelection(context);
	if (_sceneKeys && Shortcuts::Pressed("Paste")) PasteActors(context);
	if (_sceneKeys && Shortcuts::Pressed("Duplicate")) DuplicateSelection(context);

	// Delete in the Viewport (the Hierarchy checks its own focus).
	// Show Navigation: the P key, the Tools menu (it changes NavigationSystem::showNavigation) and the Settings window agree.
	if (NavigationSystem::showNavigation != appliedNavigation)
	{
		editorSettings.showNavigation = NavigationSystem::showNavigation;
		settingsDirty = true;
	}
	if (viewportHovered && !ImGui::GetIO().WantTextInput && Shortcuts::Pressed("Show Navigation"))
	{
		editorSettings.showNavigation = !editorSettings.showNavigation;
		settingsDirty = true;
	}
	NavigationSystem::showNavigation = editorSettings.showNavigation;
	appliedNavigation = editorSettings.showNavigation;

	if (viewportHovered && !viewport.measureTool && Shortcuts::Pressed("Delete Selection"))
		DeleteSelection(context);
}
