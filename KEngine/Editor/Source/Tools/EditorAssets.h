#pragma once
#include "EditorContext.h"
#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

// The files of Content seen from the rest of the editor: drag and drop from the Content browser, and opening a file in its editor.
namespace Krampus
{
	/// <summary>ImGui payload of a file dragged from the Content browser: its path ("Content/Characters/Hero.png"), ending with a 0.</summary>
	inline constexpr const char* DRAG_ASSET = "KRAMPUS_CONTENT";

	/// <summary>Opens a file of Content in its editor (scene, script, animation, shape, curve...), or with Windows.</summary>
	void OpenAsset(EditorContext& _context, const std::filesystem::path& _file);

	/// <summary>
	/// Call right after an item: makes it a drop target for files of Content with one of _extensions (lower case, with the dot).
	/// </summary>
	/// <returns>True on the frame a matching file is dropped; _name is then its name (ContentPath::AssetNameOf).</returns>
	bool AcceptAssetDrop(std::string& _name, std::initializer_list<const char*> _extensions);
	bool AcceptAssetDrop(std::string& _name, const std::vector<std::string>& _extensions);

	/// <summary>A button with the name of the file (a list of the files of that kind on click), and Edit to open it.</summary>
	/// <param name="_extension">".kanim"...: the kind listed. _name has no extension.</param>
	/// <returns>True when another file was picked.</returns>
	bool DrawFilePicker(EditorContext& _context, const char* _label, std::string& _name, const char* _extension, const char* _emptyChoice);

	/// <summary>
	/// What a file dropped in the level makes, at _position (world): a picture or a shape a sprite actor, an animation or a graph an
	/// animated sprite actor, a sound a sound actor (an undo step, selected). A scene opens instead.
	/// </summary>
	/// <returns>The new actor, or nullptr (a scene, or a kind of file that makes no actor: a warning).</returns>
	Actor* SpawnFromAsset(EditorContext& _context, const std::filesystem::path& _file, const FVector2& _position);

	/// <returns>The file being dragged from the Content browser, or an empty path.</returns>
	std::filesystem::path DraggedAsset();

	/// <returns>The file or folder selected in the Content browser (empty when none).</returns>
	std::filesystem::path SelectedContentFile();

	/// <summary>The Content browser opens the folder of _file and selects it (next frame), and takes the focus.</summary>
	void ShowInContentBrowser(const std::filesystem::path& _file);
}
