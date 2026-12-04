#include "EditorContext.h"
#include "EditorScene.h"
#include "Scene/Scene.h"

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

using namespace Krampus;

// When the game is rebuilt the host reloads the module and the level would come back as the first scene: the scene being edited
// is saved just before the reload (with what was not saved yet) and opened again right after.

bool Krampus::IsHotReloading()
{
	return GetEnvironmentVariableW(L"KRAMPUS_HOT_RELOAD", nullptr, 0) > 0;
}

void Krampus::SaveSession(EditorContext& _context)
{
	Level* _level = _context.GetLevel();
	if (!_level || !Cast<SceneLevel>(_level)) return;

	std::error_code _error;
	std::filesystem::create_directories(RELOAD_BACKUP_PATH.parent_path(), _error);

	bool _saved = false;
	if (_context.playing && _context.hasSnapshot)
		_saved = std::filesystem::copy_file(PLAY_SNAPSHOT_PATH, RELOAD_BACKUP_PATH, std::filesystem::copy_options::overwrite_existing, _error);	// reload during Play: back to the edited scene
	else if (!_context.playing)
		_saved = Scene::Save(*_level, RELOAD_BACKUP_PATH);
	if (!_saved) return;

	std::ofstream _file(SESSION_FILE, std::ios::trunc);
	_file << _context.scenePath.generic_string() << "\n"
		<< _context.cameraCenter.x << " " << _context.cameraCenter.y << " " << _context.cameraZoom << "\n"	// the editor camera survives too
		<< (_context.SceneDirty() ? 1 : 0) << "\n";	// and the fact that the scene has unsaved changes (asked again before closing)
}

void Krampus::RestoreSession(EditorContext& _context)
{
	if (!IsHotReloading()) return;
	if (!std::filesystem::exists(RELOAD_BACKUP_PATH) || !std::filesystem::exists(SESSION_FILE)) return;

	std::ifstream _file(SESSION_FILE);
	std::string _scene;
	std::getline(_file, _scene);

	float _x = 0.f, _y = 0.f, _zoom = 1.f;
	if (_file >> _x >> _y >> _zoom)
	{
		_context.cameraCenter = FVector2(_x, _y);
		_context.cameraZoom = _zoom;
		_context.cameraReady = true;
	}
	int _dirty = 0;
	if (_file >> _dirty && _dirty)
	{
		_context.sceneChanges = 1;
		_context.savedChanges = 0;
	}

	_context.scenePath = _scene;
	Scene::Open(*_context.engine, RELOAD_BACKUP_PATH.generic_string());
	Notify("Game reloaded");
	LOG_MSG("Game reloaded: scene " + (_scene.empty() ? std::string("(not saved)") : _scene) + " restored with its unsaved changes.");
}

namespace
{
	// A file the editor makes as it works (Saved/Editor: _undo, _play_snapshot.ka7, session.txt...), not a preference (Settings/Editor).
	bool IsEditorWorkFile(const std::filesystem::path& _path)
	{
		const std::string _name = _path.filename().string();
		return _name.rfind('_', 0) == 0 || _name == "session.txt";
	}

	// Moves every file and folder of _directory with _where(entry) (an empty path = stays), then removes _directory if it is
	// empty. What is already at the target wins: the old one is dropped.
	template<typename Where>
	int MoveFolder(const std::filesystem::path& _directory, const Where& _where)
	{
		std::error_code _error;
		if (!std::filesystem::is_directory(_directory, _error)) return 0;

		std::vector<std::filesystem::path> _old;	// listed first: the folder is changed while it is walked otherwise
		for (const std::filesystem::directory_entry& _entry : std::filesystem::directory_iterator(_directory, _error))
			_old.push_back(_entry.path());

		int _moved = 0;
		for (const std::filesystem::path& _path : _old)
		{
			const std::filesystem::path _target = _where(_path);
			if (_target.empty()) continue;
			if (std::filesystem::exists(_target, _error))
			{
				std::filesystem::remove_all(_path, _error);
				continue;
			}
			std::filesystem::create_directories(_target.parent_path(), _error);
			std::filesystem::rename(_path, _target, _error);
			if (!_error) ++_moved;
		}
		if (std::filesystem::is_empty(_directory, _error))
			std::filesystem::remove(_directory, _error);
		if (_moved > 0)
			LOG_MSG("Editor: " + std::to_string(_moved) + " file(s) moved out of " + _directory.generic_string());
		return _moved;
	}
}

void Krampus::MoveOldEditorFiles()
{
	std::error_code _error;
	std::filesystem::create_directories(EDITOR_DATA_DIRECTORY, _error);
	std::filesystem::create_directories(EDITOR_SAVED_DIRECTORY, _error);

	const auto _editorFile = [](const std::filesystem::path& _path)
	{
		return (IsEditorWorkFile(_path) ? EDITOR_SAVED_DIRECTORY : EDITOR_DATA_DIRECTORY) / _path.filename();
	};

	// Content/Editor, Content/_internal/Editor (older versions): the newest comes first in OLD_EDITOR_DATA_DIRECTORIES, so its files win.
	for (const std::filesystem::path& _oldDirectory : OLD_EDITOR_DATA_DIRECTORIES)
		MoveFolder(_oldDirectory, _editorFile);

	// The work files once kept with the preferences in Settings/Editor.
	MoveFolder(EDITOR_DATA_DIRECTORY, [](const std::filesystem::path& _path)
	{
		return IsEditorWorkFile(_path) ? EDITOR_SAVED_DIRECTORY / _path.filename() : std::filesystem::path();
	});

	// Settings/Logs (older versions): the logs go to Saved/Logs, the crash reports to Saved/Crashes.
	MoveFolder("Settings/Logs", [](const std::filesystem::path& _path)
	{
		return _path.filename() == "Crashes" ? std::filesystem::path("Saved/Crashes") : std::filesystem::path("Saved/Logs") / _path.filename();
	});

	// Content/_internal held nothing but the editor's folder.
	if (std::filesystem::is_directory("Content/_internal", _error) && std::filesystem::is_empty("Content/_internal", _error))
		std::filesystem::remove("Content/_internal", _error);
}
