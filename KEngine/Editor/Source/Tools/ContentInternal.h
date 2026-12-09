#pragma once
#include <imgui.h>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
#include "EditorAssets.h"

// What the files ContentPanel*.cpp share (the Content browser is split in several files to stay readable).
namespace Krampus::ContentInternal
{
	enum class Kind { Folder, Scene, Script, Texture, Audio, Font, Shape, Curve, Shader, InputAction, InputContext, Animation, AnimationGraph, Particles, Material, Data, Other };

	inline constexpr const char* DRAG_CONTENT = DRAG_ASSET;

	// The Assets menu of the menu bar (ContentMenu.cpp) and the Content browser: the browser copies what it shows each frame, the menu
	// leaves requests that the browser does at its next frame (it owns the windows that ask for a name or a confirmation).
	struct MenuRequests
	{
		int						createKind	= -1;	// index in NewAssetKinds
		bool					newFolder	= false;
		bool					newScript	= false;
		bool					rename		= false;
		bool					remove		= false;
		std::filesystem::path	openFolder;
		std::filesystem::path	selectFile;	// opens its folder and selects it (ShowInContentBrowser)
	};
	inline MenuRequests				g_menuRequests;
	inline std::filesystem::path	g_shownFolder;
	inline std::filesystem::path	g_selectedEntry;

	// A move asked by a drop (tile or folder tree), done after the lists are drawn.
	inline std::filesystem::path g_moveSource;
	inline std::filesystem::path g_moveFolder;

	// ContentIcons.cpp: what a file is and how it is drawn
	bool IsIdentifier(const std::string& _name);
	void OpenWithSystem(const std::filesystem::path& _path);
	void ShowInExplorer(const std::filesystem::path& _path);
	std::string LowerExtension(const std::filesystem::path& _path);
	std::string AssetNameOf(const std::filesystem::path& _file, const char* _folder);
	std::string ShaderNameOf(const std::filesystem::path& _file);
	std::string ShapeNameOf(const std::filesystem::path& _file);
	std::string CurveNameOf(const std::filesystem::path& _file);
	// "Vehicle/Throttle" for Content/Input/Vehicle/Throttle.kinputaction: the name the Input Mapping Editor uses.
	std::string InputNameOf(const std::filesystem::path& _file);
	Kind KindOf(const std::filesystem::directory_entry& _entry);
	const char* NameOfKind(const Kind& _kind);
	void DrawIcon(ImDrawList* _draw, const ImVec2& _min, const ImVec2& _max, const std::filesystem::directory_entry& _entry, const Kind& _kind, const bool& _hovered);
	std::string FileSizeText(const std::filesystem::directory_entry& _entry);

	// ContentFiles.cpp: what can be done to the files (create, delete, rename, move, import)
	std::filesystem::path NewFolderIn(const std::filesystem::path& _parent);
	bool HasSubfolder(const std::filesystem::path& _path);
	bool CanDelete(const std::filesystem::path& _path);
	std::vector<std::filesystem::path> FilesToDelete(const std::filesystem::path& _path);
	bool MoveToRecycleBin(const std::vector<std::filesystem::path>& _files);
	bool IsScriptFile(const std::filesystem::path& _path);
	std::string RenameEntry(const std::filesystem::path& _path, const std::string& _newName, std::filesystem::path& _result);
	std::string MoveEntry(const std::filesystem::path& _source, const std::filesystem::path& _folder);
	std::string PrintablePath(const std::filesystem::path& _path);
	std::vector<std::filesystem::path> ImportDropped(const std::vector<std::filesystem::path>& _paths, const std::filesystem::path& _folder);

	bool ValidFileName(const std::string& _name);

	// ContentCreate.cpp: Create > ... in the right click menu
	struct NewAsset
	{
		const char*		label;
		const char*		extension;
		const char*		defaultName;
		const char*		tooltip;
		std::function<bool(const std::filesystem::path& _file, const std::string& _name)>	create;	// writes the default content
	};
	const std::vector<NewAsset>& NewAssetKinds();
	/// <summary>"NewShape", else "NewShape2"...: a name no file of the folder has.</summary>
	std::string FreeName(const std::filesystem::path& _folder, const NewAsset& _kind);
	/// <returns>An error text, empty if the file was created (_result).</returns>
	std::string CreateAsset(const NewAsset& _kind, const std::filesystem::path& _folder, const std::string& _fileName, std::filesystem::path& _result);

	// ContentFavorites.cpp: folders pinned at the top of the folder tree
	bool IsFavorite(const std::filesystem::path& _folder);
	void FavoriteMenuItem(const std::filesystem::path& _folder);
	void DrawFavorites(std::filesystem::path& _current);
}
