#include "TestFramework.h"
#include "Utilities/Debug/LogStore.h"
#include <functional>
#include <thread>
#include <fstream>
#include <regex>

using namespace Krampus;

KDEFINE_LOG_CATEGORY(LogTestDeclared, Warning);

namespace
{
	std::vector<LogEntry> Collect(const std::function<void()>& _log)
	{
		std::vector<LogEntry> _entries;
		Logger::DrainEntries(_entries);	// whatever an earlier test left
		_entries.clear();
		Logger::collectEntries = true;
		_log();
		Logger::collectEntries = false;
		Logger::DrainEntries(_entries);
		return _entries;
	}

	LogEntry Entry(VerbosityType _type, uint16_t _category)
	{
		LogEntry _entry;
		_entry.type = _type;
		_entry.category = _category;
		return _entry;
	}
}

TEST(LogCategory_DeclaredNameDropsLogPrefix)
{
	CHECK(LogTestDeclared.GetName() == "TestDeclared");
	CHECK(Logger::FindCategory("TestDeclared") == &LogTestDeclared);
	CHECK(Logger::FindCategory("LogTestDeclared") == &LogTestDeclared);
	CHECK(Logger::GetCategories()[LogTestDeclared.GetIndex()] == &LogTestDeclared);
	CHECK(Logger::GetCategories()[0] == nullptr);
}

TEST(LogCategory_FromPrefix)
{
	size_t _skip = 0;
	LogCategory* _network = Logger::CategoryFromPrefix("TestNet: hosting on 7777", _skip);
	CHECK(_network && _network->GetName() == "TestNet");
	CHECK(_skip == 9);
	CHECK(Logger::CategoryFromPrefix("TestNet: again", _skip) == _network);	// made once
	CHECK(Logger::CategoryFromPrefix("TestDeclared: shares the declared one", _skip) == &LogTestDeclared);

	CHECK(!Logger::CategoryFromPrefix("C:\\path\\file.txt", _skip));
	CHECK(!Logger::CategoryFromPrefix("file.cpp(12,3): error C2065", _skip));
	CHECK(!Logger::CategoryFromPrefix("two words: no", _skip));
	CHECK(!Logger::CategoryFromPrefix("no colon here", _skip));
	CHECK(!Logger::CategoryFromPrefix("Time:12", _skip));	// no space after the colon
	CHECK(_skip == 0);

	LogCategory* _logic = Logger::CategoryFromPrefix("Logic: a word starting with Log", _skip);
	CHECK(_logic && _logic->GetName() == "Logic");
}

TEST(LogCategory_Verbosity)
{
	CHECK(LogTestDeclared.GetVerbosity() == VerbosityType::Warning);
	LogTestDeclared.SetVerbosity(VerbosityType::VeryVerbose);
	CHECK(LogTestDeclared.HasOverride());
	CHECK(LogTestDeclared.GetVerbosity() == VerbosityType::VeryVerbose);
	LogTestDeclared.SetVerbosity(VerbosityType::Fatal);
	CHECK(LogTestDeclared.GetVerbosity() == VerbosityType::Warning);	// errors are never hidden by a category
	LogTestDeclared.ResetVerbosity();
	CHECK(!LogTestDeclared.HasOverride());
}

#ifdef DEBUG
TEST(Logger_EntriesAreStructured)
{
	const std::vector<LogEntry> _entries = Collect([]
	{
		LOG_WARNING("TestNet: port busy");
		KLOG(LogTestDeclared, Error, "declared");
		KLOG(LogTestDeclared, Display, "below Warning: dropped");
		LOG_MSG("no category here");
	});
	CHECK(_entries.size() == 3);
	if (_entries.size() != 3) return;

	CHECK(_entries[0].type == VerbosityType::Warning);
	CHECK(_entries[0].message == "port busy");
	CHECK(Logger::GetCategories()[_entries[0].category]->GetName() == "TestNet");
	CHECK(std::string_view(_entries[0].file).ends_with("LoggerTests.cpp"));
	CHECK(_entries[0].line > 0);
	CHECK(_entries[0].thread == 0);

	CHECK(_entries[1].category == LogTestDeclared.GetIndex());
	CHECK(_entries[1].message == "declared");
	CHECK(_entries[2].category == 0);
	CHECK(_entries[2].message == "no category here");
	CHECK(_entries[0].id < _entries[1].id && _entries[1].id < _entries[2].id);
}

namespace
{
	struct FakeObject
	{
		[[nodiscard]] uint64_t GetId() const { return 42; }
		[[nodiscard]] std::string GetName() const { return "Crate"; }
	};
}

TEST(Logger_ContextAndCallStack)
{
	const int _before = Logger::stackFrom;
	Logger::stackFrom = VerbosityType::Error;
	const FakeObject _object;
	const std::vector<LogEntry> _entries = Collect([&]
	{
		KLOG_OBJECT(LogTestDeclared, Warning, &_object, "about an object");
		KLOG_ASSET(LogTestDeclared, Error, "Textures/Missing.png", "about an asset");
		KLOG_OBJECT(LogTestDeclared, Warning, static_cast<const FakeObject*>(nullptr), "null object");
	});
	Logger::stackFrom = VERBOSITY_COUNT;
	const std::vector<LogEntry> _noStack = Collect([] { LOG_ERROR("TestStack: off"); });
	Logger::stackFrom = _before;

	CHECK(_entries.size() == 3);
	if (_entries.size() != 3) return;
	CHECK(_entries[0].objectId == 42 && _entries[0].objectName == "Crate" && _entries[0].asset.empty());
	CHECK(_entries[0].stack.empty());				// a warning: below stackFrom
	CHECK(_entries[1].asset == "Textures/Missing.png" && _entries[1].objectId == 0);
	CHECK(!_entries[1].stack.empty());				// an error keeps its return addresses
	CHECK(_entries[2].objectId == 0 && _entries[2].objectName.empty());
	CHECK(_noStack.size() == 1 && _noStack[0].stack.empty());
}

TEST(Logger_ManyThreadsKeepEveryEntryInOrder)
{
	constexpr int THREADS = 8;
	constexpr int EACH = 500;
	const std::vector<LogEntry> _entries = Collect([]
	{
		std::vector<std::thread> _threads;
		for (int _t = 0; _t < THREADS; ++_t)
			_threads.emplace_back([_t] { for (int _i = 0; _i < EACH; ++_i) LOG(VerbosityType::Log, "TestThreads: " + std::to_string(_t)); });
		for (std::thread& _thread : _threads) _thread.join();
	});
	CHECK(_entries.size() == THREADS * EACH);
	bool _ordered = true, _otherThread = true;
	for (size_t _i = 0; _i < _entries.size(); ++_i)
	{
		if (_i > 0 && _entries[_i].id != _entries[_i - 1].id + 1) _ordered = false;
		if (_entries[_i].thread == 0) _otherThread = false;
	}
	CHECK(_ordered);
	CHECK(_otherThread);
	Logger::Flush();
}
// The line written to log.txt keeps its format (the Log Files window and other tools read it back).
TEST(Logger_FileLineFormat)
{
	KLOG(LogTestDeclared, Warning, "format check");
	LOG_WARNING("TestNet: prefixed check");
	Logger::Flush();
	std::ifstream _file("Saved/Logs/log.txt");
	std::string _line, _declared, _prefixed;
	while (std::getline(_file, _line))
	{
		if (_line.find("format check") != std::string::npos) _declared = _line;
		if (_line.find("prefixed check") != std::string::npos) _prefixed = _line;
	}
	const std::regex _format(R"(\[\d\d/\d\d/\d{4} \d\d:\d\d:\d\d\] Warning: (TestDeclared: format check|TestNet: prefixed check) \(File : LoggerTests\.cpp \| Func : .+ \| Line : \d+\))");
	CHECK(std::regex_match(_declared, _format));
	CHECK(std::regex_match(_prefixed, _format));
}
#endif

TEST(LogStore_CountsAndEviction)
{
	LogStore _store;
	_store.SetCapacity(3);
	std::vector<LogEntry> _batch = { Entry(VerbosityType::Error, 2), Entry(VerbosityType::Log, 1), Entry(VerbosityType::Log, 2), Entry(VerbosityType::Warning, 1) };
	_store.Add(std::move(_batch));

	CHECK(_store.Size() == 3);
	CHECK(_store.GetEvicted() == 1);
	CHECK(_store.FirstPosition() == 1);
	CHECK(_store.EndPosition() == 4);
	CHECK(!_store.Contains(0));
	CHECK(_store.At(1).type == VerbosityType::Log);
	CHECK(_store.GetCounts()[VerbosityType::Error] == 0);	// the evicted error is no longer counted
	CHECK(_store.GetCounts()[VerbosityType::Log] == 2);
	CHECK(_store.GetCounts(1)[VerbosityType::Warning] == 1);
	CHECK(_store.GetCounts(2)[VerbosityType::Log] == 1);
	CHECK(_store.GetCounts(42)[VerbosityType::Log] == 0);

	_store.Clear();
	CHECK(_store.Size() == 0);
	CHECK(_store.FirstPosition() == 4);	// positions are never reused
	CHECK(_store.GetEvicted() == 1);
	CHECK(_store.GetCounts()[VerbosityType::Log] == 0);

	std::vector<LogEntry> _more = { Entry(VerbosityType::Display, 0) };
	_store.Add(std::move(_more));
	CHECK(_store.Contains(4));
	_store.SetCapacity(0);	// clamped to 1
	CHECK(_store.Size() == 1);
}
