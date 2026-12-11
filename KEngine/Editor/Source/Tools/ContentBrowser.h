#pragma once
#include "ContentInternal.h"
#include "AssetReferences.h"
#include "ContentOrganize.h"
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// One Content browser window (there may be several: Content, Content 2...). Each keeps its own folder, history, view and dialogs;
// they share the index (ContentIndex) and the files. ContentPanel.cpp draws the window, ContentViews.cpp what is in it,
// ContentDialogs.cpp the windows that ask a name or a confirmation, ContentBrowserFile.cpp what is remembered between sessions.
namespace Krampus::ContentInternal
{
	enum class ContentView : int { Grid, List, Details };
	enum class ContentSort : int { Name, Type, Size, Modified };

	// A file to create, asked from a right click menu: its name is typed in a small window.
	struct CreateRequest
	{
		int						kind	= -1;	// index in NewAssetKinds, -1: none
		std::filesystem::path	folder;
		char					name[128]	= "";
		std::string				error;
		bool					ask		= false;	// open the window on this frame
		bool					script	= false;	// New Script asked: the script window opens
	};

	struct BrowserDialogs
	{
		CreateRequest						create;
		char								scriptName[64]		= "";
		std::string							scriptParent		= "Actor";
		char								parentFilter[64]	= "";
		std::string							scriptError;
		std::vector<std::filesystem::path>	pendingDelete;
		std::vector<std::string>			deleteUsers;	// files outside the deletion that name what it deletes (shown in the dialog)
		bool								askDelete		= false;
		std::filesystem::path				renameTarget;
		char								renameBuffer[128]	= "";
		std::string							renameError;
		bool								askRename		= false;
		std::vector<std::filesystem::path>	batchTargets;			// the batch rename
		std::size_t							batchSkipped	= 0;	// scripts left out
		BatchRenameRule						batch;
		std::string							batchError;
		bool								askBatch		= false;
		std::vector<std::filesystem::path>	importPaths;			// Explorer files whose names are already in importFolder
		std::filesystem::path				importFolder;
		std::vector<std::filesystem::path>	importConflicts;
		bool								askImport		= false;
	};

	inline const std::string RECENT_COLLECTION = "#Recent";	// the files opened lately, shown like a collection

	constexpr int DRAWER_ID = 999;	// the drawer's id: the panels keep 0, 1, 2... ("Content 2" is the second panel)

	struct BrowserState
	{
		int									id			= 0;		// 0: the "Content" window, which cannot be closed
		bool								open		= true;
		bool								drawer		= false;	// the Content Drawer: slides up from the bottom (ContentDrawer.cpp), keeps its state hidden
		bool								drawerShown	= false;
		bool								drawerPinned = false;	// stays open on a click outside / Escape
		float								drawerHeight = 340.f;
		std::filesystem::path				current		= CONTENT_DIRECTORY;
		std::vector<std::filesystem::path>	back;					// the folders shown before (the last is the most recent)
		std::vector<std::filesystem::path>	forward;
		std::filesystem::path				selected;				// the file the Preview and the status bar show (the last clicked)
		std::vector<std::filesystem::path>	selection;				// with selected: the files selected together (see Selection)
		std::filesystem::path				anchor;					// where a Shift + click range starts
		std::string							collection;				// shown instead of the folder: a collection's name, or RECENT_COLLECTION
		char								filter[128]	= "";
		ContentView							view		= ContentView::Grid;
		ContentSort							sort		= ContentSort::Name;
		bool								descending	= false;
		float								tileSize	= 86.f;
		bool								showSources	= true;
		float								sourcesWidth = 180.f;
		bool								focusSearch	= false;
		bool								revealInTree = true;
		std::vector<std::string>			typeFilters;			// AssetType ids: only these types are shown (empty: all)
		bool								searchSubfolders = true;	// a search or a filter looks in the subfolders too
		bool								showPreview	= false;		// the Preview / Details panel on the right
		float								previewWidth = 260.f;

		struct ItemsCache	// the list shown, rebuilt only when the index, the folder, the search, the filters or the order change
		{
			std::uint64_t						version	= 0;
			std::string							key;
			std::vector<const AssetRecord*>		items;
		};
		mutable ItemsCache					cache;	// open the tree down to the folder shown (after a navigation)
		BrowserDialogs						dialogs;

		// What the views ask, done after they are drawn (changing the folder while its list is drawn would be unsafe).
		std::filesystem::path				openFolder;
		std::string							openCollection;
		std::filesystem::path				dropFolder;		// the folder tile under files dropped from the Explorer

		[[nodiscard]] std::string WindowName() const;
		[[nodiscard]] bool IsSearching() const { return filter[0] != '\0' || !typeFilters.empty(); }	// "Content", "Content 2###Content2"...
	};

	// ContentPanel.cpp
	void Navigate(BrowserState& _browser, const std::filesystem::path& _folder);	// with history
	void StartRename(BrowserState& _browser, const std::filesystem::path& _path);
	void StartDelete(BrowserState& _browser, const std::vector<std::filesystem::path>& _paths);

	// ContentViews.cpp
	void DrawSources(EditorContext& _context, BrowserState& _browser);
	void DrawFilters(BrowserState& _browser);	// the Filters popup's content
	void DrawFilterTags(BrowserState& _browser);	// the active filters as tags (click: removed)
	void DrawItems(EditorContext& _context, BrowserState& _browser, const ImVec2* _dropPosition);	// _dropPosition: where Explorer files were dropped this frame, or nullptr
	void DrawCreateMenu(const std::filesystem::path& _folder, CreateRequest& _request);	// a "Create" submenu
	void DrawCreateItems(const std::filesystem::path& _folder, CreateRequest& _request);	// its items, by category
	[[nodiscard]] std::vector<const AssetRecord*> ItemsOf(const BrowserState& _browser);	// filtered and sorted
	[[nodiscard]] std::string DateText(std::int64_t _modified);

	// ContentCollections.cpp: the selection, the collections, the recent files, the batch rename
	[[nodiscard]] std::vector<std::filesystem::path> Selection(const BrowserState& _browser);	// what an action on "the selection" acts on
	[[nodiscard]] bool IsSelected(const BrowserState& _browser, const std::filesystem::path& _path);
	void ClickSelect(BrowserState& _browser, const std::filesystem::path& _path, const bool& _rightClick);	// Ctrl: add or remove, Shift: a range
	void SelectAll(BrowserState& _browser);
	[[nodiscard]] std::vector<std::filesystem::path> Outermost(std::vector<std::filesystem::path> _paths);	// without what is inside another one
	bool CollectionItems(const std::string& _name, std::vector<std::string>& _out);	// false: no such collection
	[[nodiscard]] std::uint64_t CollectionsVersion();
	void NoteRecent(const std::filesystem::path& _file);	// an asset was opened
	void CollectionsFollow(const std::filesystem::path& _from, const std::filesystem::path& _to);	// a file or folder moved
	void RemoveFromCollection(const std::string& _name, const std::vector<std::filesystem::path>& _paths);
	void AddToCollectionMenu(const std::vector<std::filesystem::path>& _paths);
	void DrawCollections(BrowserState& _browser);	// in the sources, under the favorites
	void StartBatchRename(BrowserState& _browser, const std::vector<std::filesystem::path>& _paths);
	void DrawBatchRename(EditorContext& _context, BrowserState& _browser);

	// ContentHistory.cpp: undo / redo of what the browsers did to the files (apart from the scene's history)
	float FlashOf(const std::filesystem::path& _path);	// 1 just after a file was created, moved or renamed here, fading to 0 (drawn on its tile)
	void RecordMoves(const std::string& _label, const std::vector<std::pair<std::filesystem::path, std::filesystem::path>>& _moves);	// after: from, to
	void RecordCreated(const std::string& _label, const std::vector<std::filesystem::path>& _paths);	// after they were created
	bool RecordBefore(const std::string& _label, const std::vector<std::filesystem::path>& _paths);	// before they change or go; false: too big, not recorded
	void RecordAfter(const std::vector<std::filesystem::path>& _created = { });	// after that change, with the files it created
	void DropLastRecord();	// the change failed
	[[nodiscard]] bool CanUndoFiles();
	[[nodiscard]] bool CanRedoFiles();
	[[nodiscard]] std::string UndoFilesLabel();
	[[nodiscard]] std::string RedoFilesLabel();
	void UndoFiles(EditorContext& _context);
	void RedoFiles(EditorContext& _context);

	// ContentImport.cpp: files coming from outside (Explorer drop, Replace with File) and Reload from Disk
	void ImportInto(BrowserState& _browser, const std::vector<std::filesystem::path>& _paths, const std::filesystem::path& _folder);	// asks when a name is taken
	void DrawImportConflicts(BrowserState& _browser);
	void ReloadFromDisk(const std::filesystem::path& _path);
	void StartReplace(EditorContext& _context, const std::filesystem::path& _path);	// the Windows file picker, on its thread
	void PumpReplace();	// every frame: the file picked replaces the asset

	// ContentPreview.cpp: pictures that need the file read (animation, shape, font, sound) and the Preview / Details panel
	bool DrawThumbnail(ImDrawList* _draw, const ImVec2& _min, const ImVec2& _max, const std::filesystem::path& _path, const AssetType* _type, const bool& _animate);	// false: draw the badge
	void ForgetPreview(const std::filesystem::path& _path);	// the file changed or went away: read again when shown
	void ClearPreviews();									// OnDetach: GPU and audio resources go before the module
	void DrawPreviewPanel(EditorContext& _context, BrowserState& _browser);

	// ContentDialogs.cpp: create, rename, delete, new script (the windows of one browser)
	void DrawDialogs(EditorContext& _context, BrowserState& _browser);
	void FollowMove(EditorContext& _context, const AssetReferences::Renames& _renames, const std::filesystem::path& _from, const std::filesystem::path& _to);

	// ContentReferences.cpp: the Reference Viewer (who names a file, what it names, the assets nothing names)
	void ShowReferences(const std::filesystem::path& _file);
	void ShowUnusedAssets();
	std::vector<std::string> UsersOutside(const std::vector<std::filesystem::path>& _paths);	// files that name what would be deleted, outside it
	void DrawReferenceViewer(EditorContext& _context, BrowserState& _browser);

	// ContentDrawer.cpp: the Content Drawer, a browser that slides up from the bottom (Ctrl + Space, the status bar button)
	bool BeginDrawer(BrowserState& _browser);	// false: hidden, draw nothing (End not called)
	bool EndDrawer(BrowserState& _browser);	// closes it on a click outside or Escape. True: Dock in Layout was clicked

	// ContentBrowserFile.cpp: the browsers open and how each looked (Settings/Editor/ContentBrowser.cfg, personal, not packed)
	void LoadBrowsers(std::vector<BrowserState>& _browsers);
	void SaveBrowsers(const std::vector<BrowserState>& _browsers);
}
