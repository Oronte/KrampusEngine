#include "AssetReferences.h"
#include "Core/ContentPath.h"
#include "Scene/Scene.h"
#include "Managers/SaveManager.h"
#include "Managers/LevelManager.h"
#include "Graphics/Shapes/ShapeAssets.h"
#include "Curves/CurveAssets.h"
#include "Input/InputAssets.h"
#include <fstream>
#include <sstream>

using namespace Krampus;

namespace
{
	// Text assets that may name other assets: they are searched too.
	constexpr const char* TEXT_ASSETS[] = { ".kinputaction", ".kinputcontext", ".kanim", ".kanimgraph", ".kparticles", ".kmaterial", ".kdata" };

	std::string Lower(std::string _text)
	{
		std::transform(_text.begin(), _text.end(), _text.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		return _text;
	}

	// A content path given by the editor ("Content/X") as the engine names it (ContentPath::Root, absolute outside Ship).
	std::filesystem::path FromContent(const std::filesystem::path& _path)
	{
		std::error_code _error;
		const std::filesystem::path _relative = std::filesystem::relative(_path, CONTENT_DIRECTORY, _error);
		return _error || _relative.empty() || _relative.begin()->string() == ".." ? _path : ContentPath::Root() / _relative;
	}

	bool ReplaceInNode(SaveNode& _node, const AssetReferences::Renames& _renames)
	{
		bool _changed = false;
		for (auto& [_key, _value] : _node.GetFields())
		{
			if (_key == "name" || _key == "class") continue;	// an actor called like a texture keeps its name
			if (auto* _text = std::get_if<String>(&_value))							_changed |= AssetReferences::ReplaceValue(*_text, _renames);
			else if (auto* _texts = std::get_if<std::vector<String>>(&_value))		for (String& _t : *_texts) _changed |= AssetReferences::ReplaceValue(_t, _renames);
			else if (auto* _child = std::get_if<SaveNodePtr>(&_value))				{ if (*_child) _changed |= ReplaceInNode(**_child, _renames); }
			else if (auto* _children = std::get_if<std::vector<SaveNodePtr>>(&_value))	for (SaveNodePtr& _c : *_children) if (_c) _changed |= ReplaceInNode(*_c, _renames);
		}
		return _changed;
	}

	bool ReplaceInScene(const std::filesystem::path& _file, const AssetReferences::Renames& _renames)
	{
		SaveNode _root;
		if (SaveManager::LoadFromFile(_file, _root) != SaveResult::Success) return false;
		if (!ReplaceInNode(_root, _renames)) return false;
		if (SaveManager::SaveToFile(_file, _root) != SaveResult::Success)
		{
			LOG_ERROR("Asset references: cannot write " + _file.generic_string());
			return false;
		}
		return true;
	}

	bool ReplaceInTextFile(const std::filesystem::path& _file, const AssetReferences::Renames& _renames)
	{
		std::string _text;
		{
			std::ifstream _in(_file, std::ios::binary);
			if (!_in) return false;
			std::ostringstream _read;
			_read << _in.rdbuf();
			_text = _read.str();
		}
		if (!ContentPath::ReplaceNames(_text, _renames)) return false;
		std::ofstream _out(_file, std::ios::binary | std::ios::trunc);
		_out << _text;
		return static_cast<bool>(_out);
	}

	// The scene being edited: saved aside, its names replaced, loaded again (like an undo step), so its unsaved changes stay.
	bool ReplaceInOpenScene(EditorContext& _context, const AssetReferences::Renames& _renames)
	{
		Level* _level = _context.GetLevel();
		if (!_level || _context.playing) return false;
		const std::filesystem::path _file = EDITOR_SAVED_DIRECTORY / "_asset_rename.ka7";
		std::error_code _error;
		std::filesystem::create_directories(_file.parent_path(), _error);
		if (!Scene::Save(*_level, _file, true) || !ReplaceInScene(_file, _renames)) return false;

		LevelManager* _levels = _context.engine->GetLevelManager();
		_levels->SetNextChangeSilent();
		_levels->SetLevel<SceneLevel>()->SetScenePath(_file);
		_context.Select(nullptr);	// the whole selection: the level is replaced
		_context.selectedWidget = nullptr;
		return true;
	}

}

AssetReferences::Renames AssetReferences::NamesOf(const std::filesystem::path& _from, const std::filesystem::path& _to)
{
	Renames _renames;
	const auto _add = [&](const std::filesystem::path& _old, const std::filesystem::path& _new)
	{
		if (!ContentPath::KindOf(_old)) return;
		const std::string _oldName = ContentPath::AssetNameOf(FromContent(_old));
		const std::string _newName = ContentPath::AssetNameOf(FromContent(_new));
		if (_oldName != _newName) _renames.push_back({ _oldName, _newName });
	};

	std::error_code _error;
	if (std::filesystem::is_directory(_from, _error))
	{
		for (const auto& _entry : std::filesystem::recursive_directory_iterator(_from, _error))
			if (_entry.is_regular_file()) _add(_entry.path(), _to / std::filesystem::relative(_entry.path(), _from, _error));
	}
	else
	{
		_add(_from, _to);
	}
	return _renames;
}

bool AssetReferences::ReplaceValue(std::string& _value, const Renames& _renames)
{
	for (const auto& [_old, _new] : _renames)
		if (_value == _old) { _value = _new; return true; }
	return false;
}

int AssetReferences::Update(EditorContext& _context, const Renames& _renames)
{
	if (_renames.empty()) return 0;

	int _files = 0;
	std::error_code _error;
	for (const auto& _entry : std::filesystem::recursive_directory_iterator(CONTENT_DIRECTORY, _error))
	{
		if (!_entry.is_regular_file()) continue;
		const std::string _extension = Lower(_entry.path().extension().string());
		bool _changed = false;
		if (_extension == Scene::EXTENSION) _changed = ReplaceInScene(_entry.path(), _renames);
		else if (std::any_of(std::begin(TEXT_ASSETS), std::end(TEXT_ASSETS), [&](const char* _e) { return _extension == _e; }))
			_changed = ReplaceInTextFile(_entry.path(), _renames);
		if (_changed)
		{
			++_files;
			LOG(VerbosityType::Log, "Asset references: updated " + _entry.path().generic_string());
		}
	}

	if (ReplaceInOpenScene(_context, _renames)) LOG(VerbosityType::Log, "Asset references: the open scene follows");

	// What was read under an old name is read again under the new one.
	ShapeAssets::ClearCache();
	CurveAssets::ClearCache();
	InputAssets::ClearCache();
	return _files;
}
