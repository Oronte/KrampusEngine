#pragma once
#include "EditorContext.h"
#include <imgui.h>

namespace Krampus
{
	enum class ThumbnailLoad
	{
		Now,	// loaded at once (an editor that needs its picture)
		Budget,	// a few loads a frame at most, nullptr meanwhile (a grid of many pictures)
	};

	/// <summary>
	/// Picture of an image file, loaded the first time it is asked for and kept while the memory budget allows (big files and unreadable
	/// ones give nullptr). Shared by the Content browser, the asset pickers and the editors. Use the pointer during this frame only.
	/// </summary>
	sf::Texture* ThumbnailOf(const std::filesystem::path& _path, const ThumbnailLoad& _load = ThumbnailLoad::Now);

	/// <returns>True when the picture has not been tried yet (Budget mode: it is coming).</returns>
	bool IsThumbnailPending(const std::filesystem::path& _path);

	/// <summary>Forgets the picture of a file that changed or went away (it is reloaded when asked again). Safe during a frame.</summary>
	void InvalidateThumbnail(const std::filesystem::path& _path);

	/// <returns>The handle ImGui::Image needs for a texture.</returns>
	ImTextureID TextureId(const sf::Texture& _texture);

	/// <summary>
	/// Frees every picture at once. Only when nothing drawn this frame uses them: before the module is unloaded (OnDetach).
	/// </summary>
	void ClearThumbnails();
}
