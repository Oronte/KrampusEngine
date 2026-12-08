#include "ViewportInternal.h"
#include "Actors/Actor.h"
#include "Components/SpriteComponent.h"
#include "Components/PhysicsComponent.h"
#include "Graphics/Shapes/ShapeAssets.h"
#include "Utilities/Math/Polygon2D.h"
#include <fstream>


using namespace Krampus;

// Same math as Polygon2D::Transform, into a reused buffer (called for every visible actor every frame).
bool Viewport::Outline(Actor* _actor, std::vector<FVector2>& _out)
{
	_out.clear();
	SpriteComponent* _sprite = _actor->GetComponent<SpriteComponent>();
	if (!_sprite) return false;
	const std::vector<FVector2>& _points = _sprite->GetShapeObject()->GetOutline().points;
	const FVector2 _position = _sprite->GetPosition();
	const FVector2 _scale = _sprite->GetScale();
	const float _radians = _sprite->GetRotation().ToRadians();
	const float _cos = std::cos(_radians), _sin = std::sin(_radians);
	for (const FVector2& _point : _points)
	{
		const float _x = _point.x * _scale.x, _y = _point.y * _scale.y;
		_out.emplace_back(_position.x + _x * _cos - _y * _sin, _position.y + _x * _sin + _y * _cos);
	}
	return !_out.empty();
}

void Viewport::Bounds(Actor* _actor, FVector2& _low, FVector2& _high, std::vector<FVector2>& _scratch)
{
	_low = _high = _actor->GetPosition();
	if (!Outline(_actor, _scratch)) return;
	_low = _high = _scratch.front();
	for (const FVector2& _point : _scratch)
	{
		_low = FVector2(std::min(_low.x, _point.x), std::min(_low.y, _point.y));
		_high = FVector2(std::max(_high.x, _point.x), std::max(_high.y, _point.y));
	}
}

bool Viewport::Hit(Actor* _actor, const FVector2& _point, std::vector<FVector2>& _scratch)
{
	if (PhysicsComponent* _physics = _actor->GetComponent<PhysicsComponent>(); _physics && _physics->ContainsPoint(_point)) return true;
	return Outline(_actor, _scratch) && Polygon2D(_scratch).Contains(_point);
}

bool Viewport::BoundsOf(const std::vector<Actor*>& _actors, FVector2& _low, FVector2& _high, std::vector<FVector2>& _scratch, const bool& _children)
{
	bool _any = false;
	const std::function<void(Actor*)> _add = [&](Actor* _actor)
	{
		if (!_actor || _actor->IsHiddenInEditor()) return;
		FVector2 _a, _b;
		Bounds(_actor, _a, _b, _scratch);
		_low = _any ? FVector2(std::min(_low.x, _a.x), std::min(_low.y, _a.y)) : _a;
		_high = _any ? FVector2(std::max(_high.x, _b.x), std::max(_high.y, _b.y)) : _b;
		_any = true;
		if (_children)
			for (Actor* _child : _actor->GetChildren()) _add(_child);
	};
	for (Actor* _actor : _actors) _add(_actor);
	return _any;
}

void Viewport::CloseOnEscape()
{
	if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
}

void Viewport::Label(ImDrawList* _draw, const ImVec2& _at, const char* _text, const ImU32& _color, const float& _alpha)
{
	const ImVec2 _size = ImGui::CalcTextSize(_text);
	const float _pad = 4.f;
	_draw->AddRectFilled(ImVec2(_at.x - _pad, _at.y - 2.f), ImVec2(_at.x + _size.x + _pad, _at.y + _size.y + 2.f), Fade(IM_COL32(18, 19, 22, 225), _alpha), 3.f);
	_draw->AddText(_at, Fade(_color, _alpha), _text);
}

// ---- Camera bookmarks: one line per bookmark, "scene | slot | x | y | zoom | name". The scenes are kept apart, so the file
// holds the bookmarks of every scene; only the lines of the open scene are replaced when it is saved.

namespace
{
	const std::filesystem::path BOOKMARKS_FILE = EDITOR_DATA_DIRECTORY / "CameraBookmarks.cfg";

	std::string SceneKey(const std::filesystem::path& _scene)
	{
		return _scene.empty() ? std::string("(unsaved)") : _scene.lexically_normal().generic_string();
	}

	std::vector<std::string> Split(const std::string& _line)
	{
		std::vector<std::string> _parts;
		std::stringstream _stream(_line);
		std::string _part;
		while (std::getline(_stream, _part, '|')) _parts.push_back(_part);
		return _parts;
	}
}

void Viewport::LoadBookmarks(State& _state, const std::filesystem::path& _scene)
{
	_state.bookmarks = { };
	_state.bookmarksScene = _scene;
	_state.bookmarksLoaded = true;
	std::ifstream _file(BOOKMARKS_FILE);
	const std::string _key = SceneKey(_scene);
	std::string _line;
	while (std::getline(_file, _line))
	{
		const std::vector<std::string> _parts = Split(_line);
		if (_parts.size() < 5 || _parts[0] != _key) continue;
		try
		{
			const int _slot = std::stoi(_parts[1]);
			if (_slot < 0 || _slot >= static_cast<int>(_state.bookmarks.size())) continue;
			Bookmark _bookmark;
			_bookmark.center = FVector2(std::stof(_parts[2]), std::stof(_parts[3]));
			_bookmark.zoom = std::max(0.001f, std::stof(_parts[4]));
			_bookmark.name = _parts.size() > 5 ? _parts[5] : "";
			_state.bookmarks[_slot] = _bookmark;
		}
		catch (const std::exception&)
		{
			LOG_WARNING("Viewport: a camera bookmark line could not be read in " + BOOKMARKS_FILE.generic_string());
		}
	}
}

void Viewport::SaveBookmarks(const State& _state)
{
	// Keep the lines of the other scenes.
	std::vector<std::string> _lines;
	const std::string _key = SceneKey(_state.bookmarksScene);
	{
		std::ifstream _file(BOOKMARKS_FILE);
		std::string _line;
		while (std::getline(_file, _line))
			if (!_line.empty() && Split(_line).front() != _key) _lines.push_back(_line);
	}
	for (size_t _i = 0; _i < _state.bookmarks.size(); ++_i)
		if (const std::optional<Bookmark>& _bookmark = _state.bookmarks[_i])
		{
			std::string _name = _bookmark->name;
			std::replace(_name.begin(), _name.end(), '|', '/');
			_lines.push_back(_key + "|" + std::to_string(_i) + "|" + std::to_string(_bookmark->center.x) + "|" + std::to_string(_bookmark->center.y) + "|"
				+ std::to_string(_bookmark->zoom) + "|" + _name);
		}

	std::error_code _error;
	std::filesystem::create_directories(BOOKMARKS_FILE.parent_path(), _error);
	std::ofstream _file(BOOKMARKS_FILE, std::ios::trunc);
	if (!_file)
	{
		LOG_WARNING("Viewport: cannot write " + BOOKMARKS_FILE.generic_string());
		return;
	}
	for (const std::string& _line : _lines) _file << _line << "\n";
}
