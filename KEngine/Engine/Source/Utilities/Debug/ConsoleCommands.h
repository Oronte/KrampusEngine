#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace Krampus
{
	class SettingsSection;
	class Engine;

	/// <summary>Where a command may run: the editor tells which one it is in (ConsoleCommands::Execute).</summary>
	enum CommandContext : uint8_t
	{
		InEdit		= 1,		// the editor, the level frozen
		InPlay		= 2,		// the game runs
		InPause		= 4,		// the game is paused
		Anywhere	= InEdit | InPlay | InPause,
	};

	enum class CommandArgType : uint8_t { Bool, Int, Float, String, Enum };

	/// <summary>One argument of a console command.</summary>
	struct CommandArg
	{
		std::string							name;
		CommandArgType						type			= CommandArgType::String;
		std::string							description;
		bool								optional		= false;
		std::string							defaultValue;			// given when optional and missing (empty: absent, Has() is false)
		double								min				= 0.0;	// numbers: min == max: no limit
		double								max				= 0.0;
		std::vector<std::string>			choices;				// Enum: the values accepted (any case), the first one written is kept
		std::function<std::vector<std::string>()> suggest;			// values the autocompletion offers (scene names, categories...)
		bool								rest			= false;	// String, last argument only: takes the rest of the line ("echo")
		bool								sensitive		= false;	// never kept in the history
	};

	/// <summary>The arguments of a command, checked and named (CommandArg::name).</summary>
	class CommandValues
	{
		std::vector<std::pair<std::string, std::string>>	values;

	public:
		void Set(const std::string& _name, std::string _value);
		[[nodiscard]] bool Has(const std::string& _name) const;
		[[nodiscard]] const std::string& String(const std::string& _name) const;	// "" when absent
		[[nodiscard]] bool Bool(const std::string& _name) const;
		[[nodiscard]] int Int(const std::string& _name) const;
		[[nodiscard]] float Float(const std::string& _name) const;
	};

	/// <summary>What a command prints. The editor's Console shows it (Command category of the Logger).</summary>
	struct CommandOutput
	{
		std::vector<std::pair<bool, std::string>>	lines;		// true: an error
		bool										failed	= false;

		void Print(std::string _text) { lines.emplace_back(false, std::move(_text)); }
		void Error(std::string _text) { lines.emplace_back(true, std::move(_text)); failed = true; }
	};

	/// <summary>
	/// A command of the Console: "log.level Physics Verbose". Registered explicitly (ConsoleCommands::Register), never made from the
	/// reflected functions on its own. run is called on the main thread, with arguments already checked against args.
	/// </summary>
	struct ConsoleCommand
	{
		std::string										name;			// "log.level": any case when typed
		std::vector<std::string>						aliases;
		std::string										description;
		std::string										category;		// "Log", "Scene", "Game"...
		std::vector<CommandArg>							args;
		uint8_t											contexts	= Anywhere;
		std::function<void(const CommandValues&, CommandOutput&)> run;
		std::string										owner;			// who registered it ("Engine", "Editor", a plugin): Unregister removes all of an owner
	};

	enum class CVarType : uint8_t { Bool, Int, Float, String, Vector2 };

	/// <summary>
	/// A console variable: a value of the engine explicitly exposed by name ("t.TimeScale"), read and set from the Console for this
	/// session. It points at the real value (a setting, a debug flag); it never copies it.
	/// </summary>
	struct CVar
	{
		std::string										name;
		std::string										description;
		std::string										category;
		CVarType										type		= CVarType::String;
		double											min			= 0.0;	// min == max: no limit
		double											max			= 0.0;
		bool											readOnly	= false;
		std::string										note;			// why read only, or when it takes effect
		std::function<std::string()>					get;
		std::function<bool(const std::string&)>		set;			// gets a value already checked (type, range), in its written form
		std::function<void()>							reset;			// back to the value before the session
		std::function<std::string()>					original;		// that value
		std::function<bool()>							changed;		// set this session
		std::string										owner;
	};

	/// <summary>A suggestion of the autocompletion.</summary>
	struct Completion
	{
		std::string		text;			// what replaces the word being typed
		std::string		detail;			// description, or the current value of a variable
		int				score	= 0;
	};

	struct CompletionResult
	{
		size_t						from		= 0;	// the word being typed: [from, end of the line)
		std::vector<Completion>		items;				// best first
		std::string					signature;			// "log.level <category> <level>" when a command is typed
		int							argument	= -1;	// the argument being typed in signature (-1: the name)
	};

	/// <summary>
	/// The commands and variables of the Console. The engine registers its own (RegisterEngine), the editor and the plugins theirs.
	/// Main thread only. Nothing here runs the system's shell or any code typed by the user: a line is a name and checked arguments.
	/// </summary>
	namespace ConsoleCommands
	{
		void Register(ConsoleCommand _command);
		void RegisterCVar(CVar _cvar);
		/// <summary>Removes every command and variable of that owner (a plugin turned off, the editor unloading).</summary>
		void Unregister(const std::string& _owner);

		[[nodiscard]] const ConsoleCommand* Find(std::string_view _name);
		[[nodiscard]] const CVar* FindCVar(std::string_view _name);
		[[nodiscard]] const std::vector<ConsoleCommand>& All();
		[[nodiscard]] const std::vector<CVar>& AllCVars();

		/// <summary>A variable on a property of a settings section (its type, range and tooltip are the property's). Set: for this session only.</summary>
		CVar FromSetting(SettingsSection& _section, const std::string& _property, std::string _name, std::string _category, std::string _owner);
		/// <summary>A variable on a plain value of the engine (a debug flag); reset puts back the value it had when registered.</summary>
		CVar FromValue(bool* _value, std::string _name, std::string _description, std::string _category, std::string _owner);
		CVar FromValue(float* _value, std::string _name, std::string _description, std::string _category, std::string _owner, double _min = 0.0, double _max = 0.0);
		CVar FromValue(int* _value, std::string _name, std::string _description, std::string _category, std::string _owner, double _min = 0.0, double _max = 0.0);

		/// <summary>The engine's commands and variables (settings, log, debug). Again after a hot reload: replaces those of "Engine".</summary>
		void RegisterEngine(Engine& _engine);

		/// <summary>Words separated by spaces, "quoted parts" with \" and \\ inside. _error says what is wrong (an unclosed quote).</summary>
		std::vector<std::string> Tokenize(std::string_view _line, std::string& _error);

		/// <summary>
		/// Runs a line: a command with its arguments, "name" (shows a variable), "name value" (sets it). _context: where the editor is.
		/// </summary>
		/// <returns>False when nothing ran (unknown name, bad arguments, not here): _output says why.</returns>
		bool Execute(std::string_view _line, uint8_t _context, CommandOutput& _output);

		/// <summary>What the line can be completed with (the cursor at its end), and the signature of the command typed.</summary>
		CompletionResult Complete(std::string_view _line, uint8_t _context);

		/// <summary>The line as the history keeps it: the command alone when an argument is sensitive.</summary>
		std::string HistoryText(std::string_view _line);

		/// <summary>"log.level <category> <level> [x]": the arguments, optional ones in brackets.</summary>
		std::string Signature(const ConsoleCommand& _command);
		const char* TypeName(CVarType _type);
	}
}
