#pragma once
#include "EditorContext.h"
#include "OutlinerInternal.h"
#include "OutlinerSettings.h"
#include <functional>
#include <imgui.h>

// What HierarchyPanel.cpp (the rows), OutlinerActions.cpp (undoable changes, drag and drop) and OutlinerMenus.cpp (header, menus,
// renames, status bar, popups) share.

namespace Krampus { class ClassInfo; }

namespace Krampus::Outliner
{
	/// <summary>The state of the World Outliner panel. Kept in the DLL: a hot reload starts it again (the scene keeps its folders).</summary>
	struct Panel
	{
		TreeState							tree;
		char								searchBuffer[128]	= "";
		std::string							search;							// the text of searchBuffer; view.query is made from it
		View								view;							// search, filters, sort: only how the list looks
		std::string							selectedFolder;					// a folder row is selected (no actor then)
		bool								clickedHere		= false;		// the selection changed by a click here: no need to scroll
		const Actor*						pendingClick	= nullptr;		// pressed while selected with others: selected alone on release, unless dragged
		const Actor*						lastSelected	= nullptr;		// only compared, never used
		std::uint64_t						revealId		= 0;			// selected elsewhere: opened and scrolled to
		std::uint64_t						hiddenRevealId	= 0;			// the selection the search hides, already said once
		const OutlinerSettings*				prefs			= nullptr;		// EditorContext::outlinerSettings, set when the panel is drawn
		float								rowsLeft		= 0.f;			// screen x of the rows, last frame: the column header lines up with them
		float								rowsRight		= 0.f;
		int									scrollToRow		= -1;
		float								scrollTarget	= -1.f;			// smooth scrolling: where the list glides to (-1: still)
		float								scrollSet		= -1.f;			// what it set last frame: anything else moved it, which wins
		std::unordered_set<std::string>		flashKeys;						// RowKey of what was just created, moved or renamed
		double								flashTime		= -10.0;			// moved to from the keyboard: kept on screen
		bool								focusSearch		= false;		// Ctrl+F: the search field takes the keyboard
		float								scroll			= 0.f;			// of the rows, remembered with the scene
		float								restoreScroll	= 0.f;			// read from the memory, applied for a few frames (until the rows are laid out)
		int									restoreFrames	= 0;
		std::string							memoryScene;					// the scene whose memory the state is (Saved/Editor/Outliner)
		bool								memoryReady		= false;

		// F2: the row that shows a text field
		bool								renaming		= false;
		RowKind								renameKind		= RowKind::Actor;
		std::uint64_t						renameId		= 0;			// actor or widget
		std::string							renameFolder;					// folder
		char								renameBuffer[128]	= "";
		bool								renameFocus		= false;
		bool								renameIsNew		= false;		// the folder was just made: its name is part of that undo step

		// While dragging: what dropping on the target under the mouse would do, shown in the drag preview (the target is often
		// drawn before the dragged row, whose preview would cover a tooltip of its own).
		std::string							dropHint;
		bool								dropHintOk		= false;
		int									dropHintFrame	= -10;

		// While dragging: the closed row the mouse rests on opens after a moment.
		std::string							dragHoverKey;
		double								dragHoverStart	= 0.0;
		int									dragHoverFrame	= -10;

		std::string							askDeleteFolder;				// the Delete Folder question is open for it
		std::vector<std::function<void()>>	deferred;						// changes asked while drawing, applied after
	};

	extern Panel panel;

	/// <summary>The Outliner's preferences (Settings > World Outliner); the defaults before the panel is first drawn.</summary>
	const OutlinerSettings& Prefs();
	/// <summary>Height of a line and width of one level of indentation, from the preferences.</summary>
	float RowHeight();
	float IndentWidth();

	// ---- Actions (OutlinerActions.cpp): each one is a single undo step, and says in a notification what it could not do.

	Actor* AddActor(EditorContext& _context, Level& _level, const ClassInfo* _class, const std::string& _folder);
	void AddWidget(EditorContext& _context, Level& _level, const ClassInfo* _class);
	/// <summary>A new folder in _parent, selected, its name being typed.</summary>
	void CreateFolder(EditorContext& _context, Level& _level, const std::string& _parent);
	/// <summary>A new folder next to the selected actors, they go in it, it is selected and its name is being typed.</summary>
	void CreateFolderFromSelection(EditorContext& _context, Level& _level);
	/// <summary>The selected actors without a selected parent go to the folder (empty: the scene root); attached ones stay with their parent.</summary>
	void MoveSelectionToFolder(EditorContext& _context, Level& _level, const std::string& _folder);
	/// <summary>_record false: the name of a folder just made, part of its undo step.</summary>
	void RenameFolder(EditorContext& _context, Level& _level, const std::string& _path, const std::string& _name, const bool& _record = true);
	/// <summary>Moves a folder into another one (empty: the scene root).</summary>
	void MoveFolderInto(EditorContext& _context, Level& _level, const std::string& _path, const std::string& _parent);
	/// <summary>Without its contents: they go to the parent folder. With them: its actors and their children are deleted too.</summary>
	void DeleteFolder(EditorContext& _context, Level& _level, const std::string& _path, const bool& _withContents);
	/// <summary>The selected actors without a selected parent leave their parent and their folder (they keep their place in the world).</summary>
	void MoveSelectionToRoot(EditorContext& _context, Level& _level);
	// ---- Eyes, locks, isolation (editor only: the game, its physics and its saved data never see them)

	/// <summary>Closes or opens the eye of the selected actors (their children follow through inheritance).</summary>
	void SetSelectionHidden(EditorContext& _context, Level& _level, const bool& _hidden);
	/// <summary>Hides every actor that is not selected, nor holding a selected one (a parent hidden would hide its children).</summary>
	void HideUnselected(EditorContext& _context, Level& _level);
	/// <summary>Opens every eye: actors, widgets and folders.</summary>
	void ShowAll(EditorContext& _context, Level& _level);
	void SetSelectionLocked(EditorContext& _context, Level& _level, const bool& _locked);
	/// <summary>Removes every lock: actors, widgets and folders.</summary>
	void UnlockAll(EditorContext& _context, Level& _level);
	/// <summary>The eye (_eye true) or the lock of a folder. The actors' own eyes and locks are kept.</summary>
	void SetFolderFlag(EditorContext& _context, Level& _level, const std::string& _path, const bool& _eye, const bool& _value);
	/// <summary>The Viewport's Isolation mode on these actors (and their children): the rest is hidden and not picked until it ends.</summary>
	void Isolate(EditorContext& _context, const std::vector<Actor*>& _actors, const std::string& _what);
	void ExitIsolation(EditorContext& _context);
	[[nodiscard]] bool IsIsolating(const EditorContext& _context);

	/// <summary>Selects the children of _actor, or all its descendants.</summary>
	void SelectBelow(EditorContext& _context, Actor* _actor, const bool& _recursive);
	void SelectFolderContents(EditorContext& _context, Level& _level, const std::string& _path, const bool& _recursive);
	/// <summary>Opens or closes every row under _folder (empty: the whole tree). Not undoable: it is only how the list looks.</summary>
	void SetOpenBelow(Level& _level, const std::string& _folder, const bool& _open);

	void StartRename(const RowKind& _kind, const std::uint64_t& _id, const std::string& _name);
	void StartRenameFolder(const std::string& _path);
	bool IsRenaming(const Row& _row);
	/// <summary>The text field of the row being renamed: Enter or a click elsewhere keeps the name, Esc cancels.</summary>
	void DrawRenameField(EditorContext& _context, Level& _level, const ImVec2& _position, const float& _width);

	void DrawHeader(EditorContext& _context, Level& _level);
	/// <summary>Sets the search text (the field shows it too). The closed rows of the previous search are forgotten.</summary>
	void SetSearch(const std::string& _text);
	/// <summary>The search field, the Filters and View menus and the active filters (OutlinerFilters.cpp).</summary>
	void DrawSearchBar(EditorContext& _context);
	void DrawStatusBar(EditorContext& _context, Level& _level);
	void DrawPopups(EditorContext& _context, Level& _level);
	/// <summary>Batch Rename of the selected actors (OutlinerBatchRename.cpp): opened by OpenBatchRename, drawn every frame.</summary>
	void OpenBatchRename(EditorContext& _context);
	void DrawBatchRename(EditorContext& _context, Level& _level);
	/// <summary>The Selection Groups menu (OutlinerGroups.cpp): named sets of actors to select again; they never move nor change the actors.</summary>
	void SelectionGroupsMenu(EditorContext& _context, Level& _level);
	/// <summary>The name popup of a new or renamed group, drawn every frame.</summary>
	void DrawGroupPopup(EditorContext& _context, Level& _level);

	// ---- Keyboard and memory (OutlinerKeyboard.cpp)

	void ToggleOpen(const Row& _row, const bool& _open);
	/// <summary>Arrows, Shift+arrows, Ctrl+A, Ctrl+F, Ctrl+Shift+N, F, while the Outliner has the keyboard. After BuildRows.</summary>
	void HandleKeyboard(EditorContext& _context, Level& _level);
	/// <summary>When the scene changes: saves what the Outliner remembers of the previous one, reads the new one's.</summary>
	void SyncViewMemory(const EditorContext& _context);
	/// <summary>Writes Saved/Editor/Outliner/&lt;scene&gt;.txt. Also before a hot reload and at exit.</summary>
	void SaveViewMemory();

	// ---- Motion (OutlinerMotion.cpp): looks only, nothing waits for it

	/// <returns>"a<id>", "w<id>", "f<path>", "scene", "hud": the same line from one frame to the next.</returns>
	std::string RowKey(const Row& _row);
	/// <summary>A short flash on a line just created, moved or renamed (several at once add up).</summary>
	void Flash(const std::string& _key);
	/// <summary>The hover and selection backgrounds of a line, fading in and out, and its flash.</summary>
	void DrawRowBackground(const Row& _row, const ImVec2& _min, const ImVec2& _max, const bool& _selected);
	/// <summary>The open / closed arrow, turning.</summary>
	void DrawOpenArrow(const Row& _row, const ImVec2& _position, const ImU32& _color);
	/// <returns>The color of an eye or lock moving between its off and on colors.</returns>
	ImVec4 ToggleColor(const char* _id, const bool& _on, const ImVec4& _onColor, const ImVec4& _offColor);
	/// <returns>The opacity of a popup that opens (push it as ImGuiStyleVar_Alpha before BeginPopup...).</returns>
	float MenuAlpha(const ImGuiID& _popup);
	/// <summary>Scrolls the rows (call inside their child): gliding when _smooth and smooth scrolling is on, else at once.</summary>
	void ScrollTo(const float& _y, const bool& _smooth);
	/// <summary>The mouse wheel and the glide, once per frame inside the rows' child.</summary>
	void UpdateScrolling(const float& _rowH);

	// ---- Columns (OutlinerColumns.cpp)

	/// <returns>Where the shown columns start on a line (the name is cut there).</returns>
	float ColumnsLeft(const EditorContext& _context, const ImVec2& _rowMin, const float& _rowWidth);
	void DrawColumnCells(EditorContext& _context, const Row& _row, const ImVec2& _rowMin, const float& _rowWidth);
	/// <summary>The titles above the rows (click: sort; drag an edge: resize), only when a column is shown.</summary>
	void DrawColumnHeader(EditorContext& _context);
	void ColumnsMenu(EditorContext& _context);
	/// <summary>Says in a notification what a rename did to the event lists that named the old names.</summary>
	void SayRenameResult(const RenameResult& _result);
	/// <summary>The drag of a row and what can be dropped on it (said in a tooltip before the drop).</summary>
	void DragAndDrop(EditorContext& _context, Level& _level, const Row& _row, const ImVec2& _rowMin, const float& _rowWidth);
	void EmptyAreaDrop(EditorContext& _context, Level& _level);
	void RowMenu(EditorContext& _context, Level& _level, const Row& _row);
	/// <summary>The items of the scene menu (its row, the empty area), for things made in _folder.</summary>
	void SceneMenuItems(EditorContext& _context, Level& _level, const std::string& _folder);
}
