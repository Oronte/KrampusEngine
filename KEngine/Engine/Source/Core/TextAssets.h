#pragma once
#include "Utilities/System/Event.h"
#include <filesystem>
#include <string>
#include <vector>

namespace Krampus
{

	/// <summary>
	/// The text files of the assets made in the editor that have no registry of their own (.kanim, .kanimgraph, .kparticles,
	/// .kmaterial, .kdata). An asset is used by its name: its path from Content without extension (see ContentPath).
	/// The text of a file is read once and kept; Save writes it and tells everything that uses it (OnChanged).
	/// Each kind reads its own format from the text (AnimationAsset::Decode...).
	/// </summary>
	class TextAssets
	{
	public:
		/// <returns>The file of an asset: Content/<name><extension> (see ContentPath::Resolve).</returns>
		static std::filesystem::path PathOf(const std::string& _name, const char* _extension);

		/// <returns>The text of the file, or nullptr when it is missing (a warning, once). Valid until the next Save or ClearCache.</returns>
		static const std::string* Read(const std::string& _name, const char* _extension);

		static bool Exists(const std::string& _name, const char* _extension);

		/// <summary>Writes the file (its folders are made) and broadcasts OnChanged.</summary>
		static bool Save(const std::string& _name, const char* _extension, const std::string& _text);

		/// <returns>The names of every file of Content with this extension, sorted.</returns>
		static std::vector<std::string> List(const char* _extension);

		/// <summary>Forgets the files read: the next Read reads them again.</summary>
		static void ClearCache();

		/// <returns>A number that changes at each Save and ClearCache: what keeps a copy of a file reads it again when it differs.</returns>
		static unsigned Version();

		/// <summary>Broadcast with the name and extension of a file that was saved ("Hero/Run.kanim").</summary>
		static Event<const std::string&>& OnChanged();
	};

}
