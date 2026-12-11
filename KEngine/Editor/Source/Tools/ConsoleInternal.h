#pragma once
#include "EditorContext.h"
#include "EditorSettings.h"
#include "ConsoleSettings.h"
#include "ConsoleSearch.h"
#include "Utilities/Debug/LogStore.h"
#include <imgui.h>
#include <set>
#include <unordered_map>

// The Console panel, split in files: EditorConsole.cpp (window, toolbar, status bar), ConsoleView.cpp (what is shown: filters, rows,
// selection, pause), ConsoleList.cpp (the lines and the keyboard), ConsoleDetails.cpp (the selected line), ConsoleFilters.cpp (filters menu,
// filter tags, presets, the Log Categories window), ConsoleSearch.cpp (the query, without ImGui), ConsoleDiagnostics.cpp (source, call stack,
// actor and asset of a line, bookmarks), ConsoleTimeline.cpp (the timeline strip and the Log Statistics window).
namespace Krampus::Console
{
	/// <summary>A line of the list: an entry (line 0) or, when it is expanded, one more line of its message.</summary>
	struct Row
	{
		uint64_t	position	= 0;	// in Panel::store
		uint32_t	line		= 0;
	};

	/// <summary>Collapse: the entries alike (level, category, source, message, object, asset) shown as one row.</summary>
	struct Group
	{
		std::vector<uint64_t>	positions;		// store positions, oldest first; the row is the first one
	};

	/// <summary>A call stack frame, named by DbgHelp (Console::StackOf).</summary>
	struct StackFrame
	{
		uint64_t		address		= 0;
		std::string		module;
		std::string		function;		// empty: no symbol
		std::string		file;
		int				line		= 0;
		bool			system		= false;	// Windows, the C runtime or the Logger itself: hidden unless asked
	};

	/// <summary>One second of the timeline: lines of each kind written then.</summary>
	struct Second
	{
		uint32_t	lines		= 0;
		uint32_t	warnings	= 0;
		uint32_t	errors		= 0;		// Error and Fatal
	};

	/// <summary>A message that comes back (Log Statistics): counted on every line drained, before any filter.</summary>
	struct Repeat
	{
		uint64_t		count		= 0;
		VerbosityType	type		= VerbosityType::Log;
		uint16_t		category	= 0;
		std::string		text;			// first line of the message (at most 160 characters)
	};

	struct Panel
	{
		LogStore					store;							// every entry kept (bounded), shared by every view of it
		std::vector<LogEntry>		incoming;						// drained from the Logger each frame, then moved into store
		std::vector<LogCategory*>	categories;						// the Logger's categories, read once per frame

		// ---- What is shown (ConsoleView.cpp)
		std::deque<Row>				rows;							// entries that pass the filters, oldest first, plus their expanded lines
		size_t						shownEntries	= 0;			// rows with line 0
		uint64_t					filteredEnd		= 0;			// store positions before this one were tested against the filters
		bool						refilter		= true;			// a filter changed: test every kept entry again
		char						searchText[256]	= "";
		LogQuery					query;							// read from searchText; a text with a mistake keeps the last good query
		std::string					queryText;						// the text of query (searchText may hold a refused one)
		std::string					searchError;					// why searchText was refused, empty when it is fine
		// Categories, by name ("" for the lines without one). OR between them: categoryOnly shows those of the set, else hides them.
		std::set<std::string>		categoryFilter;
		bool						categoryOnly	= false;
		LogChannel					channel			= LogChannel::All;	// the tab above the list: a filter over the same store
		bool						channelChanged	= false;		// set from outside (ShowConsole): the tab bar selects it
		bool						applySearch		= false;		// searchText was set from outside: read it at the next frame
		uint64_t					errorsSeen		= 0;			// totals of errors when the Console last had the focus
		uint64_t					newErrors		= 0;			// errors (not Build) since the last notification
		std::string					firstNewError;
		double						lastErrorNotify	= -100.0;
		bool						filtering		= false;		// a refilter goes on over the next frames (time budget)
		bool						categoriesOpen	= false;		// the Log Categories window
		bool						queryCase		= false;		// the search preferences the query was read with
		bool						queryRegex		= false;
		std::set<uint64_t>			expanded;						// multi-line entries shown whole in the list
		double						timeFrom		= -1.0;			// timeline range filter, in elapsed seconds (-1: none)
		double						timeTo			= -1.0;

		// ---- Collapse (ConsoleSettings::collapse): one row per group
		std::vector<Group>			groups;
		std::unordered_map<uint64_t, std::vector<uint32_t>> groupsByKey;	// key hash -> groups (alike entries are compared, not only hashed)
		std::unordered_map<uint64_t, uint32_t> groupOf;				// first position -> group
		bool						collapsed		= false;		// the rows were made with collapse on
		size_t						occurrence		= 0;			// the occurrence of the focused group the details show
		uint64_t					occurrenceOf	= UINT64_MAX;	// the group (first position) occurrence belongs to

		// ---- Bookmarks: store positions; they go with their line when it is evicted
		std::set<uint64_t>			bookmarks;
		bool						bookmarkedOnly	= false;
		uint64_t					bookmarksLost	= 0;

		// ---- Timeline and statistics (ConsoleTimeline.cpp), over every line drained since the start (filters ignored)
		std::vector<Second>			timeline;						// index: whole seconds of LogEntry::elapsed
		double						viewFrom		= 0.0;			// the seconds the timeline shows; viewTo <= viewFrom: all of them
		double						viewTo			= 0.0;
		std::unordered_map<uint64_t, Repeat> repeats;
		std::array<uint64_t, VERBOSITY_COUNT> totals{ };			// lines drained since the start, per level
		bool						statsOpen		= false;
		bool						cvarsOpen		= false;		// the Console Variables window

		// ---- Pause Display: the list stops taking new entries (the Logger and the store go on)
		bool						paused			= false;
		uint64_t					pauseEnd		= 0;			// store position where the list stopped
		uint64_t					evictedAtPause	= 0;

		// ---- Selection: store positions, so it survives new lines and filters
		std::set<uint64_t>			selection;
		uint64_t					anchor			= 0;			// Shift+click extends from here
		uint64_t					focus			= 0;			// the keyboard moves from here; also the line of the details
		bool						hasFocus		= false;

		// ---- Scrolling (ConsoleList.cpp)
		bool						following		= true;			// at the bottom: new lines stay in view
		uint64_t					unseen			= 0;			// lines added while not following or paused
		bool						jumpToLatest	= false;
		bool						jumpToOldest	= false;
		bool						scrollToFocus	= false;
		float						scrollCorrection = 0.f;			// rows dropped at the top: scroll up by as much to stay on the same line
		bool						scrollSmooth	= false;		// the next scrollToFocus glides (a jump: F3, F4, bookmark, timeline)
		float						scrollTarget	= -1.f;			// smooth scrolling: where the list glides to (-1: no glide)
		float						scrollSet		= -1.f;			// where it was put last frame (moved by something else: the glide stops)

		// ---- Motion (ConsoleMotion.cpp): times the transitions start at
		uint64_t					flashRow		= 0;
		double						flashTime		= -100.0;
		double						commandTime		= -100.0;
		bool						commandOk		= true;
		LogChannel					shownChannel	= LogChannel::All;
		double						channelTime		= -100.0;
		uint64_t					expandedRow		= 0;
		double						expandTime		= -100.0;
		uint64_t					detailsOf		= 0;
		double						detailsTime		= -100.0;
		double						lastErrorTime	= -100.0;		// the status bar's error count glows a moment after
		bool						buildFailed		= false;		// a "Compilation / Packaging FAILED" line came (openOnBuildFailure)
		bool						errorCame		= false;		// an error came (openOnError)
		double						lastOpenOnError	= -100.0;

		bool						focusSearch		= false;
		bool						keyboard		= false;		// the Console window had the focus last frame (ConsoleFocused)
		bool						wasPlaying		= false;
		bool						wasCompiling	= false;

		EditorContext*				context			= nullptr;		// this frame's
		EditorSettings*				editorSettings	= nullptr;		// this frame's preferences
		ConsoleSettings*			settings		= nullptr;
	};
	extern Panel panel;

	// ---- The level filters: five groups (Verbose = VeryVerbose + Verbose, Errors = Error + Fatal), saved in EditorSettings
	enum ConsoleGroup { GroupVerbose, GroupLog, GroupMessage, GroupWarning, GroupError, GroupCount };
	constexpr const char* GROUP_NAMES[GroupCount] = { "Verbose", "Log", "Messages", "Warnings", "Errors" };
	constexpr VerbosityType GROUP_COLORS[GroupCount] = { VerbosityType::Verbose, VerbosityType::Log, VerbosityType::Display, VerbosityType::Warning, VerbosityType::Error };
	constexpr const char* GROUP_TOOLTIPS[GroupCount] =
	{
		"Verbose and VeryVerbose lines: repeated details.", "Log lines: useful context.", "Display lines: the milestones (scene loaded, Play, compile...).",
		"Warnings: a problem you can fix.", "Errors and fatal errors: something failed.",
	};

	inline Bool& Shown(int _group)
	{
		EditorSettings& _settings = *panel.editorSettings;
		Bool* const _shown[GroupCount] = { &_settings.consoleShowVerbose, &_settings.consoleShowLog, &_settings.consoleShowMessages,
			&_settings.consoleShowWarnings, &_settings.consoleShowErrors };
		return *_shown[_group];
	}

	inline uint64_t CountOf(const LogStore::Counts& _counts, int _group)
	{
		switch (_group)
		{
		case GroupVerbose:	return _counts[VerbosityType::VeryVerbose] + _counts[VerbosityType::Verbose];
		case GroupLog:		return _counts[VerbosityType::Log];
		case GroupMessage:	return _counts[VerbosityType::Display];
		case GroupWarning:	return _counts[VerbosityType::Warning];
		default:			return _counts[VerbosityType::Error] + _counts[VerbosityType::Fatal];
		}
	}


	// ---- ConsoleView.cpp
	/// <summary>Takes the Logger's new entries, drops what was evicted, filters the new entries. Once per frame, before drawing.</summary>
	void Update();
	/// <summary>Empties the Console (not the log file).</summary>
	void Clear();
	void SetPaused(bool _paused);
	/// <returns>True when the level filters show this kind of entry.</returns>
	bool LevelShown(VerbosityType _type);
	/// <returns>The row index of an entry's first line, or -1 when it is not shown.</returns>
	int RowOf(uint64_t _position);
	void ToggleExpanded(uint64_t _position);
	/// <summary>Click on an entry: alone, Ctrl (toggle) or Shift (from the anchor).</summary>
	void ClickEntry(uint64_t _position, bool _ctrl, bool _shift);
	void SelectAll();
	/// <returns>The entries selected and still kept, oldest first.</returns>
	std::vector<uint64_t> SelectedPositions();

	// ---- Text of an entry
	const std::string& CategoryName(uint16_t _index);
	/// <returns>The message lines count (1 without a line break).</returns>
	uint32_t LineCount(const std::string& _message);
	/// <returns>Line _line of the message (no line break).</returns>
	std::string_view MessageLine(const std::string& _message, uint32_t _line);
	/// <returns>"Player.cpp", the file name of a source path.</returns>
	std::string_view FileName(const char* _path);
	/// <returns>"22:30:18".</returns>
	std::string ClockText(const LogEntry& _entry, bool _withDate = false);
	/// <summary>"Network: message": what the search looks in.</summary>
	void SearchedText(std::string& _out, const LogEntry& _entry);
	/// <summary>"[22:30:18] Warning: Network: message (Player.cpp:12, Update)": one entry as the log file writes it.</summary>
	std::string PlainText(const LogEntry& _entry);
	/// <summary>Every field known about an entry, one per line.</summary>
	std::string DetailsText(const LogEntry& _entry);
	/// <returns>"12,345".</returns>
	std::string Thousands(uint64_t _value);
	ImVec4 LevelColor(VerbosityType _type);
	/// <returns>The icon of a level ("" for Log and below, or without the icon font).</returns>
	const char* LevelIcon(VerbosityType _type);

	/// <summary>Reads searchText again with the search preferences (case, regex). Refilters when it is a good query.</summary>
	void SetSearch();
	bool CategoryShown(const std::string& _name);
	void ToggleCategory(const std::string& _name);
	/// <summary>Only this category.</summary>
	void IsolateCategory(const std::string& _name);
	void ShowAllCategories();
	enum class Step { Any, Errors, Bookmarks };
	/// <summary>Selects the next (or previous) shown entry of that kind, going round at the ends.</summary>
	void StepTo(bool _forward, Step _kind = Step::Any);
	/// <returns>The group of a row's entry in collapse mode, or nullptr.</returns>
	const Group* GroupOf(uint64_t _position);
	/// <returns>Its occurrences shown (1 when not collapsed).</returns>
	size_t OccurrencesOf(uint64_t _position);

	// ---- ConsoleFilters.cpp
	void FiltersMenu();
	/// <summary>One removable tag per filter that hides lines, under the toolbar. Nothing when every line is shown.</summary>
	void DrawFilterTags();
	/// <returns>True when some filter hides lines.</returns>
	bool AnyFilter();
	void DrawCategoriesWindow();

	// ---- EditorConsole.cpp
	/// <summary>Every level and category shown again, the search emptied.</summary>
	void ResetFilters();
	/// <summary>Writes the Console's preferences (EditorSettings and ConsoleSettings) to Settings/Editor/EditorSettings.cfg.</summary>
	void SavePrefs();

	// ---- ConsoleMotion.cpp: looks only, nothing waits for it
	bool MotionOn();
	/// <returns>0 -> 1 toward _target, kept per id (Fade); at once when the animations are off.</returns>
	float Blend(ImGuiID _id, bool _target, float _seconds);
	/// <returns>0 -> 1 over _seconds since _start (1 when the animations are off).</returns>
	float Since(double _start, float _seconds);
	void PushRowColors();
	void PopRowColors();
	/// <summary>After a row's Selectable (drawn with PushRowColors): its hover, selection and flash, faded, under the cells.</summary>
	void DrawRowBackground(uint64_t _position, uint32_t _line, bool _selected);
	void FlashRow(uint64_t _position);
	ImVec4 ToggleColor(const char* _id, bool _on, const ImVec4& _onColor, const ImVec4& _offColor);
	float MenuAlpha(ImGuiID _popup);
	void CommandDone(bool _ok);
	/// <summary>After the command field: its border green (done) or red (refused) for a moment.</summary>
	void DrawCommandFeedback();
	bool SmoothScrolling();
	/// <summary>Inside the list: scrolls to _y, gliding when _smooth and smooth scrolling is on.</summary>
	void ScrollTo(float _y, bool _smooth);
	/// <summary>Inside the list, each frame: the wheel and the glide.</summary>
	void UpdateScrolling(float _rowHeight);
	/// <summary>The list moved by _pixels without a scroll (rows dropped at the top): a glide moves with it.</summary>
	void ShiftScroll(float _pixels);

	// ---- ConsoleExportWindows.cpp: Export Logs, Bug Report, Log Files
	void OpenExport();
	/// <summary>Reads a log file of the disk into the Log Files window (not into the Console).</summary>
	void OpenLogFile(const std::filesystem::path& _file);
	/// <returns>The log of the last run (Saved/Logs/log-backup-<date>.txt), or an empty path.</returns>
	std::filesystem::path PreviousLog();
	void DrawFileWindows(EditorContext& _context);

	// ---- ConsoleList.cpp
	void DrawList(EditorContext& _context, const ImVec2& _size);
	/// <summary>The selected entries to the clipboard, as the log file writes them, oldest first.</summary>
	void CopySelected();
	void HandleKeyboard();

	// ---- ConsoleDiagnostics.cpp
	/// <summary>A small button after the previous item, or on the next line when it does not fit (narrow details).</summary>
	bool FlowButton(const char* _label);
	/// <summary>
	/// The source file of a line on this computer: the path it was compiled from, else the same path under this project (KEngine/,
	/// Content/, Plugins/), when it is a source file (.cpp, .h...). Never a path read from the message.
	/// </summary>
	bool ResolveSource(const char* _file, std::filesystem::path& _out);
	/// <summary>Opens it in Visual Studio at that line (logs why when it cannot).</summary>
	void OpenSource(const char* _file, int _line);
	/// <summary>The frames of an entry's call stack, named on first use (DbgHelp), kept for later.</summary>
	const std::vector<StackFrame>& StackOf(uint64_t _position);
	void DrawStack(uint64_t _position);
	std::string StackText(uint64_t _position);
	/// <returns>The actor of an entry (KLOG_OBJECT) when it is still in the open level, else nullptr.</returns>
	Actor* ActorOf(const LogEntry& _entry);
	/// <summary>Select, Focus... (menu items when _menu, else buttons).</summary>
	void ObjectActions(const LogEntry& _entry, bool _menu);
	/// <summary>The file of an entry's asset (KLOG_ASSET) in Content, empty when missing or an engine asset.</summary>
	std::filesystem::path AssetFileOf(const LogEntry& _entry);
	void AssetActions(const LogEntry& _entry, bool _menu);
	void ToggleBookmark(uint64_t _position);
	/// <summary>Drops the cached stacks of the entries no longer kept.</summary>
	void ForgetStacks(uint64_t _first);

	// ---- ConsoleTimeline.cpp
	/// <summary>Counts the new entries (timeline, repeats, totals) before they go into the store.</summary>
	void CountIncoming(const std::vector<LogEntry>& _entries);
	void DrawTimeline();
	void DrawStatisticsWindow();

	// ---- ConsoleDetails.cpp
	void DrawDetails(EditorContext& _context);

	// ---- ConsoleCommandLine.cpp
	/// <returns>Height of the command line under the list (0 when hidden).</returns>
	float CommandLineHeight();
	void DrawCommandLine(EditorContext& _context);
	void DrawCVarBrowser(EditorContext& _context);
}
