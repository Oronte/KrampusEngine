#pragma once

// The pages of the two settings windows, in order (SettingsWindow.cpp draws them, the Settings menu lists them).
// Project Settings: what the game is and does (Settings/EngineSettings.cfg, the .kproject, the open scene).
// Editor Preferences: how this editor looks and behaves for you (Settings/Editor/).
namespace Krampus::SettingsPages
{
	constexpr const char* PROJECT[] = { "Project", "Display", "Physics", "Time", "Audio", "Input", "Network", "Gameplay Tags", "Logging",
		"Startup and Packaging", "Current Scene", "Plugins" };
	constexpr const char* EDITOR[] = { "General", "Viewport", "World Outliner", "Inspector", "Console", "Shortcuts", "Colors" };
}
