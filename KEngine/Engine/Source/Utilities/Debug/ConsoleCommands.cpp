#include "ConsoleCommands.h"
#include "Core/Engine.h"
#include "Core/Settings.h"
#include "Navigation/NavigationSystem.h"
#include "Reflection/Reflection.h"
#include "Utilities/System/FuzzySearch.h"
#include <charconv>
#include <sstream>

using namespace Krampus;

namespace
{
	struct Registry
	{
		std::vector<ConsoleCommand>	commands;
		std::vector<CVar>			cvars;
	};

	Registry& Get()
	{
		static Registry _registry;	// function-static: plugins may register from their own static init
		return _registry;
	}

	std::string Lower(std::string_view _text)
	{
		std::string _lower(_text);
		for (char& _c : _lower) _c = static_cast<char>(std::tolower(static_cast<unsigned char>(_c)));
		return _lower;
	}

	bool Same(std::string_view _a, std::string_view _b)
	{
		return _a.size() == _b.size() && std::equal(_a.begin(), _a.end(), _b.begin(),
			[](char _x, char _y) { return std::tolower(static_cast<unsigned char>(_x)) == std::tolower(static_cast<unsigned char>(_y)); });
	}

	size_t EditDistance(std::string_view _a, std::string_view _b)
	{
		std::vector<size_t> _row(_b.size() + 1);
		for (size_t _j = 0; _j <= _b.size(); ++_j) _row[_j] = _j;
		for (size_t _i = 1; _i <= _a.size(); ++_i)
		{
			size_t _diagonal = _row[0];
			_row[0] = _i;
			for (size_t _j = 1; _j <= _b.size(); ++_j)
			{
				const size_t _above = _row[_j];
				const bool _same = std::tolower(static_cast<unsigned char>(_a[_i - 1])) == std::tolower(static_cast<unsigned char>(_b[_j - 1]));
				_row[_j] = std::min({ _row[_j] + 1, _row[_j - 1] + 1, _diagonal + (_same ? 0 : 1) });
				_diagonal = _above;
			}
		}
		return _row[_b.size()];
	}

	std::string ContextNames(uint8_t _contexts)
	{
		std::string _names;
		const std::pair<uint8_t, const char*> NAMES[] = { { InEdit, "edit mode" }, { InPlay, "play" }, { InPause, "pause" } };
		for (const auto& [_flag, _name] : NAMES)
			if (_contexts & _flag) _names += (_names.empty() ? "" : ", ") + std::string(_name);
		return _names;
	}

	std::string Number(double _value)
	{
		std::string _text = std::format("{}", _value);
		return _text;
	}

	bool InRange(double _value, double _min, double _max) { return _min == _max || (_value >= _min && _value <= _max); }

	std::optional<std::string> ParseBool(std::string_view _text)
	{
		const std::string _lower = Lower(_text);
		if (_lower == "true" || _lower == "1" || _lower == "on" || _lower == "yes") return std::string("true");
		if (_lower == "false" || _lower == "0" || _lower == "off" || _lower == "no") return std::string("false");
		return std::nullopt;
	}

	template<typename T>
	std::optional<T> ParseNumber(std::string_view _text)
	{
		T _value{ };
		const auto [_end, _error] = std::from_chars(_text.data(), _text.data() + _text.size(), _value);
		if (_error != std::errc() || _end != _text.data() + _text.size()) return std::nullopt;
		return _value;
	}

	std::string RangeText(double _min, double _max) { return _min == _max ? std::string() : std::format(" ({} to {})", Number(_min), Number(_max)); }

	/// <summary>Checks one argument; _out gets its written form ("true", "0.5", the choice as declared).</summary>
	bool CheckArg(const CommandArg& _arg, const std::string& _text, std::string& _out, std::string& _error)
	{
		switch (_arg.type)
		{
		case CommandArgType::Bool:
			if (const auto _value = ParseBool(_text)) { _out = *_value; return true; }
			_error = std::format("{}: \"{}\" is not true or false.", _arg.name, _text);
			return false;
		case CommandArgType::Int:
		{
			const auto _value = ParseNumber<int>(_text);
			if (!_value) { _error = std::format("{}: \"{}\" is not a whole number.", _arg.name, _text); return false; }
			if (!InRange(*_value, _arg.min, _arg.max)) { _error = std::format("{}: {} is out of range{}.", _arg.name, *_value, RangeText(_arg.min, _arg.max)); return false; }
			_out = std::to_string(*_value);
			return true;
		}
		case CommandArgType::Float:
		{
			const auto _value = ParseNumber<double>(_text);
			if (!_value) { _error = std::format("{}: \"{}\" is not a number.", _arg.name, _text); return false; }
			if (!InRange(*_value, _arg.min, _arg.max)) { _error = std::format("{}: {} is out of range{}.", _arg.name, _text, RangeText(_arg.min, _arg.max)); return false; }
			_out = Number(*_value);
			return true;
		}
		case CommandArgType::Enum:
			for (const std::string& _choice : _arg.choices)
				if (Same(_choice, _text)) { _out = _choice; return true; }
			{
				std::string _choices;
				for (const std::string& _choice : _arg.choices) _choices += (_choices.empty() ? "" : ", ") + _choice;
				_error = std::format("{}: \"{}\" is not one of {}.", _arg.name, _text, _choices);
			}
			return false;
		default:
			_out = _text;
			return true;
		}
	}

	/// <summary>Checks a value for a variable; _out gets its written form.</summary>
	bool CheckCVar(const CVar& _cvar, const std::string& _text, std::string& _out, std::string& _error)
	{
		switch (_cvar.type)
		{
		case CVarType::Bool:
			if (const auto _value = ParseBool(_text)) { _out = *_value; return true; }
			_error = std::format("{} takes true or false, not \"{}\".", _cvar.name, _text);
			return false;
		case CVarType::Int:
		case CVarType::Float:
		{
			const auto _value = ParseNumber<double>(_text);
			if (!_value || (_cvar.type == CVarType::Int && std::floor(*_value) != *_value))
			{
				_error = std::format("{} takes a {}, not \"{}\".", _cvar.name, _cvar.type == CVarType::Int ? "whole number" : "number", _text);
				return false;
			}
			if (!InRange(*_value, _cvar.min, _cvar.max)) { _error = std::format("{}: {} is out of range{}.", _cvar.name, _text, RangeText(_cvar.min, _cvar.max)); return false; }
			_out = _cvar.type == CVarType::Int ? std::to_string(static_cast<long long>(*_value)) : Number(*_value);
			return true;
		}
		case CVarType::Vector2:
		{
			std::string _spaced = _text;
			std::replace(_spaced.begin(), _spaced.end(), ',', ' ');
			std::istringstream _stream(_spaced);
			std::string _x, _y, _more;
			_stream >> _x >> _y >> _more;
			const auto _a = ParseNumber<double>(_x), _b = ParseNumber<double>(_y);
			if (!_a || !_b || !_more.empty()) { _error = std::format("{} takes two numbers (x y), not \"{}\".", _cvar.name, _text); return false; }
			_out = Number(*_a) + ", " + Number(*_b);
			return true;
		}
		default:
			_out = _text;
			return true;
		}
	}

	const ConsoleCommand* Closest(std::string_view _name, std::string& _suggestion)
	{
		size_t _best = std::max<size_t>(2, _name.size() / 3) + 1;
		const ConsoleCommand* _command = nullptr;
		for (const ConsoleCommand& _candidate : Get().commands)
			if (const size_t _distance = EditDistance(_name, _candidate.name); _distance < _best) { _best = _distance; _command = &_candidate; _suggestion = _candidate.name; }
		for (const CVar& _candidate : Get().cvars)
			if (const size_t _distance = EditDistance(_name, _candidate.name); _distance < _best) { _best = _distance; _command = nullptr; _suggestion = _candidate.name; }
		return _command;
	}

	std::string Quoted(const std::string& _text)
	{
		if (_text.find_first_of(" \"") == std::string::npos && !_text.empty()) return _text;
		std::string _quoted = "\"";
		for (const char _c : _text) { if (_c == '"' || _c == '\\') _quoted.push_back('\\'); _quoted.push_back(_c); }
		return _quoted + "\"";
	}

	void AddCandidates(CompletionResult& _result, const std::string& _partial, const std::vector<std::string>& _values, const std::function<std::string(const std::string&)>& _detail = { })
	{
		for (const std::string& _value : _values)
		{
			const int _score = FuzzyScore(_partial, _value);
			if (_score < 0) continue;
			_result.items.push_back({ Quoted(_value), _detail ? _detail(_value) : std::string(), _score });
		}
	}

	std::vector<std::string> CVarNames()
	{
		std::vector<std::string> _names;
		for (const CVar& _cvar : Get().cvars) _names.push_back(_cvar.name);
		return _names;
	}

	std::vector<std::string> CommandAndCVarNames()
	{
		std::vector<std::string> _names = CVarNames();
		for (const ConsoleCommand& _command : Get().commands) _names.push_back(_command.name);
		return _names;
	}

	std::vector<std::string> CategoryNames()
	{
		std::vector<std::string> _names;
		for (const LogCategory* _category : Logger::GetCategories())
			if (_category) _names.push_back(_category->GetName());
		std::sort(_names.begin(), _names.end());
		return _names;
	}

	void RegisterBuiltins()
	{
		static bool _done = false;
		if (_done) return;
		_done = true;

		ConsoleCommand _help;
		_help.name = "help";
		_help.category = "Console";
		_help.description = "Lists the commands, or tells how to use one.";
		_help.args = { { .name = "command", .optional = true, .suggest = CommandAndCVarNames } };
		_help.run = [](const CommandValues& _values, CommandOutput& _output)
		{
			if (_values.Has("command"))
			{
				const std::string& _name = _values.String("command");
				if (const ConsoleCommand* _command = ConsoleCommands::Find(_name))
				{
					_output.Print(ConsoleCommands::Signature(*_command) + "  -  " + _command->description);
					for (const CommandArg& _arg : _command->args)
						if (!_arg.description.empty()) _output.Print("  " + _arg.name + ": " + _arg.description);
					if (_command->contexts != Anywhere) _output.Print("  Runs in: " + ContextNames(_command->contexts));
				}
				else if (const CVar* _cvar = ConsoleCommands::FindCVar(_name))
					_output.Print(std::format("{} ({}) = {}  -  {}", _cvar->name, ConsoleCommands::TypeName(_cvar->type), _cvar->get(), _cvar->description));
				else _output.Error("Unknown command or variable \"" + _name + "\".");
				return;
			}
			std::vector<const ConsoleCommand*> _sorted;
			for (const ConsoleCommand& _command : ConsoleCommands::All()) _sorted.push_back(&_command);
			std::sort(_sorted.begin(), _sorted.end(), [](const ConsoleCommand* _a, const ConsoleCommand* _b) { return _a->name < _b->name; });
			_output.Print(std::format("{} commands (help <command> for one; cvars for the variables):", _sorted.size()));
			for (const ConsoleCommand* _command : _sorted) _output.Print("  " + ConsoleCommands::Signature(*_command) + "  -  " + _command->description);
		};
		_help.owner = "Console";
		ConsoleCommands::Register(std::move(_help));

		ConsoleCommand _cvars;
		_cvars.name = "cvars";
		_cvars.category = "Console";
		_cvars.description = "Lists the console variables (those whose name has the text given), with their values.";
		_cvars.args = { { .name = "filter", .optional = true } };
		_cvars.run = [](const CommandValues& _values, CommandOutput& _output)
		{
			const std::string _filter = Lower(_values.String("filter"));
			size_t _shown = 0;
			for (const CVar& _cvar : ConsoleCommands::AllCVars())
			{
				if (!_filter.empty() && Lower(_cvar.name).find(_filter) == std::string::npos) continue;
				++_shown;
				_output.Print(std::format("  {} = {}{}{}  -  {}", _cvar.name, _cvar.get(), _cvar.changed && _cvar.changed() ? "  (changed)" : "",
					_cvar.readOnly ? "  (read only)" : "", _cvar.description));
			}
			if (_shown == 0) _output.Print("No variable" + (_filter.empty() ? std::string() : " has \"" + _filter + "\" in its name") + ".");
		};
		_cvars.owner = "Console";
		ConsoleCommands::Register(std::move(_cvars));

		ConsoleCommand _reset;
		_reset.name = "reset";
		_reset.category = "Console";
		_reset.description = "Puts a console variable back to the value it had before this session changed it.";
		_reset.args = { { .name = "variable", .description = "A name listed by cvars.", .suggest = CVarNames } };
		_reset.run = [](const CommandValues& _values, CommandOutput& _output)
		{
			const CVar* _cvar = ConsoleCommands::FindCVar(_values.String("variable"));
			if (!_cvar) { _output.Error("Unknown variable \"" + _values.String("variable") + "\" (cvars lists them)."); return; }
			if (_cvar->readOnly || !_cvar->reset) { _output.Error(_cvar->name + " is read only."); return; }
			_cvar->reset();
			_output.Print(_cvar->name + " = " + _cvar->get());
		};
		_reset.owner = "Console";
		ConsoleCommands::Register(std::move(_reset));

		ConsoleCommand _echo;
		_echo.name = "echo";
		_echo.category = "Console";
		_echo.description = "Prints the text.";
		_echo.args = { { .name = "text", .rest = true } };
		_echo.run = [](const CommandValues& _values, CommandOutput& _output) { _output.Print(_values.String("text")); };
		_echo.owner = "Console";
		ConsoleCommands::Register(std::move(_echo));
	}
}

// ---- CommandValues

void CommandValues::Set(const std::string& _name, std::string _value)
{
	for (auto& [_key, _stored] : values)
		if (_key == _name) { _stored = std::move(_value); return; }
	values.emplace_back(_name, std::move(_value));
}

bool CommandValues::Has(const std::string& _name) const
{
	return std::any_of(values.begin(), values.end(), [&](const auto& _value) { return _value.first == _name; });
}

const std::string& CommandValues::String(const std::string& _name) const
{
	static const std::string NONE;
	for (const auto& [_key, _value] : values)
		if (_key == _name) return _value;
	return NONE;
}

bool CommandValues::Bool(const std::string& _name) const { return String(_name) == "true"; }
int CommandValues::Int(const std::string& _name) const { return ParseNumber<int>(String(_name)).value_or(0); }
float CommandValues::Float(const std::string& _name) const { return static_cast<float>(ParseNumber<double>(String(_name)).value_or(0.0)); }

// ---- Registry

void ConsoleCommands::Register(ConsoleCommand _command)
{
	RegisterBuiltins();
	std::erase_if(Get().commands, [&](const ConsoleCommand& _other) { return Same(_other.name, _command.name); });	// same name: replaced
	Get().commands.push_back(std::move(_command));
}

void ConsoleCommands::RegisterCVar(CVar _cvar)
{
	RegisterBuiltins();
	std::erase_if(Get().cvars, [&](const CVar& _other) { return Same(_other.name, _cvar.name); });
	Get().cvars.push_back(std::move(_cvar));
}

void ConsoleCommands::Unregister(const std::string& _owner)
{
	std::erase_if(Get().commands, [&](const ConsoleCommand& _command) { return _command.owner == _owner; });
	std::erase_if(Get().cvars, [&](const CVar& _cvar) { return _cvar.owner == _owner; });
}

const ConsoleCommand* ConsoleCommands::Find(std::string_view _name)
{
	RegisterBuiltins();
	for (const ConsoleCommand& _command : Get().commands)
	{
		if (Same(_command.name, _name)) return &_command;
		for (const std::string& _alias : _command.aliases) if (Same(_alias, _name)) return &_command;
	}
	return nullptr;
}

const CVar* ConsoleCommands::FindCVar(std::string_view _name)
{
	for (const CVar& _cvar : Get().cvars)
		if (Same(_cvar.name, _name)) return &_cvar;
	return nullptr;
}

const std::vector<ConsoleCommand>& ConsoleCommands::All() { RegisterBuiltins(); return Get().commands; }
const std::vector<CVar>& ConsoleCommands::AllCVars() { return Get().cvars; }

const char* ConsoleCommands::TypeName(CVarType _type)
{
	switch (_type)
	{
	case CVarType::Bool:	return "bool";
	case CVarType::Int:		return "int";
	case CVarType::Float:	return "float";
	case CVarType::Vector2:	return "x y";
	default:				return "text";
	}
}

std::string ConsoleCommands::Signature(const ConsoleCommand& _command)
{
	std::string _text = _command.name;
	for (const CommandArg& _arg : _command.args)
		_text += _arg.optional ? " [" + _arg.name + "]" : " <" + _arg.name + ">";
	return _text;
}

// ---- Variables

CVar ConsoleCommands::FromSetting(SettingsSection& _section, const std::string& _property, std::string _name, std::string _category, std::string _owner)
{
	CVar _cvar;
	_cvar.name = std::move(_name);
	_cvar.category = std::move(_category);
	_cvar.owner = std::move(_owner);
	const PropertyInfo* _info = _section.FindProperty(_property);
	if (!_info)
	{
		_cvar.readOnly = true;
		_cvar.note = "no property " + _property + " in " + _section.Title();
		_cvar.get = [] { return std::string("?"); };
		return _cvar;
	}
	_cvar.description = _info->tooltip + std::format(" (Settings > {} > {}; changed here: this session only.)", _section.Title(), _property);
	_cvar.min = _info->min;
	_cvar.max = _info->max;
	switch (_info->type)
	{
	case PropertyType::Bool:	_cvar.type = CVarType::Bool; break;
	case PropertyType::Int:		_cvar.type = CVarType::Int; break;
	case PropertyType::Float:	_cvar.type = CVarType::Float; break;
	case PropertyType::Vector2:	_cvar.type = CVarType::Vector2; break;
	case PropertyType::String:	_cvar.type = CVarType::String; break;
	default:					_cvar.readOnly = true; _cvar.note = "this kind of setting is edited in the Settings window"; break;
	}
	if (_info->readOnly || _info->apply == SettingApply::Restart)
	{
		_cvar.readOnly = true;
		_cvar.note = "takes effect at the next start: change it in the Settings window";
	}
	SettingsSection* _settings = &_section;
	_cvar.get = [_settings, _property] { return _settings->GetText(_property).value_or("?"); };
	_cvar.set = [_settings, _property](const std::string& _text) { return _settings->SetSessionText(_property, _text); };
	_cvar.reset = [_settings, _property] { _settings->ClearSessionText(_property); };
	_cvar.changed = [_settings, _property] { return _settings->HasSessionText(_property); };
	_cvar.original = [_settings, _property] { return _settings->TextToSave(_property, _settings->GetText(_property).value_or("")); };
	return _cvar;
}

namespace
{
	template<typename T>
	CVar FromPointer(T* _value, std::string _name, std::string _description, std::string _category, std::string _owner, CVarType _type, double _min, double _max)
	{
		CVar _cvar;
		_cvar.name = std::move(_name);
		_cvar.description = std::move(_description);
		_cvar.category = std::move(_category);
		_cvar.owner = std::move(_owner);
		_cvar.type = _type;
		_cvar.min = _min;
		_cvar.max = _max;
		const T _initial = *_value;
		const auto _text = [](T _v) -> std::string
		{
			if constexpr (std::is_same_v<T, bool>) return _v ? "true" : "false";
			else return Number(static_cast<double>(_v));
		};
		_cvar.get = [_value, _text] { return _text(*_value); };
		_cvar.set = [_value](const std::string& _written)
		{
			if constexpr (std::is_same_v<T, bool>) *_value = _written == "true";
			else *_value = static_cast<T>(ParseNumber<double>(_written).value_or(0.0));
			return true;
		};
		_cvar.reset = [_value, _initial] { *_value = _initial; };
		_cvar.changed = [_value, _initial] { return *_value != _initial; };
		_cvar.original = [_initial, _text] { return _text(_initial); };
		return _cvar;
	}
}

CVar ConsoleCommands::FromValue(bool* _value, std::string _name, std::string _description, std::string _category, std::string _owner)
{
	return FromPointer(_value, std::move(_name), std::move(_description), std::move(_category), std::move(_owner), CVarType::Bool, 0.0, 0.0);
}

CVar ConsoleCommands::FromValue(float* _value, std::string _name, std::string _description, std::string _category, std::string _owner, double _min, double _max)
{
	return FromPointer(_value, std::move(_name), std::move(_description), std::move(_category), std::move(_owner), CVarType::Float, _min, _max);
}

CVar ConsoleCommands::FromValue(int* _value, std::string _name, std::string _description, std::string _category, std::string _owner, double _min, double _max)
{
	return FromPointer(_value, std::move(_name), std::move(_description), std::move(_category), std::move(_owner), CVarType::Int, _min, _max);
}

// ---- The engine's own

void ConsoleCommands::RegisterEngine(Engine& _engine)
{
	Unregister("Engine");
	EngineSettings& _settings = _engine.GetSettings();
	const std::tuple<SettingsSection*, const char*, const char*, const char*> SETTINGS[] =
	{
		{ &_settings.time, "timeScale", "t.TimeScale", "Time" }, { &_settings.time, "maxFrameRate", "t.MaxFPS", "Time" },
		{ &_settings.window, "verticalSync", "r.VSync", "Render" }, { &_settings.audio, "globalVolume", "a.Volume", "Audio" },
		{ &_settings.physics, "gravity", "p.Gravity", "Physics" }, { &_settings.physics, "subSteps", "p.SubSteps", "Physics" },
		{ &_settings.physics, "sleeping", "p.Sleeping", "Physics" }, { &_settings.physics, "continuous", "p.Continuous", "Physics" },
		{ &_settings.physics, "maxLinearSpeed", "p.MaxLinearSpeed", "Physics" },
	};
	for (const auto& [_section, _property, _name, _category] : SETTINGS)
		RegisterCVar(FromSetting(*_section, _property, _name, _category, "Engine"));
	RegisterCVar(FromValue(&NavigationSystem::showNavigation, "debug.ShowNavigation",
		"Draws the navigation meshes, modifiers, links and agent paths (also View > Show Navigation).", "Debug", "Engine"));

	ConsoleCommand _categories;
	_categories.name = "log.categories";
	_categories.category = "Log";
	_categories.description = "Lists the log categories and the level each one is written from.";
	_categories.run = [](const CommandValues&, CommandOutput& _output)
	{
		for (const LogCategory* _category : Logger::GetCategories())
			if (_category)
				_output.Print(std::format("  {}: {}{}", _category->GetName(), VerbosityName(_category->GetVerbosity()), _category->HasOverride() ? " (changed)" : ""));
	};
	_categories.owner = "Engine";
	Register(std::move(_categories));

	ConsoleCommand _level;
	_level.name = "log.level";
	_level.category = "Log";
	_level.description = "The lowest level written for a category, this session only (warnings and errors are always written).";
	_level.args =
	{
		{ .name = "category", .description = "A name listed by log.categories.", .suggest = CategoryNames },
		{ .name = "level", .type = CommandArgType::Enum, .description = "Default puts back the declared level.",
			.choices = { "Default", "VeryVerbose", "Verbose", "Log", "Display", "Warning" } },
	};
	_level.run = [](const CommandValues& _values, CommandOutput& _output)
	{
		LogCategory* _category = Logger::FindCategory(_values.String("category"));
		if (!_category) { _output.Error("No category \"" + _values.String("category") + "\" (log.categories lists them)."); return; }
		const std::string& _choice = _values.String("level");
		if (_choice == "Default") _category->ResetVerbosity();
		else
			for (int _type = VeryVerbose; _type <= Warning; ++_type)
				if (_choice == VerbosityName(static_cast<VerbosityType>(_type))) _category->SetVerbosity(static_cast<VerbosityType>(_type));
		_output.Print(std::format("{} is written from {}.", _category->GetName(), VerbosityName(_category->GetVerbosity())));
	};
	_level.owner = "Engine";
	Register(std::move(_level));
}

// ---- Parsing, running, completing

std::vector<std::string> ConsoleCommands::Tokenize(std::string_view _line, std::string& _error)
{
	_error.clear();
	std::vector<std::string> _tokens;
	std::string _current;
	bool _quoted = false, _inToken = false;
	for (size_t _i = 0; _i < _line.size(); ++_i)
	{
		const char _c = _line[_i];
		if (_quoted && _c == '\\' && _i + 1 < _line.size() && (_line[_i + 1] == '"' || _line[_i + 1] == '\\')) { _current.push_back(_line[++_i]); continue; }
		if (_c == '"') { _quoted = !_quoted; _inToken = true; continue; }
		if (!_quoted && (_c == ' ' || _c == '\t'))
		{
			if (_inToken) _tokens.push_back(std::move(_current));
			_current.clear();
			_inToken = false;
			continue;
		}
		_current.push_back(_c);
		_inToken = true;
	}
	if (_quoted) _error = "A quote is not closed.";
	if (_inToken) _tokens.push_back(std::move(_current));
	return _tokens;
}

bool ConsoleCommands::Execute(std::string_view _line, uint8_t _context, CommandOutput& _output)
{
	RegisterBuiltins();
	std::string _error;
	const std::vector<std::string> _tokens = Tokenize(_line, _error);
	if (!_error.empty()) { _output.Error(_error); return false; }
	if (_tokens.empty()) return false;

	if (const CVar* _cvar = FindCVar(_tokens[0]); _cvar && !Find(_tokens[0]))
	{
		if (_tokens.size() == 1)
		{
			_output.Print(std::format("{} = {}{}  -  {}", _cvar->name, _cvar->get(), _cvar->changed && _cvar->changed() && _cvar->original
				? " (was " + _cvar->original() + ")" : "", _cvar->description));
			return true;
		}
		if (_cvar->readOnly || !_cvar->set) { _output.Error(_cvar->name + " is read only" + (_cvar->note.empty() ? "." : ": " + _cvar->note + ".")); return false; }
		std::string _text = _tokens[1];
		for (size_t _i = 2; _i < _tokens.size(); ++_i) _text += " " + _tokens[_i];	// "p.Gravity 0 500"
		if (_tokens.size() > 2 && _cvar->type != CVarType::Vector2 && _cvar->type != CVarType::String)
		{
			_output.Error(std::format("{} takes one value, not {}.", _cvar->name, _tokens.size() - 1));
			return false;
		}
		std::string _written;
		if (!CheckCVar(*_cvar, _text, _written, _error)) { _output.Error(_error); return false; }
		if (!_cvar->set(_written)) { _output.Error(_cvar->name + " refused \"" + _written + "\"."); return false; }
		_output.Print(std::format("{} = {}", _cvar->name, _cvar->get()));
		return true;
	}

	const ConsoleCommand* _command = Find(_tokens[0]);
	if (!_command)
	{
		std::string _suggestion;
		Closest(_tokens[0], _suggestion);
		_output.Error(std::format("Unknown command \"{}\".{} Type help for the list.", _tokens[0], _suggestion.empty() ? "" : " Did you mean " + _suggestion + "?"));
		return false;
	}
	if (!(_command->contexts & _context))
	{
		_output.Error(std::format("{} only runs in {}.", _command->name, ContextNames(_command->contexts)));
		return false;
	}

	CommandValues _values;
	std::vector<bool> _given(_command->args.size(), false);
	size_t _next = 0;
	const std::string _usage = "Usage: " + Signature(*_command);
	for (size_t _i = 1; _i < _tokens.size(); ++_i)
	{
		const std::string& _token = _tokens[_i];
		size_t _index = std::string::npos;
		std::string _text = _token;
		// name=value: a named argument, in any place.
		if (const size_t _equal = _token.find('='); _equal != std::string::npos && _equal > 0)
			for (size_t _a = 0; _a < _command->args.size(); ++_a)
				if (Same(_command->args[_a].name, std::string_view(_token).substr(0, _equal))) { _index = _a; _text = _token.substr(_equal + 1); }
		if (_index == std::string::npos)
		{
			while (_next < _command->args.size() && _given[_next]) ++_next;
			if (_next >= _command->args.size()) { _output.Error(std::format("Too many arguments: \"{}\" is extra. {}", _token, _usage)); return false; }
			_index = _next;
			if (_command->args[_index].rest)
				for (size_t _r = _i + 1; _r < _tokens.size(); ++_r) _text += " " + _tokens[_r];
		}
		const CommandArg& _arg = _command->args[_index];
		std::string _written;
		if (!CheckArg(_arg, _text, _written, _error)) { _output.Error(_error + " " + _usage); return false; }
		_values.Set(_arg.name, std::move(_written));
		_given[_index] = true;
		if (_arg.rest && _text != _token) break;
	}
	for (size_t _a = 0; _a < _command->args.size(); ++_a)
	{
		const CommandArg& _arg = _command->args[_a];
		if (_given[_a]) continue;
		if (!_arg.optional) { _output.Error(std::format("Missing {}. {}", _arg.name, _usage)); return false; }
		if (!_arg.defaultValue.empty()) _values.Set(_arg.name, _arg.defaultValue);
	}
	_command->run(_values, _output);
	return !_output.failed;
}

CompletionResult ConsoleCommands::Complete(std::string_view _line, uint8_t _context)
{
	RegisterBuiltins();
	CompletionResult _result;
	// Where the word being typed starts: after the last space outside quotes.
	bool _quoted = false;
	for (size_t _i = 0; _i < _line.size(); ++_i)
	{
		if (_line[_i] == '\\' && _quoted) { ++_i; continue; }
		if (_line[_i] == '"') _quoted = !_quoted;
		else if (!_quoted && (_line[_i] == ' ' || _line[_i] == '\t')) _result.from = _i + 1;
	}
	std::string _error;
	const std::vector<std::string> _done = Tokenize(_line.substr(0, _result.from), _error);
	std::vector<std::string> _partialTokens = Tokenize(_line.substr(_result.from), _error);
	std::string _partial = _partialTokens.empty() ? std::string() : _partialTokens.front();

	if (_done.empty())	// the name
	{
		for (const ConsoleCommand& _command : Get().commands)
		{
			if (!(_command.contexts & _context)) continue;
			const int _score = FuzzyScore(_partial, _command.name);
			if (_score >= 0) _result.items.push_back({ _command.name, _command.description, _score });
		}
		for (const CVar& _cvar : Get().cvars)
		{
			const int _score = FuzzyScore(_partial, _cvar.name);
			if (_score >= 0) _result.items.push_back({ _cvar.name, "= " + _cvar.get() + "  " + _cvar.description, _score });
		}
	}
	else if (const CVar* _cvar = FindCVar(_done[0]); _cvar && !Find(_done[0]))
	{
		_result.signature = std::format("{} <{}{}>", _cvar->name, TypeName(_cvar->type), RangeText(_cvar->min, _cvar->max));
		_result.argument = 0;
		if (_done.size() == 1 && _cvar->type == CVarType::Bool) AddCandidates(_result, _partial, { "true", "false" });
		if (_done.size() == 1 && _result.items.empty() && _partial.empty()) _result.items.push_back({ _cvar->get(), "current value", 0 });
	}
	else if (const ConsoleCommand* _command = Find(_done[0]))
	{
		_result.signature = Signature(*_command);
		size_t _index = 0;
		for (size_t _i = 1; _i < _done.size(); ++_i)
			if (_done[_i].find('=') == std::string::npos) ++_index;
		const CommandArg* _arg = nullptr;
		if (const size_t _equal = _partial.find('='); _equal != std::string::npos)
		{
			for (const CommandArg& _named : _command->args)
				if (Same(_named.name, std::string_view(_partial).substr(0, _equal))) _arg = &_named;
			_partial.erase(0, _equal + 1);
			_result.from += _equal + 1;
		}
		else if (!_command->args.empty())
		{
			if (_index >= _command->args.size() && _command->args.back().rest) _index = _command->args.size() - 1;
			if (_index < _command->args.size()) _arg = &_command->args[_index];
		}
		if (_arg)
		{
			_result.argument = static_cast<int>(_arg - _command->args.data());
			if (_arg->type == CommandArgType::Bool) AddCandidates(_result, _partial, { "true", "false" });
			if (_arg->type == CommandArgType::Enum) AddCandidates(_result, _partial, _arg->choices);
			if (_arg->suggest) AddCandidates(_result, _partial, _arg->suggest());
		}
	}
	std::stable_sort(_result.items.begin(), _result.items.end(), [](const Completion& _a, const Completion& _b) { return _a.score > _b.score; });
	if (_result.items.size() > 50) _result.items.resize(50);
	return _result;
}

std::string ConsoleCommands::HistoryText(std::string_view _line)
{
	std::string _error;
	const std::vector<std::string> _tokens = Tokenize(_line, _error);
	if (_tokens.empty()) return std::string(_line);
	if (const ConsoleCommand* _command = Find(_tokens[0]))
		for (const CommandArg& _arg : _command->args)
			if (_arg.sensitive) return _tokens[0];
	return std::string(_line);
}
