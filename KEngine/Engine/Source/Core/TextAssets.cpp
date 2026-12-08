#include "TextAssets.h"
#include "Core/AssetPack.h"
#include "Core/ContentPath.h"
#include <fstream>
#include <set>
#include <unordered_map>

using namespace Krampus;

namespace
{
	// Plain text (no GPU or audio resource): fine in a static.
	std::unordered_map<std::string, std::string>& Cache()
	{
		static std::unordered_map<std::string, std::string> _cache;
		return _cache;
	}

	unsigned& VersionCounter()
	{
		static unsigned _version = 1;
		return _version;
	}

	std::set<std::string>& Warned()
	{
		static std::set<std::string> _warned;
		return _warned;
	}

	const char* FolderOf(const char* _extension)
	{
		const ContentPath::Kind* _kind = ContentPath::KindOf(std::string("x") + _extension);
		return _kind ? _kind->folder : "";
	}
}

std::filesystem::path TextAssets::PathOf(const std::string& _name, const char* _extension)
{
	return ContentPath::Resolve(FolderOf(_extension), _name + _extension);
}

const std::string* TextAssets::Read(const std::string& _name, const char* _extension)
{
	if (_name.empty()) return nullptr;
	const std::string _key = _name + _extension;
	auto _found = Cache().find(_key);
	if (_found != Cache().end()) return &_found->second;

	std::unique_ptr<std::istream> _file = AssetPack::OpenStream(PathOf(_name, _extension));
	if (!_file)
	{
		if (Warned().insert(_key).second) LOG_WARNING("Assets: no file " + PathOf(_name, _extension).generic_string());
		return nullptr;
	}
	std::string _text((std::istreambuf_iterator<char>(*_file)), std::istreambuf_iterator<char>());
	return &Cache().insert_or_assign(_key, std::move(_text)).first->second;
}

bool TextAssets::Exists(const std::string& _name, const char* _extension)
{
	return !_name.empty() && AssetPack::Exists(PathOf(_name, _extension));
}

bool TextAssets::Save(const std::string& _name, const char* _extension, const std::string& _text)
{
	if (_name.empty()) return false;
	const std::filesystem::path _path = PathOf(_name, _extension);
	std::error_code _error;
	std::filesystem::create_directories(_path.parent_path(), _error);
	{
		std::ofstream _file(_path, std::ios::binary | std::ios::trunc);
		if (!(_file << _text))
		{
			LOG_ERROR("Assets: cannot write " + _path.generic_string());
			return false;
		}
	}
	++VersionCounter();
	const std::string _key = _name + _extension;
	Cache().insert_or_assign(_key, _text);
	Warned().erase(_key);
	OnChanged().Broadcast(_key);
	return true;
}

std::vector<std::string> TextAssets::List(const char* _extension)
{
	std::vector<std::string> _names = ContentPath::List(FolderOf(_extension), { _extension });
	for (std::string& _name : _names) _name = std::filesystem::path(_name).replace_extension().generic_string();
	return _names;
}

unsigned TextAssets::Version()
{
	return VersionCounter();
}

void TextAssets::ClearCache()
{
	++VersionCounter();
	Cache().clear();
	Warned().clear();
}

Event<const std::string&>& TextAssets::OnChanged()
{
	static Event<const std::string&> _event;
	return _event;
}
