#pragma once
#include "GameFramework/Level.h"
#include "GameplayTags/GameplayTag.h"
#include <functional>
#include <set>
#include <unordered_set>

// The World Outliner (HierarchyPanel.cpp draws it): the rows it shows, built from the level every frame (OutlinerTree.cpp), and its
// folders. Folders only organize the Outliner: they never change a transform, a parent or anything the game sees.

namespace Krampus
{
	class Actor;
	class Widget;

	namespace Outliner
	{
		enum class RowKind : std::uint8_t { Scene, Folder, Actor, Hud, Widget };

		/// <summary>One line of the Outliner, in the order it is drawn.</summary>
		struct Row
		{
			RowKind			kind		= RowKind::Actor;
			int				depth		= 0;
			bool			hasChildren	= false;
			bool			open		= false;
			Actor*			actor		= nullptr;	// RowKind::Actor
			Widget*			widget		= nullptr;	// RowKind::Widget
			std::string		folder;					// RowKind::Folder: its whole path ("Gameplay/Enemies")
			bool			context		= false;	// a search or a filter is on and this row does not match: shown to place a match
		};

		/// <summary>What the Outliner keeps from one frame to the next. Ids and folder paths, never pointers: they survive undo.</summary>
		struct TreeState
		{
			std::vector<Row>					rows;
			std::unordered_set<std::uint64_t>	closed;			// actors and widgets shown closed (their GetId)
			std::unordered_set<std::string>		closedFolders;
			bool								sceneClosed	= false;
			bool								hudClosed	= false;
			// While a search or filter is on everything that leads to a match is open: these are the rows closed then (the panel
			// clears them when the search changes), so the usual closed rows come back after.
			std::unordered_set<std::uint64_t>	closedFiltered;
			std::unordered_set<std::string>		closedFoldersFiltered;
			int									matches		= 0;	// actors and widgets that match the search and filters
			// The search is the costly part of a frame (10 000 actors: ~100 ms in Debug): each object's answer is kept with a
			// signature of everything the search reads (name, path, folder, components, tags, states), and asked again only when
			// that signature or the search changes.
			std::string											matchView;	// ViewKey of the answers kept
			std::unordered_map<std::uint64_t, std::pair<std::size_t, bool>>	matchCache;	// object id (widgets: id with the top bit) -> signature, answer
		};

		// ---- Search and filters (OutlinerSearch.cpp)

		/// <summary>
		/// One word of the search. Without a key it looks everywhere: the name (letters in order, one typo forgiven from 4 letters),
		/// the class, the components, the tags and the path ("Gameplay/Player/Gun"). With a key ("class:Enemy") only there.
		/// "-" in front keeps what does NOT match.
		/// </summary>
		struct Term
		{
			std::string		key;		// "", name, class, component, tag, folder, parent, active, visible, locked
			std::string		value;
			bool			negated		= false;
		};

		/// <summary>The search text cut in words: every word must match (AND). Quotes keep spaces: name:"Big Rock".</summary>
		struct Query
		{
			std::vector<Term>	terms;
			std::string			error;		// a word that was not understood (and ignored), said under the search field
			[[nodiscard]] bool Empty() const { return terms.empty(); }
		};

		Query ParseQuery(const std::string& _text);

		/// <summary>States an object can be required to be in: every one checked must hold (AND).</summary>
		enum StateFilter : std::uint32_t
		{
			Filter_Active = 1 << 0, Filter_Inactive = 1 << 1, Filter_Visible = 1 << 2, Filter_Hidden = 1 << 3, Filter_Locked = 1 << 4,
			Filter_Unlocked = 1 << 5, Filter_Selected = 1 << 6, Filter_Root = 1 << 7, Filter_Child = 1 << 8, Filter_NoComponents = 1 << 9,
		};

		/// <summary>The Filters menu. Inside a group any checked entry is enough (OR); the groups, the states and the search all must match (AND).</summary>
		struct Filters
		{
			std::set<std::string>		classes;		// the class or a parent class (widgets too)
			std::set<std::string>		components;		// has one of them
			std::vector<GameplayTag>	tags;			// has one of them, or a child tag ("Enemy" keeps "Enemy.Boss")
			std::uint32_t				states	= 0;	// StateFilter
			[[nodiscard]] bool Any() const { return !classes.empty() || !components.empty() || !tags.empty() || states != 0; }
			[[nodiscard]] int Count() const;
		};

		enum class SortKey : std::uint8_t { Natural, Name, Class, Components, Active };

		/// <summary>How the rows are listed: what is searched, filtered, how siblings are sorted. Only the list: never the level.</summary>
		struct View
		{
			Query								query;
			Filters								filters;
			SortKey								sort		= SortKey::Natural;
			bool								descending	= false;
			bool								flat		= false;	// a search or filter lists the matches one under the other
			std::function<bool(const IGameObject*)>	isSelected;				// for Filter_Selected
			[[nodiscard]] bool Filtering() const { return !query.Empty() || filters.Any(); }
		};

		[[nodiscard]] bool Matches(const View& _view, const Actor& _actor);
		[[nodiscard]] bool Matches(const View& _view, const Widget& _widget);
		/// <returns>A text that changes whenever the search or the filters change (the key of TreeState::matchCache).</returns>
		std::string ViewKey(const View& _view);
		/// <returns>A hash of everything Matches reads of the object (the same value: the same answer).</returns>
		std::size_t MatchSignature(const View& _view, const Actor& _actor);
		std::size_t MatchSignature(const View& _view, const Widget& _widget);
		/// <returns>For each letter of _name, whether the name words of the search match it (to highlight them).</returns>
		std::vector<bool> NameHighlight(const Query& _query, const std::string& _name);
		/// <returns>True when _pattern is in _text with at most _errors letters wrong, missing or extra, case ignored.</returns>
		bool ApproxContains(const std::string& _text, const std::string& _pattern, const int& _errors);

		/// <summary>
		/// Lists the rows of the level: the scene, its folders (sorted, before the actors), the actors without a parent in their
		/// folder, the children under their parent (a child's folder is not used), then the HUD and its widgets. A closed row hides
		/// what is under it. Siblings follow _view.sort. With a search or filters: the matches, under their parents and folders
		/// (dimmed context rows, opened whatever was closed), or one under the other (_view.flat).
		/// </summary>
		void BuildRows(TreeState& _state, Level& _level, const View& _view = {});

		// ---- Renames (OutlinerRename.cpp)

		/// <summary>One object to rename: an actor or a widget.</summary>
		struct Renaming
		{
			Actor*			actor	= nullptr;
			Widget*			widget	= nullptr;
			std::string		name;
		};

		struct RenameResult
		{
			int		renamed		= 0;
			int		retargeted	= 0;	// event list calls that named an old name, now pointing at the new one
			int		ambiguous	= 0;	// calls that named an old name several objects had: left as they were (they may now point elsewhere)
		};

		/// <summary>
		/// Renames, and points the event list calls that targeted an object by its old name ("A:Old") at its new name, when that old
		/// name was only its own. Names are the only links that break on a rename: actor references use ids. Not undoable on its own.
		/// </summary>
		RenameResult RenameObjects(Level& _level, const std::vector<Renaming>& _renamings);

		/// <summary>The options of Batch Rename, applied in this order: find / replace, pattern, prefix and suffix, case.</summary>
		struct BatchRename
		{
			enum class Case : std::uint8_t { Keep, Upper, Lower };
			std::string		find;
			std::string		replace;				// empty: what is found is removed
			bool			matchCase	= false;
			std::string		pattern		= "{name}";	// {name}, {class}, {index}, {index:03} (3 digits, zeros in front)
			std::string		prefix;
			std::string		suffix;
			Case			casing		= Case::Keep;
			int				start		= 1;		// {index} of the first object
			int				step		= 1;
		};

		/// <returns>The new name of the _position-th object (from 0) given to Batch Rename. The same inputs always give the same name.</returns>
		std::string BatchName(const BatchRename& _options, const std::string& _name, const std::string& _class, const int& _position);

		// ---- Folders ("Gameplay/Enemies": the parent of a folder is the path before its last '/')

		std::string FolderParent(const std::string& _path);
		std::string FolderLeaf(const std::string& _path);
		/// <returns>Every folder of the level, sorted: those made in the Outliner, those an actor names, and their parents.</returns>
		std::vector<std::string> FolderPaths(const Level& _level);
		bool FolderExists(const Level& _level, const std::string& _path);
		/// <returns>True when _path is _folder or inside it.</returns>
		bool IsInFolder(const std::string& _path, const std::string& _folder);
		/// <returns>An error to show, or empty when _name can be the name of a folder in _parent.</returns>
		std::string CheckFolderName(const Level& _level, const std::string& _parent, const std::string& _name, const std::string& _current = "");
		/// <returns>A folder name not used in _parent yet: "New Folder", "New Folder 2"...</returns>
		std::string UniqueFolderName(const Level& _level, const std::string& _parent);

		/// <summary>Makes the folder exist (it stays when it has no actor). Not undoable on its own: record before.</summary>
		void AddFolder(Level& _level, const std::string& _path);
		/// <summary>Moves a folder (rename, or another parent): its subfolders and actors follow, its color too.</summary>
		void MoveFolder(Level& _level, const std::string& _from, const std::string& _to);
		/// <summary>Removes the folder: what was in it (actors, subfolders) goes to its parent. No actor is deleted.</summary>
		void RemoveFolderKeepContents(Level& _level, const std::string& _path);
		/// <returns>The actors without a parent in this folder or below (the children follow their parent).</returns>
		std::vector<Actor*> ActorsInFolder(Level& _level, const std::string& _path, const bool& _recursive);
		/// <summary>Puts the actor in the folder (empty: the scene root). An attached actor is detached first (it keeps its place).</summary>
		void MoveActorToFolder(Actor* _actor, const std::string& _folder);
		/// <returns>The color of a folder; alpha 0 when it has none (the theme's).</returns>
		Color FolderColor(const Level& _level, const std::string& _path);
		void SetFolderColor(Level& _level, const std::string& _path, const Color& _color);

		/// <returns>The entry of a folder in the level's list (made when _create and missing), or nullptr.</returns>
		Level::EditorFolder* FindFolder(Level& _level, const std::string& _path, const bool& _create);
		/// <returns>True when the folder or a folder above it has its eye closed / its lock on.</returns>
		bool FolderHidden(const Level& _level, const std::string& _path);
		bool FolderLocked(const Level& _level, const std::string& _path);
		/// <summary>
		/// Gives the actors without a parent the eye and lock of their folders (SceneObject::editorFolderHidden / Locked, never saved),
		/// so the Viewport and every IsHiddenInEditor / IsLockedInEditor see them. The actors' own eyes and locks are untouched: opening
		/// a folder's eye again brings back each actor as it was. Called every frame.
		/// </summary>
		void ApplyFolderStates(Level& _level);

		/// <returns>The actors of a selection group that are still in the level (ids of deleted actors are skipped).</returns>
		std::vector<Actor*> GroupMembers(Level& _level, const Level::SelectionGroup& _group);
		/// <returns>_name, or "_name 2", "_name 3"... when a group already has it.</returns>
		std::string UniqueGroupName(const Level& _level, const std::string& _name);

		// ---- Columns (OutlinerSearch.cpp): only what KrampusEngine really has (no render layer nor draw order)

		enum class Column : std::uint8_t { Class, Components, Tags, Active, Network };
		/// <returns>The text of a column for a line: "SpriteActor", "2: SpriteComponent, PhysicsComponent", "Enemy, Team.Red",
		/// "On" / "Off", "Synced" or "". Widgets only have a class and Active.</returns>
		std::string ColumnText(const Actor& _actor, const Column& _column);
		std::string ColumnText(const Widget& _widget, const Column& _column);

		// ---- What the Outliner remembers of a scene between sessions and hot reloads (a personal file in Saved/Editor, never the scene)

		/// <summary>The open / closed rows (by actor id and folder path), the search, the filters, the sort and the scroll.</summary>
		struct ViewMemory
		{
			TreeState*		tree	= nullptr;
			std::string*	search	= nullptr;
			View*			view	= nullptr;
			float			scroll	= 0.f;
		};
		/// <returns>The memory as lines of text ("closed 0123abcd", "folder Gameplay/Enemies", "search goblin"...).</returns>
		std::string WriteViewMemory(const ViewMemory& _memory);
		/// <summary>Reads what WriteViewMemory wrote. Unknown lines are skipped (an older or newer editor wrote them).</summary>
		void ReadViewMemory(const std::string& _text, ViewMemory& _memory);
	}
}
