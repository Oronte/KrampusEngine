#include "SpriteTools.h"
#include "Core/ContentPath.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "Reflection/Reflection.h"
#include "Actors/Actor.h"
#include "Components/PhysicsComponent.h"
#include "Graphics/Shapes/ShapeAssets.h"
#include "Graphics/Resources/Animation.h"
#include "EditorScene.h"
#include "Core/AssetPack.h"
#include <map>
#include <unordered_map>

using namespace Krampus;

namespace
{
	struct Mask
	{
		int							threshold	= -1;
		std::unique_ptr<sf::Texture>	texture;
	};

	struct SpriteToolsState
	{
		std::map<std::string, std::unique_ptr<sf::Image>>	images;		// nullptr: could not be read (not tried again)
		std::map<std::string, Mask>							masks;
	} state;

	bool Opaque(const sf::Image& _image, const int& _x, const int& _y, const int& _threshold)
	{
		return _image.getPixel(sf::Vector2u(static_cast<unsigned>(_x), static_cast<unsigned>(_y))).a > _threshold;
	}

	// The part of _area inside the picture.
	IRect Clip(const sf::Image& _image, const IRect& _area)
	{
		const int _width = static_cast<int>(_image.getSize().x), _height = static_cast<int>(_image.getSize().y);
		const int _x0 = std::clamp(_area.GetPosition().x, 0, _width), _y0 = std::clamp(_area.GetPosition().y, 0, _height);
		const int _x1 = std::clamp(_area.GetPosition().x + _area.GetSize().x, 0, _width), _y1 = std::clamp(_area.GetPosition().y + _area.GetSize().y, 0, _height);
		return IRect(IVector2(_x0, _y0), IVector2(std::max(0, _x1 - _x0), std::max(0, _y1 - _y0)));
	}

	float DistanceToSegment(const FVector2& _p, const FVector2& _a, const FVector2& _b)
	{
		const float _dx = _b.x - _a.x, _dy = _b.y - _a.y;
		const float _length = _dx * _dx + _dy * _dy;
		const float _t = _length > 0.f ? std::clamp(((_p.x - _a.x) * _dx + (_p.y - _a.y) * _dy) / _length, 0.f, 1.f) : 0.f;
		const float _x = _a.x + _dx * _t - _p.x, _y = _a.y + _dy * _t - _p.y;
		return std::sqrt(_x * _x + _y * _y);
	}

	// Douglas-Peucker on the open line _points[_first.._last]: keeps the points that are more than _tolerance away.
	void Simplify(const std::vector<FVector2>& _points, const size_t _first, const size_t _last, const float& _tolerance, std::vector<bool>& _keep)
	{
		if (_last <= _first + 1) return;
		float _farthest = 0.f;
		size_t _index = _first;
		for (size_t _i = _first + 1; _i < _last; ++_i)
		{
			const float _distance = DistanceToSegment(_points[_i], _points[_first], _points[_last]);
			if (_distance > _farthest) { _farthest = _distance; _index = _i; }
		}
		if (_farthest <= _tolerance) return;
		_keep[_index] = true;
		Simplify(_points, _first, _index, _tolerance, _keep);
		Simplify(_points, _index, _last, _tolerance, _keep);
	}
}

const sf::Image* SpriteTools::ImageOf(const std::string& _texture)
{
	auto _found = state.images.find(_texture);
	if (_found != state.images.end()) return _found->second.get();

	auto _image = std::make_unique<sf::Image>();
	if (!_image->loadFromFile(AssetPack::DiskPath(ContentPath::Resolve("Textures", _texture)).string()))	// "_internal/X": KEngine/Content
	{
		LOG_WARNING("Sprite tools: cannot read the picture " + _texture);
		_image.reset();
	}
	return (state.images[_texture] = std::move(_image)).get();
}

const sf::Texture* SpriteTools::TransparencyMask(const std::string& _texture, const int& _threshold)
{
	const sf::Image* _image = ImageOf(_texture);
	if (!_image) return nullptr;
	Mask& _mask = state.masks[_texture];
	if (_mask.texture && _mask.threshold == _threshold) return _mask.texture.get();

	sf::Image _tint(_image->getSize(), sf::Color::Transparent);
	const ImVec4 _color = EditorTheme::Get(EditorTheme::Custom::Selection);
	const sf::Color _shown(static_cast<std::uint8_t>(_color.x * 255.f), static_cast<std::uint8_t>(_color.y * 255.f), static_cast<std::uint8_t>(_color.z * 255.f), 110);
	for (unsigned _y = 0; _y < _image->getSize().y; ++_y)
		for (unsigned _x = 0; _x < _image->getSize().x; ++_x)
			if (_image->getPixel({ _x, _y }).a <= _threshold) _tint.setPixel({ _x, _y }, _shown);

	_mask.texture = std::make_unique<sf::Texture>();
	if (!_mask.texture->loadFromImage(_tint)) { _mask.texture.reset(); return nullptr; }
	_mask.threshold = _threshold;
	return _mask.texture.get();
}

IRect SpriteTools::OpaqueBounds(const sf::Image& _image, const IRect& _area, const int& _threshold)
{
	const IRect _clip = Clip(_image, _area);
	const int _x0 = _clip.GetPosition().x, _y0 = _clip.GetPosition().y;
	int _minX = INT_MAX, _minY = INT_MAX, _maxX = -1, _maxY = -1;
	for (int _y = _y0; _y < _y0 + _clip.GetSize().y; ++_y)
		for (int _x = _x0; _x < _x0 + _clip.GetSize().x; ++_x)
			if (Opaque(_image, _x, _y, _threshold))
			{
				_minX = std::min(_minX, _x); _maxX = std::max(_maxX, _x);
				_minY = std::min(_minY, _y); _maxY = std::max(_maxY, _y);
			}
	if (_maxX < 0) return IRect(IVector2(_x0, _y0), IVector2(0, 0));
	return IRect(IVector2(_minX, _minY), IVector2(_maxX - _minX + 1, _maxY - _minY + 1));
}

Polygon2D SpriteTools::TraceOutline(const sf::Image& _image, const IRect& _area, const int& _threshold, const float& _tolerance)
{
	const IRect _clip = Clip(_image, _area);
	const int _w = _clip.GetSize().x, _h = _clip.GetSize().y, _ox = _clip.GetPosition().x, _oy = _clip.GetPosition().y;
	if (_w <= 0 || _h <= 0) return { };

	// 1. The biggest opaque part (pixels joined by their sides).
	std::vector<int> _region(static_cast<size_t>(_w) * _h, -1);
	const auto _at = [_w](const int _x, const int _y) { return static_cast<size_t>(_y) * _w + _x; };
	int _best = -1, _bestCount = 0, _regions = 0;
	std::vector<std::pair<int, int>> _stack;
	for (int _y = 0; _y < _h; ++_y)
		for (int _x = 0; _x < _w; ++_x)
		{
			if (_region[_at(_x, _y)] >= 0 || !Opaque(_image, _ox + _x, _oy + _y, _threshold)) continue;
			const int _id = _regions++;
			int _count = 0;
			_stack.assign(1, { _x, _y });
			_region[_at(_x, _y)] = _id;
			while (!_stack.empty())
			{
				const auto [_cx, _cy] = _stack.back();
				_stack.pop_back();
				++_count;
				const int _next[4][2] = { { _cx + 1, _cy }, { _cx - 1, _cy }, { _cx, _cy + 1 }, { _cx, _cy - 1 } };
				for (const auto& _n : _next)
				{
					if (_n[0] < 0 || _n[1] < 0 || _n[0] >= _w || _n[1] >= _h || _region[_at(_n[0], _n[1])] >= 0) continue;
					if (!Opaque(_image, _ox + _n[0], _oy + _n[1], _threshold)) continue;
					_region[_at(_n[0], _n[1])] = _id;
					_stack.push_back({ _n[0], _n[1] });
				}
			}
			if (_count > _bestCount) { _bestCount = _count; _best = _id; }
		}
	if (_best < 0) return { };

	// 2. Its border: the pixel sides between the part and the rest, each going around its pixel the same way (corners of the grid).
	const auto _in = [&](const int _x, const int _y) { return _x >= 0 && _y >= 0 && _x < _w && _y < _h && _region[_at(_x, _y)] == _best; };
	const auto _key = [_w](const int _x, const int _y) { return static_cast<long long>(_y) * (_w + 1) + _x; };
	std::unordered_multimap<long long, std::pair<int, int>> _edges;	// from a corner to the next one
	for (int _y = 0; _y < _h; ++_y)
		for (int _x = 0; _x < _w; ++_x)
		{
			if (!_in(_x, _y)) continue;
			if (!_in(_x, _y - 1)) _edges.insert({ _key(_x, _y), { _x + 1, _y } });
			if (!_in(_x + 1, _y)) _edges.insert({ _key(_x + 1, _y), { _x + 1, _y + 1 } });
			if (!_in(_x, _y + 1)) _edges.insert({ _key(_x + 1, _y + 1), { _x, _y + 1 } });
			if (!_in(_x - 1, _y)) _edges.insert({ _key(_x, _y + 1), { _x, _y } });
		}

	// 3. Walk the loops; the outside one is the longest (holes are inside it).
	std::vector<FVector2> _outline;
	while (!_edges.empty())
	{
		auto _edge = _edges.begin();
		const long long _start = _edge->first;
		std::vector<FVector2> _loop;
		long long _corner = _start;
		while (_edge != _edges.end())
		{
			const std::pair<int, int> _to = _edge->second;
			_edges.erase(_edge);
			_loop.emplace_back(static_cast<float>(_to.first), static_cast<float>(_to.second));
			_corner = _key(_to.first, _to.second);
			if (_corner == _start) break;
			_edge = _edges.find(_corner);
		}
		if (_loop.size() > _outline.size()) _outline = std::move(_loop);
	}
	if (_outline.size() < 3) return { };

	// 4. Fewer points: Douglas-Peucker on the two halves of the loop.
	size_t _far = 0;
	float _farthest = 0.f;
	for (size_t _i = 1; _i < _outline.size(); ++_i)
	{
		const float _dx = _outline[_i].x - _outline[0].x, _dy = _outline[_i].y - _outline[0].y;
		if (_dx * _dx + _dy * _dy > _farthest) { _farthest = _dx * _dx + _dy * _dy; _far = _i; }
	}
	std::vector<FVector2> _closed = _outline;
	_closed.push_back(_outline[0]);
	std::vector<bool> _keep(_closed.size(), false);
	_keep[0] = _keep[_far] = true;
	Simplify(_closed, 0, _far, std::max(0.25f, _tolerance), _keep);
	Simplify(_closed, _far, _closed.size() - 1, std::max(0.25f, _tolerance), _keep);

	Polygon2D _result;
	for (size_t _i = 0; _i + 1 < _closed.size(); ++_i)
		if (_keep[_i]) _result.points.emplace_back(_closed[_i].x + _ox, _closed[_i].y + _oy);
	return _result;
}

bool SpriteTools::MakeCollider(EditorContext& _context, Actor& _actor, const Polygon2D& _outline, const IRect& _area, const FVector2& _size, const FVector2& _pivot, const std::string& _name)
{
	if (_outline.points.size() < 3 || _area.GetSize().x <= 0 || _area.GetSize().y <= 0) return false;

	// Pixels of the picture -> the sprite: the area fills its size, the pivot is the (0, 0) (the actor's position).
	Polygon2D _shape;
	const float _sx = _size.x / static_cast<float>(_area.GetSize().x), _sy = _size.y / static_cast<float>(_area.GetSize().y);
	for (const FVector2& _point : _outline.points)
		_shape.points.emplace_back((_point.x - _area.GetPosition().x) * _sx - _pivot.x * _size.x, (_point.y - _area.GetPosition().y) * _sy - _pivot.y * _size.y);
	if (!ShapeAssets::Save(_name, _shape)) return false;

	_context.history.Record(_context, "Collider from sprite");
	PhysicsComponent* _physics = _actor.GetComponent<PhysicsComponent>();
	if (!_physics)
		if (ClassInfo* _class = ClassRegistry::Find("PhysicsComponent"))
			_physics = Cast<PhysicsComponent>(_class->componentFactory(&_actor));
	if (!_physics) return false;
	_physics->SetMatchSprite(false);
	_physics->SetBodyShape(PhysicsComponent::BodyShape::Polygon);
	_physics->SetShapePolygon(_name);
	LOG_MSG("Sprite tools: collider " + _name + " (" + std::to_string(_shape.points.size()) + " points) given to " + _actor.GetName());
	return true;
}

bool SpriteTools::PivotButtons(FVector2& _pivot)
{
	bool _changed = false;
	static const char* NAMES[3][3] = { { "Top left", "Top", "Top right" }, { "Left", "Middle", "Right" }, { "Bottom left", "Bottom", "Bottom right" } };
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2.f, 2.f));
	for (int _row = 0; _row < 3; ++_row)
		for (int _column = 0; _column < 3; ++_column)
		{
			const FVector2 _value(_column * 0.5f, _row * 0.5f);
			const bool _on = std::fabs(_pivot.x - _value.x) < 0.001f && std::fabs(_pivot.y - _value.y) < 0.001f;
			ImGui::PushID(_row * 3 + _column);
			if (_column > 0) ImGui::SameLine();
			if (_on) ImGui::PushStyleColor(ImGuiCol_Button, EditorTheme::Get(EditorTheme::Custom::Selection));
			if (ImGui::Button("##pivot", ImVec2(18.f, 18.f))) { _pivot = _value; _changed = true; }
			if (_on) ImGui::PopStyleColor();
			EditorUI::Tooltip((std::string("Pivot: ") + NAMES[_row][_column]).c_str());
			ImGui::PopID();
		}
	ImGui::PopStyleVar();
	return _changed;
}

void SpriteTools::DrawPivot(ImDrawList* _draw, const ImVec2& _at)
{
	const ImU32 _color = EditorTheme::GetU32(EditorTheme::Custom::GizmoFree);
	_draw->AddCircle(_at, 7.f, IM_COL32(0, 0, 0, 200), 0, 4.f);
	_draw->AddCircle(_at, 7.f, _color, 0, 2.f);
	_draw->AddLine(ImVec2(_at.x - 11.f, _at.y), ImVec2(_at.x + 11.f, _at.y), _color, 1.5f);
	_draw->AddLine(ImVec2(_at.x, _at.y - 11.f), ImVec2(_at.x, _at.y + 11.f), _color, 1.5f);
}

void SpriteTools::DrawFrameTools(EditorContext& _context, FrameTools& _tools, AnimationClip& _clip, const std::function<void(const char*)>& _record,
	const std::function<void()>& _apply, const std::string& _texture, const IRect& _frame, ShapeObject* _shape)
{
	const sf::Image* _image = _texture.empty() ? nullptr : ImageOf(_texture);
	if (!_image) return;

	ImGui::SeparatorText("Sprite");
	ImGui::Checkbox("Show transparent", &_tools.showTransparent);
	EditorUI::Tooltip("Tints the transparent pixels of the sheet.");
	EditorUI::SliderInt("Alpha threshold", &_tools.threshold, 0, 254);
	EditorUI::Tooltip("A pixel whose alpha (0-255) is at or under this value counts as transparent, for the opaque rectangle and the collider.");
	const IRect _opaque = OpaqueBounds(*_image, _frame, _tools.threshold);
	if (_opaque.GetSize().x > 0)
		ImGui::Text("Opaque in this frame: %d, %d  %d x %d", _opaque.GetPosition().x - _frame.GetPosition().x, _opaque.GetPosition().y - _frame.GetPosition().y, _opaque.GetSize().x, _opaque.GetSize().y);
	else
		ImGui::TextDisabled("This frame is all transparent");

	// Pivot of the clip: while it plays the sprite turns around it (a sword swing, feet that stay on the ground...).
	bool _own = _clip.pivot.x >= 0.f;
	if (ImGui::Checkbox("Own pivot", &_own))
	{
		_record("pivot");
		_clip.pivot = _own ? (_shape ? _shape->GetPivot() : FVector2(0.5f, 0.5f)) : FVector2(-1.f, -1.f);
		_apply();
	}
	EditorUI::Tooltip("This animation sets the pivot of the sprite while it plays. Off: the sprite keeps its own pivot (Inspector, Sprite Editor).");
	if (_own)
	{
		FVector2 _pivot = _clip.pivot;
		bool _changed = PivotButtons(_pivot);
		float _values[2] = { _pivot.x, _pivot.y };
		if (ImGui::DragFloat2("Pivot", _values, 0.005f, 0.f, 1.f, "%.3f")) { _pivot = FVector2(std::clamp(_values[0], 0.f, 1.f), std::clamp(_values[1], 0.f, 1.f)); _changed = true; }
		EditorUI::Tooltip("Pivot of the sprite while this animation plays: 0,0 top left, 0.5,0.5 middle, 0.5,1 bottom middle. Or click on the preview.");
		if (_changed) { _record("pivot"); _clip.pivot = _pivot; _apply(); }
	}

	// Collider from this frame, for an actor (a HUD widget has no physics).
	EditorUI::SliderFloat("Tolerance", &_tools.tolerance, 0.5f, 20.f, "%.1f px");
	EditorUI::Tooltip("How far (in pixels of the picture) the collider may be from the real edge: higher, fewer points.");
	ImGui::BeginDisabled(!_context.selected || _opaque.GetSize().x <= 0);
	if (ImGui::Button("Collider from this frame", ImVec2(-1.f, 0.f)))
	{
		const Polygon2D _outline = TraceOutline(*_image, _frame, _tools.threshold, _tools.tolerance);
		const FVector2 _size = _shape && _shape->GetShapeType() == ShapeType::Rectangle ? _shape->GetSize() : FVector2(static_cast<float>(_frame.GetSize().x), static_cast<float>(_frame.GetSize().y));
		const FVector2 _pivot = _clip.pivot.x >= 0.f ? _clip.pivot : (_shape ? _shape->GetPivot() : FVector2(0.5f, 0.5f));
		const std::string _name = "Colliders/" + _context.selected->GetName() + "_" + std::string(_clip.name);
		if (MakeCollider(_context, *_context.selected, _outline, _frame, _size, _pivot, _name)) Notify("Collider " + _name + " made", NotifyType::Success);
		else Notify("Could not make the collider", NotifyType::Error);
	}
	ImGui::EndDisabled();
	EditorUI::Tooltip("Traces the opaque pixels of the frame shown, saves them as Content/Shapes/Colliders/<actor>_<animation>.kshape and gives that shape to the actor's PhysicsComponent (added if missing).");
}

void SpriteTools::Clear()
{
	state.masks.clear();
	state.images.clear();
}
