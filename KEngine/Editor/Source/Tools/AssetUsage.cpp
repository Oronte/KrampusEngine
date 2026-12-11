#include "AssetUsage.h"
#include "Core/ContentPath.h"
#include "Managers/SaveManager.h"
#include "Scene/Scene.h"
#include <algorithm>
#include <fstream>
#include <set>
#include <sstream>

using namespace Krampus;

namespace
{
	// Text assets that may name other assets (the list of AssetReferences.cpp).
	constexpr const char* TEXT_ASSETS[] = { ".kinputaction", ".kinputcontext", ".kanim", ".kanimgraph", ".kparticles", ".kmaterial", ".kdata" };
	constexpr const char* SCRIPTS[] = { ".h", ".hpp", ".cpp" };

	std::string Lower(std::string _text)
	{
		std::transform(_text.begin(), _text.end(), _text.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		return _text;
	}

	bool OneOf(const std::string& _extension, const auto& _list)
	{
		return std::any_of(std::begin(_list), std::end(_list), [&](const char* _e) { return _extension == _e; });
	}

	std::string ReadText(const std::filesystem::path& _file)
	{
		std::ifstream _in(_file, std::ios::binary);
		std::ostringstream _read;
		_read << _in.rdbuf();
		return _read.str();
	}

	// The string values of a scene, one per line; names and classes are not references (an actor called like a texture).
	void Values(const SaveNode& _node, std::string& _out)
	{
		for (const auto& [_key, _value] : _node.GetFields())
		{
			if (_key == "name" || _key == "class") continue;
			if (auto* _text = std::get_if<String>(&_value))								_out += *_text + '\n';
			else if (auto* _texts = std::get_if<std::vector<String>>(&_value))			for (const String& _t : *_texts) _out += _t + '\n';
			else if (auto* _child = std::get_if<SaveNodePtr>(&_value))					{ if (*_child) Values(**_child, _out); }
			else if (auto* _children = std::get_if<std::vector<SaveNodePtr>>(&_value))	for (const SaveNodePtr& _c : *_children) if (_c) Values(*_c, _out);
		}
	}
}

AssetUsage::Graph AssetUsage::Link(const std::vector<std::pair<std::string, std::string>>& _assets, const std::vector<Source>& _sources)
{
	Graph _graph;
	for (const auto& [_name, _path] : _assets) _graph.assets.push_back(_path);
	std::sort(_graph.assets.begin(), _graph.assets.end());
	_graph.assets.erase(std::unique(_graph.assets.begin(), _graph.assets.end()), _graph.assets.end());

	for (const Source& _source : _sources)
	{
		std::set<std::string> _found;
		for (const auto& [_name, _path] : _assets)
			if (_path != _source.path && ContentPath::HasName(_source.text, _name)) _found.insert(_path);
		for (const std::string& _path : _found)
		{
			_graph.uses[_source.path].push_back(_path);
			_graph.usedBy[_path].push_back(_source.path);
		}
	}
	return _graph;
}

std::string AssetUsage::Literals(const std::string& _code)
{
	std::string _out;
	for (std::size_t _i = 0; _i < _code.size(); ++_i)
	{
		if (_code[_i] == '/' && _i + 1 < _code.size() && _code[_i + 1] == '/') { _i = _code.find('\n', _i); if (_i == std::string::npos) break; continue; }
		if (_code[_i] == '\'') { _i += _code.compare(_i, 3, "'\\''") == 0 ? 3 : 2; continue; }	// '"' is not a string
		if (_code[_i] != '"') continue;
		std::string _literal;
		for (++_i; _i < _code.size() && _code[_i] != '"' && _code[_i] != '\n'; ++_i)
		{
			if (_code[_i] == '\\' && _i + 1 < _code.size()) ++_i;
			_literal += _code[_i];
		}
		_out += _literal + '\n';
	}
	return _out;
}

AssetUsage::Graph AssetUsage::Scan(const std::filesystem::path& _content, const std::vector<std::filesystem::path>& _extraTexts)
{
	std::vector<std::pair<std::string, std::string>> _assets;
	std::vector<Source> _sources;
	std::error_code _error;
	for (auto _it = std::filesystem::recursive_directory_iterator(_content, _error); !_error && _it != std::filesystem::recursive_directory_iterator(); _it.increment(_error))
	{
		const std::filesystem::path& _file = _it->path();
		if (_it->is_directory(_error))
		{
			// The engine's and the plugins' files: the engine's code uses them, they are not the project's to clean up.
			const std::string _folder = _file.filename().string();
			if (_folder.starts_with("_internal") || _folder.starts_with("_plugin_")) _it.disable_recursion_pending();
			continue;
		}
		if (!_it->is_regular_file(_error)) continue;
		const std::string _path = _file.generic_string();
		const std::string _extension = Lower(_file.extension().string());
		if (ContentPath::KindOf(_file)) _assets.emplace_back(ContentPath::AssetNameOf(_file), _path);

		if (_extension == Scene::EXTENSION)
		{
			SaveNode _root;
			if (SaveManager::LoadFromFile(_file, _root) != SaveResult::Success) continue;
			Source& _source = _sources.emplace_back(Source{ _path, "" });
			Values(_root, _source.text);
		}
		else if (OneOf(_extension, TEXT_ASSETS))	_sources.push_back({ _path, ReadText(_file) });
		else if (OneOf(_extension, SCRIPTS))		_sources.push_back({ _path, Literals(ReadText(_file)) });
	}
	for (const std::filesystem::path& _file : _extraTexts)
		if (std::filesystem::is_regular_file(_file, _error)) _sources.push_back({ _file.generic_string(), ReadText(_file) });
	return Link(_assets, _sources);
}

std::vector<std::string> AssetUsage::Unused(const Graph& _graph)
{
	std::vector<std::string> _unused;
	for (const std::string& _asset : _graph.assets)
		if (!_graph.usedBy.contains(_asset)) _unused.push_back(_asset);
	return _unused;
}
