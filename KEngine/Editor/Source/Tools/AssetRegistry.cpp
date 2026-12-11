#include "AssetRegistry.h"
#include <algorithm>
#include <chrono>
#include <functional>
#include <fstream>
#include <sstream>

using namespace Krampus;
namespace fs = std::filesystem;

namespace
{
	std::string Lower(std::string _text)
	{
		std::ranges::transform(_text, _text.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		return _text;
	}

	std::string ParentOf(const std::string& _key)
	{
		const std::size_t _slash = _key.rfind('/');
		return _slash == std::string::npos ? std::string() : _key.substr(0, _slash);
	}

	std::string FileNameOf(const std::string& _key)
	{
		const std::size_t _slash = _key.rfind('/');
		return _slash == std::string::npos ? _key : _key.substr(_slash + 1);
	}

	// The candidates of _added for one missing file, by a rule.
	template <typename Rule>
	std::vector<std::size_t> Candidates(const AssetRecord& _missing, const std::vector<AssetRecord>& _added, const std::vector<bool>& _taken, Rule&& _rule)
	{
		std::vector<std::size_t> _found;
		for (std::size_t _i = 0; _i < _added.size(); ++_i)
			if (!_taken[_i] && _rule(_missing, _added[_i])) _found.push_back(_i);
		return _found;
	}
}

AssetMoveMatch Krampus::FindMoves(const std::vector<AssetRecord>& _missing, const std::vector<AssetRecord>& _added)
{
	AssetMoveMatch _match;
	std::vector<bool> _taken(_added.size(), false);
	std::vector<bool> _done(_missing.size(), false);

	const auto _sameName = [](const AssetRecord& _a, const AssetRecord& _b) { return _a.lowerName == _b.lowerName; };
	const auto _sameSize = [](const AssetRecord& _a, const AssetRecord& _b) { return _a.size == _b.size; };
	const auto _sameDate = [](const AssetRecord& _a, const AssetRecord& _b) { return _a.modified != 0 && _a.modified == _b.modified; };

	// The surest rule first for every file, then the next one for those left: a weak match never takes the file of a strong one.
	const std::vector<std::function<bool(const AssetRecord&, const AssetRecord&)>> _rules =
	{
		[&](const AssetRecord& _a, const AssetRecord& _b) { return _sameSize(_a, _b) && _sameName(_a, _b); },
		[&](const AssetRecord& _a, const AssetRecord& _b) { return _sameSize(_a, _b) && _sameDate(_a, _b) && _a.extension == _b.extension; },
		[&](const AssetRecord& _a, const AssetRecord& _b) { return _sameName(_a, _b); },
	};
	for (const auto& _rule : _rules)
		for (std::size_t _m = 0; _m < _missing.size(); ++_m)
		{
			if (_done[_m] || _missing[_m].folder) continue;
			const std::vector<std::size_t> _found = Candidates(_missing[_m], _added, _taken, _rule);
			if (_found.size() == 1)
			{
				_match.moves.push_back({ _missing[_m].path, _added[_found.front()].path });
				_taken[_found.front()] = true;
				_done[_m] = true;
			}
			else if (_found.size() > 1)
			{
				std::vector<std::string> _paths;
				for (const std::size_t _i : _found) _paths.push_back(_added[_i].path);
				_match.ambiguous.emplace_back(_missing[_m].path, std::move(_paths));
				_done[_m] = true;
			}
		}
	return _match;
}

AssetRegistry::AssetRegistry(fs::path _root)
	: root(std::move(_root))
{ }

std::string AssetRegistry::Key(const fs::path& _path)
{
	std::string _key = _path.lexically_normal().generic_string();
	while (_key.size() > 1 && _key.back() == '/') _key.pop_back();
	return _key;
}

void AssetRegistry::StartScan()
{
	records.clear();
	children.clear();
	pending = { root };
	scanning = true;
	++version;
}

bool AssetRegistry::Step(const double _milliseconds)
{
	if (!scanning) return true;
	const auto _end = std::chrono::steady_clock::now() + std::chrono::duration<double, std::milli>(_milliseconds);
	while (!pending.empty())
	{
		const fs::path _folder = std::move(pending.back());
		pending.pop_back();
		std::error_code _error;
		if (!fs::exists(_folder, _error)) continue;
		if (_folder == root) Add(fs::directory_entry(_folder, _error));
		for (const fs::directory_entry& _entry : fs::directory_iterator(_folder, _error))
		{
			Add(_entry);
			if (_entry.is_directory(_error)) pending.push_back(_entry.path());
		}
		if (std::chrono::steady_clock::now() >= _end) break;	// one folder at least per call: the scan always moves on
	}
	scanning = !pending.empty();
	++version;
	return !scanning;
}

void AssetRegistry::ScanAll()
{
	StartScan();
	while (!Step(1000.0)) { }
}

AssetRecord AssetRegistry::Describe(const fs::directory_entry& _entry)
{
	std::error_code _error;
	AssetRecord _record;
	_record.path = Key(_entry.path());
	_record.parent = ParentOf(_record.path);
	_record.name = FileNameOf(_record.path);
	_record.lowerName = Lower(_record.name);
	_record.folder = _entry.is_directory(_error);
	if (!_record.folder)
	{
		_record.extension = Lower(_entry.path().extension().string());
		_record.size = _entry.file_size(_error);
		if (_error) _record.size = 0;
	}
	_record.modified = _entry.last_write_time(_error).time_since_epoch().count();
	return _record;
}

void AssetRegistry::Add(const fs::directory_entry& _entry)
{
	AssetRecord _record = Describe(_entry);
	const bool _new = !records.contains(_record.path);
	if (_new && _record.path != Key(root)) children[_record.parent].push_back(_record.path);
	records[_record.path] = std::move(_record);
}

void AssetRegistry::Forget(const std::string& _key)
{
	if (const auto _kids = children.find(_key); _kids != children.end())
	{
		const std::vector<std::string> _list = std::move(_kids->second);
		children.erase(_kids);
		for (const std::string& _child : _list) Forget(_child);
	}
	if (records.erase(_key))
		if (const auto _siblings = children.find(ParentOf(_key)); _siblings != children.end())
			std::erase(_siblings->second, _key);
}

void AssetRegistry::Refresh(const fs::path& _path)
{
	std::error_code _error;
	const fs::directory_entry _entry(_path, _error);
	if (_error || !_entry.exists(_error))
	{
		Remove(_path);
		return;
	}
	// A file or folder new to the index needs its parents (created by an outside tool, several levels at once).
	const std::string _key = Key(_path);
	const std::string _rootKey = Key(root);
	if (_key != _rootKey && !records.contains(ParentOf(_key)) && ParentOf(_key).starts_with(_rootKey)) Refresh(ParentOf(_key));
	Add(_entry);
	if (_entry.is_directory(_error))
		for (const fs::directory_entry& _child : fs::recursive_directory_iterator(_path, _error))
			Add(_child);
	++version;
}

void AssetRegistry::Remove(const fs::path& _path)
{
	Forget(Key(_path));
	++version;
}

const AssetRecord* AssetRegistry::Find(const fs::path& _path) const
{
	const auto _found = records.find(Key(_path));
	return _found != records.end() ? &_found->second : nullptr;
}

std::vector<const AssetRecord*> AssetRegistry::ChildrenOf(const fs::path& _folder) const
{
	std::vector<const AssetRecord*> _list;
	if (const auto _kids = children.find(Key(_folder)); _kids != children.end())
		for (const std::string& _key : _kids->second)
			if (const auto _record = records.find(_key); _record != records.end()) _list.push_back(&_record->second);
	std::ranges::sort(_list, [](const AssetRecord* _a, const AssetRecord* _b)
	{
		if (_a->folder != _b->folder) return _a->folder;
		return _a->lowerName < _b->lowerName;
	});
	return _list;
}

std::vector<AssetRecord> AssetRegistry::Files() const
{
	std::vector<AssetRecord> _files;
	for (const auto& [_key, _record] : records)
		if (!_record.folder) _files.push_back(_record);
	return _files;
}

std::vector<const AssetRecord*> AssetRegistry::DescendantsOf(const fs::path& _folder) const
{
	std::vector<const AssetRecord*> _list;
	std::vector<std::string> _pending = { Key(_folder) };
	while (!_pending.empty())
	{
		const std::string _key = std::move(_pending.back());
		_pending.pop_back();
		const auto _kids = children.find(_key);
		if (_kids == children.end()) continue;
		for (const std::string& _child : _kids->second)
			if (const auto _record = records.find(_child); _record != records.end())
			{
				_list.push_back(&_record->second);
				if (_record->second.folder) _pending.push_back(_child);
			}
	}
	return _list;
}

std::vector<AssetRecord> AssetRegistry::FilesUnder(const fs::path& _path) const
{
	std::vector<AssetRecord> _files;
	const std::string _key = Key(_path);
	const auto _record = records.find(_key);
	if (_record == records.end()) return _files;
	if (!_record->second.folder) { _files.push_back(_record->second); return _files; }
	if (const auto _kids = children.find(_key); _kids != children.end())
		for (const std::string& _child : _kids->second)
			for (AssetRecord& _file : FilesUnder(_child)) _files.push_back(std::move(_file));
	return _files;
}

bool AssetRegistry::SaveSnapshot(const fs::path& _file) const
{
	std::error_code _error;
	fs::create_directories(_file.parent_path(), _error);
	const fs::path _temporary = fs::path(_file).concat(".tmp");
	{
		std::ofstream _out(_temporary, std::ios::binary | std::ios::trunc);
		if (!_out) return false;
		_out << "# Krampus asset index 1: path, size, date\n";
		for (const auto& [_key, _record] : records)
			if (!_record.folder) _out << _record.path << '\t' << _record.size << '\t' << _record.modified << '\n';
		if (!_out) return false;
	}
	fs::rename(_temporary, _file, _error);	// the old snapshot stays whole until the new one is written
	return !_error;
}

std::optional<std::vector<AssetRecord>> AssetRegistry::LoadSnapshot(const fs::path& _file)
{
	std::ifstream _in(_file, std::ios::binary);
	if (!_in) return std::nullopt;
	std::vector<AssetRecord> _files;
	std::string _line;
	while (std::getline(_in, _line))
	{
		if (_line.empty() || _line.front() == '#') continue;
		if (_line.back() == '\r') _line.pop_back();
		std::istringstream _fields(_line);
		AssetRecord _record;
		std::string _size, _date;
		if (!std::getline(_fields, _record.path, '\t') || !std::getline(_fields, _size, '\t') || !std::getline(_fields, _date)) continue;
		try
		{
			_record.size = std::stoull(_size);
			_record.modified = std::stoll(_date);
		}
		catch (...) { continue; }	// a damaged line is skipped, not the file
		_record.parent = ParentOf(_record.path);
		_record.name = FileNameOf(_record.path);
		_record.lowerName = Lower(_record.name);
		_record.extension = Lower(fs::path(_record.name).extension().string());
		_files.push_back(std::move(_record));
	}
	return _files;
}
