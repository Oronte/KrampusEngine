#include "EditorContext.h"
#include "EditorScene.h"
#include "EditorTheme.h"
#include "EditorWidgets.h"
#include "Scene/Scene.h"
#include <imgui.h>
#include <chrono>

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

using namespace Krampus;

// What keeps the work safe and easy to find again: autosave (and the question after a crash), recent scenes, notifications,
// and the name of the scene in the title of the window.

namespace
{
	constexpr size_t	MAX_RECENT_SCENES	= 10;
	constexpr double	TOAST_SECONDS		= 3.5;
	constexpr size_t	MAX_TOASTS			= 5;

	struct Toast
	{
		std::string		text;
		bool			error	= false;
		double			start	= 0.0;
	};

	struct SafetyState
	{
		std::vector<Toast>		toasts;
		bool					started			= false;	// the first frame (start of the editor) is done
		bool					askRecover		= false;	// the recovery question is shown
		std::string				recoverScene;
		std::string				recoverTime;
		bool					autoSaveOnDisk	= false;
		double					dirtySince		= -1.0;		// when the changes not autosaved yet began
		int						autoSavedChanges = -1;		// sceneChanges at the last autosave
		std::filesystem::path	lastRecent;
	} state;

	std::vector<std::filesystem::path> ReadRecent()
	{
		std::vector<std::filesystem::path> _scenes;
		std::ifstream _file(RECENT_SCENES_FILE);
		for (std::string _line; std::getline(_file, _line);)
			if (!_line.empty()) _scenes.emplace_back(_line);
		return _scenes;
	}

	void WriteRecent(const std::vector<std::filesystem::path>& _scenes)
	{
		std::error_code _error;
		std::filesystem::create_directories(RECENT_SCENES_FILE.parent_path(), _error);
		std::ofstream _file(RECENT_SCENES_FILE, std::ios::trunc);
		for (const std::filesystem::path& _scene : _scenes)
			_file << _scene.generic_string() << "\n";
	}

	void AddRecent(const std::filesystem::path& _scene)
	{
		std::vector<std::filesystem::path> _scenes = ReadRecent();
		std::erase(_scenes, _scene);
		_scenes.insert(_scenes.begin(), _scene);
		if (_scenes.size() > MAX_RECENT_SCENES) _scenes.resize(MAX_RECENT_SCENES);
		WriteRecent(_scenes);
	}

	std::string Now()
	{
		const std::time_t _time = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
		std::tm _local { };
		localtime_s(&_local, &_time);
		char _text[16];
		std::strftime(_text, sizeof(_text), "%H:%M", &_local);
		return _text;
	}

	void AutoSave(EditorContext& _context)
	{
		Level* _level = _context.GetLevel();
		if (!_level || !Cast<SceneLevel>(_level)) return;

		std::error_code _error;
		std::filesystem::create_directories(AUTOSAVE_PATH.parent_path(), _error);
		if (!Scene::Save(*_level, AUTOSAVE_PATH, true))
		{
			Notify("Autosave failed", true);
			return;
		}
		std::ofstream _info(AUTOSAVE_INFO, std::ios::trunc);
		_info << _context.scenePath.generic_string() << "\n" << Now() << "\n";
		state.autoSaveOnDisk = true;
		state.autoSavedChanges = _context.sceneChanges;
		LOG(VerbosityType::Log, "Editor: autosave to " + AUTOSAVE_PATH.generic_string());
		Notify("Autosaved");
	}

	void ReopenLastScene(EditorContext& _context)
	{
		const std::vector<std::filesystem::path> _recent = RecentScenes();
		if (_recent.empty() || _recent.front() == _context.scenePath) return;
		LOG_MSG("Editor: opening the last scene, " + _recent.front().generic_string() + " (Settings > Editor > reopenLastScene)");
		OpenScene(_context, _recent.front());
	}

	// At the start of the editor (not after a hot reload): an autosave still there means the last session did not end normally.
	void Start(EditorContext& _context, const bool& _reopenLastScene)
	{
		std::error_code _error;
		state.autoSaveOnDisk = std::filesystem::exists(AUTOSAVE_PATH, _error);
		if (IsHotReloading()) return;

		if (state.autoSaveOnDisk)
		{
			std::ifstream _info(AUTOSAVE_INFO);
			std::getline(_info, state.recoverScene);
			std::getline(_info, state.recoverTime);
			state.askRecover = true;
			return;
		}
		if (_reopenLastScene) ReopenLastScene(_context);
	}

	void DrawRecoverQuestion(EditorContext& _context, const bool& _reopenLastScene)
	{
		if (!ImGui::IsPopupOpen("Recover unsaved changes")) ImGui::OpenPopup("Recover unsaved changes");
		if (!ImGui::BeginPopupModal("Recover unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

		const std::string _scene = state.recoverScene.empty() ? std::string("a scene never saved") : "\"" + std::filesystem::path(state.recoverScene).stem().string() + "\"";
		ImGui::TextUnformatted("The editor did not close normally last time.");
		ImGui::Text("The unsaved changes of %s were autosaved%s%s.", _scene.c_str(), state.recoverTime.empty() ? "" : " at ", state.recoverTime.c_str());

		if (ImGui::Button("Recover"))
		{
			_context.history.Clear();
			_context.selected = nullptr;
			_context.selectedWidget = nullptr;
			_context.scenePath = state.recoverScene;
			_context.sceneChanges = 1;	// not saved: Save puts them back in the scene file
			_context.savedChanges = 0;
			Scene::Open(*_context.engine, AUTOSAVE_PATH.generic_string());
			LOG_MSG("Editor: unsaved changes recovered from the autosave (" + AUTOSAVE_PATH.generic_string() + ")");
			Notify("Changes recovered: save the scene to keep them");
			state.askRecover = false;
			ImGui::CloseCurrentPopup();
		}
		EditorUI::Tooltip("Opens the autosaved scene. Its changes are not in the scene file yet: save it (Ctrl+S) to keep them.");
		ImGui::SameLine();
		if (ImGui::Button("Discard"))
		{
			state.askRecover = false;
			DeleteAutoSave();
			state.autoSaveOnDisk = false;
			LOG_MSG("Editor: autosave discarded");
			if (_reopenLastScene) ReopenLastScene(_context);
			ImGui::CloseCurrentPopup();
		}
		EditorUI::Tooltip("Deletes the autosave: those changes are lost for good.");
		ImGui::EndPopup();
	}

	// "Krampus Engine - Project | Scene *": the host sets the first part, the module adds the scene.
	void UpdateTitle(EditorContext& _context, void* _nativeWindow)
	{
		const HWND _window = static_cast<HWND>(_nativeWindow);
		wchar_t _text[512] = L"";
		GetWindowTextW(_window, _text, 512);
		std::wstring _current = _text;
		std::wstring _base = _current.substr(0, _current.find(L" | "));

		const std::string _scene = (_context.scenePath.empty() ? std::string("Untitled scene") : _context.scenePath.stem().string()) + (_context.SceneDirty() ? " *" : "");
		const std::wstring _wanted = _base + L" | " + std::filesystem::path(_scene).wstring();
		if (_wanted != _current) SetWindowTextW(_window, _wanted.c_str());
	}
}

void Krampus::Notify(const std::string& _text, const bool& _error)
{
	state.toasts.push_back({ _text, _error, ImGui::GetTime() });
	if (state.toasts.size() > MAX_TOASTS) state.toasts.erase(state.toasts.begin());
}

void Krampus::DrawNotifications()
{
	const double _now = ImGui::GetTime();
	std::erase_if(state.toasts, [_now](const Toast& _toast) { return _now - _toast.start > TOAST_SECONDS; });

	const ImGuiViewport* _viewport = ImGui::GetMainViewport();
	const float _margin = 12.f;
	float _bottom = _viewport->WorkPos.y + _viewport->WorkSize.y - _margin;
	const ImGuiWindowFlags _flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing
		| ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking;

	int _index = 0;
	for (auto _it = state.toasts.rbegin(); _it != state.toasts.rend(); ++_it, ++_index)	// newest at the bottom
	{
		const double _left = TOAST_SECONDS - (_now - _it->start);
		const float _alpha = static_cast<float>(std::clamp(std::min(_left / 0.5, (_now - _it->start) / 0.15), 0.0, 1.0));	// fades in and out
		ImGui::SetNextWindowPos(ImVec2(_viewport->WorkPos.x + _viewport->WorkSize.x - _margin, _bottom), ImGuiCond_Always, ImVec2(1.f, 1.f));
		ImGui::SetNextWindowViewport(_viewport->ID);
		ImGui::PushStyleVar(ImGuiStyleVar_Alpha, _alpha);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.f, 8.f));
		const std::string _name = "##notification" + std::to_string(_index);
		if (ImGui::Begin(_name.c_str(), nullptr, _flags))
		{
			if (_it->error) ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Get(EditorTheme::Custom::ConsoleError));
			ImGui::TextUnformatted(_it->text.c_str());
			if (_it->error) ImGui::PopStyleColor();
			_bottom -= ImGui::GetWindowHeight() + 6.f;
		}
		ImGui::End();
		ImGui::PopStyleVar(2);
	}
}

void Krampus::DeleteAutoSave()
{
	if (state.askRecover) return;	// closed before answering: the question comes back next time
	std::error_code _error;
	std::filesystem::remove(AUTOSAVE_PATH, _error);
	std::filesystem::remove(AUTOSAVE_INFO, _error);
}

std::vector<std::filesystem::path> Krampus::RecentScenes()
{
	std::vector<std::filesystem::path> _scenes = ReadRecent();
	std::error_code _error;
	std::erase_if(_scenes, [&_error](const std::filesystem::path& _scene) { return !std::filesystem::exists(_scene, _error); });
	return _scenes;
}

void Krampus::ClearRecentScenes()
{
	WriteRecent({ });
	state.lastRecent.clear();
}

void Krampus::UpdateSceneSafety(EditorContext& _context, void* _nativeWindow, const int& _autoSaveMinutes, const bool& _reopenLastScene)
{
	if (!state.started)
	{
		state.started = true;
		Start(_context, _reopenLastScene);
	}
	if (state.askRecover) DrawRecoverQuestion(_context, _reopenLastScene);

	// Recent scenes: every scene the editor works on (opened, saved as, reopened) goes to the top of the list.
	if (!_context.scenePath.empty() && _context.scenePath != state.lastRecent)
	{
		state.lastRecent = _context.scenePath;
		AddRecent(_context.scenePath);
	}

	// Autosave: the changes not saved yet are copied every few minutes; once saved (or dropped) the copy goes.
	const double _now = ImGui::GetTime();
	if (!_context.SceneDirty())
	{
		state.dirtySince = -1.0;
		state.autoSavedChanges = -1;
		if (state.autoSaveOnDisk && !state.askRecover)
		{
			DeleteAutoSave();
			state.autoSaveOnDisk = false;
		}
	}
	else if (_context.sceneChanges != state.autoSavedChanges)
	{
		if (state.dirtySince < 0.0) state.dirtySince = _now;
		if (_autoSaveMinutes > 0 && !_context.playing && !state.askRecover && _now - state.dirtySince >= _autoSaveMinutes * 60.0)
		{
			AutoSave(_context);
			state.dirtySince = -1.0;
		}
	}

	if (_nativeWindow) UpdateTitle(_context, _nativeWindow);
}
