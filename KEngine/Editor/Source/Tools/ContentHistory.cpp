#include "EditorContext.h"
#include "EditorNotifications.h"
#include "EditorWidgets.h"
#include <imgui.h>
#include <map>
#include "ContentBrowser.h"

using namespace Krampus;
using namespace Krampus::ContentInternal;

// The history of what the Content browsers did to the files (decision CB6: apart from the scene's undo). A move or a rename is undone
// by moving back (the references follow again); a created, deleted or replaced file by a copy kept in Saved/Editor/ContentUndo
// (deleting also sends to the Recycle Bin). Ctrl+Z / Ctrl+Y while a browser has the focus.
// shortcut: the history lives in the module, so a hot reload forgets it (the copies are wiped at the next first use); keep it on disk if that matters.

namespace
{
	const std::filesystem::path	UNDO_DIRECTORY	= "Saved/Editor/ContentUndo";
	constexpr std::size_t		MAX_STEPS		= 50;
	constexpr std::uintmax_t	MAX_BYTES		= 1024ull * 1024ull * 1024ull;	// all the copies together
	constexpr std::uintmax_t	MAX_FILE_BYTES	= 256ull * 1024ull * 1024ull;		// bigger: not copied, the Recycle Bin keeps it

	struct Snapshot
	{
		std::filesystem::path	path;
		std::filesystem::path	before;		// a copy of what was there before the step
		std::filesystem::path	after;		// after it
		bool					existedBefore	= false;	// false: nothing was there (undo sends it to the Recycle Bin)
		bool					existsAfter		= false;
	};

	struct Step
	{
		int														id		= 0;
		std::string												label;
		std::vector<std::pair<std::filesystem::path, std::filesystem::path>>	moves;	// from, to
		std::vector<Snapshot>									files;
		std::uintmax_t											bytes	= 0;
	};

	struct HistoryState
	{
		std::vector<Step>	undo;
		std::vector<Step>	redo;
		int					nextId	= 1;
		bool				wiped	= false;
	} state;

	std::uintmax_t SizeOf(const std::filesystem::path& _path)
	{
		std::error_code _error;
		if (!std::filesystem::is_directory(_path, _error)) return std::filesystem::file_size(_path, _error);
		std::uintmax_t _size = 0;
		for (const auto& _entry : std::filesystem::recursive_directory_iterator(_path, _error))
			if (_entry.is_regular_file(_error)) _size += _entry.file_size(_error);
		return _size;
	}

	void Forget(const Step& _step)
	{
		std::error_code _error;
		std::filesystem::remove_all(UNDO_DIRECTORY / std::to_string(_step.id), _error);
	}

	// A copy of _path for the step, or an empty path when it is too big or cannot be copied.
	std::filesystem::path Keep(Step& _step, const std::filesystem::path& _path, const char* _when)
	{
		const std::uintmax_t _size = SizeOf(_path);
		if (_size > MAX_FILE_BYTES) return { };
		const std::filesystem::path _copy = UNDO_DIRECTORY / std::to_string(_step.id) / (std::to_string(_step.files.size()) + _when) / _path.filename();
		std::error_code _error;
		std::filesystem::create_directories(_copy.parent_path(), _error);
		std::filesystem::copy(_path, _copy, std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing, _error);
		if (_error) return { };
		_step.bytes += _size;
		return _copy;
	}

	Step NewStep(const std::string& _label)
	{
		if (!state.wiped)	// the copies of a previous session (or before a hot reload) are of no use
		{
			std::error_code _error;
			std::filesystem::remove_all(UNDO_DIRECTORY, _error);
			state.wiped = true;
		}
		Step _step;
		_step.id = state.nextId++;
		_step.label = _label;
		return _step;
	}

	void Push(Step&& _step)
	{
		for (const Step& _old : state.redo) Forget(_old);
		state.redo.clear();
		state.undo.push_back(std::move(_step));
		std::uintmax_t _bytes = 0;
		for (const Step& _kept : state.undo) _bytes += _kept.bytes;
		while (!state.undo.empty() && (state.undo.size() > MAX_STEPS || _bytes > MAX_BYTES))
		{
			_bytes -= state.undo.front().bytes;
			Forget(state.undo.front());
			state.undo.erase(state.undo.begin());
		}
	}

	void Changed(const std::filesystem::path& _path)
	{
		ContentIndex().Refresh(_path);
		ForgetPreview(_path);
	}

	// _path becomes _copy again (or nothing, when !_exists). What is there now goes to the Recycle Bin first: never lost.
	bool Restore(const std::filesystem::path& _path, const std::filesystem::path& _copy, const bool& _exists)
	{
		std::error_code _error;
		if (std::filesystem::exists(_path, _error) && !MoveToRecycleBin({ _path })) return false;
		if (_exists)
		{
			std::filesystem::create_directories(_path.parent_path(), _error);
			std::filesystem::copy(_copy, _path, std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing, _error);
			if (_error) return false;
		}
		Changed(_path);
		return true;
	}

	bool MoveBack(EditorContext& _context, const std::filesystem::path& _from, const std::filesystem::path& _to)
	{
		const AssetReferences::Renames _renames = AssetReferences::NamesOf(_from, _to);
		std::string _error;
		std::filesystem::path _result = _to;
		if (_from.parent_path() == _to.parent_path())	// a rename: a script renames its other half and its class too
			_error = RenameEntry(_from, IsScriptFile(_from) ? _to.stem().string() : _to.filename().string(), _result);
		else
			_error = MoveEntry(_from, _to.parent_path());
		if (!_error.empty())
		{
			LOG_ERROR("Content: " + _error);
			return false;
		}
		FollowMove(_context, _renames, _from, _result);
		Changed(_from);
		Changed(_result);
		return true;
	}

	bool Apply(EditorContext& _context, const Step& _step, const bool& _undo)
	{
		bool _ok = true;
		if (_undo)
		{
			for (auto _it = _step.moves.rbegin(); _it != _step.moves.rend(); ++_it) _ok &= MoveBack(_context, _it->second, _it->first);
			for (const Snapshot& _file : _step.files) _ok &= Restore(_file.path, _file.before, _file.existedBefore);
		}
		else
		{
			for (const Snapshot& _file : _step.files) _ok &= Restore(_file.path, _file.after, _file.existsAfter);
			for (const auto& [_from, _to] : _step.moves) _ok &= MoveBack(_context, _from, _to);
		}
		return _ok;
	}

	void Move(EditorContext& _context, std::vector<Step>& _from, std::vector<Step>& _to, const bool& _undo)
	{
		if (_from.empty()) return;
		Step _step = std::move(_from.back());
		_from.pop_back();
		const bool _ok = Apply(_context, _step, _undo);
		Notify(std::string(_undo ? "Undone: " : "Redone: ") + _step.label + (_ok ? "" : " (not everything: see the Console)"), _ok ? NotifyType::Info : NotifyType::Warning);
		_to.push_back(std::move(_step));
	}
}

// ---- The flash on a file the browsers just made, moved or renamed (and the folder it went to): the result, at a glance.
namespace
{
	std::map<std::string, double> g_flashes;	// path -> when (ImGui time)

	void Flash(const std::filesystem::path& _path)
	{
		if (EditorUI::MotionSeconds(1.f) > 0.f) g_flashes[_path.generic_string()] = ImGui::GetTime();
	}
}

float ContentInternal::FlashOf(const std::filesystem::path& _path)
{
	if (g_flashes.empty()) return 0.f;
	const auto _found = g_flashes.find(_path.generic_string());
	if (_found == g_flashes.end()) return 0.f;
	const float _duration = EditorUI::MotionSeconds(0.6f);
	const float _left = _duration > 0.f ? 1.f - static_cast<float>(ImGui::GetTime() - _found->second) / _duration : 0.f;
	if (_left > 0.f) return _left * _left;	// eased out
	g_flashes.erase(_found);
	return 0.f;
}

void ContentInternal::RecordMoves(const std::string& _label, const std::vector<std::pair<std::filesystem::path, std::filesystem::path>>& _moves)
{
	if (_moves.empty()) return;
	for (const auto& [_from, _to] : _moves) { Flash(_to); Flash(_to.parent_path()); }	// the file, and the folder it went to
	Step _step = NewStep(_label);
	_step.moves = _moves;
	Push(std::move(_step));
}

void ContentInternal::RecordCreated(const std::string& _label, const std::vector<std::filesystem::path>& _paths)
{
	if (_paths.empty()) return;
	for (const std::filesystem::path& _path : _paths) Flash(_path);
	Step _step = NewStep(_label);
	for (const std::filesystem::path& _path : _paths)
	{
		Snapshot _file { _path };
		_file.after = Keep(_step, _path, "after");
		_file.existsAfter = true;
		if (_file.after.empty()) continue;	// too big to be written again by a redo: undoing it would lose it, so it is left out
		_step.files.push_back(std::move(_file));
	}
	if (_step.files.empty()) Forget(_step);
	else Push(std::move(_step));
}

bool ContentInternal::RecordBefore(const std::string& _label, const std::vector<std::filesystem::path>& _paths)
{
	Step _step = NewStep(_label);
	std::error_code _error;
	for (const std::filesystem::path& _path : _paths)
	{
		Snapshot _file { _path };
		_file.existedBefore = std::filesystem::exists(_path, _error);
		if (_file.existedBefore && (_file.before = Keep(_step, _path, "before")).empty())
		{
			Forget(_step);	// too big or unreadable: the step could not be undone, none is recorded
			return false;
		}
		_step.files.push_back(std::move(_file));
	}
	Push(std::move(_step));
	return true;
}

void ContentInternal::RecordAfter(const std::vector<std::filesystem::path>& _created)
{
	if (state.undo.empty()) return;
	Step& _step = state.undo.back();
	for (const std::filesystem::path& _path : _created) _step.files.push_back({ _path });
	std::error_code _error;
	for (Snapshot& _file : _step.files)
	{
		_file.existsAfter = std::filesystem::exists(_file.path, _error);
		if (_file.existsAfter) Flash(_file.path);	// imported, replaced
		if (_file.existsAfter && (_file.after = Keep(_step, _file.path, "after")).empty())
		{
			DropLastRecord();	// a redo could not write it again
			return;
		}
	}
}

void ContentInternal::DropLastRecord()
{
	if (state.undo.empty()) return;
	Forget(state.undo.back());
	state.undo.pop_back();
}

bool ContentInternal::CanUndoFiles() { return !state.undo.empty(); }
bool ContentInternal::CanRedoFiles() { return !state.redo.empty(); }
std::string ContentInternal::UndoFilesLabel() { return state.undo.empty() ? std::string() : state.undo.back().label; }
std::string ContentInternal::RedoFilesLabel() { return state.redo.empty() ? std::string() : state.redo.back().label; }
void ContentInternal::UndoFiles(EditorContext& _context) { Move(_context, state.undo, state.redo, true); }
void ContentInternal::RedoFiles(EditorContext& _context) { Move(_context, state.redo, state.undo, false); }
