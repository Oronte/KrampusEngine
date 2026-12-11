#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Krampus
{

	/// <summary>One file or folder of Content as the editor indexes it (nothing is loaded: name, size, date).</summary>
	struct AssetRecord
	{
		std::string		path;			// from the project root, with '/': "Content/Characters/Hero.png"
		std::string		parent;			// "Content/Characters"
		std::string		name;			// "Hero.png"
		std::string		lowerName;		// for the search and the sort
		std::string		extension;		// lower case with the dot, empty for a folder
		bool			folder		= false;
		std::uintmax_t	size		= 0;
		std::int64_t	modified	= 0;	// last write time, in the file clock's ticks
	};

	/// <summary>A file that is now somewhere else: its old and new paths (from the project root).</summary>
	struct AssetMove
	{
		std::string		from;
		std::string		to;
	};

	/// <summary>What FindMoves found between two lists of files.</summary>
	struct AssetMoveMatch
	{
		std::vector<AssetMove>												moves;		// one candidate each
		std::vector<std::pair<std::string, std::vector<std::string>>>		ambiguous;	// a missing file and its candidates (several): the user chooses
	};

	/// <summary>
	/// The files that disappeared (_missing) and the ones that appeared (_added) paired into moves: same size and same file name,
	/// else same size and same date (a rename keeps the date), else same file name only (edited after the move) when only one has it.
	/// shortcut: a file renamed AND rewritten (new date, new size) while the editor was closed is not found; a content hash of each file in the
	/// snapshot would catch it.
	/// </summary>
	AssetMoveMatch FindMoves(const std::vector<AssetRecord>& _missing, const std::vector<AssetRecord>& _added);

	/// <summary>
	/// The index of the files of a Content folder for the editor: scanned once (a part per frame), then kept up to date by the Content browser's
	/// own operations and the file watcher. The views read it instead of the disk. Version() changes with every change: a view keeps its sorted,
	/// filtered list until it differs.
	/// </summary>
	class AssetRegistry
	{
	public:
		explicit AssetRegistry(std::filesystem::path _root = "Content");

		/// <summary>Forgets everything and starts a new scan (done by Step).</summary>
		void StartScan();

		/// <summary>Scans for about _milliseconds. Returns true when the scan is complete (nothing to do).</summary>
		bool Step(double _milliseconds);

		/// <summary>The whole scan at once (tests, small projects).</summary>
		void ScanAll();

		[[nodiscard]] bool IsReady() const { return !scanning; }

		/// <summary>Reads a file or folder from the disk (a folder: with everything under it). A path that no longer exists is removed.</summary>
		void Refresh(const std::filesystem::path& _path);

		/// <summary>Forgets a path and everything under it.</summary>
		void Remove(const std::filesystem::path& _path);

		[[nodiscard]] const AssetRecord* Find(const std::filesystem::path& _path) const;

		/// <returns>The direct children of a folder, folders first then by name (case ignored).</returns>
		[[nodiscard]] std::vector<const AssetRecord*> ChildrenOf(const std::filesystem::path& _folder) const;

		/// <returns>Everything under a folder (files and folders, at any depth), in no particular order. Valid until the index changes.</returns>
		[[nodiscard]] std::vector<const AssetRecord*> DescendantsOf(const std::filesystem::path& _folder) const;

		/// <returns>Every file (not folders), in no particular order.</returns>
		[[nodiscard]] std::vector<AssetRecord> Files() const;

		/// <returns>The files indexed at a path: the file itself, or every file under a folder.</returns>
		[[nodiscard]] std::vector<AssetRecord> FilesUnder(const std::filesystem::path& _path) const;

		/// <summary>A record read from the disk (not added).</summary>
		static AssetRecord Describe(const std::filesystem::directory_entry& _entry);

		[[nodiscard]] std::size_t Count() const { return records.size(); }
		[[nodiscard]] std::uint64_t Version() const { return version; }
		[[nodiscard]] const std::filesystem::path& Root() const { return root; }

		/// <summary>The files as a text file (path, size, date a line): what the editor knew when it closed.</summary>
		bool SaveSnapshot(const std::filesystem::path& _file) const;

		/// <returns>The files of a snapshot; nothing when the file is missing or unreadable.</returns>
		static std::optional<std::vector<AssetRecord>> LoadSnapshot(const std::filesystem::path& _file);

		/// <summary>The path as the index writes it (generic, relative to the working folder).</summary>
		static std::string Key(const std::filesystem::path& _path);

	private:
		void Add(const std::filesystem::directory_entry& _entry);
		void Forget(const std::string& _key);

		std::filesystem::path										root;
		std::unordered_map<std::string, AssetRecord>				records;
		std::unordered_map<std::string, std::vector<std::string>>	children;	// folder key -> child keys
		std::vector<std::filesystem::path>							pending;	// folders still to scan
		bool														scanning	= false;
		std::uint64_t												version		= 1;
	};

}
