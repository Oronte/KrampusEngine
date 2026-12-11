#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <vector>

// Which files name which assets: the scenes (their values), the text assets, the string literals of the scripts and the
// settings. What the Reference Viewer, the delete warning and the unused assets list read. Nothing here edits a file.
namespace Krampus::AssetUsage
{
	/// <summary>A file that may name assets, and the text searched in it (whole names, the rule of ContentPath::HasName).</summary>
	struct Source
	{
		std::string		path;	// from the project root, with '/'
		std::string		text;
	};

	struct Graph
	{
		std::map<std::string, std::vector<std::string>>	uses;		// a file -> the asset files it names
		std::map<std::string, std::vector<std::string>>	usedBy;		// an asset file -> the files that name it
		std::vector<std::string>						assets;		// every asset file, sorted
	};

	/// <summary>Links the sources to the assets (name, path) they name. A file never uses itself. Pure: tested.</summary>
	Graph Link(const std::vector<std::pair<std::string, std::string>>& _assets, const std::vector<Source>& _sources);

	/// <summary>The string literals of C++ code, one per line ("Textures/Hero.png" in LoadTexture("Textures/Hero.png")). Tested.</summary>
	std::string Literals(const std::string& _code);

	/// <summary>Reads every asset and source under _content, plus _extraTexts (settings files). Reads scenes: not per frame.</summary>
	Graph Scan(const std::filesystem::path& _content, const std::vector<std::filesystem::path>& _extraTexts);

	/// <returns>The assets nothing names (scenes too: the start scene is in the settings). A name built in code is not seen.</returns>
	std::vector<std::string> Unused(const Graph& _graph);
}
