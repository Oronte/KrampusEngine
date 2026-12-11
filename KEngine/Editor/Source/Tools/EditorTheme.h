#pragma once
#include <imgui.h>
#include <filesystem>

namespace Krampus
{

	/// <summary>
	/// The look of the editor: every color of the Dear ImGui style (windows, buttons, tabs, text...) plus the ones the editor draws itself
	/// (Console lines, gizmo, Viewport background), the sizes (rounding, padding) and the font.
	/// Colors are edited in Settings > Colors and stored in Settings/Editor/Theme.cfg.
	/// </summary>
	namespace EditorTheme
	{
		enum class Custom
		{
			Background,		// behind the docked windows
			Selection,		// selected tool button
			ConsoleLog,
			ConsoleMessage,
			ConsoleWarning,
			ConsoleError,
			ConsoleFatal,
			GizmoX,
			GizmoY,
			GizmoFree,
			GizmoRing,
			PlayMode,		// menu bar, Stop button and Viewport border while the game runs
			PlayButton,		// the Play button
			Curve,			// the curves of the Curve Editor and their previews
			Grid,			// lines of the Viewport grid
			Hover,			// outline of the actor under the mouse in the Viewport
			Guide,			// smart guides, snapping marks and distances in the Viewport
			Measure,		// measuring tool of the Viewport
			NotifySuccess,	// text of the notifications of something that worked (Scene saved, Compile OK)
			OutlinerFolder,	// the folders of the World Outliner that have no color of their own
			OutlinerMatch,	// the letters of a name that the World Outliner search found
			ContentFolder,	// Content browser: the color of each type of asset (icon, type strip, filters)
			ContentScene,
			ContentScript,
			ContentTexture,
			ContentAudio,
			ContentFont,
			ContentAnimation,
			ContentShader,
			ContentShape,
			ContentInput,
			ContentOther,	// data assets and files of no known type
			Count
		};

		std::filesystem::path GetPath();

		/// <summary>Reads Theme.cfg (missing: the Krampus Dark theme) and applies it to ImGui. Needs an ImGui context.</summary>
		void Load();

		/// <returns>False if the file could not be written.</returns>
		bool Save();

		/// <summary>The colors of the Krampus Dark theme (the default one).</summary>
		void ApplyKrampusDark();

		/// <summary>
		/// Sizes of the interface (rounding, padding, spacing) for this interface scale. Called again when Settings > Editor > uiScale changes.
		/// </summary>
		void ApplyStyle(const float& _scale);

		/// <summary>
		/// Loads the font of the editor (Segoe UI, with the icons of EditorIcons.h) at this interface scale: sharp at any size,
		/// unlike a scaled bitmap font. Falls back on the ImGui font when Windows has none. Call it between two frames.
		/// </summary>
		void LoadFonts(const float& _scale);

		/// <returns>_symbol (UTF-8 from Segoe UI Symbol) when the font has it, else _fallback. New code: Icons::Get (EditorIcons.h).</returns>
		const char* Symbol(const char* _symbol, const char* _fallback);

		/// <returns>A color the editor draws itself.</returns>
		ImVec4 Get(const Custom& _color);
		ImU32 GetU32(const Custom& _color);

		/// <returns>The color lightened, for an element under the mouse.</returns>
		ImU32 Lighten(const ImU32& _color);

		/// <returns>The color darkened.</returns>
		ImU32 Darken(const ImU32& _color);

		/// <summary>The Colors page of the Settings window. Returns true when a color changed.</summary>
		bool DrawSettingsPage();
	}
}
