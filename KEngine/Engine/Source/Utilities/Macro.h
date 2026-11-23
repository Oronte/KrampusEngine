#pragma once

// STL
#include <iostream>
#include <fstream>
#include <string>
#include <algorithm>
#include <functional>
#include <typeindex>
#include <typeinfo>
#include <exception>
#include <random>
#include <filesystem>
#include <any>
#include <thread>
#include <mutex>
#include <format>
#include <limits>
#include <type_traits>
#include <utility>
#include <cstddef>
#include <memory>
#include <cmath>
#include <cassert>

// Collections
#include <vector>
#include <list>
#include <queue>
#include <map>
#include <set>

// SFML
#include "SFML/Graphics.hpp"
#include "SFML/Window.hpp"
#include "SFML/System.hpp"
#include "SFML/Audio.hpp"
#include "SFML/Network.hpp"

// Krampus
#include "Utilities/System/Types/Types.h"
#include "Utilities/System/Printable.h"

#define DEBUG_INFO		std::string("(File : " + std::filesystem::path(__FILE__).filename().string() + " | Func : " + __func__ + " | Line : " + std::to_string(__LINE__) + ")")
#define NAME_OF(_name)	#_name
#define PROJECT_ROOT	std::string(PROJECT_ROOT_DIR)
// Next to Content/ (the game): Settings/ = the settings files (EngineSettings.cfg, GameplayTags.cfg; only those go in a package's
// pak, AssetPack::BuildPak) and the editor's preferences (Settings/Editor); Saved/ = what the engine writes as it runs (Logs,
// Crashes, Screenshots, SaveGames, the editor's work files): all but SaveGames can be deleted. The engine's own assets are in KEngine/Content.
#ifdef SHIP
#define CONTENT_PATH	std::string("Content/")		// a shipped game finds Content next to its exe (the exe moves to its own folder at start)
#define SETTINGS_PATH	std::string("Settings/")
#define SAVED_PATH		std::string("Saved/")
#else
#define CONTENT_PATH	PROJECT_ROOT + "/Content/"
#define SETTINGS_PATH	PROJECT_ROOT + "/Settings/"
#define SAVED_PATH		PROJECT_ROOT + "/Saved/"
#endif

/// Pixels per meter between the SFML world and Box2D.
inline constexpr float PX_TO_M = 100.f;
