#pragma once
#include "ViewportSettings.h"	// KVIEWPORT_ENUM

namespace Krampus
{
	/// <summary>
	/// Preferences of the Console panel. Saved next to EditorSettings in Settings/Editor/EditorSettings.cfg, under [ConsoleSettings].
	/// The older Console switches (consoleMaxLines, autoScrollConsole, the level filters, consoleShowSource) stay in EditorSettings so
	/// the saved values of existing projects are kept. Personal and editor only: they never change what the Logger writes.
	/// </summary>
	class ConsoleSettings : public SettingsSection
	{
		KCLASS(ConsoleSettings, IGameObject)

	public:
		enum ViewMode { Compact, Detailed, Raw, Table };

		const char* Title() const override { return "Console"; }
		const char* Description() const override { return "Look and behavior of the Console panel. Editor only: hiding lines here never stops the Logger from writing them (Saved/Logs/log.txt)."; }

		// ---- Appearance
		KVIEWPORT_ENUM(viewMode, "Compact", "Detailed", "Raw", "Table") = Compact;
		KPROPERTY(Bool, showTimestamps) = true;
		KPROPERTY(Bool, showIcons) = true;
		KPROPERTY(Bool, showCategories) = true;
		KPROPERTY(Bool, showDetails) = true;
		KPROPERTY_RANGE(Float, detailsHeight, 60.f, 800.f) = 150.f;
		KPROPERTY(Bool, showTimeline) = true;

		// ---- Search
		KPROPERTY(Bool, searchCaseSensitive) = false;
		KPROPERTY(Bool, searchRegex) = false;
		KPROPERTY(Bool, highlightMatches) = true;

		// ---- Behavior
		KPROPERTY(Bool, clearOnPlay) = false;
		KPROPERTY(Bool, clearOnCompile) = false;
		KPROPERTY(Bool, notifyErrors) = true;
		KPROPERTY(Bool, collapse) = false;
		KPROPERTY(Bool, openOnError) = false;
		KPROPERTY(Bool, openOnBuildFailure) = false;

		// ---- Animations (their speed and Reduced Motion are the editor's: Settings > Editor > Animations)
		KPROPERTY(Bool, animations) = true;
		KPROPERTY(Bool, smoothScrolling) = true;

		// ---- Diagnostics
		KVIEWPORT_ENUM(captureStack, "Never", "Errors", "Warnings and errors") = 1;	// Errors
		KPROPERTY(Bool, showSystemFrames) = false;

		// Command line
		KPROPERTY(Bool, showCommandLine) = true;
		KPROPERTY(Bool, autocomplete) = true;
		KPROPERTY_RANGE(Int, commandHistorySize, 0, 1000) = 100;
		KPROPERTY(Bool, persistCommandHistory) = true;

		KTOOLTIP(viewMode, "Compact: level, time and message. Detailed: every column known (frame, thread, source...). Raw: the lines as in the log file. Table: columns you choose, resize and move (right click a header).");
		KTOOLTIP(showTimestamps, "Compact view: the time of each line, before the message.");
		KTOOLTIP(showIcons, "Compact and Detailed views: an icon for the messages, warnings and errors (the level also has its color and its name in the details).");
		KTOOLTIP(showCategories, "Compact view: the category of each line (Network, Physics...), before the message.");
		KTOOLTIP(showDetails, "The details of the selected line under the list: full message, level, category, time, frame, thread, source.");
		KTOOLTIP(detailsHeight, "Height of the details under the list, in pixels (or drag the line between them).");
		KTOOLTIP(searchCaseSensitive, "The search tells capitals from small letters (Aa button of the Console).");
		KTOOLTIP(searchRegex, "The plain words of the search are regular expressions, ECMAScript like JavaScript (.* button of the Console). The fields (level:, file:...) stay plain text.");
		KTOOLTIP(highlightMatches, "The words found are marked in the lines of the Console.");
		KTOOLTIP(showTimeline, "A strip under the list: how many lines, warnings and errors were written each second. Wheel: zoom; drag: move; click: go to that moment; Shift+drag: show only that time.");
		KTOOLTIP(collapse, "Lines alike (same level, category, source line, message, actor and asset) shown once with their count. The details go through each occurrence.");
		KTOOLTIP(captureStack, "Lines that keep their call stack, shown in the details (names looked up only then). Errors: cheap, a line rarely fails. Warnings and errors: more context, a little slower when many warnings come.");
		KTOOLTIP(showSystemFrames, "The call stack also shows the frames of Windows, of the C runtime and of the Logger itself.");
		KTOOLTIP(clearOnPlay, "Empties the Console when Play starts. The log file keeps everything.");
		KTOOLTIP(clearOnCompile, "Empties the Console when a compilation starts (Compile, F7). The log file keeps everything.");

		KTOOLTIP(showCommandLine, "A field under the list to type commands (help lists them) and console variables (cvars).");
		KTOOLTIP(autocomplete, "The command line shows the commands, variables and values that match what is typed. Tab: take the highlighted one.");
		KTOOLTIP(commandHistorySize, "Lines typed that Up / Down bring back (0: none kept).");
		KTOOLTIP(persistCommandHistory, "The lines typed are kept for the next start, in Saved/Editor/ConsoleHistory.txt. Arguments marked sensitive are never written.");
		KMETA(showCommandLine, .Category("Command Line"));
		KMETA(autocomplete, .Category("Command Line").Keywords("completion suggest"));
		KMETA(commandHistorySize, .Category("Command Line"));
		KMETA(persistCommandHistory, .Category("Command Line").Keywords("save history"));
		KMETA(viewMode, .Category("Appearance"));
		KMETA(showTimestamps, .Category("Appearance"));
		KMETA(showIcons, .Category("Appearance"));
		KMETA(showCategories, .Category("Appearance"));
		KMETA(showDetails, .Category("Appearance"));
		KMETA(detailsHeight, .Category("Appearance"));
		KMETA(searchCaseSensitive, .Category("Search"));
		KMETA(searchRegex, .Category("Search").Keywords("regular expression pattern"));
		KMETA(highlightMatches, .Category("Search"));
		KMETA(clearOnPlay, .Category("Behavior"));
		KMETA(clearOnCompile, .Category("Behavior"));
		KTOOLTIP(notifyErrors, "A notification when errors are logged while the Console does not have the focus: one at most every 10 seconds, with the count and a button to show them. Build errors have their own.");
		KMETA(notifyErrors, .Category("Behavior").Keywords("toast popup alert"));
		KMETA(showTimeline, .Category("Appearance"));
		KMETA(collapse, .Category("Behavior").Keywords("duplicate group same"));
		KMETA(captureStack, .Category("Diagnostics").Keywords("call stack trace"));
		KMETA(showSystemFrames, .Category("Diagnostics").Keywords("call stack trace"));
		KTOOLTIP(openOnError, "When an error is logged, the Console comes to the front (at most every 10 seconds, never while you type in a field). Its filters stay as they are.");
		KMETA(openOnError, .Category("Behavior").Keywords("focus show error popup"));
		KTOOLTIP(openOnBuildFailure, "When a Compile or a Package fails, the Console comes to the front on its Build channel, with only the errors (its search is replaced).");
		KMETA(openOnBuildFailure, .Category("Behavior").Keywords("focus show compile build failed"));
		KTOOLTIP(animations, "Short transitions of the Console: hover and selection fade, filter buttons, menus, details, expanded messages, the line reached by F3 / F4, the command line after Enter. Never a wait: the action is done first. Off: everything at once. Also off when the editor's animations are off.");
		KMETA(animations, .Category("Animations").Keywords("motion transition fade"));
		KTOOLTIP(smoothScrolling, "The mouse wheel and the jumps (F3, F4, bookmarks, the newest lines) glide instead of jumping. Dragging the scrollbar stays immediate; a wheel or a drag stops a glide at once. Off with Reduced Motion.");
		KMETA(smoothScrolling, .Category("Animations").Keywords("motion scroll wheel"));
	};
}
