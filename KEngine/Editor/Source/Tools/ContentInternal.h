#pragma once
#include <imgui.h>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
#include "EditorAssets.h"
#include "AssetTypes.h"
#include "AssetRegistry.h"

// What the files ContentPanel*.cpp share (the Content browser is split in several files to stay readable).
namespace Krampus::ContentInternal
{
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
	inline std::vector<std::filesystem::path> g_dragSelection;	// the files dragged with the one in the payload (the selection it was in)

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
	// _type: AssetTypes::Of(the entry), nullptr for a file no type claims.
	void DrawIcon(ImDrawList* _draw, const ImVec2& _min, const ImVec2& _max, const std::filesystem::path& _path, const AssetType* _type, const bool& _hovered);
	std::string FileSizeText(std::uintmax_t _bytes);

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
	enum class ImportConflict { KeepBoth, Replace, Skip };	// what a dropped file does when the folder already has its name
	std::vector<std::filesystem::path> ImportDropped(const std::vector<std::filesystem::path>& _paths, const std::filesystem::path& _folder, const ImportConflict& _conflict = ImportConflict::KeepBoth);

	bool ValidFileName(const std::string& _name);

	// ContentCreate.cpp: Create > ... in the right click menu, one entry per AssetCreator of the AssetTypes
	struct NewAsset
	{
		std::string		label;
		std::string		extension;
		std::string		defaultName;
		std::string		tooltip;
		std::string		category;	// of its type: the Add menu groups by it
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

	// ContentIndex.cpp: the index of Content (AssetRegistry) kept current by the file watcher; repairs what names a file moved outside.
	AssetRegistry& ContentIndex();
	void UpdateContentIndex(EditorContext& _context);	// each frame
	void StopContentIndex();
	void SaveOpenBrowsers();	// ContentPanel.cpp: the browsers open and how they look (ContentBrowser.cfg)							// EditorLayer::OnDetach: ends the watcher thread, saves the snapshot
}
