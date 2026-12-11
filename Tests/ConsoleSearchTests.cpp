#include "TestFramework.h"
#include "ConsoleSearch.h"

using namespace Krampus;

namespace
{
	LogEntry Make(VerbosityType _type, std::string _message, uint64_t _frame = 10, uint32_t _thread = 0, const char* _file = "C:/Game/Source/Player.cpp", const char* _function = "Update")
	{
		LogEntry _entry;
		_entry.type = _type;
		_entry.message = std::move(_message);
		_entry.frame = _frame;
		_entry.thread = _thread;
		_entry.file = _file;
		_entry.function = _function;
		_entry.line = 12;
		return _entry;
	}

	bool Match(const char* _query, const LogEntry& _entry, std::string_view _category = "Physics", bool _caseSensitive = false, bool _regex = false)
	{
		LogQuery _q;
		_q.Parse(_query, _caseSensitive, _regex);
		return _q.Error().empty() && _q.Matches(_entry, _category);
	}
}

TEST(ConsoleSearch_PlainWords)
{
	const LogEntry _entry = Make(VerbosityType::Warning, "Body without shape on Player\n  second line: Timeout");
	CHECK(Match("", _entry));
	CHECK(Match("shape", _entry));
	CHECK(Match("SHAPE player", _entry));			// every word, any case
	CHECK(!Match("shape missing", _entry));
	CHECK(Match("timeout", _entry));				// a later line of the message
	CHECK(Match("physics", _entry));				// the category
	CHECK(Match("player.cpp", _entry));				// the file
	CHECK(Match("update", _entry));					// the function
	CHECK(Match("missing,shape", _entry));			// one of them
	CHECK(!Match("-shape", _entry));
	CHECK(Match("\"without shape\"", _entry));
	CHECK(!Match("\"shape without\"", _entry));
	CHECK(!Match("SHAPE", _entry, "Physics", true));	// case sensitive
	CHECK(Match("Body", _entry, "Physics", true));
}

TEST(ConsoleSearch_Fields)
{
	const LogEntry _entry = Make(VerbosityType::Error, "connection refused", 1500, 3, "C:/Game/My Files/Net.cpp", "Connect");
	CHECK(Match("level:error", _entry));
	CHECK(Match("level:warning,error", _entry));
	CHECK(!Match("level:warning", _entry));
	CHECK(Match("level:>=warning", _entry));
	CHECK(!Match("level:>=fatal", _entry));
	CHECK(Match("category:phys", _entry));
	CHECK(!Match("-category:Physics", _entry));
	CHECK(Match("-category:Input", _entry));
	CHECK(Match("file:\"My Files\"", _entry));
	CHECK(Match("func:connect", _entry));
	CHECK(Match("frame:1500", _entry));
	CHECK(Match("frame:1000..2000", _entry));
	CHECK(!Match("frame:>=1501", _entry));
	CHECK(Match("thread:#3", _entry));
	CHECK(!Match("thread:main", _entry));
	CHECK(Match("message:refused -message:timeout level:error", _entry));
	CHECK(!Match("msg:physics", _entry));			// the message only, not the category
	CHECK(Match("unknown:field", Make(VerbosityType::Log, "an unknown:field stays a plain word")));
	CHECK(Match("\"Network: x\"", Make(VerbosityType::Log, "Network: x")));	// a colon inside quotes is not a field
}

TEST(ConsoleSearch_Errors)
{
	LogQuery _q;
	_q.Parse("level:loud", false, false);
	CHECK(!_q.Error().empty());
	CHECK(_q.IsEmpty());
	_q.Parse("frame:abc", false, false);
	CHECK(!_q.Error().empty());
	_q.Parse("(unclosed", false, true);
	CHECK(!_q.Error().empty());
	_q.Parse(std::string(LogQuery::MAX_PATTERN + 1, 'a'), false, true);
	CHECK(!_q.Error().empty());
	_q.Parse("(unclosed", false, false);			// not a regex: a plain word
	CHECK(_q.Error().empty());
}

TEST(ConsoleSearch_Regex)
{
	const LogEntry _entry = Make(VerbosityType::Log, "loaded 42 textures in 3 ms");
	CHECK(Match("\\d+ textures", _entry, "", false, true));
	CHECK(Match("^LOADED", _entry, "", false, true));
	CHECK(!Match("^LOADED", _entry, "", true, true));
	CHECK(!Match("-textures$", Make(VerbosityType::Log, "some textures"), "", false, true));
	CHECK(Match("level:log \\d", _entry, "", false, true));	// fields stay plain with regex on
}

TEST(ConsoleSearch_Highlights)
{
	LogQuery _q;
	std::vector<std::pair<size_t, size_t>> _marks;
	_q.Parse("net network -hidden", false, false);
	_q.Highlights("Network: network up", _marks);
	CHECK(_marks.size() == 2);
	if (_marks.size() == 2)
	{
		CHECK(_marks[0].first == 0 && _marks[0].second == 7);	// "Net" inside "Network": one mark
		CHECK(_marks[1].first == 9 && _marks[1].second == 7);
	}
	_q.Parse("\\d+", false, true);
	_q.Highlights("a 12 b 345", _marks);
	CHECK(_marks.size() == 2);
	_q.Parse("level:error", false, false);
	_q.Highlights("error", _marks);
	CHECK(_marks.empty());	// a field is not highlighted in the text
}

TEST(ConsoleSearch_ActorAndAsset)
{
	LogEntry _entry = Make(VerbosityType::Warning, "body without shape");
	_entry.objectId = 42;
	_entry.objectName = "Crate 3";
	_entry.asset = "Textures/Crate.png";
	CHECK(Match("actor:crate", _entry));
	CHECK(Match("actor:\"Crate 3\"", _entry));
	CHECK(Match("actor:42", _entry));
	CHECK(!Match("actor:Player", _entry));
	CHECK(Match("asset:crate.png", _entry));
	CHECK(!Match("-asset:crate.png", _entry));
	const LogEntry _plain = Make(VerbosityType::Warning, "Crate 3 fell");	// the name in the text is not the actor
	CHECK(!Match("actor:crate", _plain));
	CHECK(!Match("asset:crate", _plain));
}

TEST(ConsoleSearch_Channels)
{
	CHECK(ChannelOf(Make(VerbosityType::Log, "x", 1, 0, "C:\\Users\\A B\\Proj\\KEngine\\Engine\\Source\\Core\\Engine.cpp"), "Engine") == LogChannel::Engine);
	CHECK(ChannelOf(Make(VerbosityType::Log, "x", 1, 0, "C:/Proj/KEngine/Editor/Source/Tools/EditorLayer.cpp"), "Editor") == LogChannel::Editor);
	CHECK(ChannelOf(Make(VerbosityType::Log, "x", 1, 0, "C:/Proj/Content/Scripts/Player.cpp"), "Player") == LogChannel::Gameplay);
	CHECK(ChannelOf(Make(VerbosityType::Log, "x", 1, 0, "C:/Proj/Plugins/JuicyUI/Source/Runtime/Juicy.cpp"), "JuicyUI") == LogChannel::Plugins);
	CHECK(ChannelOf(Make(VerbosityType::Log, "x", 1, 0, "C:/Proj/KEngine/Engine/Source/Network/NetworkManager.cpp"), "Network") == LogChannel::Network);
	CHECK(ChannelOf(Make(VerbosityType::Error, "x", 1, 0, "C:/Proj/Content/Scripts/Player.cpp"), "Build") == LogChannel::Build);	// a compiler error on a script
	CHECK(ChannelOf(Make(VerbosityType::Log, "x", 1, 0, ""), "Other") == LogChannel::Other);
	CHECK(std::string(ChannelName(LogChannel::Gameplay)) == "Gameplay");
}
