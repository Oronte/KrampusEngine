#include "TestFramework.h"
#include "Utilities/Debug/Logger.h"
#include <filesystem>

// Runs every TEST in a temporary folder (the tests may write files), with the Logger started. Exit code = number of failed tests.
int main()
{
	namespace fs = std::filesystem;
	const fs::path _dir = fs::temp_directory_path() / "KrampusEngineTests";
	fs::remove_all(_dir);
	fs::create_directories(_dir);
	fs::current_path(_dir);

	Krampus::Logger::Init();

	int _failedTests = 0;
	for (const KrampusTests::TestCase& _test : KrampusTests::AllTests())
	{
		const int _before = KrampusTests::FailedChecks();
		_test.run();
		const bool _ok = KrampusTests::FailedChecks() == _before;
		if (!_ok) ++_failedTests;
		std::printf("[%s] %s\n", _ok ? " OK " : "FAIL", _test.name);
	}
	std::printf("%zu tests, %d failed\n", KrampusTests::AllTests().size(), _failedTests);

	Krampus::Logger::Shutdown();
	return _failedTests;
}
