// SoftBodyComponent: drawing (the texture bent over the triangles, or a color, and the outline) and the debug view.
#include "SoftBodyComponent.h"
#include "SpriteComponent.h"
#include "GameFramework/Level.h"
#include "Managers/TextureManager.h"
#include "Utilities/Debug/Debug.h"
#include <SFML/Graphics/VertexArray.hpp>

std::vector<Krampus::FVector2> Krampus::SoftBodyComponent::DrawnPositions(const Rest& _rest) const
{
	std::vector<FVector2> _positions;
	if (IsBuilt())
	{
		const float _c = std::cos(angle), _s = std::sin(angle);
		for (size_t _i = 0; _i < particles.size(); ++_i)
		{
			const b2Vec2 _ball = b2Body_GetPosition(particles[_i]);
			const FVector2 _edge = nodes[_i].edge;
			_positions.push_back(FVector2(_ball.x, _ball.y) * PX_TO_M + FVector2(_edge.x * _c - _edge.y * _s, _edge.x * _s + _edge.y * _c));
		}
		return _positions;
	}
	// Before Play: the rest shape where the actor is.
	const FVector2 _position = GetOwner()->GetPosition(), _scale = GetOwner()->GetScale();
	const float _radians = static_cast<float>(GetOwner()->GetRotation().ToRadians());
	const float _c = std::cos(_radians), _s = std::sin(_radians);
	for (size_t _i = 0; _i < _rest.local.size(); ++_i)
	{
		const FVector2 _p(_rest.local[_i].x * _scale.x + _rest.edge[_i].x, _rest.local[_i].y * _scale.y + _rest.edge[_i].y);
		_positions.push_back(_position + FVector2(_p.x * _c - _p.y * _s, _p.x * _s + _p.y * _c));
	}
	return _positions;
}

const sf::Texture* Krampus::SoftBodyComponent::CurrentTexture(sf::FloatRect& _rect)
{
	if (useSpriteTexture)
		if (SpriteComponent* _sprite = GetOwner()->GetComponent<SpriteComponent>())
			if (const sf::Shape* _shape = _sprite->GetShapeObject()->GetShape()->Get(); _shape && _shape->getTexture())
			{
				const sf::IntRect _r = _shape->getTextureRect();
				_rect = sf::FloatRect(sf::Vector2f(_r.position), sf::Vector2f(_r.size));
				return _shape->getTexture();
			}
	if (useSpriteTexture || texture.empty()) return nullptr;
	if (loadedName != texture)
	{
		loadedName = texture;
		loadedTexture = M_TEXTURE.GetSharedTexture(String(texture));
	}
	if (!loadedTexture) return nullptr;
	_rect = sf::FloatRect({ 0.f, 0.f }, sf::Vector2f(loadedTexture->getSize()));
	return loadedTexture.get();
}

void Krampus::SoftBodyComponent::Draw(Window& _window)
{
	if (!IsActive()) return;
	if (!IsBuilt()) SyncWithSprite();	// the editor: follows the sprite as it is edited
	const Rest _preview = IsBuilt() ? Rest() : MakeRest();
	const std::vector<FVector2> _positions = DrawnPositions(_preview);
	if (_positions.size() < 3) return;
	sf::RenderTarget& _target = _window.GetRenderWindow();

	// The fill: the triangles, the texture's rest coordinates on them (it bends with the body).
	const std::vector<int>& _triangles = IsBuilt() ? triangles : _preview.triangles;
	std::vector<FVector2> _uv;
	if (IsBuilt()) for (const Node& _node : nodes) _uv.push_back(_node.uv);
	else _uv = _preview.uv;
	sf::FloatRect _rect;
	const sf::Texture* _texture = CurrentTexture(_rect);
	sf::VertexArray _fill(sf::PrimitiveType::Triangles);
	for (const int _index : _triangles)
	{
		if (_index < 0 || static_cast<size_t>(_index) >= _positions.size()) continue;
		const FVector2 _uvAt = _uv[_index];
		_fill.append(sf::Vertex{ sf::Vector2f(_positions[_index].x, _positions[_index].y), _texture ? sf::Color::White : sf::Color(fillColor),
			sf::Vector2f(_rect.position.x + _uvAt.x * _rect.size.x, _rect.position.y + _uvAt.y * _rect.size.y) });
	}
	sf::RenderStates _states;
	_states.texture = _texture;
	_target.draw(_fill, _states);

	// The outline: a band along the ring, longer by half its width at both ends of each piece so the corners have no gap.
	if (outlineThickness <= 0.f) return;
	const std::vector<int>& _ring = IsBuilt() ? ring : _preview.ring;
	const float _half = outlineThickness * 0.5f;
	sf::VertexArray _band(sf::PrimitiveType::Triangles);
	for (size_t _i = 0; _i < _ring.size(); ++_i)
	{
		const FVector2 _from = _positions[_ring[_i]], _to = _positions[_ring[(_i + 1) % _ring.size()]];
		const FVector2 _d = _to - _from;
		const float _length = std::sqrt(_d.x * _d.x + _d.y * _d.y);
		if (_length <= 0.f) continue;
		const FVector2 _along = _d / _length * _half, _across(-_along.y, _along.x);
		const FVector2 _a = _from - _along, _b = _to + _along;
		const sf::Vector2f _corners[4] = { { _a.x + _across.x, _a.y + _across.y }, { _b.x + _across.x, _b.y + _across.y },
										   { _b.x - _across.x, _b.y - _across.y }, { _a.x - _across.x, _a.y - _across.y } };
		for (const int _k : { 0, 1, 2, 0, 2, 3 }) _band.append(sf::Vertex{ _corners[_k], outlineColor });
	}
	_target.draw(_band);
}

void Krampus::SoftBodyComponent::DrawDebug()
{
#ifdef DEBUG
	// The balls (green; the center yellow) and the springs (grey). Before Play: the balls of the rest shape.
	if (!IsBuilt())
	{
		const Rest _rest = MakeRest();
		const FVector2 _position = GetOwner()->GetPosition(), _scale = GetOwner()->GetScale();
		const float _radians = static_cast<float>(GetOwner()->GetRotation().ToRadians());
		const float _c = std::cos(_radians), _s = std::sin(_radians);
		for (const FVector2& _local : _rest.local)
		{
			const FVector2 _p(_local.x * _scale.x, _local.y * _scale.y);
			Debug::DrawDebugCircle(GetLevel(), _position + FVector2(_p.x * _c - _p.y * _s, _p.x * _s + _p.y * _c), std::max(1.f, particleRadius), 10, Color::Green());
		}
		return;
	}
	for (const b2JointId& _spring : springs)
	{
		if (!b2Joint_IsValid(_spring)) continue;
		const b2Vec2 _a = b2Body_GetPosition(b2Joint_GetBodyA(_spring)), _b = b2Body_GetPosition(b2Joint_GetBodyB(_spring));
		Debug::DrawDebugSegment(GetLevel(), FVector2(_a.x, _a.y) * PX_TO_M, FVector2(_b.x, _b.y) * PX_TO_M, Color(150, 150, 150));
	}
	for (size_t _i = 0; _i < particles.size(); ++_i)
	{
		const b2Vec2 _ball = b2Body_GetPosition(particles[_i]);
		const bool _isCenter = mode == Mode::Blob && _i + 1 == particles.size();
		Debug::DrawDebugCircle(GetLevel(), FVector2(_ball.x, _ball.y) * PX_TO_M, std::max(1.f, particleRadius), 10, _isCenter ? Color::Yellow() : Color::Green());
	}
#endif
}
