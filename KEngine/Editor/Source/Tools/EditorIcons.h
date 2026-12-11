#pragma once
#include <string>

// The icons of the editor: Segoe Fluent Icons (Windows 11), or Segoe MDL2 Assets (Windows 10, same code points), loaded from
// Windows with the text font (EditorTheme::LoadFonts), never shipped with the engine. One action keeps one icon everywhere:
// take it from here, never write a code point in a panel. Icons::Get gives a text instead when Windows has neither font.
// The code points: https://learn.microsoft.com/windows/apps/design/style/segoe-fluent-icons-font
namespace Krampus::Icons
{

	// Game
	constexpr const char* Play           = "\xEE\x9D\xA8";	// U+E768, the Play button
	constexpr const char* Stop           = "\xEE\x9C\x9A";	// U+E71A, the Stop button
	constexpr const char* Pause          = "\xEE\x9D\xA9";	// U+E769, Pause / Resume
	constexpr const char* NextFrame      = "\xEE\xA2\x93";	// U+E893, Next Frame

	// Files and builds
	constexpr const char* Save           = "\xEE\x9D\x8E";	// U+E74E, Save Scene
	constexpr const char* Compile        = "\xEE\xA4\x8F";	// U+E90F, Compile
	constexpr const char* Package        = "\xEF\x85\x98";	// U+F158, Package Game
	constexpr const char* Code           = "\xEE\xA5\x83";	// U+E943, Open Solution
	constexpr const char* Folder         = "\xEE\xA2\xB7";	// U+E8B7, a folder
	constexpr const char* Settings       = "\xEE\x9C\x93";	// U+E713, settings, logic
	constexpr const char* Search         = "\xEE\x9C\xA1";	// U+E721, a search field
	constexpr const char* Clear          = "\xEE\x9C\x91";	// U+E711, clear, close

	// Viewport tools
	constexpr const char* Select         = "\xEE\xA2\xB0";	// U+E8B0, select tool
	constexpr const char* Transform      = "\xEE\xA2\xB3";	// U+E8B3, move + rotate + scale tool
	constexpr const char* Move           = "\xEE\x9F\x82";	// U+E7C2, move tool
	constexpr const char* Rotate         = "\xEE\x9E\xAD";	// U+E7AD, rotate tool, rotation snap
	constexpr const char* Scale          = "\xEE\x9D\x80";	// U+E740, scale tool, scale snap
	constexpr const char* Pivot          = "\xEE\x9E\xB7";	// U+E7B7, pivot mode
	constexpr const char* Grid           = "\xEE\xA0\x8A";	// U+E80A, grid
	constexpr const char* ObjectSnap     = "\xEE\x9C\x9B";	// U+E71B, object snapping
	constexpr const char* Guides         = "\xEE\xA3\xA3";	// U+E8E3, smart guides
	constexpr const char* Show           = "\xEE\x9E\xB3";	// U+E7B3, visible, the Show menu
	constexpr const char* Hidden         = "\xEE\xB4\x9A";	// U+ED1A, hidden
	constexpr const char* Isolate        = "\xEE\x9C\x9C";	// U+E71C, isolation
	constexpr const char* PixelPerfect   = "\xEE\xA2\xA9";	// U+E8A9, pixel perfect
	constexpr const char* Measure        = "\xEE\xB5\x9E";	// U+ED5E, measuring tool
	constexpr const char* Focus          = "\xEE\x9C\x9E";	// U+E71E, focus on the selection
	constexpr const char* Bookmark       = "\xEE\x9C\xB4";	// U+E734, camera bookmarks
	constexpr const char* Resolution     = "\xEE\x9F\xB4";	// U+E7F4, resolution preview
	constexpr const char* Immersive      = "\xEE\xA6\xA6";	// U+E9A6, immersive Viewport
	constexpr const char* Lock           = "\xEE\x9C\xAE";	// U+E72E, locked
	constexpr const char* Unlock         = "\xEE\x9E\x85";	// U+E785, unlocked

	// Actors (Hierarchy, Viewport billboards)
	constexpr const char* Actor          = "\xEE\xA8\xBB";	// U+EA3B, an actor
	constexpr const char* Camera         = "\xEE\x9C\xA2";	// U+E722, a camera
	constexpr const char* Light          = "\xEE\x9C\x86";	// U+E706, a light
	constexpr const char* Sound          = "\xEE\x9D\xA7";	// U+E767, a sound
	constexpr const char* Effect         = "\xEE\x9E\x94";	// U+E794, particles, effects
	constexpr const char* Sprite         = "\xEE\xAE\x9F";	// U+EB9F, a sprite
	constexpr const char* Spawn          = "\xEE\x9F\x81";	// U+E7C1, a spawn point
	constexpr const char* Star           = "\xEE\x9C\xB5";	// U+E735, a star

	// States
	constexpr const char* Info           = "\xEE\xA5\x86";	// U+E946, information
	constexpr const char* Success        = "\xEE\xA4\xB0";	// U+E930, success
	constexpr const char* Warning        = "\xEE\x9E\xBA";	// U+E7BA, warning
	constexpr const char* Error          = "\xEE\x9E\x83";	// U+E783, error

	// Console
	constexpr const char* Filter         = "\xEE\x9C\x9C";	// U+E71C, filters
	constexpr const char* Copy           = "\xEE\xA3\x88";	// U+E8C8, copy
	constexpr const char* More           = "\xEE\x9C\x92";	// U+E712, more actions (overflow menu)
	constexpr const char* Down           = "\xEE\x9D\x8B";	// U+E74B, go to the newest, auto-scroll
	constexpr const char* Delete         = "\xEE\x9D\x8D";	// U+E74D, clear the Console
	constexpr const char* List           = "\xEE\xA3\xBD";	// U+E8FD, view mode

	// Content browser
	constexpr const char* Back           = "\xEE\x9C\xAB";	// U+E72B, back in the history
	constexpr const char* Forward        = "\xEE\x9C\xAA";	// U+E72A, forward in the history
	constexpr const char* Up             = "\xEE\x9D\x8A";	// U+E74A, the parent folder
	constexpr const char* Add            = "\xEE\x9C\x90";	// U+E710, add, create
	constexpr const char* GridView       = "\xEF\x83\xA2";	// U+F0E2, tiles view
	constexpr const char* Details        = "\xEE\xA2\xBC";	// U+E8BC, details view (columns)
	constexpr const char* Sources        = "\xEE\xA2\xA0";	// U+E8A0, show the sources panel
	constexpr const char* History        = "\xEE\xA0\x9C";	// U+E81C, the files opened lately
	constexpr const char* Collection     = "\xEE\xA3\xB1";	// U+E8F1, a collection of assets
	constexpr const char* Pin            = "\xEE\x9C\x98";	// U+E718, pin (the Content Drawer stays open)

	/// <returns>_icon when the icon font is loaded, else _fallback (a short text such as "Grid").</returns>
	const char* Get(const char* _icon, const char* _fallback);

	/// <returns>The icon named _name ("Rotate", "Sound": the names above), "" for an unknown name or without the icon font. For icons named in data (reflection).</returns>
	const char* Find(const std::string& _name);

	/// <returns>"icon  text" for a button or a menu, or the text alone when the icon font is missing.</returns>
	std::string Label(const char* _icon, const std::string& _text);
}
