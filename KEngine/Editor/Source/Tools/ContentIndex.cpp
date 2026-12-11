#include "EditorContext.h"
#include "EditorNotifications.h"
#include "AssetReferences.h"
#include "AssetRegistry.h"
#include "AssetWatcher.h"
#include "EditorThumbnails.h"
#include "ContentInternal.h"
#include "ContentBrowser.h"
#include "EditorPanels.h"
#include "Core/TextAssets.h"
#include "Curves/CurveAssets.h"
#include "Graphics/Shapes/ShapeAssets.h"
#include "Input/InputAssets.h"
#include <optional>
#include <set>
#include <unordered_set>

using namespace Krampus;

// The index of Content for the editor (AssetRegistry), kept current by the watcher; a file moved or renamed outside the editor (Explorer,
// git, while the editor was closed) is found again by its size and name or date, and what named it follows (decision CB1).

namespace
{
	const std::filesystem::path SNAPSHOT = EDITOR_SAVED_DIRECTORY / "ContentIndex.txt";

	struct ContentIndexState
	{
		AssetRegistry								registry		{ CONTENT_DIRECTORY };
		AssetWatcher								watcher;
		bool										started			= false;
		std::optional<std::vector<AssetRecord>>		compareWith;	// the files before a scan (snapshot or overflow): compared when it ends
	} state;

	// The files of _before not in _after, and the reverse.
	void Difference(const std::vector<AssetRecord>& _before, const std::vector<AssetRecord>& _after, std::vector<AssetRecord>& _missing, std::vector<AssetRecord>& _added)
	{
		std::unordered_set<std::string> _beforeKeys, _afterKeys;
		for (const AssetRecord& _r : _before) _beforeKeys.insert(_r.path);
		for (const AssetRecord& _r : _after) _afterKeys.insert(_r.path);
		for (const AssetRecord& _r : _before) if (!_afterKeys.contains(_r.path)) _missing.push_back(_r);
		for (const AssetRecord& _r : _after) if (!_beforeKeys.contains(_r.path)) _added.push_back(_r);
	}

	std::string Short(const std::string& _path) { return std::filesystem::path(_path).filename().string(); }

	// The files that disappeared and appeared: the moves found are followed by what named them, the doubtful ones are asked.
	void Repair(EditorContext& _context, const std::vector<AssetRecord>& _missing, const std::vector<AssetRecord>& _added)
	{
		if (_missing.empty() || _added.empty()) return;
		const AssetMoveMatch _match = FindMoves(_missing, _added);

		AssetReferences::Renames _renames;
		for (const AssetMove& _move : _match.moves)
		{
			for (auto& _rename : AssetReferences::NamesOf(_move.from, _move.to)) _renames.push_back(std::move(_rename));
			ContentInternal::CollectionsFollow(_move.from, _move.to);
		}
		if (const int _files = AssetReferences::Update(_context, _renames); _files > 0)
		{
			const std::string _what = _match.moves.size() == 1 ? Short(_match.moves.front().from) + " moved to " + _match.moves.front().to
				: std::to_string(_match.moves.size()) + " files moved outside the editor";
			Notify(_what + ": " + std::to_string(_files) + (_files == 1 ? " file that names it was" : " files that name them were") + " updated.", NotifyType::Success);
			LOG_MSG("Content: references repaired after " + std::to_string(_match.moves.size()) + " outside move(s)");
		}

		for (const auto& [_from, _candidates] : _match.ambiguous)
		{
			if (AssetReferences::NamesOf(_from, _candidates.front()).empty()) continue;	// not an asset anything names
			std::vector<NotifyAction> _actions;
			for (const std::string& _to : _candidates)
			{
				if (_actions.size() == 3) break;
				_actions.push_back({ _to, "The scenes and assets that name " + _from + " will name this file instead.",
					[&_context, _from, _to]()
					{
						ContentInternal::CollectionsFollow(_from, _to);
						const int _files = AssetReferences::Update(_context, AssetReferences::NamesOf(_from, _to));
						Notify(std::to_string(_files) + " file(s) now name " + _to + ".", NotifyType::Success);
					} });
			}
			Notify(_from + " is gone and " + std::to_string(_candidates.size()) + " files look like it. Which one is it? (Ignore: what names it stays as is.)",
				NotifyType::Warning, std::move(_actions));
		}
	}
}

namespace Krampus::ContentInternal
{
	AssetRegistry& ContentIndex()
	{
		return state.registry;
	}

	void UpdateContentIndex(EditorContext& _context)
	{
		if (!state.started)
		{
			state.started = true;
			state.watcher.Start(CONTENT_DIRECTORY);	// before the scan: nothing changed during it is missed
			state.compareWith = AssetRegistry::LoadSnapshot(SNAPSHOT);
			state.registry.StartScan();
		}

		if (!state.registry.IsReady())
		{
			if (state.registry.Step(2.0) && state.compareWith)	// about 2 ms a frame until the whole of Content is known
			{
				std::vector<AssetRecord> _missing, _added;
				Difference(*state.compareWith, state.registry.Files(), _missing, _added);
				state.compareWith.reset();
				Repair(_context, _missing, _added);
			}
			return;	// the watcher keeps what changes meanwhile
		}

		std::set<std::filesystem::path> _paths;
		bool _overflow = false;
		if (!state.watcher.Poll(_paths, _overflow)) return;
		if (_overflow)
		{
			LOG(VerbosityType::Warning, "Content: too many changes at once, Content is read again");
			state.compareWith = state.registry.Files();
			state.registry.StartScan();
			return;
		}

		// What the index had at these paths and what the disk has now: a path that is gone and one that came are a move if they look alike.
		std::vector<AssetRecord> _missing, _added;
		std::error_code _error;
		for (const std::filesystem::path& _path : _paths)
		{
			const bool _onDisk = std::filesystem::exists(_path, _error);
			if (!_onDisk) for (AssetRecord& _r : state.registry.FilesUnder(_path)) _missing.push_back(std::move(_r));
			else if (!state.registry.Find(_path))
			{
				if (!std::filesystem::is_directory(_path, _error)) _added.push_back(AssetRegistry::Describe(std::filesystem::directory_entry(_path, _error)));
				else for (const auto& _entry : std::filesystem::recursive_directory_iterator(_path, _error))
					if (_entry.is_regular_file(_error)) _added.push_back(AssetRegistry::Describe(_entry));
			}
		}
		bool _engineFile = false;
		for (const std::filesystem::path& _path : _paths)
		{
			state.registry.Refresh(_path);
			ContentInternal::ForgetPreview(_path);	// its picture and what was read from it are read again when shown
			if (const AssetType* _type = AssetTypes::Of(_path); _type && _type->id == "Texture") ContentInternal::ReloadFromDisk(_path);	// the scene's sprites too
			_engineFile |= ContentInternal::LowerExtension(_path).starts_with(".k");
		}
		if (_engineFile)
		{
			// A shape, curve, input or text asset changed outside its editor (or was saved): the scene reads the file again.
			ShapeAssets::ClearCache();
			CurveAssets::ClearCache();
			InputAssets::ClearCache();
			TextAssets::ClearCache();
		}
		Repair(_context, _missing, _added);
	}

	void StopContentIndex()
	{
		state.watcher.Stop();
		if (state.started && state.registry.IsReady()) state.registry.SaveSnapshot(SNAPSHOT);
		state.started = false;
	}
}

void Krampus::StopContentBrowser()
{
	ContentInternal::SaveOpenBrowsers();
	ContentInternal::ClearPreviews();
	ContentInternal::StopContentIndex();
}
