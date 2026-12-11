#pragma once
#include "Utilities/Debug/Logger.h"
#include <istream>

namespace Krampus
{
	// The Console's exports, the log files read back and the masking of the bug report (no ImGui: EngineTests checks them).

	enum class ExportFormat : uint8_t { Text, Csv, Json, Markdown };

	struct ExportOptions
	{
		ExportFormat	format		= ExportFormat::Text;
		bool			time		= true;		// date and time of each line
		bool			category	= true;
		bool			source		= true;		// file, line, function
		bool			fullPaths	= false;	// the file's whole path, else its name
		bool			stack		= true;		// the call stack, when the line has one
		bool			metadata	= false;	// frame, thread, actor, asset, id
		bool			bom			= false;	// UTF-8 with a byte order mark (Excel reads accents right); always UTF-8
	};

	/// <summary>A line to export: the entry, the name of its category and its stack already named ("Function  File.cpp:12").</summary>
	struct ExportRow
	{
		const LogEntry*				entry		= nullptr;
		std::string					category;
		std::vector<std::string>	stack;
	};

	[[nodiscard]] const char* FormatExtension(ExportFormat _format);	// ".txt", ".csv", ".json", ".md"
	[[nodiscard]] std::string ExportLogs(const std::vector<ExportRow>& _rows, const ExportOptions& _options);

	/// <summary>A line of a log file read back (Saved/Logs/log.txt or a copy). entry.file / entry.function point into file / function:
	/// keep the vector as it is (no push, no move of its items) while the entries are used.</summary>
	struct ImportedLine
	{
		LogEntry		entry;
		std::string		category;
		std::string		file;
		std::string		function;
		std::string		time;		// as written: "11/12/2026 10:58:21"
	};

	/// <summary>
	/// Reads a log file written by the Logger: "[date time] Level: Category: message (File : X | Func : Y | Line : N)". A line without the
	/// "[date" start continues the message above (multi-line messages). A line of another form is kept whole as a Log message.
	/// </summary>
	[[nodiscard]] std::vector<ImportedLine> ParseLogFile(std::istream& _in);

	/// <summary>Replaces each of _paths (any case, / or \) by its _labels one: "C:\Users\Me\Proj\Content\A.png" -> "<Project>/Content/A.png".</summary>
	[[nodiscard]] std::string MaskPaths(std::string _text, const std::vector<std::pair<std::string, std::string>>& _paths);
}
