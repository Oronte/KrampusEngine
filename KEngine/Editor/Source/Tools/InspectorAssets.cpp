#include "EditorContext.h"
#include "EditorWidgets.h"
#include "EditorAssets.h"
#include "InspectorInternal.h"
#include "Core/ContentPath.h"
#include "Core/AssetPack.h"
#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <unordered_map>

using namespace Krampus;

// The asset properties of the Inspector and the Content browser: which file a value names, the right click menu, a missing file.
namespace Krampus::InspectorInternal
{
	namespace
	{
		std::string LowerExtensionOf(const std::string& _name)
		{
			std::string _extension = std::filesystem::path(_name).extension().string();
			std::transform(_extension.begin(), _extension.end(), _extension.begin(), [](const unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
			return _extension;
		}

		bool TakesFiles(const PropertyInfo& _property)
		{
			return _property.type == PropertyType::Texture || _property.type == PropertyType::Font || _property.type == PropertyType::Sound
				|| _property.type == PropertyType::Asset || _property.type == PropertyType::Shape || _property.type == PropertyType::Curve
				|| _property.type == PropertyType::CurveVector || _property.type == PropertyType::CurveColor || _property.type == PropertyType::Scene;
		}
	}

	std::filesystem::path FileOfAssetValue(const std::string& _value, const std::vector<std::string>& _extensions)
	{
		if (_value.empty()) return { };
		for (const std::string& _extension : _extensions)
		{
			const ContentPath::Kind* _kind = ContentPath::KindOf("x" + _extension);
			const bool _keeps = !_kind || _kind->keepsExtension;
			if (_keeps && LowerExtensionOf(_value) != _extension) continue;	// "Hero.png" is not a .jpg
			const std::filesystem::path _file = ContentPath::Resolve(_kind ? _kind->folder : "", _keeps ? _value : _value + _extension);
			if (AssetPack::Exists(_file)) return _file;	// knows the engine's and plugins' files ("_internal/...") and the pak
		}
		return { };
	}

	bool IsMissingAsset(const PropertyInfo& _property, const std::string& _value)
	{
		// Shapes, curves and scenes say it themselves (with what is used instead); a list of input contexts is several names.
		const bool _own = _property.type == PropertyType::Texture || _property.type == PropertyType::Font || _property.type == PropertyType::Sound
			|| _property.type == PropertyType::Asset;
		if (!_own || _value.empty()) return false;

		// Asked every frame for each shown file property: the disk is checked again at most once a second per value.
		struct Known { bool missing; double checked; };
		static std::unordered_map<std::string, Known> s_known;	// plain data: nothing to release at unload
		const double _now = ImGui::GetTime();
		const std::string _key = std::to_string(static_cast<int>(_property.type)) + "|" + _value;
		if (const auto _found = s_known.find(_key); _found != s_known.end() && _now - _found->second.checked < 1.0) return _found->second.missing;
		if (s_known.size() > 512) s_known.clear();
		const bool _missing = FileOfAssetValue(_value, DropExtensionsOf(_property)).empty();
		s_known[_key] = Known{ _missing, _now };
		return _missing;
	}

	bool DrawAssetMenuItems(const PropertyInfo& _property, std::string& _value)
	{
		const std::vector<std::string> _extensions = DropExtensionsOf(_property);
		if (_extensions.empty()) return false;
		const bool _list = _property.type == PropertyType::InputContexts;
		bool _changed = false;
		ImGui::Separator();

		const std::filesystem::path _selected = SelectedContentFile();
		std::string _selectedExtension = _selected.extension().string();
		std::transform(_selectedExtension.begin(), _selectedExtension.end(), _selectedExtension.begin(), [](const unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		const bool _usable = !_selected.empty() && std::find(_extensions.begin(), _extensions.end(), _selectedExtension) != _extensions.end();
		const std::string _selectedName = _usable ? ContentPath::AssetNameOf(_selected) : std::string();
		if (ImGui::MenuItem(_list ? "Add selected in Content browser" : "Use selected in Content browser", _usable ? _selectedName.c_str() : nullptr, false, _usable && !_property.readOnly))
		{
			_value = _list && !_value.empty() ? _value + ", " + _selectedName : _selectedName;
			_changed = true;
		}
		EditorUI::Tooltip(_usable ? "Puts the file selected in the Content browser here."
			: "Select a file of this kind in the Content browser first (or drag it onto the property).");

		if (!_list && TakesFiles(_property))
		{
			const std::filesystem::path _file = FileOfAssetValue(_value, _extensions);
			const bool _canShow = !_file.empty() && !IsInternalPath(_file);
			if (ImGui::MenuItem("Show in Content browser", nullptr, false, _canShow)) ShowInContentBrowser(_file);
			EditorUI::Tooltip(_file.empty() ? "No file: the value is empty or its file is missing."
				: !_canShow ? "A file of the engine or of a plugin: the Content browser does not show those." : "Opens its folder in the Content browser and selects it.");
		}

		if (ImGui::MenuItem("Clear", nullptr, false, !_value.empty() && !_property.readOnly))
		{
			_value.clear();
			_changed = true;
		}
		EditorUI::Tooltip("Empties the property (no file).");
		return _changed;
	}
}
