#include "EditorContext.h"
#include "EditorTools.h"
#include "EditorWidgets.h"
#include "EditorAssets.h"
#include "Core/ContentPath.h"
#include <fstream>
#include <imgui.h>
#include "ContentInternal.h"

using namespace Krampus;
using namespace Krampus::ContentInternal;

// Content browser > right click > Create: a new file of any kind (AssetTypes), in the folder shown (or the folder clicked), opened in its editor.

namespace Krampus::ContentInternal
{
	const std::vector<NewAsset>& NewAssetKinds()
	{
		// Rebuilt at each call (a few entries): a plugin may have added a type since. Valid until the next call.
		static std::vector<NewAsset> _kinds;
		_kinds.clear();
		for (const AssetType& _type : AssetTypes::All())
			for (const AssetCreator& _creator : _type.creators)
				_kinds.push_back({ _creator.label, _type.extensions.front(), _creator.defaultName, _creator.tooltip, _type.category, _creator.write });
		return _kinds;
	}

	std::string FreeName(const std::filesystem::path& _folder, const NewAsset& _kind)
	{
		for (int _n = 1; ; ++_n)
		{
			const std::string _name = _n == 1 ? std::string(_kind.defaultName) : _kind.defaultName + std::to_string(_n);
			if (!std::filesystem::exists(_folder / (_name + _kind.extension))) return _name;
		}
	}

	std::string CreateAsset(const NewAsset& _kind, const std::filesystem::path& _folder, const std::string& _fileName, std::filesystem::path& _result)
	{
		if (!ValidFileName(_fileName)) return "This name cannot be used";
		_result = _folder / (_fileName + _kind.extension);
		if (std::filesystem::exists(_result)) return "\"" + _result.filename().string() + "\" already exists here";

		// An empty file first: the registries find a file where it is (ContentPath), so the content goes exactly here.
		std::error_code _error;
		std::filesystem::create_directories(_folder, _error);
		std::ofstream(_result, std::ios::binary).close();
		const std::string _name = ContentPath::AssetNameOf(_result);
		if (!_kind.create(_result, _name))
		{
			std::filesystem::remove(_result, _error);
			return "Cannot write " + _result.generic_string();
		}
		LOG_MSG("Content: created " + _result.generic_string());
		return "";
	}
}
