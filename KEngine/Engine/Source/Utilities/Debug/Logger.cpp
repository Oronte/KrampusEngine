#include "Logger.h"
#include "Managers/TimerManager.h"
#include "Managers/AudioManager.h"
#include <cstdlib>
#include <ctime>
#include <algorithm>

// From kernel32 (windows.h is kept out of the engine's files): the return addresses of the calling thread.
extern "C" __declspec(dllimport) unsigned short __stdcall RtlCaptureStackBackTrace(unsigned long _framesToSkip, unsigned long _framesToCapture, void** _backTrace, unsigned long* _hash);

using namespace Krampus;

namespace
{
    /// <summary>Every category, declared or made from a prefix. Index 0 is nullptr ("no category").</summary>
    struct CategoryRegistry
    {
        std::mutex                                      mutex;
        std::mutex                                      makeMutex;  // held while a category is made from a prefix
        std::vector<LogCategory*>                       all         = { nullptr };
        std::unordered_map<std::string, LogCategory*>   byName;
        std::deque<std::unique_ptr<LogCategory>>        made;       // the ones made from a prefix

        static constexpr size_t                         MAX_MADE    = 256;  // a message like "Id42: ..." must not grow it forever
    };

    // A function static: the categories of other files register during static initialization, in any order.
    CategoryRegistry& Registry()
    {
        static CategoryRegistry _registry;
        return _registry;
    }

    // Set in the process environment, which outlives a reload of the module: log.txt is emptied once per run, not at each hot reload.
    constexpr const char* LOG_STARTED_VARIABLE = "KRAMPUS_LOG_STARTED";

    /// <summary>"LogPhysics" -> "Physics"; "Logic" stays "Logic".</summary>
    std::string ShortName(const std::string& _name)
    {
        const bool _prefixed = _name.size() > 3 && _name.starts_with("Log") && std::isupper(static_cast<unsigned char>(_name[3]));
        return _prefixed ? _name.substr(3) : _name;
    }

    uint32_t ThreadIndex(const std::thread::id& _main)
    {
        static std::atomic<uint32_t> _next = 1;
        thread_local const uint32_t _index = std::this_thread::get_id() == _main ? 0 : _next++;
        return _index;
    }
}

const char* Krampus::VerbosityName(VerbosityType _type)
{
    static constexpr const char* _table[] =
    {
        "VeryVerbose", "Verbose", "Log", "Display",
        "Warning", "Error", "Fatal"
    };
    const int _index = static_cast<int>(_type);
    return _index >= 0 && _index < VERBOSITY_COUNT ? _table[_index] : "?";
}

Krampus::LogCategory::LogCategory(const char* _declaredName, VerbosityType _defaultVerbosity)
    : name(ShortName(_declaredName)), defaultVerbosity(_defaultVerbosity)
{

    CategoryRegistry& _registry = Registry();
    std::lock_guard _lock(_registry.mutex);
    index = static_cast<uint16_t>(_registry.all.size());
    _registry.all.push_back(this);
    _registry.byName.try_emplace(name, this);   // a declared category and a prefix one of the same name: the first stays
}

VerbosityType Krampus::LogCategory::GetVerbosity() const
{
    const int _override = verbosityOverride.load(std::memory_order_relaxed);
    int _level = _override >= 0 ? _override : static_cast<int>(defaultVerbosity);
    if (_override < 0)
    {
        if (Logger::verboseLogging) _level = std::min(_level, static_cast<int>(Logger::veryVerboseLogging ? VerbosityType::VeryVerbose : VerbosityType::Verbose));
    }
    return static_cast<VerbosityType>(std::min(_level, static_cast<int>(VerbosityType::Warning)));    // warnings and errors are never hidden here
}

namespace
{
    /// <summary>The console colors of a level (std::cout only, never the file).</summary>
    const Gradient& LevelGradient(VerbosityType _type)
    {
        static const Gradient COLORS[VERBOSITY_COUNT] =
        {
            Gradient(Color(27, 27, 33), Color(37, 37, 51)),         // VeryVerbose
            Gradient(Color(55, 55, 61), Color(69, 69, 93)),         // Verbose
            Gradient(Color(100, 100, 119), Color(143, 143, 194)),   // Log
            Gradient(Color(221, 221, 246), Color(122, 122, 236)),   // Display
            Gradient(Color(255, 231, 0), Color(255, 76, 17)),       // Warning
            Gradient(Color(193, 6, 11), Color(249, 56, 67)),        // Error
            Gradient(Color(255, 0, 95), Color(118, 37, 184)),       // Fatal
        };
        return COLORS[std::clamp(static_cast<int>(_type), 0, VERBOSITY_COUNT - 1)];
    }

    /// <summary>"dd/mm/yyyy hh:mm:ss" (TimerManager::GetCurrentRealTime's format), made again only when the second changes.</summary>
    const std::string& Timestamp()
    {
        thread_local time_t _second = -1;
        thread_local std::string _text;
        const time_t _now = std::time(nullptr);
        if (_now != _second)
        {
            _second = _now;
            std::tm _local{ };
            localtime_s(&_local, &_now);
            char _buffer[32];
            std::snprintf(_buffer, sizeof(_buffer), "%02d/%02d/%04d %02d:%02d:%02d", _local.tm_mday, _local.tm_mon + 1, _local.tm_year + 1900,
                _local.tm_hour, _local.tm_min, _local.tm_sec);
            _text = _buffer;
        }
        return _text;
    }
}






void Krampus::Logger::LoggingThread()
{
    std::filesystem::create_directories(logsDir);
    std::ofstream _file(logsPath, std::ios_base::app);
    std::error_code _sizeError;
    uintmax_t _size = std::filesystem::exists(logsPath, _sizeError) ? std::filesystem::file_size(logsPath, _sizeError) : 0;   // a hot reload appends

    // The queues are only read with the lock held; it is released while a message is written.
    std::unique_lock _lock(queueMutex);
    while (true)
    {
        cv.wait(_lock, [] { return
            !logQueue.empty() ||
            !consoleQueue.empty() ||
            !running; });

        while (!logQueue.empty() || !consoleQueue.empty())
        {
            if (!consoleQueue.empty())
            {
                std::string _consoleText = std::move(consoleQueue.front());
                consoleQueue.pop();
                writing = true;
                _lock.unlock();
                std::cout << _consoleText << '\n';
                _lock.lock();
                writing = false;
            }

            if (!logQueue.empty())
            {
                std::string _logText = std::move(logQueue.front());
                logQueue.pop();
                writing = true;
                _lock.unlock();
                if (_size < MAX_FILE_BYTES)
                {
                    _file << _logText << '\n';
                    _size += _logText.size() + 1;
                    if (_size >= MAX_FILE_BYTES) _file << "[Logger] log.txt reached " << MAX_FILE_BYTES / (1024 * 1024) << " MB: the next lines of this run are only in the Console.\n";
                }
                _lock.lock();
                writing = false;
            }
        }
        // Flushed once the queues are empty, not at each line: a burst of logs costs one write to the disk.
        _lock.unlock();
        _file.flush();
        std::cout.flush();
        _lock.lock();
        drainedCv.notify_all();

        if (!running && logQueue.empty() && consoleQueue.empty()) break;    // everything queued before the shutdown is written
    }
}

bool Krampus::Logger::CanPrintInConsole(const VerbosityType& _type)
{
    return _type > VerbosityType::Log;
}

void Logger::Init()
{
#ifdef DEBUG
    if (logThread.joinable()) return;   // already running: a second std::thread on top of a joinable one would terminate the program

    mainThread = std::this_thread::get_id();
    startTime = std::chrono::steady_clock::now();

    char* _started = nullptr;
    size_t _length = 0;
    if (_dupenv_s(&_started, &_length, LOG_STARTED_VARIABLE) != 0 || !_started)
    {
        Reset();
        _putenv_s(LOG_STARTED_VARIABLE, "1");
    }
    free(_started);

    running = true;
    logThread = std::thread(LoggingThread);

    msgNotif = M_AUDIO.CreateSound("_internal/MsgLogNotif", AudioExtensionType::MP3);
    warningNotif = M_AUDIO.CreateSound("_internal/WarningLogNotif", AudioExtensionType::MP3);
    errorNotif = M_AUDIO.CreateSound("_internal/ErrorLogNotif", AudioExtensionType::MP3);
    fatalNotif = M_AUDIO.CreateSound("_internal/FatalLogNotif", AudioExtensionType::WAV);

    msgNotif.SetSpatializationEnabled(false);
    warningNotif.SetSpatializationEnabled(false);
    errorNotif.SetSpatializationEnabled(false);
    fatalNotif.SetSpatializationEnabled(false);
#endif
}

void Krampus::Logger::Shutdown()
{
#ifdef DEBUG
    {
        // Under the lock: otherwise the thread can test 'running' just before it changes and then wait forever.
        std::lock_guard _lock(queueMutex);
        running = false;
    }
    cv.notify_all();
    if (logThread.joinable())
        logThread.join();

    // Release audio now: destroying the last sound at DLL unload would stop the audio thread under the loader lock and deadlock.
    msgNotif = Sound();
    warningNotif = Sound();
    errorNotif = Sound();
    fatalNotif = Sound();
#endif
}

void Krampus::Logger::Flush()
{
#ifdef DEBUG
    if (!logThread.joinable() || std::this_thread::get_id() == logThread.get_id()) return;

    std::unique_lock _lock(queueMutex);
    drainedCv.wait_for(_lock, std::chrono::seconds(2), []
    {
        return !running || (logQueue.empty() && consoleQueue.empty() && !writing);
    });
#endif
}

void Logger::Reset()
{
#ifdef DEBUG
    // The log of the last run is kept as log-backup-<its last write>.txt (Open Previous Log), the newest BACKUPS_KEPT of them stay.
    namespace fs = std::filesystem;
    std::error_code _error;
    if (fs::file_size(logsPath, _error) > 0 && !_error)
    {
        const auto _written = std::chrono::clock_cast<std::chrono::system_clock>(fs::last_write_time(logsPath, _error));
        const std::time_t _seconds = std::chrono::system_clock::to_time_t(_written);
        std::tm _local{ };
        localtime_s(&_local, &_seconds);
        char _stamp[32];
        std::strftime(_stamp, sizeof(_stamp), "%Y-%m-%d_%H-%M-%S", &_local);
        fs::path _backup = fs::path(logsDir) / ("log-backup-" + std::string(_stamp) + ".txt");
        for (int _i = 2; fs::exists(_backup, _error); ++_i)   // two runs in the same second: never over another backup
            _backup = fs::path(logsDir) / ("log-backup-" + std::string(_stamp) + "_" + std::to_string(_i) + ".txt");
        fs::rename(logsPath, _backup, _error);
        // Another editor of this project writes it (open: no rename): its lines go on after them, never emptied.
        if (_error) return;
    }
    std::vector<fs::path> _backups;
    for (const fs::directory_entry& _file : fs::directory_iterator(logsDir, _error))
        if (_file.path().filename().string().starts_with("log-backup-") && _file.path().extension() == ".txt") _backups.push_back(_file.path());
    std::sort(_backups.begin(), _backups.end());    // the name is the date: oldest first
    for (size_t _i = 0; _i + BACKUPS_KEPT < _backups.size(); ++_i) fs::remove(_backups[_i], _error);
    std::ofstream(logsPath, std::ios_base::trunc);
#endif
}

LogCategory* Krampus::Logger::CategoryFromPrefix(std::string_view _text, size_t& _prefixLength)
{
    _prefixLength = 0;
    // "Network: hosting..." -> "Network". Not "C:\path", "file.cpp(12): error", "two words: ...".
    const size_t _colon = _text.find(':');
    if (_colon == std::string_view::npos || _colon < 2 || _colon > 24) return nullptr;
    if (_colon + 1 < _text.size() && _text[_colon + 1] != ' ') return nullptr;
    const std::string_view _word = _text.substr(0, _colon);
    if (_word.find_first_of(" ()[]\"'.\\/") != std::string_view::npos) return nullptr;

    CategoryRegistry& _registry = Registry();
    const std::string _name = ShortName(std::string(_word));
    {
        std::lock_guard _lock(_registry.mutex);
        if (const auto _found = _registry.byName.find(_name); _found != _registry.byName.end())
        {
            _prefixLength = _colon + (_colon + 1 < _text.size() ? 2 : 1);
            return _found->second;
        }
    }
    // A new one. makeMutex lets one thread at a time make categories; the constructor takes the registry's mutex itself.
    std::lock_guard _make(_registry.makeMutex);
    LogCategory* _category = FindCategory(_name);
    if (!_category)
    {
        if (_registry.made.size() >= CategoryRegistry::MAX_MADE) return nullptr;
        _registry.made.push_back(std::make_unique<LogCategory>(_name.c_str(), VerbosityType::Log));
        _category = _registry.made.back().get();
    }
    _prefixLength = _colon + (_colon + 1 < _text.size() ? 2 : 1);
    return _category;
}

void Logger::PrintLog(const LogCategory* _category, VerbosityType _type, std::string&& _text, const char* _file, const char* _function, int _line,
    LogContext&& _context)
{
#ifdef DEBUG
    if (!running)
        std::cout << "You printed a log but the Logger is not running (call => engine::Logger::Init()) " << _file << ":" << _line << std::endl;

    size_t _prefix = 0;
    if (!_category) _category = CategoryFromPrefix(_text, _prefix);

    const VerbosityType _threshold = _category ? _category->GetVerbosity()
        : verboseLogging ? (veryVerboseLogging ? VerbosityType::VeryVerbose : VerbosityType::Verbose) : VerbosityType::Log;
    if (_type >= _threshold)
    {
        // One string built in place: "[date] Level: Category: message (File : X.cpp | Func : F | Line : N)", the format of log.txt.
        const std::string_view _path(_file);
        const size_t _slash = _path.find_last_of("/\\");
        const std::string_view _fileName = _slash == std::string_view::npos ? _path : _path.substr(_slash + 1);
        const char* const _level = VerbosityName(_type);
        char _lineText[16];
        const int _lineLength = std::snprintf(_lineText, sizeof(_lineText), "%d", _line);
        const std::string& _time = Timestamp();
        const bool _named = _category && _prefix == 0;
        std::string _logText;
        _logText.reserve(_time.size() + _text.size() + _fileName.size() + std::strlen(_function) + 64 + (_named ? _category->GetName().size() : 0));
        _logText.append("[").append(_time).append("] ").append(_level).append(": ");
        if (_named) _logText.append(_category->GetName()).append(": ");
        _logText.append(_text).append(" (File : ").append(_fileName).append(" | Func : ").append(_function)
            .append(" | Line : ").append(_lineText, static_cast<size_t>(std::max(_lineLength, 0))).append(")");

        std::string _consoleText;
        const bool _console = CanPrintInConsole(_type);
        if (_console) _consoleText = canColorText ? LevelGradient(_type).GradientString(_logText) : _logText;
        {
            std::lock_guard _lock(queueMutex);     // one lock for both queues
            logQueue.push(std::move(_logText));
            if (_console) consoleQueue.push(std::move(_consoleText));
        }
        cv.notify_one();

        if (collectEntries)
        {
            LogEntry _entry;
            _entry.time = std::chrono::system_clock::now();
            _entry.elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - startTime).count();
            _entry.frame = currentFrame.load(std::memory_order_relaxed);
            _entry.thread = ThreadIndex(mainThread);
            _entry.type = _type;
            _entry.category = _category ? _category->GetIndex() : 0;
            _entry.message = _prefix ? _text.substr(_prefix) : std::move(_text);
            _entry.file = _file;
            _entry.function = _function;
            _entry.line = _line;
            _entry.objectId = _context.objectId;
            _entry.objectName = std::move(_context.objectName);
            _entry.asset = std::move(_context.asset);
            if (static_cast<int>(_type) >= stackFrom.load(std::memory_order_relaxed))
            {
                void* _frames[MAX_STACK_FRAMES];
                const unsigned short _count = RtlCaptureStackBackTrace(1, MAX_STACK_FRAMES, _frames, nullptr);  // 1: not PrintLog itself
                _entry.stack.assign(_frames, _frames + _count);
            }

            std::lock_guard _lock(entriesMutex);
            _entry.id = nextId++;   // under the lock: the ids follow the order of pendingEntries
            if (pendingEntries.size() < MAX_PENDING || _type >= VerbosityType::Warning) pendingEntries.push_back(std::move(_entry));
            else ++lostEntries;
        }

        PlayDebugSound(_type);
    }

    if (_type == VerbosityType::Fatal) THROW_EXCEPTION("Fatal exception occurred");
#endif
}

void Krampus::Logger::DrainEntries(std::vector<LogEntry>& _out)
{
    std::lock_guard _lock(entriesMutex);
    _out.insert(_out.end(), std::make_move_iterator(pendingEntries.begin()), std::make_move_iterator(pendingEntries.end()));
    pendingEntries.clear();
}

uint64_t Krampus::Logger::GetLostEntries()
{
    std::lock_guard _lock(entriesMutex);
    return lostEntries;
}

std::vector<LogCategory*> Krampus::Logger::GetCategories()
{
    CategoryRegistry& _registry = Registry();
    std::lock_guard _lock(_registry.mutex);
    return _registry.all;
}

LogCategory* Krampus::Logger::FindCategory(const std::string& _name)
{
    CategoryRegistry& _registry = Registry();
    std::lock_guard _lock(_registry.mutex);
    const auto _found = _registry.byName.find(ShortName(_name));
    return _found == _registry.byName.end() ? nullptr : _found->second;
}

void Krampus::Logger::Clear()
{
#ifdef DEBUG
    #ifdef _WIN32
        system("cls");
    #else
        system("clear");
    #endif
#endif
}

void Krampus::Logger::PlayDebugSound(const VerbosityType& _type)
{
    if (!canPlaySound)
        return;

    Sound* _sound = nullptr;
    bool _enabled = false;
    switch (_type)
    {
    case VerbosityType::Display: _sound = &msgNotif;     _enabled = canPlayMsgSound;     break;
    case VerbosityType::Warning: _sound = &warningNotif; _enabled = canPlayWarningSound; break;
    case VerbosityType::Error:   _sound = &errorNotif;   _enabled = canPlayErrorSound;   break;
    case VerbosityType::Fatal:   _sound = &fatalNotif;   _enabled = canPlayFatalSound;   break;
    default: return;
    }
    if (_enabled && _sound->IsValid() && !_sound->IsPlaying())
        _sound->Play();
}
