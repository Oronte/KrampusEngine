#include "Network/NetworkManager.h"
#include "EditorContext.h"
#include "EditorScene.h"
#include "Scene/Scene.h"
#include "Managers/LevelManager.h"
#include "Managers/InputManager.h"

using namespace Krampus;

void Krampus::Play(EditorContext& _context)
{
	if (_context.playing) return;

	LOG_MSG("Editor: Play");

	// Whatever the game does while it runs, Stop gets the scene back as it is now.
	_context.hasSnapshot = false;
	if (Level* _level = _context.GetLevel())
	{
		if (Cast<SceneLevel>(_level))
		{
			std::filesystem::create_directories(PLAY_SNAPSHOT_PATH.parent_path());
			_context.hasSnapshot = Scene::Save(*_level, PLAY_SNAPSHOT_PATH);
		}
	}

	_context.playing = true;
	_context.engine->SetLevelPaused(false);
	_context.engine->SetGamePaused(false);
}

void Krampus::TogglePause(EditorContext& _context)
{
	if (!_context.playing) return;
	const bool _paused = !_context.engine->IsGamePaused();
	_context.engine->SetGamePaused(_paused);
	_context.stepFrame = false;
	LOG_MSG(_paused ? "Editor: game paused" : "Editor: game resumed");
}

void Krampus::StepFrame(EditorContext& _context)
{
	if (!_context.playing) return;
	_context.engine->SetGamePaused(false);	// for the next frame only: EditorLayer::OnUpdate pauses again after it
	_context.stepFrame = true;
}

void Krampus::Stop(EditorContext& _context)
{
	if (!_context.playing) return;

	LOG_MSG("Editor: Stop (the scene goes back to how it was before Play)");

	_context.playing = false;
	_context.stepFrame = false;
	_context.engine->SetGamePaused(false);
	_context.engine->SetLevelPaused(true);
	_context.engine->GetNetwork()->Disconnect();	// the network game ends with the play session
	_context.engine->GetInputManager()->ResetPlayers();	// contexts the game added end with it too
	_context.Select(nullptr);	// the whole selection: the level is replaced
	_context.selectedWidget = nullptr;

	// The level is swapped at the start of the next frame.
	if (_context.hasSnapshot)
		_context.engine->GetLevelManager()->SetLevel<SceneLevel>()->SetScenePath(PLAY_SNAPSHOT_PATH);
	else
		_context.engine->GetLevelManager()->ReloadLevel(); // level built by code: start it again

	_context.hasSnapshot = false;
}
