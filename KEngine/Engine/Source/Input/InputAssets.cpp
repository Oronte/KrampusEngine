#include "InputAssets.h"
#include "Core/AssetPack.h"
#include <set>

using namespace Krampus;

namespace
{
	// One cache per kind of asset. Plain data (no GPU or audio resource): fine in a static.
	template<typename T>
	struct Store
	{
		std::unordered_map<std::string, std::shared_ptr<const T>>	cache;	// nullptr kept for a missing file: not reopened every call
		std::set<std::string>										warned;
	};

	Store<InputAction>& Actions() { static Store<InputAction> _store; return _store; }
	Store<InputContext>& Contexts() { static Store<InputContext> _store; return _store; }

	template<typename T>
	std::shared_ptr<const T> Load(Store<T>& _store, const std::string& _name, const std::filesystem::path& _path, const char* _kind)
	{
		if (_name.empty()) return nullptr;
		if (const auto _found = _store.cache.find(_name); _found != _store.cache.end()) return _found->second;

		T _asset;
		_asset.name = _name;
		std::vector<std::string> _warnings;
		bool _ok = false;
		if (std::unique_ptr<std::istream> _file = AssetPack::OpenStream(_path))
		{
			const std::string _text((std::istreambuf_iterator<char>(*_file)), std::istreambuf_iterator<char>());
			_ok = T::Decode(_text, _asset, &_warnings);
		}
		for (const std::string& _warning : _warnings)
			LOG_WARNING(std::string("Input: ") + _kind + " \"" + _name + "\", " + _warning);
		if (!_ok)
		{
			if (_store.warned.insert(_name).second)
				LOG_WARNING(std::string("Input: no valid ") + _kind + " \"" + _name + "\" (" + _path.generic_string() + ")");
			return _store.cache[_name] = nullptr;
		}
		LOG(VerbosityType::Verbose, std::string("Input: loaded ") + _kind + " " + _name);
		return _store.cache[_name] = std::make_shared<const T>(std::move(_asset));
	}

	template<typename T>
	bool Save(Store<T>& _store, const T& _asset, const std::filesystem::path& _path, const char* _kind)
	{
		if (_asset.name.empty())
		{
			LOG_ERROR(std::string("Input: cannot save a ") + _kind + " without a name");
			return false;
		}
		std::error_code _error;
		std::filesystem::create_directories(_path.parent_path(), _error);
		std::ofstream _file(_path, std::ios::trunc);
		if (_file) _file << "# KrampusEngine input " << _kind << "\n" << _asset.Encode();
		_file.close();
		if (!_file)
		{
			LOG_ERROR("Input: cannot write " + _path.generic_string());
			return false;
		}
		_store.cache[_asset.name] = std::make_shared<const T>(_asset);
		_store.warned.erase(_asset.name);
		LOG_MSG(std::string("Input: saved ") + _kind + " " + _asset.name);
		const std::string _copy = _asset.name;
		InputAssets::OnChanged().Broadcast(_copy);
		return true;
	}

	template<typename T>
	bool Delete(Store<T>& _store, const std::string& _name, const std::filesystem::path& _path)
	{
		std::error_code _error;
		const bool _removed = std::filesystem::remove(_path, _error);
		_store.cache.erase(_name);
		if (_removed)
		{
			LOG_MSG("Input: deleted " + _name);
			const std::string _copy = _name;
			InputAssets::OnChanged().Broadcast(_copy);
		}
		return _removed;
	}

	template<typename T>
	bool Rename(Store<T>& _store, const std::string& _from, const std::string& _to, const std::filesystem::path& _fromPath, const std::filesystem::path& _toPath)
	{
		if (_to.empty() || AssetPack::Exists(_toPath)) return false;
		std::error_code _error;
		std::filesystem::create_directories(_toPath.parent_path(), _error);
		std::filesystem::rename(_fromPath, _toPath, _error);
		if (_error) return false;
		_store.cache.erase(_from);
		_store.cache.erase(_to);
		LOG_MSG("Input: renamed " + _from + " to " + _to);
		const std::string _old = _from, _new = _to;
		InputAssets::OnChanged().Broadcast(_old);
		InputAssets::OnChanged().Broadcast(_new);
		return true;
	}

	std::vector<std::string> List(const char* _extension)
	{
		// shortcut: lists the disk only (the editor); a packaged game names its contexts instead of listing them.
		std::vector<std::string> _names;
		std::error_code _error;
		for (const std::filesystem::directory_entry& _entry : std::filesystem::recursive_directory_iterator(InputAssets::Folder(), _error))
		{
			if (!_entry.is_regular_file() || _entry.path().extension() != _extension) continue;
			std::filesystem::path _relative = std::filesystem::relative(_entry.path(), InputAssets::Folder(), _error);
			_relative.replace_extension();
			_names.push_back(_relative.generic_string());
		}
		std::sort(_names.begin(), _names.end());
		return _names;
	}
}

std::filesystem::path InputAssets::Folder() { return std::filesystem::path(CONTENT_PATH) / "Input"; }
std::filesystem::path InputAssets::ActionPath(const std::string& _name) { return Folder() / (_name + ACTION_EXTENSION); }
std::filesystem::path InputAssets::ContextPath(const std::string& _name) { return Folder() / (_name + CONTEXT_EXTENSION); }

std::shared_ptr<const InputAction> InputAssets::GetAction(const std::string& _name) { return Load(Actions(), _name, ActionPath(_name), "action"); }
std::shared_ptr<const InputContext> InputAssets::GetContext(const std::string& _name) { return Load(Contexts(), _name, ContextPath(_name), "context"); }

bool InputAssets::SaveAction(const InputAction& _action) { return Save(Actions(), _action, ActionPath(_action.name), "action"); }
bool InputAssets::SaveContext(const InputContext& _context) { return Save(Contexts(), _context, ContextPath(_context.name), "context"); }
bool InputAssets::DeleteAction(const std::string& _name) { return Delete(Actions(), _name, ActionPath(_name)); }
bool InputAssets::DeleteContext(const std::string& _name) { return Delete(Contexts(), _name, ContextPath(_name)); }

bool InputAssets::RenameAction(const std::string& _from, const std::string& _to)
{
	if (!Rename(Actions(), _from, _to, ActionPath(_from), ActionPath(_to))) return false;
	for (const std::string& _contextName : ListContexts())
	{
		const std::shared_ptr<const InputContext> _context = GetContext(_contextName);
		if (!_context) continue;
		InputContext _copy = *_context;
		bool _changed = false;
		for (InputBinding& _binding : _copy.bindings)
			if (_binding.action == _from) { _binding.action = _to; _changed = true; }
		if (_changed) SaveContext(_copy);
	}
	return true;
}

bool InputAssets::RenameContext(const std::string& _from, const std::string& _to)
{
	return Rename(Contexts(), _from, _to, ContextPath(_from), ContextPath(_to));
}

void InputAssets::SetAction(const InputAction& _action)
{
	Actions().cache[_action.name] = std::make_shared<const InputAction>(_action);
	const std::string _copy = _action.name;
	OnChanged().Broadcast(_copy);
}

void InputAssets::SetContext(const InputContext& _context)
{
	Contexts().cache[_context.name] = std::make_shared<const InputContext>(_context);
	const std::string _copy = _context.name;
	OnChanged().Broadcast(_copy);
}

std::vector<std::string> InputAssets::ListActions() { return List(ACTION_EXTENSION); }
std::vector<std::string> InputAssets::ListContexts() { return List(CONTEXT_EXTENSION); }

void InputAssets::ClearCache()
{
	Actions() = {};
	Contexts() = {};
}

Event<const std::string&>& InputAssets::OnChanged()
{
	static Event<const std::string&> _event;
	return _event;
}
