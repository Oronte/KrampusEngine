#include "ContentPath.h"
#include "Core/AssetPack.h"
#include "Plugins/PluginManager.h"
#include <algorithm>

using namespace Krampus;

namespace
{
	std::string Lower(std::string _text)
	{
		std::transform(_text.begin(), _text.end(), _text.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		return _text;
	}

	constexpr ContentPath::Kind KINDS[] =
	{
		{ ".png", "Textures", true, "Texture" }, { ".jpg", "Textures", true, "Texture" }, { ".jpeg", "Textures", true, "Texture" },
		{ ".bmp", "Textures", true, "Texture" }, { ".tga", "Textures", true, "Texture" }, { ".gif", "Textures", true, "Texture" },
		{ ".psd", "Textures", true, "Texture" }, { ".hdr", "Textures", true, "Texture" },
		{ ".wav", "Audio", true, "Audio" }, { ".mp3", "Audio", true, "Audio" }, { ".ogg", "Audio", true, "Audio" }, { ".flac", "Audio", true, "Audio" },
		{ ".ttf", "Fonts", true, "Font" }, { ".otf", "Fonts", true, "Font" },
		{ ".kshape", "Shapes", false, "Shape" }, { ".kcurve", "Curves", false, "Curve" },
		{ ".kinputaction", "Input", false, "Input Action" }, { ".kinputcontext", "Input", false, "Input Context" },
		{ ".frag", "Shaders", false, "Shader" }, { ".vert", "Shaders", false, "Shader" },
		{ ".ka7", "Scenes", false, "Scene" },
		{ ".kanim", "Animations", false, "Animation" }, { ".kanimgraph", "Animations", false, "Animation Graph" },
		{ ".kparticles", "Particles", false, "Particle System" }, { ".kmaterial", "Materials", false, "Material" },
		{ ".kdata", "Data", false, "Data Asset" },
		{ ".kskel", "Skeletons", false, "Skeleton" }, { ".kskanim", "Skeletons", false, "Skeletal Animation" }, { ".krig", "Skeletons", false, "Control Rig" },
	};

	bool IsEngineOrPlugin(const std::string& _file)
	{
		return _file.starts_with("_internal/") || _file.starts_with(AssetPack::PLUGIN_PREFIX);
	}

	// True when _file is inside _folder: its relative path does not climb out.
	bool Inside(const std::filesystem::path& _file, const std::filesystem::path& _folder, std::filesystem::path& _relative)
	{
		std::error_code _error;
		_relative = std::filesystem::relative(_file, _folder, _error);
		return !_error && !_relative.empty() && _relative.begin()->string() != "..";
	}
}

std::filesystem::path ContentPath::Root()
{
	std::string _root = CONTENT_PATH;
	if (!_root.empty() && (_root.back() == '/' || _root.back() == '\\')) _root.pop_back();
	return _root;
}

std::filesystem::path ContentPath::Resolve(const std::string& _folder, const std::string& _file)
{
	const std::filesystem::path _old = Root() / _folder / _file;
	if (IsEngineOrPlugin(_file) || AssetPack::Exists(_old)) return _old;
	const std::filesystem::path _anywhere = Root() / _file;
	if (AssetPack::Exists(_anywhere)) return _anywhere;
	// A new file: in the folder of its kind while the project still has it (both give the same name back through NameOf).
	std::error_code _error;
	return std::filesystem::is_directory(Root() / _folder, _error) ? _old : _anywhere;
}

std::string ContentPath::NameOf(const std::filesystem::path& _file, const std::string& _folder)
{
	std::filesystem::path _relative;
	if (Inside(_file, Root() / _folder, _relative)) return _relative.generic_string();
	if (Inside(_file, Root(), _relative)) return _relative.generic_string();
	return _file.filename().string();
}

std::vector<std::string> ContentPath::List(const std::string& _folder, const std::vector<std::string>& _extensions)
{
	std::vector<std::string> _names;
	const auto _wanted = [&](const std::filesystem::path& _path)
	{
		const std::string _extension = Lower(_path.extension().string());
		return std::any_of(_extensions.begin(), _extensions.end(), [&](const std::string& _e) { return _extension == _e; });
	};

	std::error_code _error;
	for (const auto& _entry : std::filesystem::recursive_directory_iterator(Root(), _error))
		if (_entry.is_regular_file() && _wanted(_entry.path()))
			_names.push_back(NameOf(_entry.path(), _folder));

	for (const auto& [_root, _prefix] : PluginManager::ExtraContentRoots(_folder))
	{
		if (!std::filesystem::is_directory(_root, _error)) continue;
		for (const auto& _entry : std::filesystem::recursive_directory_iterator(_root, _error))
			if (_entry.is_regular_file() && _wanted(_entry.path()))
				_names.push_back(_prefix + std::filesystem::relative(_entry.path(), _root, _error).generic_string());
	}

	std::sort(_names.begin(), _names.end());
	_names.erase(std::unique(_names.begin(), _names.end()), _names.end());
	return _names;
}

namespace
{
	bool PartOfName(const char _c) { return std::isalnum(static_cast<unsigned char>(_c)) || _c == '_' || _c == '/' || _c == '.' || _c == '-'; }
}

bool ContentPath::HasName(const std::string_view _text, const std::string_view _name)
{
	if (_name.empty()) return false;
	for (std::size_t _at = _text.find(_name); _at != std::string_view::npos; _at = _text.find(_name, _at + 1))
	{
		const std::size_t _end = _at + _name.size();
		if ((_at == 0 || !PartOfName(_text[_at - 1])) && (_end >= _text.size() || !PartOfName(_text[_end]))) return true;
	}
	return false;
}

bool ContentPath::ReplaceNames(std::string& _text, const std::vector<std::pair<std::string, std::string>>& _renames)
{
	const auto _partOfName = PartOfName;
	bool _changed = false;
	for (const auto& [_old, _new] : _renames)
	{
		if (_old.empty()) continue;
		for (std::size_t _at = _text.find(_old); _at != std::string::npos; _at = _text.find(_old, _at))
		{
			const std::size_t _end = _at + _old.size();
			const bool _whole = (_at == 0 || !_partOfName(_text[_at - 1])) && (_end >= _text.size() || !_partOfName(_text[_end]));
			if (!_whole) { _at = _end; continue; }
			_text.replace(_at, _old.size(), _new);
			_at += _new.size();
			_changed = true;
		}
	}
	return _changed;
}

const ContentPath::Kind* ContentPath::KindOf(const std::filesystem::path& _file)
{
	const std::string _extension = Lower(_file.extension().string());
	for (const Kind& _kind : KINDS) if (_extension == _kind.extension) return &_kind;
	return nullptr;
}

std::vector<std::string> ContentPath::ExtensionsOf(const std::string& _folder)
{
	std::vector<std::string> _extensions;
	for (const Kind& _kind : KINDS) if (_folder == _kind.folder) _extensions.emplace_back(_kind.extension);
	return _extensions;
}

std::string ContentPath::AssetNameOf(const std::filesystem::path& _file)
{
	const Kind* _kind = KindOf(_file);
	if (!_kind) return NameOf(_file, "");
	const std::string _name = NameOf(_file, _kind->folder);
	return _kind->keepsExtension ? _name : std::filesystem::path(_name).replace_extension().generic_string();
}
