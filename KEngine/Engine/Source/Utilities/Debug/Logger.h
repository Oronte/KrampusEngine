#pragma once
#include "Exception.h"
#include "Color.h"
#include "Utilities/System/Printable.h"
#include "Audio/Sound.h"

// Categories, declared once like Unreal's log categories:
//   KDECLARE_LOG_CATEGORY(LogPhysics);           // in a header
//   KDEFINE_LOG_CATEGORY(LogPhysics, Log);       // in one .cpp: named "Physics", logs Log and above by default
//   KLOG(LogPhysics, Warning, "body without shape");
#define KDECLARE_LOG_CATEGORY(_name)            extern Krampus::LogCategory _name
#define KDEFINE_LOG_CATEGORY(_name, _verbosity) Krampus::LogCategory _name(#_name, Krampus::VerbosityType::_verbosity)
#define KLOG(_category, _verbosity, _msg)       Krampus::Logger::PrintLog(&(_category), Krampus::VerbosityType::_verbosity, Krampus::LogText(_msg), __FILE__, __func__, __LINE__)
// The same, tied to what it is about: the editor's Console can then select the actor, or show the asset in the Content browser.
//   KLOG_OBJECT(LogPhysics, Warning, this, "body without shape");          // an Actor or Widget (its id and name are kept)
//   KLOG_ASSET(LogAssets, Error, "Textures/Player.png", "texture not found");
#define KLOG_OBJECT(_category, _verbosity, _object, _msg)   Krampus::Logger::PrintLog(&(_category), Krampus::VerbosityType::_verbosity, Krampus::LogText(_msg), __FILE__, __func__, __LINE__, Krampus::LogObject(_object))
#define KLOG_ASSET(_category, _verbosity, _asset, _msg)     Krampus::Logger::PrintLog(&(_category), Krampus::VerbosityType::_verbosity, Krampus::LogText(_msg), __FILE__, __func__, __LINE__, Krampus::LogAsset(_asset))

// Without a declared category: the first word of the message is the category when a colon follows it ("Network: ...").
#define LOG(_verbosity, _msg)   Krampus::Logger::PrintLog(nullptr, _verbosity, Krampus::LogText(_msg), __FILE__, __func__, __LINE__)
#define LOG_MSG(_msg)           LOG(Krampus::VerbosityType::Display, _msg)
#define LOG_WARNING(_msg)       LOG(Krampus::VerbosityType::Warning, _msg)
#define LOG_ERROR(_msg)         LOG(Krampus::VerbosityType::Error, _msg)
#define LOG_FATAL(_msg)         LOG(Krampus::VerbosityType::Fatal, _msg)

namespace Krampus
{

    enum VerbosityType
    {
        VeryVerbose,    // Prints a verbose message to a log file (if veryVerboseLogging is enabled).
        Verbose,        // Prints a verbose message to a log file (if verboseLogging is enabled).
        Log,            // Prints a message to a log file (does not print to console).
        Display,        // Prints a message to console (and log file).
        Warning,        // Prints a warning to console (and log file).
        Error,          // Prints an error to console (and log file).
        Fatal,          // Always prints a fatal error to console (and log file) and throw an exception.
    };
    static constexpr int VERBOSITY_COUNT = 7;

    /// <returns>"VeryVerbose", "Verbose", "Log", "Display", "Warning", "Error" or "Fatal".</returns>
    const char* VerbosityName(VerbosityType _type);

    /// <summary>
    /// A log category. Declared ones (KDEFINE_LOG_CATEGORY) live as long as their module; the Logger also makes one for each
    /// "Word: " prefix of the messages logged without a category, so both kinds share a name space ("LogNetwork" is "Network").
    /// </summary>
    class LogCategory
    {
        std::string             name;
        VerbosityType           defaultVerbosity;
        std::atomic<int>        verbosityOverride   = -1;   // -1: none
        uint16_t                index               = 0;

    public:
        /// <param name="_declaredName">"LogPhysics" or "Physics": a leading "Log" before a capital is dropped.</param>
        LogCategory(const char* _declaredName, VerbosityType _defaultVerbosity);
        LogCategory(const LogCategory&) = delete;
        LogCategory& operator=(const LogCategory&) = delete;

        [[nodiscard]] const std::string& GetName() const { return name; }
        [[nodiscard]] uint16_t GetIndex() const { return index; }
        [[nodiscard]] VerbosityType GetDefaultVerbosity() const { return defaultVerbosity; }
        [[nodiscard]] bool HasOverride() const { return verbosityOverride.load(std::memory_order_relaxed) >= 0; }
        /// <summary>The lowest level written now: the override, else the default lowered by the Logger's verbose flags. Never above Warning.</summary>
        [[nodiscard]] VerbosityType GetVerbosity() const;
        /// <summary>Changes the level for this run only (nothing saved).</summary>
        void SetVerbosity(VerbosityType _verbosity) { verbosityOverride = static_cast<int>(_verbosity); }
        void ResetVerbosity() { verbosityOverride = -1; }
    };

    /// <summary>
    /// One logged message, with what was known when it was logged. No pointer to an actor or an asset: it stays valid after them.
    /// </summary>
    struct LogEntry
    {
        uint64_t                                id          = 0;    // 1, 2, 3... in the order of the Logger
        std::chrono::system_clock::time_point   time;
        double                                  elapsed     = 0.0;  // seconds since Logger::Init
        uint64_t                                frame       = 0;    // Logger::currentFrame (Engine::Tick)
        uint32_t                                thread      = 0;    // 0: the thread that called Init, then 1, 2... by first log
        VerbosityType                           type        = VerbosityType::Log;
        uint16_t                                category    = 0;    // index in Logger::GetCategories(); 0: none
        std::string                             message;            // without the "Category: " prefix
        // shortcut: literals of the module that logged (no copy), valid while it is loaded; copy them if entries ever outlive a hot reload.
        const char*                             file        = "";
        const char*                             function    = "";
        int                                     line        = 0;
        // Given by KLOG_OBJECT / KLOG_ASSET only (never guessed from the text).
        uint64_t                                objectId    = 0;    // SceneObject::GetId(); 0: none
        std::string                             objectName;         // its name when it logged (the object may be gone since)
        std::string                             asset;              // the asset path or name it is about
        std::vector<void*>                      stack;              // return addresses, when the level is at least Logger::stackFrom
    };

    /// <summary>What a line is about (KLOG_OBJECT, KLOG_ASSET).</summary>
    struct LogContext
    {
        uint64_t    objectId    = 0;
        std::string objectName;
        std::string asset;
    };
    template<typename T>
    LogContext LogObject(const T* _object) { return _object ? LogContext{ _object->GetId(), _object->GetName(), { } } : LogContext{ }; }
    inline LogContext LogAsset(std::string _asset) { return LogContext{ 0, { }, std::move(_asset) }; }

    inline std::string LogText(std::string&& _text) { return std::move(_text); }
    inline std::string LogText(const std::string& _text) { return _text; }
    inline std::string LogText(const char* _text) { return _text ? _text : "(null)"; }
    inline std::string LogText(bool _value) { return _value ? "true" : "false"; }
    template<typename T> requires std::is_arithmetic_v<T>
    std::string LogText(T _number) { return std::to_string(_number); }
    inline std::string LogText(const IPrintable& _object) { return _object.ToString(); }
    inline std::string LogText(const IPrintable* _object) { return _object ? _object->ToString() : "(null IPrintable)"; }

    class Logger
    {
    public:
        static constexpr size_t                 MAX_PENDING         = 200000;   // entries waiting for DrainEntries; more are counted as lost

    private:
        static inline std::vector<LogEntry>     pendingEntries;
        static inline std::mutex                entriesMutex;
        static inline uint64_t                  nextId              = 1;        // under entriesMutex
        static inline uint64_t                  lostEntries         = 0;        // under entriesMutex

        static constexpr size_t                 BACKUPS_KEPT        = 10;       // log-backup-*.txt of the last runs kept (Reset)
        // shortcut: fixed limits, not settings (the Logger starts before the settings are read); make them settings if a project needs others.
        static constexpr uintmax_t              MAX_FILE_BYTES      = 512ull * 1024 * 1024;   // past this, a run writes no more to log.txt
        static inline std::string               logsDir             = "Saved/Logs/";
        static inline std::string               logsFileName        = "log.txt";

        static inline std::string               logsPath            = logsDir + logsFileName;

        static inline std::queue<std::string>   logQueue;
        static inline std::queue<std::string>   consoleQueue;
        static inline std::mutex                queueMutex;
        static inline std::condition_variable   cv;
        static inline std::condition_variable   drainedCv;          // signaled when the queues are empty and written
        static inline bool                      writing             = false;    // a message is out of the queue, not written yet
        static inline std::atomic<bool>         running             = false;
        static inline std::thread               logThread;
        static inline std::thread::id           mainThread;
        static inline std::chrono::steady_clock::time_point startTime = std::chrono::steady_clock::now();

        static inline Sound                     msgNotif;
        static inline Sound                     warningNotif;
        static inline Sound                     errorNotif;
        static inline Sound                     fatalNotif;

    public:
        static inline Bool                      verboseLogging      = false;
        static inline Bool                      veryVerboseLogging  = false;
        static inline Bool                      canPlaySound        = true;
        static inline Bool                      canPlayMsgSound     = false;
        static inline Bool                      canPlayWarningSound = true;
        static inline Bool                      canPlayErrorSound   = true;
        static inline Bool                      canPlayFatalSound   = true;

        static inline Bool                      canColorText        = true;

        /// <summary>When true, every logged message is also queued for DrainEntries. Set it only while a reader exists.</summary>
        static inline std::atomic<bool>         collectEntries      = false;
        /// <summary>Frame number written in each entry; Engine::Tick adds one.</summary>
        static inline std::atomic<uint64_t>     currentFrame        = 0;
        /// <summary>
        /// Lines of this level and above keep their call stack (return addresses, about 1 us each; the names are looked up only when
        /// someone reads them). VERBOSITY_COUNT: never. Error by default: warnings and info lines stay cheap.
        /// </summary>
        static inline std::atomic<int>          stackFrom           = static_cast<int>(VerbosityType::Error);
        static constexpr int                    MAX_STACK_FRAMES    = 48;

    private:
        static void LoggingThread();
        static bool CanPrintInConsole(const VerbosityType& _type);

    public:
        static void Init();
        static void Shutdown();
        static void Reset();
        /// <summary>
        /// Waits (at most a couple of seconds) until every queued message is written. The Logger keeps running.
        /// </summary>
        static void Flush();

        /// <summary>The macros' entry point. _category null: taken from the "Word: " prefix of _text when it has one.</summary>
        static void PrintLog(const LogCategory* _category, VerbosityType _type, std::string&& _text, const char* _file, const char* _function, int _line,
            LogContext&& _context = { });

        static void Clear();

        /// <summary>
        /// Moves the messages queued since the last call into _out (appended), oldest first. Thread-safe.
        /// </summary>
        static void DrainEntries(std::vector<LogEntry>& _out);
        /// <summary>Messages dropped because nobody drained them (more than MAX_PENDING waiting). Thread-safe.</summary>
        static uint64_t GetLostEntries();

        /// <summary>Every category, index 0 being "no category". The pointers stay valid while the module is loaded. Thread-safe.</summary>
        static std::vector<LogCategory*> GetCategories();
        /// <returns>The category of that name ("Physics" or "LogPhysics"), or nullptr. Thread-safe.</returns>
        static LogCategory* FindCategory(const std::string& _name);
        /// <returns>The category _text starts with ("Network: ..." gives Network, made when new), or nullptr. _prefixLength: chars to skip.</returns>
        static LogCategory* CategoryFromPrefix(std::string_view _text, size_t& _prefixLength);

        static void PlayDebugSound(const VerbosityType& _type);
    };

}


//////////////////////////////////////////////////////
//
//  LOG(VerbosityType::Warning, message);
//  LOG(VerbosityType::Fatal, FVector2(2.f, 3.f));
//  KLOG(LogPhysics, Verbose, "contact");
//
//////////////////////////////////////////////////////
