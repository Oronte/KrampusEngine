#include "EditorContext.h"
#include "EditorTools.h"
#include "EditorWidgets.h"
#include "EditorThumbnails.h"
#include "Core/AssetPack.h"
#include "Core/ContentPath.h"
#include "Plugins/PluginManager.h"
#include "Reflection/Reflection.h"
#include "Graphics/Resources/Animation.h"
#include "UI/Widgets/Widget.h"
#include "Actors/Actor.h"
#include "Components/InputComponent.h"
#include "Managers/InputManager.h"
#include "Graphics/Shapes/ShapeAssets.h"
#include "Graphics/Shaders/ShaderMaterial.h"
#include "EditorTheme.h"
#include "GameplayTagWidgets.h"
#include "Components/GameplayTagComponent.h"
#include <imgui.h>
#include "InspectorInternal.h"
#include <imgui_internal.h>
#include "CurveEditorInternal.h"
#include "ContentSearch.h"
#include "ContentInternal.h"
#include "EditorAssets.h"

using namespace Krampus;
using namespace Krampus::InspectorInternal;

namespace Krampus::InspectorInternal
{

	std::string Lower(std::string _text)
	{
		std::transform(_text.begin(), _text.end(), _text.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		return _text;
	}

	// Where the files of a kind live (relative to Content) and which extensions they can have.
	const char* FolderOf(const AssetKind& _kind)
	{
		switch (_kind)
		{
		case AssetKind::Font:	return "Fonts";
		case AssetKind::Sound:	return "Audio";
		default:				return "Textures";
		}
	}

	// Every file of a kind, as "Folder/Name.ext" relative to its Content folder. Rebuilt each time a picker opens.
	const std::vector<std::string>& AssetList(const AssetKind& _kind, const bool& _refresh)
	{
		static std::vector<std::string> _lists[3];
		std::vector<std::string>& _list = _lists[static_cast<int>(_kind)];
		if (!_refresh) return _list;

		// Anywhere in Content, then the engine's files ("_internal/<file>") and the plugins' ("_plugin_<Name>/<file>").
		_list = ContentPath::List(FolderOf(_kind), ContentPath::ExtensionsOf(FolderOf(_kind)));
		return _list;
	}

	void DrawFitImage(ImDrawList* _draw, const ImVec2& _min, const ImVec2& _max, const sf::Texture& _texture)
	{
		const sf::Vector2f _size(_texture.getSize());
		if (_size.x <= 0.f || _size.y <= 0.f) return;
		const float _scale = std::min((_max.x - _min.x) / _size.x, (_max.y - _min.y) / _size.y);
		const ImVec2 _half(_size.x * _scale * 0.5f, _size.y * _scale * 0.5f);
		const ImVec2 _center((_min.x + _max.x) * 0.5f, (_min.y + _max.y) * 0.5f);
		_draw->AddImage(TextureId(_texture), ImVec2(_center.x - _half.x, _center.y - _half.y), ImVec2(_center.x + _half.x, _center.y + _half.y));
	}

	// A button showing the current file (with its picture for a texture). A click opens a searchable list of the files of
	// Content/Textures, Content/Fonts or Content/Audio: pictures for textures, names for fonts and sounds.
	bool DrawAssetPicker(const char* _label, std::string& _path, const AssetKind& _kind, const char* _emptyChoice)
	{
		static char _filter[64] = "";
		bool _changed = false;
		const auto _fileOf = [&](const std::string& _name) { return ContentPath::Resolve(FolderOf(_kind), _name); };

		ImGui::PushID(_label);
		if (ImGui::FindRenderedTextEnd(_label) != _label)	// "##0" (an element of a list): no label
		{
			ImGui::TextUnformatted(_label, ImGui::FindRenderedTextEnd(_label));
			ImGui::SameLine();
		}

		// Picture of the current texture next to the button.
		const float _frame = ImGui::GetFrameHeight();
		if (_kind == AssetKind::Texture && !_path.empty())
		{
			if (sf::Texture* _texture = ThumbnailOf(_fileOf(_path)))
			{
				const ImVec2 _min = ImGui::GetCursorScreenPos();
				ImGui::Dummy(ImVec2(_frame, _frame));
				ImDrawList* _draw = ImGui::GetWindowDrawList();
				_draw->AddRectFilled(_min, ImVec2(_min.x + _frame, _min.y + _frame), ImGui::GetColorU32(ImGuiCol_FrameBg), 3.f);
				DrawFitImage(_draw, _min, ImVec2(_min.x + _frame, _min.y + _frame), *_texture);
				ImGui::SameLine();
			}
		}

		const char* _none = _emptyChoice ? _emptyChoice : (_kind == AssetKind::Sound ? "(silent)" : "(none)");
		if (ImGui::Button(_path.empty() ? _none : _path.c_str(), ImVec2(-FLT_MIN, 0.f)))
		{
			AssetList(_kind, true);
			_filter[0] = '\0';
			ImGui::OpenPopup("PickAsset");
		}

		if (ImGui::BeginPopup("PickAsset"))
		{
			ImGui::SetNextItemWidth(260.f);
			if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
			EditorUI::SearchField("##filter", "Search...", _filter, sizeof(_filter), "Shows only the files whose name has these letters, in order (hro: Hero), like the Content browser.");
			std::string _lowerFilter = Lower(_filter);
			std::erase(_lowerFilter, ' ');
			if (!_path.empty())
			{
				ImGui::SameLine();
				if (ImGui::SmallButton("Show")) { ShowInContentBrowser(_fileOf(_path)); ImGui::CloseCurrentPopup(); }
				EditorUI::Tooltip("Shows the current file in the Content browser.");
			}
			const AssetType* _type = AssetTypes::Find(_kind == AssetKind::Font ? "Font" : _kind == AssetKind::Sound ? "Audio" : "Texture");

			const bool _grid = _kind == AssetKind::Texture;
			const float _tile = 84.f;
			const float _labelHeight = ImGui::GetTextLineHeight() + 4.f;
			const ImVec2 _listSize = _grid ? ImVec2(4.f * (_tile + 8.f) + 20.f, 320.f) : ImVec2(300.f, 260.f);

			if (ImGui::BeginChild("##list", _listSize, ImGuiChildFlags_Borders))
			{
				if ((_kind == AssetKind::Sound || _emptyChoice) && ImGui::Selectable(_none, _path.empty()))
				{
					_path.clear();
					_changed = true;
					ImGui::CloseCurrentPopup();
				}

				const int _columns = _grid ? std::max(1, static_cast<int>(ImGui::GetContentRegionAvail().x / (_tile + 8.f))) : 1;
				int _index = 0;
				for (const std::string& _file : AssetList(_kind, false))
				{
					if (!_lowerFilter.empty() && !FuzzyMatch(Lower(_file), _lowerFilter)) continue;

					ImGui::PushID(_file.c_str());
					bool _picked = false;

					if (_grid)
					{
						if (_index % _columns != 0) ImGui::SameLine(0.f, 8.f);
						++_index;

						const ImVec2 _min = ImGui::GetCursorScreenPos();
						_picked = ImGui::InvisibleButton("##tile", ImVec2(_tile, _tile + _labelHeight));
						const bool _hovered = ImGui::IsItemHovered();
						const ImVec2 _max(_min.x + _tile, _min.y + _tile + _labelHeight);
						ImDrawList* _draw = ImGui::GetWindowDrawList();
						if (!ImGui::IsItemVisible())	// scrolled out: no drawing, no thumbnail to load (draw lists have a vertex limit)
						{
							ImGui::PopID();
							if (_picked) { _path = _file; _changed = true; ImGui::CloseCurrentPopup(); }
							continue;
						}

						if (_file == _path)		_draw->AddRectFilled(_min, _max, ImGui::GetColorU32(ImGuiCol_Header), 5.f);
						else if (_hovered)		_draw->AddRectFilled(_min, _max, ImGui::GetColorU32(ImGuiCol_HeaderHovered), 5.f);

						const ImVec2 _iconMin(_min.x + 4.f, _min.y + 4.f);
						const ImVec2 _iconMax(_min.x + _tile - 4.f, _min.y + _tile - 4.f);
						_draw->AddRectFilled(_iconMin, _iconMax, ImGui::GetColorU32(ImGuiCol_FrameBg), 4.f);
						if (sf::Texture* _texture = ThumbnailOf(_fileOf(_file), ThumbnailLoad::Budget))	// a big folder fills in over a few frames
							DrawFitImage(_draw, _iconMin, _iconMax, *_texture);

						const std::string _stem = std::filesystem::path(_file).stem().string();
						_draw->PushClipRect(ImVec2(_min.x + 2.f, _min.y + _tile), ImVec2(_max.x - 2.f, _max.y), true);
						_draw->AddText(ImVec2(_min.x + 4.f, _min.y + _tile + 1.f), ImGui::GetColorU32(ImGuiCol_Text), _stem.c_str());
						_draw->PopClipRect();

						// Bigger picture and the full name while the mouse is over a tile.
						if (_hovered)
						{
							ImGui::BeginTooltip();
							ImGui::TextUnformatted(_file.c_str());
							if (sf::Texture* _texture = ThumbnailOf(_fileOf(_file)))
							{
								const sf::Vector2f _size(_texture->getSize());
								const float _scale = std::min(1.f, 200.f / std::max(_size.x, _size.y));
								ImGui::Image(TextureId(*_texture), ImVec2(_size.x * _scale, _size.y * _scale));
								ImGui::TextDisabled("%d x %d", static_cast<int>(_size.x), static_cast<int>(_size.y));
							}
							ImGui::EndTooltip();
						}
					}
					else
					{
						// The waveform of a sound, "Aa" in a font: the picture the Content browser shows, at the height of a line.
						const float _icon = ImGui::GetTextLineHeight();
						const ImVec2 _start = ImGui::GetCursorScreenPos();
						_picked = ImGui::Selectable(("##" + _file).c_str(), _file == _path, ImGuiSelectableFlags_None, ImVec2(0.f, _icon));
						if (ImGui::IsItemVisible())
						{
							ImDrawList* _draw = ImGui::GetWindowDrawList();
							ContentInternal::DrawIcon(_draw, _start, ImVec2(_start.x + _icon * 1.6f, _start.y + _icon), _fileOf(_file), _type, false);
							_draw->AddText(ImVec2(_start.x + _icon * 1.6f + 6.f, _start.y), ImGui::GetColorU32(ImGuiCol_Text), _file.c_str());
						}
					}

					ImGui::PopID();

					if (_picked)
					{
						_path = _file;
						_changed = true;
						ImGui::CloseCurrentPopup();
					}
				}
			}
			ImGui::EndChild();
			ImGui::EndPopup();
		}
		ImGui::PopID();
		return _changed;
	}

	// The scenes of Content/Scenes, as "Name" (or "Folder/Name"), for a property that holds a scene.
	std::vector<std::string> SceneNames()
	{
		std::vector<std::string> _names = ContentPath::List("Scenes", { ".ka7" });
		std::erase_if(_names, [](const std::string& _name) { return _name.starts_with("_"); });	// the engine's and plugins' scenes
		for (std::string& _name : _names) _name = std::filesystem::path(_name).replace_extension().generic_string();
		return _names;
	}

	// The outline of a shape of Content/Shapes, fitted in a square of the window.
	void DrawShapePreview(ImDrawList* _draw, const ImVec2& _min, const float _size, const std::string& _shape)
	{
		_draw->AddRectFilled(_min, ImVec2(_min.x + _size, _min.y + _size), ImGui::GetColorU32(ImGuiCol_FrameBg), 3.f);
		const ImU32 _color = EditorTheme::GetU32(EditorTheme::Custom::ContentShape);	// the Shape color of the Content browser
		const Polygon2D& _polygon = ShapeAssets::Get(_shape);
		const FRect _bounds = _polygon.Bounds();
		const float _scale = (_size - 6.f) / std::max(1.f, std::max(_bounds.GetSize().x, _bounds.GetSize().y));
		const ImVec2 _center(_min.x + _size * 0.5f, _min.y + _size * 0.5f);
		const FVector2 _middle(_bounds.GetPosition().x + _bounds.GetSize().x * 0.5f, _bounds.GetPosition().y + _bounds.GetSize().y * 0.5f);
		std::vector<ImVec2> _points;
		for (const FVector2& _point : _polygon.points)
			_points.emplace_back(_center.x + (_point.x - _middle.x) * _scale, _center.y + (_point.y - _middle.y) * _scale);
		for (const std::array<int, 3>& _triangle : _polygon.Triangulate())
			_draw->AddTriangleFilled(_points[_triangle[0]], _points[_triangle[1]], _points[_triangle[2]], (_color & 0x00FFFFFF) | 0x70000000);
		_draw->AddPolyline(_points.data(), static_cast<int>(_points.size()), _color, ImDrawFlags_Closed, 1.f);
	}

	// A drop-down list of the shapes of Content/Shapes with their outline, and a button to edit the chosen one in the Shape Editor.
	bool DrawShapePicker(const char* _label, std::string& _shape)
	{
		bool _changed = false;
		const float _frame = ImGui::GetFrameHeight();
		ImGui::PushID(_label);

		const ImVec2 _previewAt = ImGui::GetCursorScreenPos();
		ImGui::Dummy(ImVec2(_frame, _frame));
		DrawShapePreview(ImGui::GetWindowDrawList(), _previewAt, _frame, _shape);
		ImGui::SameLine();

		ImGui::SetNextItemWidth(ImGui::CalcItemWidth() - _frame - ImGui::GetStyle().ItemSpacing.x - 46.f);
		if (ImGui::BeginCombo("##shape", _shape.empty() ? "(none)" : _shape.c_str(), ImGuiComboFlags_HeightLarge))
		{
			for (const std::string& _name : ShapeAssets::List())
			{
				const ImVec2 _at = ImGui::GetCursorScreenPos();
				if (ImGui::Selectable(("##" + _name).c_str(), _name == _shape, 0, ImVec2(0.f, 28.f)))
				{
					_shape = _name;
					_changed = true;
				}
				DrawShapePreview(ImGui::GetWindowDrawList(), _at, 28.f, _name);
				ImGui::SameLine(40.f);
				ImGui::TextUnformatted(_name.c_str());
			}
			if (ShapeAssets::List().empty()) ImGui::TextDisabled("No shape: Tools > Shape Editor");
			ImGui::EndCombo();
		}
		ImGui::SameLine();
		if (ImGui::Button("Edit", ImVec2(42.f, 0.f))) OpenShapeEditor(_shape);
		ImGui::SetItemTooltip("Opens this shape in the Shape Editor (Tools > Shape Editor)");
		DrawLabel(_label);

		if (!_shape.empty() && !ShapeAssets::Exists(_shape))
			EditorUI::Status(NotifyType::Warning, "No shape \"%s\" in Content/Shapes: a hexagon is used", _shape.c_str());
		ImGui::PopID();
		return _changed;
	}

	// A drop-down list of the curves of Content/Curves with their picture, and a button to edit the chosen one in the Curve Editor.
	bool DrawCurvePicker(const char* _label, std::string& _curve, const CurveType _type)
	{
		bool _changed = false;
		const float _frame = ImGui::GetFrameHeight();
		ImGui::PushID(_label);

		const ImVec2 _previewAt = ImGui::GetCursorScreenPos();
		ImGui::Dummy(ImVec2(_frame * 1.6f, _frame));
		CurveEditor::DrawPreview(ImGui::GetWindowDrawList(), _previewAt, ImVec2(_previewAt.x + _frame * 1.6f, _previewAt.y + _frame), _curve);
		ImGui::SameLine();

		ImGui::SetNextItemWidth(ImGui::CalcItemWidth() - _frame * 1.6f - ImGui::GetStyle().ItemSpacing.x - 46.f);
		if (ImGui::BeginCombo("##curve", _curve.empty() ? "(none)" : _curve.c_str(), ImGuiComboFlags_HeightLarge))
		{
			if (ImGui::Selectable("(none)", _curve.empty()) && !_curve.empty())
			{
				_curve.clear();
				_changed = true;
			}
			const std::vector<std::string> _names = CurveAssets::List();
			for (const std::string& _name : _names)
			{
				if (CurveAssets::Get(_name).type != _type) continue;	// only the curves of the type of the property
				const ImVec2 _at = ImGui::GetCursorScreenPos();
				if (ImGui::Selectable(("##" + _name).c_str(), _name == _curve, 0, ImVec2(0.f, 26.f)))
				{
					_curve = _name;
					_changed = true;
				}
				CurveEditor::DrawPreview(ImGui::GetWindowDrawList(), _at, ImVec2(_at.x + 46.f, _at.y + 26.f), _name);
				ImGui::SameLine(56.f);
				ImGui::TextUnformatted(_name.c_str());
			}
			if (std::none_of(_names.begin(), _names.end(), [_type](const std::string& _name) { return CurveAssets::Get(_name).type == _type; }))
				ImGui::TextDisabled("No %s curve: Tools > Curve Editor", CurveAsset::NameOf(_type));
			ImGui::EndCombo();
		}
		ImGui::SameLine();
		if (ImGui::Button("Edit", ImVec2(42.f, 0.f))) OpenCurveEditor(_curve);
		ImGui::SetItemTooltip("Opens this curve in the Curve Editor (Tools > Curve Editor), where curves are also made");
		DrawLabel(_label);

		if (!_curve.empty() && !CurveAssets::Exists(_curve))
			ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "No curve \"%s\" in Content/Curves: it gives 0", _curve.c_str());
		else if (!_curve.empty() && CurveAssets::Get(_curve).type != _type)
			ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "\"%s\" is a %s curve, this property wants a %s one", _curve.c_str(),
				CurveAsset::NameOf(CurveAssets::Get(_curve).type), CurveAsset::NameOf(_type));
		ImGui::PopID();
		return _changed;
	}

	// A drop-down list of the scenes. A name that matches no file is shown in red: the game would start on an empty level.
	bool DrawScenePicker(const char* _label, std::string& _scene)
	{
		bool _changed = false;
		const std::vector<std::string> _names = SceneNames();
		const bool _exists = std::find(_names.begin(), _names.end(), _scene) != _names.end();

		if (ImGui::BeginCombo(_label, _scene.empty() ? "(none)" : _scene.c_str()))
		{
			if (ImGui::Selectable("(none)", _scene.empty()))
			{
				_scene.clear();
				_changed = true;
			}
			for (const std::string& _name : _names)
			{
				if (ImGui::Selectable(_name.c_str(), _name == _scene))
				{
					_scene = _name;
					_changed = true;
				}
			}
			if (_names.empty()) ImGui::TextDisabled("No scene in Content/Scenes");
			ImGui::EndCombo();
		}
		if (!_exists && !_scene.empty())
			EditorUI::Status(NotifyType::Error, "No scene named \"%s\" in Content/Scenes", _scene.c_str());
		return _changed;
	}

	// One check box per name. Returns true when a bit changed.
	bool DrawFlags(const PropertyInfo& _property, int& _bits)
	{
		bool _changed = false;
		const int _total = static_cast<int>(_property.flagNames.size());
		int _count = 0;
		for (int _i = 0; _i < _total; ++_i)
			if (_bits & (1 << _i)) ++_count;

		if (ImGui::TreeNode(_property.name.c_str(), "%s  (%d / %d)", Reflection::DisplayNameOf(_property).c_str(), _count, _total))
		{
			if (ImGui::SmallButton("None")) { _bits = 0; _changed = true; }
			ImGui::SameLine();
			if (ImGui::SmallButton("All")) { _bits = -1; _changed = true; }

			if (ImGui::BeginTable("##flags", 2))
			{
				for (int _i = 0; _i < _total; ++_i)
				{
					ImGui::TableNextColumn();
					bool _on = (_bits & (1 << _i)) != 0;
					if (ImGui::Checkbox(_property.flagNames[_i].c_str(), &_on))
					{
						_bits = _on ? (_bits | (1 << _i)) : (_bits & ~(1 << _i));
						_changed = true;
					}
				}
				ImGui::EndTable();
			}
			ImGui::TreePop();
		}
		return _changed;
	}
}
