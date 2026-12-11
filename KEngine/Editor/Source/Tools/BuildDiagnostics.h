#pragma once
#include <set>
#include <string>
#include <string_view>
#include <vector>

// The diagnostics of a build (Compile, Package), read from the raw output of CMake / MSBuild / MSVC / the linker. No ImGui: tested
// by EngineTests. A line becomes a diagnostic only when it has the exact shape those tools print ("file(12,3): error C2065: ...",
// "LINK : fatal error LNK1104: ...", "CMake Error at file:12 (...)"): a text that just says "error" stays plain output.
namespace Krampus
{
	enum class BuildSeverity : uint8_t { Error, Warning, Note };

	struct BuildNote
	{
		std::string		file;
		int				line	= 0;
		std::string		text;
	};

	struct BuildDiagnostic
	{
		BuildSeverity				severity	= BuildSeverity::Error;
		std::string					code;		// C2065, LNK1104, MSB3073; empty for CMake
		std::string					message;
		std::string					file;		// as printed (absolute for MSVC); empty when the tool gave none (the linker)
		int							line		= 0;
		int							column		= 0;
		std::string					project;	// "EditorModule" from the [....vcxproj] MSBuild adds
		std::string					tool;		// "MSVC", "MSBuild", "CMake", or what printed it ("LINK", "Engine.lib(Actor.obj)")
		std::vector<std::string>	extra;		// the lines that follow and belong to it (template "with [ T=int ]", CMake's text)
		std::vector<BuildNote>		notes;		// "note: see reference to ..." of a template error
		size_t						rawLine		= 0;	// its first line in the raw output
	};

	class BuildParser
	{
		std::vector<BuildDiagnostic>	diagnostics;
		std::vector<int>				owners;		// per raw line: the diagnostic it belongs to, or -1
		std::set<std::string>			seen;		// MSBuild prints some twice
		int								open		= -1;		// the diagnostic the next lines may continue
		bool							cmakeBlock	= false;	// open is a CMake message: its text follows, indented
		int								counts[3]	= { };

		int Add(BuildDiagnostic _diagnostic);

	public:
		/// <summary>One line of the raw output (without its end of line).</summary>
		void Feed(std::string_view _line);

		[[nodiscard]] const std::vector<BuildDiagnostic>& Diagnostics() const { return diagnostics; }
		/// <returns>For each line fed: the index of the diagnostic it is part of, or -1.</returns>
		[[nodiscard]] const std::vector<int>& LineOwners() const { return owners; }
		[[nodiscard]] int Count(BuildSeverity _severity) const { return counts[static_cast<int>(_severity)]; }
	};

	const char* SeverityName(BuildSeverity _severity);
}
