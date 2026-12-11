#pragma once
#include "Utilities/Debug/Logger.h"
#include <regex>
#include <optional>

namespace Krampus
{
	/// <summary>
	/// The Console's search (no ImGui: EngineTests checks it). A query is words separated by spaces, all of them needed (AND):
	///   physics timeout          both words, anywhere (message, category, file name, function)
	///   "two words"              a phrase
	///   -timeout                 not this word
	///   a,b                      one of them (OR)
	///   level:warning            a field: level, category (cat), file, function (func), thread, frame, message (msg), actor, asset
	///   level:>=warning  frame:100..200  frame:>=1500  thread:main  -category:Input  file:"My File.cpp"
	/// With regex on, the plain words are ECMAScript regular expressions (fields stay plain text).
	/// </summary>
	class LogQuery
	{
	public:
		enum class Field { Any, Message, Category, File, Function, Level, Thread, Frame, Actor, Asset };

		struct Term
		{
			Field						field	= Field::Any;
			bool						negate	= false;
			std::vector<std::string>	values;				// OR; lowercase unless the search is case sensitive
			std::vector<std::regex>		patterns;			// regex mode, plain words only (same order as values)
			int							minLevel = -1;		// level:>=warning
			uint32_t					levelMask = 0;		// level:warning,error (bit per VerbosityType)
			uint64_t					from	= 0, to = UINT64_MAX;	// frame or thread range
		};

		static constexpr size_t		MAX_PATTERN		= 256;		// longer regular expressions are refused
		static constexpr size_t		REGEX_SPAN		= 2048;		// a regular expression looks at this many characters of a text at most

	private:
		std::vector<Term>	terms;
		bool				caseSensitive	= false;
		bool				regex			= false;
		std::string			error;

	public:
		/// <summary>Reads _text. On a mistake (bad regex, bad value), Error() says it and the query keeps no term.</summary>
		void Parse(std::string_view _text, bool _caseSensitive, bool _regex);

		[[nodiscard]] bool IsEmpty() const { return terms.empty(); }
		[[nodiscard]] const std::string& Error() const { return error; }
		[[nodiscard]] const std::vector<Term>& Terms() const { return terms; }

		/// <returns>True when the entry has every term. _category: its category's name ("" for none).</returns>
		[[nodiscard]] bool Matches(const LogEntry& _entry, std::string_view _category) const;

		/// <summary>Where the words looked for appear in _text (start, length), sorted, at most 64: what the Console highlights.</summary>
		void Highlights(std::string_view _text, std::vector<std::pair<size_t, size_t>>& _out) const;

		/// <returns>VerbosityType for "warning", "Error", "info"... or -1.</returns>
		static int ParseLevel(std::string_view _name);
	};

	/// <summary>
	/// Where a line comes from, for the Console's channels: one store, each channel only a filter over it. Build: the Build category;
	/// Network: a category whose name starts with Net or Steam; else by the source file: Plugins/, Content/Scripts/ (Gameplay),
	/// KEngine/Editor/, KEngine/Engine/. Other: none of these (a file elsewhere, no file); it is only in All.
	/// </summary>
	enum class LogChannel : uint8_t { All, Engine, Gameplay, Editor, Build, Network, Plugins, Other };
	static constexpr int LOG_CHANNEL_COUNT = 7;	// the ones the Console shows as tabs (All to Plugins)

	[[nodiscard]] LogChannel ChannelOf(const LogEntry& _entry, std::string_view _category);
	[[nodiscard]] const char* ChannelName(LogChannel _channel);
}
