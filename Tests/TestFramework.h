#pragma once
#include <cmath>
#include <cstdio>
#include <vector>

// The smallest test framework: TEST(Name) { CHECK(...); } anywhere in Tests/, run by EngineTests (Main.cpp).
namespace KrampusTests
{
	struct TestCase
	{
		const char*	name;
		void		(*run)();
	};

	inline std::vector<TestCase>& AllTests() { static std::vector<TestCase> _tests; return _tests; }
	inline int& FailedChecks() { static int _failed = 0; return _failed; }

	struct TestRegistrar
	{
		TestRegistrar(const char* _name, void (*_run)()) { AllTests().push_back({ _name, _run }); }
	};

	inline void Fail(const char* _expr, const char* _file, const int _line)
	{
		++FailedChecks();
		std::printf("    FAILED: %s (%s:%d)\n", _expr, _file, _line);
	}
}

#define TEST(Name) \
	static void KTest_##Name(); \
	static KrampusTests::TestRegistrar KTestRegistrar_##Name{ #Name, &KTest_##Name }; \
	static void KTest_##Name()

#define CHECK(Expr) do { if (!(Expr)) KrampusTests::Fail(#Expr, __FILE__, __LINE__); } while (false)
#define CHECK_NEAR(A, B, Eps) CHECK(std::fabs((A) - (B)) <= (Eps))
