#include "TestFramework.h"
#include "BuildDiagnostics.h"

using namespace Krampus;

namespace
{
	BuildParser Parse(std::initializer_list<const char*> _lines)
	{
		BuildParser _parser;
		for (const char* _line : _lines) _parser.Feed(_line);
		return _parser;
	}
}

TEST(BuildDiagnostics_MsvcErrorWithSpaces)
{
	const BuildParser _parser = Parse({
		"C:\\Users\\A B\\My Game (x86)\\Foo Bar.cpp(12,5): error C2065: '_x': undeclared identifier [C:\\Users\\A B\\My Game (x86)\\Intermediate\\Game.vcxproj]",
		"C:\\Users\\A B\\My Game (x86)\\Foo Bar.cpp(12,5): error C2065: '_x': undeclared identifier [C:\\Users\\A B\\My Game (x86)\\Intermediate\\Game.vcxproj]",
		"  12>C:\\Src\\Thing.cpp(40): warning C4100: '_a': unreferenced parameter",
	});
	CHECK(_parser.Diagnostics().size() == 2);		// the repeated line counted once
	CHECK(_parser.Count(BuildSeverity::Error) == 1 && _parser.Count(BuildSeverity::Warning) == 1);
	if (_parser.Diagnostics().size() == 2)
	{
		const BuildDiagnostic& _error = _parser.Diagnostics()[0];
		CHECK(_error.file == "C:\\Users\\A B\\My Game (x86)\\Foo Bar.cpp");
		CHECK(_error.line == 12 && _error.column == 5);
		CHECK(_error.code == "C2065" && _error.tool == "MSVC");
		CHECK(_error.message == "'_x': undeclared identifier");
		CHECK(_error.project == "Game");
		const BuildDiagnostic& _warning = _parser.Diagnostics()[1];
		CHECK(_warning.file == "C:\\Src\\Thing.cpp" && _warning.line == 40 && _warning.column == 0);
		CHECK(_warning.project.empty());
	}
	CHECK(_parser.LineOwners().size() == 3 && _parser.LineOwners()[1] == 0);
}

TEST(BuildDiagnostics_TemplateErrorIsOne)
{
	const BuildParser _parser = Parse({
		"C:\\Src\\Pool.h(20,10): error C2440: 'initializing': cannot convert from 'T' to 'int'",
		"          with",
		"          [",
		"              T=std::string",
		"          ]",
		"C:\\Src\\Pool.h(20,10): note: No user-defined-conversion operator available",
		"C:\\Src\\Game.cpp(7): note: see reference to function template instantiation 'int Pool<std::string>::Get(void)' being compiled",
		"  Game.cpp",
	});
	CHECK(_parser.Diagnostics().size() == 1);
	if (!_parser.Diagnostics().empty())
	{
		const BuildDiagnostic& _error = _parser.Diagnostics()[0];
		CHECK(_error.extra.size() == 4);
		CHECK(_error.notes.size() == 2);
		if (_error.notes.size() == 2) CHECK(_error.notes[1].file == "C:\\Src\\Game.cpp" && _error.notes[1].line == 7);
	}
	CHECK(_parser.LineOwners().back() == -1);
}

TEST(BuildDiagnostics_LinkerMsbuildCmake)
{
	const BuildParser _parser = Parse({
		"LINK : fatal error LNK1104: cannot open file 'C:\\Bin\\EditorModule.dll' [C:\\P\\Intermediate\\Editor\\EditorModule.vcxproj]",
		"Engine.lib(Actor.obj) : error LNK2005: \"void Foo(void)\" already defined in Game.obj",
		"C:\\VS\\MSBuild\\Microsoft\\VC\\v180\\Microsoft.CppCommon.targets(166,5): error MSB3073: The command \"cmake -P x.cmake\" exited with code 1.",
		"CMake Error at C:/Proj Dir/KEngine/CMake/Package.cmake:42 (message):",
		"  The scene Content/Scenes/Start.ka7 does not exist.",
		"  Check Settings > Ship.",
		"",
		"-- Configuring incomplete, errors occurred!",
	});
	CHECK(_parser.Diagnostics().size() == 4);
	if (_parser.Diagnostics().size() == 4)
	{
		const BuildDiagnostic& _link = _parser.Diagnostics()[0];
		CHECK(_link.tool == "LINK" && _link.code == "LNK1104" && _link.file.empty() && _link.project == "EditorModule");
		CHECK(_parser.Diagnostics()[1].tool == "Engine.lib(Actor.obj)" && _parser.Diagnostics()[1].code == "LNK2005");
		CHECK(_parser.Diagnostics()[2].code == "MSB3073" && _parser.Diagnostics()[2].tool == "MSBuild" && _parser.Diagnostics()[2].line == 166);
		const BuildDiagnostic& _cmake = _parser.Diagnostics()[3];
		CHECK(_cmake.tool == "CMake" && _cmake.file == "C:/Proj Dir/KEngine/CMake/Package.cmake" && _cmake.line == 42);
		CHECK(_cmake.message == "The scene Content/Scenes/Start.ka7 does not exist.");
		CHECK(_cmake.extra.size() == 1);
	}
	CHECK(_parser.LineOwners().back() == -1);
}

// The word error alone is not a diagnostic.
TEST(BuildDiagnostics_PlainTextStaysPlain)
{
	const BuildParser _parser = Parse({
		"Error: something happened",
		"  Errors.cpp",
		"  Compiling LogErrors.cpp (error handling)",
		"warning: this is not MSVC",
		"Build error summary: 0 errors",
		"  EditorModule.vcxproj -> C:\\Bin\\EditorModule.dll",
	});
	CHECK(_parser.Diagnostics().empty());
	CHECK(_parser.Count(BuildSeverity::Error) == 0);
}
