#include "TestFramework.h"
#include "Utilities/Debug/LogStore.h"
#include "ConsoleSearch.h"
#include "ConsoleExport.h"
#include <chrono>
#include <fstream>
#include <sstream>
#include <thread>
#include <map>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>

// The Console's benchmarks (phase 11). They run only with KRAMPUS_BENCH set (ctest stays fast) and print what they measure:
// nothing here checks a target time, the numbers go in the final report. The concurrency test at the end always runs.

using namespace Krampus;

KDEFINE_LOG_CATEGORY(LogBench, Log);

namespace
{
	using Clock = std::chrono::steady_clock;
	double Ms(Clock::time_point _from) { return std::chrono::duration<double, std::milli>(Clock::now() - _from).count(); }
	bool Enabled() { return std::getenv("KRAMPUS_BENCH") != nullptr; }

	size_t PrivateBytes()
	{
		PROCESS_MEMORY_COUNTERS_EX _counters{ };
		K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&_counters), sizeof(_counters));
		return _counters.PrivateUsage;
	}

	// Lines like a real run: levels, categories, sources, a few multi-line ones.
	std::vector<LogEntry> MakeEntries(size_t _count)
	{
		static constexpr const char* FILES[] = { "C:/Proj/KEngine/Engine/Source/Physics/World.cpp", "C:/Proj/Content/Scripts/Player.cpp",
			"C:/Proj/KEngine/Editor/Source/Tools/EditorLayer.cpp", "C:/Proj/Plugins/JuicyUI/Source/Runtime/Juicy.cpp" };
		std::vector<LogEntry> _entries(_count);
		for (size_t _i = 0; _i < _count; ++_i)
		{
			LogEntry& _entry = _entries[_i];
			_entry.id = _i + 1;
			_entry.type = static_cast<VerbosityType>(_i % 97 == 0 ? VerbosityType::Error : _i % 13 == 0 ? VerbosityType::Warning : VerbosityType::Log);
			_entry.category = static_cast<uint16_t>(_i % 4);
			_entry.frame = _i / 20;
			_entry.message = "body " + std::to_string(_i) + " moved to (" + std::to_string(_i % 640) + ", 120) after the collision with wall";
			if (_i % 500 == 0) _entry.message += "\nsecond line\nthird line";
			_entry.file = FILES[_i % 4];
			_entry.function = "Tick";
			_entry.line = 40 + static_cast<int>(_i % 30);
			_entry.time = std::chrono::system_clock::now();
		}
		return _entries;
	}

	const char* const CATEGORY_NAMES[] = { "", "Physics", "Player", "Editor" };
}

TEST(ConsoleBench_StoreSearchFilterExport)
{
	if (!Enabled()) return;
	std::printf("\n== Console benchmarks (%s) ==\n",
#ifdef DEBUG
		"Debug");
#else
		"Release");
#endif
	for (const size_t _count : { 1000ull, 10000ull, 100000ull, 500000ull, 1000000ull })
	{
		std::vector<LogEntry> _source = MakeEntries(_count);
		const size_t _before = PrivateBytes();
		Clock::time_point _start = Clock::now();
		LogStore _store;
		_store.SetCapacity(_count);
		_store.Add(std::move(_source));
		const double _add = Ms(_start);
		const double _memory = (static_cast<double>(PrivateBytes()) - static_cast<double>(_before)) / (1024.0 * 1024.0);

		const auto _scan = [&](const char* _text, bool _regex)
		{
			LogQuery _query;
			_query.Parse(_text, false, _regex);
			const Clock::time_point _from = Clock::now();
			size_t _hits = 0;
			for (uint64_t _p = _store.FirstPosition(); _p < _store.EndPosition(); ++_p)
			{
				const LogEntry& _entry = _store.At(_p);
				_hits += _query.Matches(_entry, CATEGORY_NAMES[_entry.category]);
			}
			std::printf("    search %-28s %8.2f ms  (%zu hits)\n", _text, Ms(_from), _hits);
		};
		std::printf("%zu lines: store %.2f ms, memory ~%.1f MB (%.0f bytes a line)\n", _count, _add, _memory, _memory * 1024.0 * 1024.0 / static_cast<double>(_count));
		_scan("collision", false);
		_scan("level:>=warning", false);
		_scan("category:Physics -wall", false);
		_scan("frame:100..200", false);
		_scan("body [0-9]+5 moved", true);

		Clock::time_point _channel = Clock::now();
		size_t _gameplay = 0;
		for (uint64_t _p = _store.FirstPosition(); _p < _store.EndPosition(); ++_p)
			_gameplay += ChannelOf(_store.At(_p), CATEGORY_NAMES[_store.At(_p).category]) == LogChannel::Gameplay;
		std::printf("    channel filter (Gameplay)            %8.2f ms  (%zu hits)\n", Ms(_channel), _gameplay);

		if (_count <= 100000)
		{
			std::vector<ExportRow> _rows;
			for (uint64_t _p = _store.FirstPosition(); _p < _store.EndPosition(); ++_p) _rows.push_back({ &_store.At(_p), CATEGORY_NAMES[_store.At(_p).category], { } });
			for (int _f = 0; _f < 4; ++_f)
			{
				ExportOptions _options;
				_options.format = static_cast<ExportFormat>(_f);
				_options.metadata = true;
				const Clock::time_point _from = Clock::now();
				const std::string _text = ExportLogs(_rows, _options);
				std::printf("    export %-5s %8.2f ms  %6.1f MB\n", FormatExtension(_options.format), Ms(_from), _text.size() / (1024.0 * 1024.0));
			}
		}
	}

	// Eviction: a Console of 50 000 lines (the default Max Lines) receiving 1 000 000.
	{
		LogStore _store;
		_store.SetCapacity(50000);
		const Clock::time_point _from = Clock::now();
		for (int _batch = 0; _batch < 100; ++_batch) _store.Add(MakeEntries(10000));
		std::printf("eviction: 1 000 000 lines into 50 000: %.1f ms (generation included), %llu evicted, %zu kept\n", Ms(_from),
			static_cast<unsigned long long>(_store.GetEvicted()), _store.Size());
	}

	// A log file read back (Log Files window).
	{
		std::ostringstream _file;
		for (int _i = 0; _i < 100000; ++_i)
			_file << "[11/12/2026 10:58:21] Log: Physics: body " << _i << " moved (File : World.cpp | Func : Tick | Line : 30)\n";
		std::istringstream _in(_file.str());
		const Clock::time_point _from = Clock::now();
		const std::vector<ImportedLine> _lines = ParseLogFile(_in);
		std::printf("read back a 100 000-line log file: %.1f ms (%zu lines)\n", Ms(_from), _lines.size());
	}
}

#ifdef DEBUG
TEST(ConsoleBench_Logger)
{
	if (!Enabled()) return;
	std::vector<LogEntry> _drained;
	Logger::DrainEntries(_drained);
	_drained.clear();
	const int _stackBefore = Logger::stackFrom;
	Logger::collectEntries = true;

	// One thread, with and without the call stack, then the disk write.
	for (const bool _stack : { false, true })
	{
		Logger::stackFrom = _stack ? static_cast<int>(VerbosityType::VeryVerbose) : VERBOSITY_COUNT;
		constexpr int COUNT = 100000;
		const Clock::time_point _from = Clock::now();
		for (int _i = 0; _i < COUNT; ++_i) KLOG(LogBench, Log, "body " + std::to_string(_i) + " moved after the collision");
		const double _produce = Ms(_from);
		const Clock::time_point _flushFrom = Clock::now();
		Logger::Flush();
		const double _flush = Ms(_flushFrom);
		const Clock::time_point _drainFrom = Clock::now();
		Logger::DrainEntries(_drained);
		const double _drain = Ms(_drainFrom);
		std::printf("Logger, 1 thread, %d lines%s: %.1f ms (%.2f us a line), then log.txt written in %.1f ms, drained in %.1f ms (%zu entries)\n",
			COUNT, _stack ? " with call stacks" : "", _produce, _produce * 1000.0 / COUNT, _flush, _drain, _drained.size());
		_drained.clear();
	}
	Logger::stackFrom = _stackBefore;

	// 8 producers while the "Console" drains every millisecond: throughput, nothing lost, nothing twice.
	{
		constexpr int THREADS = 8, EACH = 25000;
		std::atomic<bool> _done = false;
		std::vector<LogEntry> _all;
		std::thread _consumer([&]
		{
			std::vector<LogEntry> _batch;
			while (!_done) { Logger::DrainEntries(_batch); for (LogEntry& _e : _batch) _all.push_back(std::move(_e)); _batch.clear(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
			Logger::DrainEntries(_batch);
			for (LogEntry& _e : _batch) _all.push_back(std::move(_e));
		});
		const Clock::time_point _from = Clock::now();
		std::vector<std::thread> _producers;
		for (int _t = 0; _t < THREADS; ++_t)
			_producers.emplace_back([] { for (int _i = 0; _i < EACH; ++_i) KLOG(LogBench, Log, "thread line " + std::to_string(_i)); });
		for (std::thread& _producer : _producers) _producer.join();
		const double _produce = Ms(_from);
		_done = true;
		_consumer.join();
		Logger::Flush();
		std::printf("Logger, %d threads x %d lines with a consumer draining: %.1f ms (%.0f lines/s), %zu received, %llu lost\n",
			THREADS, EACH, _produce, THREADS * EACH / (_produce / 1000.0), _all.size(), static_cast<unsigned long long>(Logger::GetLostEntries()));
	}
	Logger::collectEntries = false;
	Logger::DrainEntries(_drained);
}
#endif

#ifdef DEBUG
// Always runs: producers, a consumer draining at the same time and a search over what it received, like the editor does.
TEST(Logger_ProducersWhileConsoleDrainsAndSearches)
{
	std::vector<LogEntry> _ignored;
	Logger::DrainEntries(_ignored);
	Logger::collectEntries = true;
	constexpr int THREADS = 4, EACH = 2000;
	std::atomic<bool> _done = false;
	LogStore _store;
	_store.SetCapacity(THREADS * EACH);
	size_t _searched = 0;
	std::thread _consumer([&]
	{
		LogQuery _query;
		_query.Parse("thread", false, false);
		std::vector<LogEntry> _batch;
		while (true)
		{
			const bool _last = _done;
			Logger::DrainEntries(_batch);
			_store.Add(std::move(_batch));
			_batch.clear();
			for (uint64_t _p = _store.FirstPosition(); _p < _store.EndPosition(); ++_p) _searched += _query.Matches(_store.At(_p), "");
			if (_last) break;
		}
	});
	std::vector<std::thread> _producers;
	for (int _t = 0; _t < THREADS; ++_t)
		_producers.emplace_back([] { for (int _i = 0; _i < EACH; ++_i) KLOG(LogBench, Log, "thread " + std::to_string(_i)); });
	for (std::thread& _producer : _producers) _producer.join();
	_done = true;
	_consumer.join();
	Logger::collectEntries = false;

	CHECK(_store.Size() == static_cast<size_t>(THREADS * EACH));
	// Each producer's lines arrive in its order, ids keep growing.
	bool _ordered = true;
	uint64_t _lastId = 0;
	std::map<uint32_t, int> _expected;
	for (uint64_t _p = _store.FirstPosition(); _p < _store.EndPosition(); ++_p)
	{
		const LogEntry& _entry = _store.At(_p);
		_ordered &= _entry.id > _lastId;
		_lastId = _entry.id;
		_ordered &= _entry.message == "thread " + std::to_string(_expected[_entry.thread]++);
	}
	CHECK(_ordered);
	CHECK(_searched > 0);
}
#endif
