#pragma once
#include "Graphics/Window.h"
#include "Managers/LayerStack.h"
#include "Core/Settings.h"

namespace Krampus
{

	class LevelManager;
	class InputManager;
	class NetworkManager;
	class Mouse;

	/// <summary>
	/// Main engine class managing core runtime systems including the window, levels, inputs, and the game loop.
	/// </summary>
	class Engine
	{
		Bool						shouldClose = false;
		std::unique_ptr<LevelManager>	levelManager;
		std::unique_ptr<InputManager>	inputManager;
		std::unique_ptr<NetworkManager>	network;
		Window						window;
		std::unique_ptr<Mouse>			mouse;
		LayerStack					layerStack;
		EngineSettings				settings;
		Bool						levelPaused = false;
		Bool						gamePaused = false;
		Event<>::ListenerHandle		handle;

	public:
		/// <summary>
		/// Event triggered when the engine stops.
		/// </summary>
		Event<>						onEngineStop;
		
	public:
		/// <summary>
		/// Gets the LevelManager responsible for loading and switching levels.
		/// </summary>
		/// <returns>Pointer to the LevelManager.</returns>
		LevelManager* GetLevelManager()
		{
			return levelManager.get();
		}

		/// <summary>
		/// Gets the InputManager responsible for handling input events.
		/// </summary>
		/// <returns>Pointer to the InputManager.</returns>
		/// <summary>Hosting, joining, messages: see Network/NetworkManager.h.</summary>
		NetworkManager* GetNetwork()
		{
			return network.get();
		}

		InputManager* GetInputManager()
		{
			return inputManager.get();
		}

		/// <summary>
		/// Gets a reference to the main application window.
		/// </summary>
		/// <returns>Reference to the Window.</returns>
		Window& GetWindowRef()
		{
			return window;
		}

		/// <summary>
		/// Gets the stack of layers (level, UI, overlays...) updated, drawn and fed events each frame.
		/// </summary>
		/// <returns>Reference to the LayerStack.</returns>
		LayerStack& GetLayerStack()
		{
			return layerStack;
		}

		/// <summary>
		/// Freezes or resumes the level logic (actors, physics, HUD). The level is still drawn. Used by the editor outside of Play mode.
		/// </summary>
		void SetLevelPaused(const Bool& _paused)
		{
			levelPaused = _paused;
		}

		/// <summary>
		/// Pauses or resumes the game in Play (editor Pause button): no level update, no timers. Unlike SetLevelPaused, the game
		/// is still running (not edit mode): IsLevelPaused stays false.
		/// </summary>
		void SetGamePaused(const Bool& _paused)
		{
			gamePaused = _paused;
		}

		Bool IsGamePaused() const
		{
			return gamePaused;
		}

		/// <summary>
		/// Checks whether the level logic is frozen.
		/// </summary>
		Bool IsLevelPaused() const
		{
			return levelPaused;
		}

		/// <summary>
		/// Gets the settings (Logger, physics, time, window, audio), stored in Settings/EngineSettings.cfg.
		/// </summary>
		EngineSettings& GetSettings()
		{
			return settings;
		}

		/// <summary>
		/// Gets the Mouse input handler.
		/// </summary>
		/// <returns>Pointer to the Mouse instance.</returns>
		Mouse* GetMouse()
		{
			return mouse.get();
		}

		/// <summary>
		/// Constructs the Engine and initializes sub-managers and window.
		/// </summary>
		/// <param name="_hostWindow">Window owned by a host application (e.g. the editor). When null, the engine creates and owns its window.</param>
		Engine(sf::RenderWindow* _hostWindow = nullptr);

		/// <summary>
		/// Destructs the Engine and cleans up resources.
		/// </summary>
		~Engine();

		/// <summary>
		/// Starts the main engine loop.
		/// </summary>
		void Start();

		/// <summary>
		/// Signals the engine to quit the game loop.
		/// </summary>
		void QuitGame();

		/// <summary>
		/// Updates engine systems and polls window events for one iteration of the game loop.
		/// </summary>
		void Update();

		/// <summary>
		/// Runs one frame of the game loop (update, render, events). Lets a host application drive the loop.
		/// </summary>
		/// <returns>False when the engine wants to quit (window closed, QuitGame, or no level).</returns>
		Bool Tick();

		/// <summary>
		/// Shuts the engine down: unloads the level, closes the window (if it owns it) and stops the Logger.
		/// </summary>
		void Stop();
	};
}
