#include "TestFramework.h"
#include "Utilities/Debug/ConsoleCommands.h"
#include "Core/Settings.h"
#include <fstream>

using namespace Krampus;

namespace
{
	const char* OWNER = "Tests";

	std::string Run(const char* _line, uint8_t _context = InEdit, bool* _ok = nullptr)
	{
		CommandOutput _output;
		const bool _ran = ConsoleCommands::Execute(_line, _context, _output);
		if (_ok) *_ok = _ran;
		std::string _text;
		for (const auto& [_error, _line] : _output.lines) _text += (_error ? "E:" : "") + _line + "\n";
		return _text;
	}

	void RegisterTestCommands(std::string& _last)
	{
		ConsoleCommand _move;
		_move.name = "test.move";
		_move.description = "test";
		_move.args =
		{
			{ .name = "who" },
			{ .name = "speed", .type = CommandArgType::Float, .optional = true, .defaultValue = "1", .min = 0.0, .max = 10.0 },
			{ .name = "mode", .type = CommandArgType::Enum, .optional = true, .choices = { "Walk", "Run" } },
		};
		_move.run = [&_last](const CommandValues& _values, CommandOutput& _output)
		{
			_last = _values.String("who") + "|" + std::to_string(_values.Float("speed")) + "|" + _values.String("mode");
			_output.Print("moved");
		};
		_move.owner = OWNER;
		ConsoleCommands::Register(std::move(_move));

		ConsoleCommand _playOnly;
		_playOnly.name = "test.playOnly";
		_playOnly.contexts = InPlay;
		_playOnly.run = [](const CommandValues&, CommandOutput& _output) { _output.Print("ran"); };
		_playOnly.owner = OWNER;
		ConsoleCommands::Register(std::move(_playOnly));

		ConsoleCommand _secret;
		_secret.name = "test.login";
		_secret.args = { { .name = "password", .sensitive = true } };
		_secret.run = [](const CommandValues&, CommandOutput&) { };
		_secret.owner = OWNER;
		ConsoleCommands::Register(std::move(_secret));
	}
}

TEST(ConsoleCommands_Tokenize)
{
	std::string _error;
	const std::vector<std::string> _tokens = ConsoleCommands::Tokenize("actor.select \"Player Character\" a\\b \"say \\\"hi\\\"\"", _error);
	CHECK(_error.empty());
	CHECK(_tokens.size() == 4);
	if (_tokens.size() == 4)
	{
		CHECK(_tokens[1] == "Player Character");
		CHECK(_tokens[2] == "a\\b");			// a backslash outside quotes stays
		CHECK(_tokens[3] == "say \"hi\"");
	}
	ConsoleCommands::Tokenize("echo \"open", _error);
	CHECK(!_error.empty());
}

TEST(ConsoleCommands_ArgumentsAreChecked)
{
	std::string _last;
	RegisterTestCommands(_last);
	bool _ok = false;

	Run("test.move Bob 2.5 run", InEdit, &_ok);
	CHECK(_ok && _last == "Bob|2.500000|Run");			// the choice as declared, any case typed
	Run("TEST.MOVE Bob", InEdit, &_ok);
	CHECK(_ok && _last == "Bob|1.000000|");				// default of an optional argument
	Run("test.move mode=walk who=Ann", InEdit, &_ok);	// named, in any order
	CHECK(_ok && _last == "Ann|1.000000|Walk");

	CHECK(Run("test.move", InEdit, &_ok).find("E:Missing who") != std::string::npos && !_ok);
	CHECK(Run("test.move Bob 2 Run extra", InEdit, &_ok).find("Too many") != std::string::npos && !_ok);
	CHECK(Run("test.move Bob fast", InEdit, &_ok).find("not a number") != std::string::npos && !_ok);
	CHECK(Run("test.move Bob 11", InEdit, &_ok).find("out of range") != std::string::npos && !_ok);
	CHECK(Run("test.move Bob 1 Fly", InEdit, &_ok).find("not one of Walk, Run") != std::string::npos && !_ok);
	CHECK(Run("test.mvoe Bob", InEdit, &_ok).find("Did you mean test.move?") != std::string::npos && !_ok);
	CHECK(Run("test.playOnly", InEdit, &_ok).find("only runs in play") != std::string::npos && !_ok);
	Run("test.playOnly", InPlay, &_ok);
	CHECK(_ok);
	CHECK(Run("echo  hello   world").find("hello world") != std::string::npos);
	CHECK(ConsoleCommands::HistoryText("test.login hunter2") == "test.login");
	CHECK(ConsoleCommands::HistoryText("test.move Bob") == "test.move Bob");

	ConsoleCommands::Unregister(OWNER);
	CHECK(ConsoleCommands::Find("test.move") == nullptr);
	CHECK(ConsoleCommands::Find("help") != nullptr);		// the others stay
}

TEST(ConsoleCommands_ValueVariables)
{
	bool _flag = false;
	float _speed = 1.f;
	ConsoleCommands::RegisterCVar(ConsoleCommands::FromValue(&_flag, "test.Flag", "a flag", "Test", OWNER));
	ConsoleCommands::RegisterCVar(ConsoleCommands::FromValue(&_speed, "test.Speed", "a speed", "Test", OWNER, 0.0, 5.0));
	bool _ok = false;

	Run("test.flag on", InEdit, &_ok);
	CHECK(_ok && _flag);
	CHECK(Run("test.Flag").find("test.Flag = true") != std::string::npos);
	Run("test.flag maybe", InEdit, &_ok);
	CHECK(!_ok && _flag);
	Run("test.speed 9", InEdit, &_ok);
	CHECK(!_ok && _speed == 1.f);							// out of range: unchanged
	Run("test.speed 2.5", InEdit, &_ok);
	CHECK(_ok && _speed == 2.5f);
	Run("reset test.speed", InEdit, &_ok);
	CHECK(_ok && _speed == 1.f);
	CHECK(Run("cvars test.").find("test.Flag = true  (changed)") != std::string::npos);

	ConsoleCommands::Unregister(OWNER);
	CHECK(ConsoleCommands::FindCVar("test.Flag") == nullptr);
}

// A setting changed from the Console is for this session: the file keeps the value it had, unless the Settings window changes it after.
TEST(ConsoleCommands_SettingVariableIsNotSaved)
{
	const std::filesystem::path _path = "ConsoleSettingTest.cfg";
	TimeSettings _time;
	ConsoleCommands::RegisterCVar(ConsoleCommands::FromSetting(_time, "timeScale", "test.TimeScale", "Test", OWNER));
	const auto _saved = [&]
	{
		EngineSettings::SaveSections(_path, { &_time });
		std::ifstream _file(_path);
		return std::string(std::istreambuf_iterator<char>(_file), std::istreambuf_iterator<char>());
	};
	bool _ok = false;

	Run("test.TimeScale 0.5", InEdit, &_ok);
	CHECK(_ok && _time.timeScale == 0.5f);
	CHECK(_time.HasSessionText("timeScale"));
	CHECK(_saved().find("timeScale = 1\n") != std::string::npos);		// the file keeps 1
	CHECK(_time.timeScale == 0.5f);										// the game keeps 0.5

	_time.timeScale = 2.f;												// the Settings window changes it: that one is kept
	CHECK(!_time.HasSessionText("timeScale"));
	CHECK(_saved().find("timeScale = 2\n") != std::string::npos);

	Run("test.TimeScale 0.25", InEdit, &_ok);
	Run("reset test.TimeScale", InEdit, &_ok);
	CHECK(_ok && _time.timeScale == 2.f);
	CHECK(Run("test.TimeScale 99", InEdit, &_ok).find("out of range") != std::string::npos && !_ok);	// the property's range (0 to 5)

	ConsoleCommands::Unregister(OWNER);
	std::error_code _error;
	std::filesystem::remove(_path, _error);
}

TEST(ConsoleCommands_Completion)
{
	std::string _last;
	RegisterTestCommands(_last);

	CompletionResult _names = ConsoleCommands::Complete("test.mo", InEdit);
	CHECK(!_names.items.empty() && _names.items.front().text == "test.move");
	CHECK(_names.from == 0);
	bool _playOnlyOffered = false;
	for (const Completion& _item : ConsoleCommands::Complete("test.", InEdit).items) _playOnlyOffered = _playOnlyOffered || _item.text == "test.playOnly";
	CHECK(!_playOnlyOffered);											// not offered where it cannot run

	CompletionResult _mode = ConsoleCommands::Complete("test.move Bob 2 r", InEdit);
	CHECK(_mode.argument == 2 && _mode.from == 16);
	CHECK(_mode.items.size() == 1 && _mode.items.front().text == "Run");
	CHECK(_mode.signature == "test.move <who> [speed] [mode]");

	ConsoleCommands::Unregister(OWNER);
}
