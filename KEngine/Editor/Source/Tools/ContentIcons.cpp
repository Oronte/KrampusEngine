#include "EditorContext.h"
#include "EditorWidgets.h"
#include "EditorThumbnails.h"
#include "Shortcuts.h"
#include "Scene/Scene.h"
#include "Graphics/Shapes/ShapeAssets.h"
#include "Curves/CurveAssets.h"
#include "Input/InputAssets.h"
#include "Core/ContentPath.h"
#include "CurveEditorInternal.h"
#include "ScriptCreator.h"
#include "FileDrop.h"
#include <imgui.h>

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#include "ContentInternal.h"
#include "ContentBrowser.h"

using namespace Krampus;
using namespace Krampus::ContentInternal;

namespace Krampus::ContentInternal
{
	bool IsIdentifier(const std::string& _name)
	{
		if (_name.empty() || std::isdigit(static_cast<unsigned char>(_name[0]))) return false;
		return std::all_of(_name.begin(), _name.end(), [](char _c) { return std::isalnum(static_cast<unsigned char>(_c)) || _c == '_'; });
	}


	void OpenWithSystem(const std::filesystem::path& _path)
	{
		ShellExecuteW(nullptr, L"open", std::filesystem::absolute(_path).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
	}

	void ShowInExplorer(const std::filesystem::path& _path)
	{
		const std::wstring _arguments = L"/select,\"" + std::filesystem::absolute(_path).wstring() + L"\"";
		ShellExecuteW(nullptr, L"open", L"explorer.exe", _arguments.c_str(), nullptr, SW_SHOWNORMAL);
	}


	std::string LowerExtension(const std::filesystem::path& _path)
	{
		std::string _extension = _path.extension().string();
		std::transform(_extension.begin(), _extension.end(), _extension.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		return _extension;
	}

	// The name an editor and the properties use: the path from Content without extension ("Enemies/Bat" for
	// Content/Enemies/Bat.kshape), or from the folder of the kind in the old layout ("Bat" for Content/Shapes/Bat.kshape).
	std::string AssetNameOf(const std::filesystem::path& _file, const char* _folder)
	{
		return std::filesystem::path(ContentPath::NameOf(_file, _folder)).replace_extension().generic_string();
	}

	std::string ShaderNameOf(const std::filesystem::path& _file)	{ return AssetNameOf(_file, "Shaders"); }
	std::string ShapeNameOf(const std::filesystem::path& _file)		{ return AssetNameOf(_file, "Shapes"); }
	std::string CurveNameOf(const std::filesystem::path& _file)		{ return AssetNameOf(_file, "Curves"); }
	std::string InputNameOf(const std::filesystem::path& _file)		{ return AssetNameOf(_file, "Input"); }

	// ---- Icons, drawn with the draw list so that no image file is needed.

	void DrawCenteredText(ImDrawList* _draw, const ImVec2& _min, const ImVec2& _max, const char* _text, const float& _fontSize, const ImU32& _color)
	{
		ImFont* _font = ImGui::GetFont();
		const ImVec2 _size = _font->CalcTextSizeA(_fontSize, FLT_MAX, 0.f, _text);
		_draw->AddText(_font, _fontSize, ImVec2((_min.x + _max.x - _size.x) * 0.5f, (_min.y + _max.y - _size.y) * 0.5f), _color, _text);
	}

	void DrawBadge(ImDrawList* _draw, const ImVec2& _min, const ImVec2& _max, const ImU32& _top, const ImU32& _bottom, const char* _text)
	{
		_draw->AddRectFilledMultiColor(_min, _max, _top, _top, _bottom, _bottom);
		_draw->AddRect(_min, _max, IM_COL32(255, 255, 255, 50), 6.f);
		DrawCenteredText(_draw, _min, _max, _text, (_max.y - _min.y) * 0.32f, IM_COL32(255, 255, 255, 235));
	}

	void DrawFolderIcon(ImDrawList* _draw, const ImVec2& _min, const ImVec2& _max, const bool& _open)
	{
		const float _w = _max.x - _min.x;
		const float _h = _max.y - _min.y;
		const ImVec2 _a(_min.x + _w * 0.06f, _min.y + _h * 0.20f);
		const ImVec2 _b(_max.x - _w * 0.06f, _max.y - _h * 0.14f);
		const ImU32 _back = IM_COL32(214, 150, 40, 255);
		const ImU32 _front = _open ? IM_COL32(255, 214, 110, 255) : IM_COL32(246, 190, 70, 255);

		_draw->AddRectFilled(_a, ImVec2(_a.x + _w * 0.40f, _a.y + _h * 0.16f), _back, 4.f);					// tab
		_draw->AddRectFilled(ImVec2(_a.x, _a.y + _h * 0.07f), _b, _back, 5.f);								// back
		_draw->AddRectFilled(ImVec2(_a.x, _a.y + _h * 0.20f), _b, _front, 5.f);								// front
		_draw->AddRect(ImVec2(_a.x, _a.y + _h * 0.20f), _b, IM_COL32(120, 80, 10, 120), 5.f);
	}

	void DrawAudioIcon(ImDrawList* _draw, const ImVec2& _min, const ImVec2& _max)
	{
		DrawBadge(_draw, _min, _max, IM_COL32(150, 90, 220, 255), IM_COL32(90, 50, 150, 255), "");
		const float _w = _max.x - _min.x;
		const float _h = _max.y - _min.y;
		const ImU32 _white = IM_COL32(255, 255, 255, 235);
		const ImVec2 _head(_min.x + _w * 0.40f, _min.y + _h * 0.68f);
		_draw->AddCircleFilled(_head, _w * 0.11f, _white);
		_draw->AddLine(ImVec2(_head.x + _w * 0.10f, _head.y), ImVec2(_head.x + _w * 0.10f, _min.y + _h * 0.24f), _white, 3.f);
		_draw->AddLine(ImVec2(_head.x + _w * 0.10f, _min.y + _h * 0.24f), ImVec2(_head.x + _w * 0.28f, _min.y + _h * 0.36f), _white, 3.f);
	}

	void DrawFileIcon(ImDrawList* _draw, const ImVec2& _min, const ImVec2& _max, const std::string& _extension)
	{
		const float _w = _max.x - _min.x;
		const float _h = _max.y - _min.y;
		const ImVec2 _a(_min.x + _w * 0.16f, _min.y + _h * 0.04f);
		const ImVec2 _b(_max.x - _w * 0.16f, _max.y - _h * 0.04f);
		const float _fold = _w * 0.22f;

		_draw->AddRectFilled(_a, _b, IM_COL32(205, 208, 215, 255), 4.f);
		_draw->AddTriangleFilled(ImVec2(_b.x - _fold, _a.y), ImVec2(_b.x, _a.y + _fold), ImVec2(_b.x - _fold, _a.y + _fold), IM_COL32(150, 154, 165, 255));
		DrawCenteredText(_draw, ImVec2(_a.x, _min.y + _h * 0.40f), ImVec2(_b.x, _b.y), _extension.empty() ? "?" : _extension.c_str() + 1, _w * 0.17f, IM_COL32(60, 62, 70, 255));
	}

	void DrawTextureIcon(ImDrawList* _draw, const ImVec2& _min, const ImVec2& _max, const std::filesystem::path& _path)
	{
		_draw->AddRectFilled(_min, _max, IM_COL32(38, 38, 44, 255), 5.f);

		if (sf::Texture* _texture = ThumbnailOf(_path, ThumbnailLoad::Budget))
		{
			// Fit inside the square, keep the proportions.
			const sf::Vector2f _size(_texture->getSize());
			if (_size.x > 0.f && _size.y > 0.f)
			{
				const float _scale = std::min((_max.x - _min.x) / _size.x, (_max.y - _min.y) / _size.y);
				const ImVec2 _half(_size.x * _scale * 0.5f, _size.y * _scale * 0.5f);
				const ImVec2 _center((_min.x + _max.x) * 0.5f, (_min.y + _max.y) * 0.5f);
				_draw->AddImage(TextureId(*_texture), ImVec2(_center.x - _half.x, _center.y - _half.y), ImVec2(_center.x + _half.x, _center.y + _half.y));
			}
		}
		else
		{
			DrawCenteredText(_draw, _min, _max, "IMG", (_max.y - _min.y) * 0.28f, IM_COL32(160, 160, 170, 255));
		}
		_draw->AddRect(_min, _max, IM_COL32(255, 255, 255, 40), 5.f);
	}

	void DrawIcon(ImDrawList* _draw, const ImVec2& _min, const ImVec2& _max, const std::filesystem::path& _path, const AssetType* _type, const bool& _hovered)
	{
		const std::string _id = _type ? _type->id : std::string();
		if (DrawThumbnail(_draw, _min, _max, _path, _type, _hovered)) return;	// animation, shape, font, sound: read from the file
		if (_id == "Folder")		DrawFolderIcon(_draw, _min, _max, _hovered);
		else if (_id == "Texture")	DrawTextureIcon(_draw, _min, _max, _path);
		else if (_id == "Audio")	DrawAudioIcon(_draw, _min, _max);	// a sound too long to read
		else if (_id == "Curve")	CurveEditor::DrawPreview(_draw, _min, _max, CurveNameOf(_path));
		else if (_type)
		{
			// The color of the type (Settings > Colors), its badge; a script shows which half it is.
			const ImU32 _color = EditorTheme::GetU32(_type->color);
			const std::string _badge = _id == "Script" && LowerExtension(_path) != ".cpp" ? std::string(".h") : _type->badge;
			DrawBadge(_draw, _min, _max, _color, EditorTheme::Darken(_color), _badge.c_str());
		}
		else						DrawFileIcon(_draw, _min, _max, LowerExtension(_path));
	}

	std::string FileSizeText(const std::uintmax_t _size)
	{
		const double _bytes = static_cast<double>(_size);
		char _buffer[32];
		if (_bytes < 1024.0)		std::snprintf(_buffer, sizeof(_buffer), "%.0f B", _bytes);
		else if (_bytes < 1048576.0)	std::snprintf(_buffer, sizeof(_buffer), "%.1f KB", _bytes / 1024.0);
		else						std::snprintf(_buffer, sizeof(_buffer), "%.1f MB", _bytes / 1048576.0);
		return _buffer;
	}

}
