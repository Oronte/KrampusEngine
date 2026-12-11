#include "TestFramework.h"
#include "ConsoleExport.h"
#include <sstream>

using namespace Krampus;

namespace
{
	LogEntry Make(VerbosityType _type, std::string _message)
	{
		LogEntry _entry;
		_entry.id = 7;
		_entry.type = _type;
		_entry.message = std::move(_message);
		_entry.file = "C:\\Proj\\Content\\Scripts\\Player.cpp";
		_entry.function = "Tick";
		_entry.line = 42;
		_entry.frame = 1500;
		return _entry;
	}
}

TEST(ConsoleExport_Text)
{
	const LogEntry _entry = Make(VerbosityType::Error, "jump failed\nsecond line");
	ExportOptions _options;
	_options.time = false;
	const std::string _text = ExportLogs({ { &_entry, "Player", { "Player::Tick  Player.cpp:42" } } }, _options);
	CHECK(_text == "Error: Player: jump failed\nsecond line (Player.cpp:42 Tick)\n    at Player::Tick  Player.cpp:42\n");
	_options.stack = false;
	_options.source = false;
	_options.category = false;
	CHECK(ExportLogs({ { &_entry, "Player", { } } }, _options) == "Error: jump failed\nsecond line\n");
	_options.fullPaths = _options.source = true;
	CHECK(ExportLogs({ { &_entry, "", { } } }, _options).find("C:\\Proj\\Content\\Scripts\\Player.cpp:42") != std::string::npos);
}

TEST(ConsoleExport_CsvQuotes)
{
	const LogEntry _entry = Make(VerbosityType::Warning, "a, \"b\"\nc");
	ExportOptions _options;
	_options.format = ExportFormat::Csv;
	_options.time = _options.stack = false;
	_options.bom = true;
	const std::string _csv = ExportLogs({ { &_entry, "Physics", { } } }, _options);
	CHECK(_csv.starts_with("\xEF\xBB\xBF" "Level,Category,Message,File,Line,Function\r\n"));
	CHECK(_csv.find("Warning,Physics,\"a, \"\"b\"\"\nc\",Player.cpp,42,Tick\r\n") != std::string::npos);
}

TEST(ConsoleExport_JsonEscapes)
{
	const LogEntry _entry = Make(VerbosityType::Log, "tab\there \"q\" back\\slash \x01 é");
	ExportOptions _options;
	_options.format = ExportFormat::Json;
	_options.time = false;
	_options.metadata = true;
	const std::string _json = ExportLogs({ { &_entry, "Net", { "f1", "f2" } } }, _options);
	CHECK(_json.find("\"message\": \"tab\\there \\\"q\\\" back\\\\slash \\u0001 é\"") != std::string::npos);
	CHECK(_json.find("\"frame\": 1500") != std::string::npos);
	CHECK(_json.find("\"stack\": [\"f1\", \"f2\"]") != std::string::npos);
	CHECK(_json.starts_with("[\n") && _json.ends_with("]\n"));
	CHECK(ExportLogs({ }, _options) == "[\n]\n");
}

TEST(ConsoleExport_MarkdownKeepsText)
{
	const LogEntry _entry = Make(VerbosityType::Error, "*not bold* # not a title");
	ExportOptions _options;
	_options.format = ExportFormat::Markdown;
	_options.time = false;
	const std::string _md = ExportLogs({ { &_entry, "UI", { } } }, _options);
	CHECK(_md.find("- **Error** `UI` `Player.cpp:42`\n  ```\n  *not bold* # not a title\n  ```\n") != std::string::npos);
}

TEST(ConsoleExport_ParseLogFile)
{
	std::istringstream _file(
		"[11/12/2026 10:58:21] Log: Audio: loaded C:/A (B)/x.mp3 (0.13 s) (File : AudioManager.cpp | Func : Load | Line : 30)\r\n"
		"[11/12/2026 10:58:22] Error: two lines\n"
		"the second one (File : Level.cpp | Func : Tick | Line : 7)\n"
		"[11/12/2026 10:58:23] Display: no category here, a sentence (File : E.cpp | Func : F | Line : 1)\n"
		"something else entirely\n");
	const std::vector<ImportedLine> _lines = ParseLogFile(_file);
	CHECK(_lines.size() == 4);
	CHECK(_lines[0].time == "11/12/2026 10:58:21" && _lines[0].category == "Audio" && _lines[0].entry.message == "loaded C:/A (B)/x.mp3 (0.13 s)");
	CHECK(std::string(_lines[0].entry.file) == "AudioManager.cpp" && _lines[0].entry.line == 30 && std::string(_lines[0].entry.function) == "Load");
	CHECK(_lines[1].entry.type == VerbosityType::Error && _lines[1].category.empty() && _lines[1].entry.message == "two lines\nthe second one");
	CHECK(_lines[2].entry.type == VerbosityType::Display && _lines[2].category.empty());
	CHECK(_lines[2].entry.message == "no category here, a sentence" && std::string(_lines[2].entry.file) == "E.cpp");
	CHECK(_lines[3].entry.message == "something else entirely" && _lines[3].entry.type == VerbosityType::Log);	// after a complete line: its own
}

TEST(ConsoleExport_MaskPaths)
{
	const std::vector<std::pair<std::string, std::string>> _paths = { { "C:\\Users\\Me\\Proj", "<Project>" }, { "C:/Users/Me", "<User>" } };
	CHECK(MaskPaths("open c:\\users\\me\\proj\\Content\\A.png failed", _paths) == "open <Project>/Content/A.png failed");
	CHECK(MaskPaths("see C:/Users/Me/Desktop/x.txt and C:/Users/Me/Proj/b.cpp", _paths) == "see <User>/Desktop/x.txt and <Project>/b.cpp");
	CHECK(MaskPaths("nothing here", _paths) == "nothing here");
	CHECK(MaskPaths("C:\\x", { { "C:", "<Drive>" } }) == "C:\\x");	// too short: not masked
}
