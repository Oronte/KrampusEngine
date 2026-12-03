// SoftBodyComponent: its rest shape (balls, outline, triangles, texture coordinates) and the box2d bodies and springs made from it.
#include "SoftBodyComponent.h"
#include "SpriteComponent.h"
#include "GameFramework/Level.h"
#include "Graphics/Shapes/ShapeAssets.h"
#include "Utilities/Math/Polygon2D.h"

namespace
{
	using Krampus::FVector2;

	float Length(const FVector2& _v) { return std::sqrt(_v.x * _v.x + _v.y * _v.y); }

	// _count points on the closed polygon, its corners kept: every edge gets its start, the rest by length.
	std::vector<FVector2> Resample(const std::vector<FVector2>& _polygon, const int _count)
	{
		const size_t _corners = _polygon.size();
		if (_count <= static_cast<int>(_corners)) return _polygon;
		std::vector<float> _lengths(_corners);
		float _perimeter = 0.f;
		for (size_t _i = 0; _i < _corners; ++_i) _perimeter += _lengths[_i] = Length(_polygon[(_i + 1) % _corners] - _polygon[_i]);
		std::vector<int> _perEdge(_corners, 1);
		int _left = _count - static_cast<int>(_corners);
		for (size_t _i = 0; _i < _corners && _perimeter > 0.f; ++_i)
		{
			const int _extra = static_cast<int>(std::floor(_lengths[_i] / _perimeter * static_cast<float>(_count - static_cast<int>(_corners))));
			_perEdge[_i] += _extra;
			_left -= _extra;
		}
		for (size_t _i = 0; _left > 0; _i = (_i + 1) % _corners, --_left) ++_perEdge[_i];	// what rounding left out
		std::vector<FVector2> _points;
		for (size_t _i = 0; _i < _corners; ++_i)
			for (int _k = 0; _k < _perEdge[_i]; ++_k)
				_points.push_back(_polygon[_i] + (_polygon[(_i + 1) % _corners] - _polygon[_i]) * (static_cast<float>(_k) / static_cast<float>(_perEdge[_i])));
		return _points;
	}

	b2Vec2 ToMeters(const FVector2& _pixels) { return b2Vec2(_pixels.x / PX_TO_M, _pixels.y / PX_TO_M); }
}

Krampus::SoftBodyComponent::Rest Krampus::SoftBodyComponent::MakeRest() const
{
	Rest _rest;
	const float _ball = std::max(1.f, particleRadius);
	if (mode == Mode::Grid)
	{
		const int _cols = std::clamp(columns, 2, 40), _rows = std::clamp(rows, 2, 40);
		const FVector2 _size(std::max(size.x, 4.f * _ball), std::max(size.y, 4.f * _ball));
		const FVector2 _step((_size.x - 2.f * _ball) / static_cast<float>(_cols - 1), (_size.y - 2.f * _ball) / static_cast<float>(_rows - 1));
		for (int _r = 0; _r < _rows; ++_r)
			for (int _c = 0; _c < _cols; ++_c)
			{
				_rest.local.push_back(FVector2(-_size.x * 0.5f + _ball + _step.x * static_cast<float>(_c), -_size.y * 0.5f + _ball + _step.y * static_cast<float>(_r)));
				_rest.edge.push_back(FVector2(_c == 0 ? -_ball : (_c == _cols - 1 ? _ball : 0.f), _r == 0 ? -_ball : (_r == _rows - 1 ? _ball : 0.f)));
			}
		const auto _at = [_cols](int _c, int _r) { return _r * _cols + _c; };
		for (int _c = 0; _c < _cols; ++_c) _rest.ring.push_back(_at(_c, 0));
		for (int _r = 1; _r < _rows; ++_r) _rest.ring.push_back(_at(_cols - 1, _r));
		for (int _c = _cols - 2; _c >= 0; --_c) _rest.ring.push_back(_at(_c, _rows - 1));
		for (int _r = _rows - 2; _r > 0; --_r) _rest.ring.push_back(_at(0, _r));
		for (int _r = 0; _r + 1 < _rows; ++_r)
			for (int _c = 0; _c + 1 < _cols; ++_c)
				_rest.triangles.insert(_rest.triangles.end(), { _at(_c, _r), _at(_c + 1, _r), _at(_c + 1, _r + 1), _at(_c, _r), _at(_c + 1, _r + 1), _at(_c, _r + 1) });
		_rest.area = _size.x * _size.y;
	}
	else
	{
		const int _count = std::clamp(points, 6, 200);
		Polygon2D _outline;	// the drawn outline: the balls are inside it by their radius
		if (outline == Outline::Circle)
			for (int _i = 0; _i < _count; ++_i)
			{
				const float _a = 6.2831853f * static_cast<float>(_i) / static_cast<float>(_count);
				_outline.points.push_back(FVector2(std::cos(_a), std::sin(_a)) * std::max(radius, 2.f * _ball));
			}
		else
		{
			std::vector<FVector2> _corners;
			if (outline == Outline::Shape && ShapeAssets::Get(polygon).points.size() >= 3) _corners = ShapeAssets::Get(polygon).points;
			else
			{
				const FVector2 _half(std::max(size.x, 4.f * _ball) * 0.5f, std::max(size.y, 4.f * _ball) * 0.5f);
				_corners = { FVector2(-_half.x, -_half.y), FVector2(_half.x, -_half.y), FVector2(_half.x, _half.y), FVector2(-_half.x, _half.y) };
			}
			_outline.points = Resample(_corners, _count);
		}
		_outline.OrderPoints();
		const size_t _n = _outline.points.size();
		for (size_t _i = 0; _i < _n; ++_i)
		{
			// The miter of the two edges: moving every corner by it moves every edge inward by exactly the ball's radius.
			const FVector2 _p = _outline.points[_i], _prev = _outline.points[(_i + _n - 1) % _n], _next = _outline.points[(_i + 1) % _n];
			const FVector2 _d1 = _p - _prev, _d2 = _next - _p;
			const float _l1 = std::max(Length(_d1), 0.001f), _l2 = std::max(Length(_d2), 0.001f);
			const FVector2 _n1(_d1.y / _l1, -_d1.x / _l1), _n2(_d2.y / _l2, -_d2.x / _l2);	// outward (positive area)
			FVector2 _miter = (_n1 + _n2) / std::max(0.2f, 1.f + _n1.x * _n2.x + _n1.y * _n2.y);
			if (Length(_miter) > 3.f) _miter = _miter / Length(_miter) * 3.f;	// a sharp corner: not too far
			_rest.edge.push_back(_miter * _ball);
			_rest.local.push_back(_p - _miter * _ball);
			_rest.ring.push_back(static_cast<int>(_i));
		}
		for (const std::array<int, 3>& _triangle : _outline.Triangulate()) _rest.triangles.insert(_rest.triangles.end(), _triangle.begin(), _triangle.end());
		_rest.local.push_back(_outline.Centroid());	// the center the spokes hold
		_rest.edge.push_back(FVector2());
		_rest.center = true;
		_rest.area = _outline.SignedArea();
	}

	// Texture coordinates: the drawn rest shape fills the texture rect.
	FVector2 _min(1e9f, 1e9f), _max(-1e9f, -1e9f);
	for (size_t _i = 0; _i < _rest.local.size(); ++_i)
	{
		const FVector2 _p = _rest.local[_i] + _rest.edge[_i];
		_min = FVector2(std::min(_min.x, _p.x), std::min(_min.y, _p.y));
		_max = FVector2(std::max(_max.x, _p.x), std::max(_max.y, _p.y));
	}
	const FVector2 _span(std::max(_max.x - _min.x, 1.f), std::max(_max.y - _min.y, 1.f));
	for (size_t _i = 0; _i < _rest.local.size(); ++_i)
	{
		const FVector2 _p = _rest.local[_i] + _rest.edge[_i] - _min;
		_rest.uv.push_back(FVector2(_p.x / _span.x, _p.y / _span.y));
	}
	return _rest;
}

bool Krampus::SoftBodyComponent::UsesSpriteShape() const
{
	return useSpriteShape && GetOwner()->GetComponent<SpriteComponent>() != nullptr;
}

void Krampus::SoftBodyComponent::SyncWithSprite()
{
	if (!useSpriteShape) return;
	const SpriteComponent* _sprite = GetOwner()->GetComponent<SpriteComponent>();
	if (!_sprite) return;
	switch (_sprite->GetShapeType())
	{
	case ShapeType::Circle:
		outline = Outline::Circle;
		radius = _sprite->GetRadius();
		size = FVector2(radius, radius) * 2.f;	// a grid: the square around it
		break;
	case ShapeType::Rectangle:
		outline = Outline::Box;
		size = _sprite->GetSize();
		break;
	case ShapeType::Polygon:
		outline = Outline::Shape;
		polygon = _sprite->GetShapeObject()->GetPolygonName();
		size = ShapeAssets::Get(polygon).Bounds().GetSize();
		break;
	}
}

void Krampus::SoftBodyComponent::Build()
{
	Clear();
	built = Snapshot();
	const Rest _rest = MakeRest();
	if (_rest.local.size() < 3) return;

	const FVector2 _position = GetOwner()->GetPosition(), _scale = GetOwner()->GetScale();
	const float _radians = static_cast<float>(GetOwner()->GetRotation().ToRadians());
	const float _cos = std::cos(_radians), _sin = std::sin(_radians);
	const auto _turn = [&](const FVector2& _v) { return FVector2(_v.x * _cos - _v.y * _sin, _v.x * _sin + _v.y * _cos); };

	std::vector<FVector2> _placed;	// from the actor's position, scaled and turned
	FVector2 _center;
	for (const FVector2& _local : _rest.local)
	{
		_placed.push_back(_turn(FVector2(_local.x * _scale.x, _local.y * _scale.y)));
		_center = _center + _placed.back();
	}
	_center = _center / static_cast<float>(_placed.size());
	for (size_t _i = 0; _i < _placed.size(); ++_i) nodes.push_back({ _placed[_i] - _center, _turn(_rest.edge[_i]), _rest.uv[_i] });
	restOffset = FVector2() - _center;
	restAngle = static_cast<float>(GetOwner()->GetRotation().ToDegrees());
	angle = 0.f;
	ring = _rest.ring;
	triangles = _rest.triangles;

	// The mass of a full body of this shape, shared by the balls.
	const float _ball = std::max(1.f, particleRadius) / PX_TO_M;
	totalMass = std::max(0.01f, density) * std::abs(_rest.area * _scale.x * _scale.y) / (PX_TO_M * PX_TO_M);
	const float _ballDensity = totalMass / static_cast<float>(_placed.size()) / (3.14159265f * _ball * _ball);

	static int _groups = 0;
	const int _group = -(1 + (++_groups % 1000000));	// the balls of one soft body never collide with each other
	const b2WorldId _world = GetLevel()->GetWorldPhysics().GetPhysicsWorldID();
	const b2Circle _circle{ b2Vec2(0.f, 0.f), _ball };
	for (const FVector2& _placedBall : _placed)
	{
		b2BodyDef _bodyDef = b2DefaultBodyDef();
		_bodyDef.type = b2_dynamicBody;
		_bodyDef.position = ToMeters(_position + _placedBall);
		// A grid ball that rolls on its own would make the body slide like on bearings; a blob's balls turn with its center (welds).
		_bodyDef.fixedRotation = !_rest.center;
		_bodyDef.gravityScale = gravityScale;
		const b2BodyId _body = b2CreateBody(_world, &_bodyDef);

		b2ShapeDef _shapeDef = b2DefaultShapeDef();
		_shapeDef.density = _ballDensity;
		_shapeDef.material.friction = std::max(0.f, friction);
		_shapeDef.material.restitution = std::max(0.f, restitution);
		_shapeDef.filter.groupIndex = _group;
		_shapeDef.enableHitEvents = true;		// onHit (read in OnPostStep)
		_shapeDef.enableContactEvents = false;	// not a PhysicsComponent: nobody else to tell
		_shapeDef.enableSensorEvents = false;
		b2CreateCircleShape(_body, &_shapeDef, &_circle);
		particles.push_back(_body);
	}

	// The springs: the outline and spokes to the center (Blob), or the lattice and its diagonals (Grid).
	std::vector<std::pair<int, int>> _pairs;
	if (_rest.center)
	{
		const int _centerBall = static_cast<int>(particles.size()) - 1;
		for (size_t _i = 0; _i < ring.size(); ++_i)
		{
			_pairs.push_back({ ring[_i], ring[(_i + 1) % ring.size()] });
			_pairs.push_back({ ring[_i], ring[(_i + 2) % ring.size()] });	// keeps the outline from folding
		}
		// Spokes: soft welds from the center, so each ball is held at its place in the center's frame (distances alone let a
		// ball cross the center: the blob turned inside out).
		for (const int _ball : ring)
		{
			b2WeldJointDef _def = b2DefaultWeldJointDef();
			_def.bodyIdA = particles[_centerBall];
			_def.bodyIdB = particles[_ball];
			_def.localAnchorA = b2Sub(b2Body_GetPosition(particles[_ball]), b2Body_GetPosition(particles[_centerBall]));
			_def.linearHertz = _def.angularHertz = std::max(0.1f, stiffness);	// 0 would be rigid for box2d
			_def.linearDampingRatio = _def.angularDampingRatio = std::max(0.f, damping);
			springs.push_back(b2CreateWeldJoint(_world, &_def));
		}
	}
	else
	{
		const int _cols = std::clamp(columns, 2, 40), _rows = std::clamp(rows, 2, 40);
		const auto _at = [_cols](int _c, int _r) { return _r * _cols + _c; };
		for (int _r = 0; _r < _rows; ++_r)
			for (int _c = 0; _c < _cols; ++_c)
			{
				if (_c + 1 < _cols) _pairs.push_back({ _at(_c, _r), _at(_c + 1, _r) });
				if (_r + 1 < _rows) _pairs.push_back({ _at(_c, _r), _at(_c, _r + 1) });
				if (_c + 1 < _cols && _r + 1 < _rows)
				{
					_pairs.push_back({ _at(_c, _r), _at(_c + 1, _r + 1) });
					_pairs.push_back({ _at(_c + 1, _r), _at(_c, _r + 1) });
				}
			}
	}
	for (const auto& [_a, _b] : _pairs)
	{
		b2DistanceJointDef _def = b2DefaultDistanceJointDef();
		_def.bodyIdA = particles[_a];
		_def.bodyIdB = particles[_b];
		_def.length = std::max(0.01f, b2Distance(b2Body_GetPosition(particles[_a]), b2Body_GetPosition(particles[_b])));
		_def.enableSpring = true;
		_def.hertz = std::max(0.f, stiffness);
		_def.dampingRatio = std::max(0.f, damping);
		_def.enableLimit = true;	// squashed or stretched this far, the spring is a rod: the body never turns inside out
		_def.minLength = _def.length * 0.25f;
		_def.maxLength = _def.length * 2.5f;
		springs.push_back(b2CreateDistanceJoint(_world, &_def));
	}
	restArea = RingArea();
	applied = { stiffness, damping, friction, restitution, gravityScale };
}

void Krampus::SoftBodyComponent::ApplySettings()
{
	for (const b2JointId& _spring : springs)
	{
		if (!b2Joint_IsValid(_spring)) continue;
		if (b2Joint_GetType(_spring) == b2_weldJoint)
		{
			b2WeldJoint_SetLinearHertz(_spring, std::max(0.1f, stiffness));
			b2WeldJoint_SetAngularHertz(_spring, std::max(0.1f, stiffness));
			b2WeldJoint_SetLinearDampingRatio(_spring, std::max(0.f, damping));
			b2WeldJoint_SetAngularDampingRatio(_spring, std::max(0.f, damping));
			continue;
		}
		b2DistanceJoint_SetSpringHertz(_spring, std::max(0.f, stiffness));
		b2DistanceJoint_SetSpringDampingRatio(_spring, std::max(0.f, damping));
	}
	for (const b2BodyId& _body : particles)
	{
		if (!b2Body_IsValid(_body)) continue;
		b2ShapeId _shape;
		if (b2Body_GetShapes(_body, &_shape, 1) == 1)
		{
			b2Shape_SetFriction(_shape, std::max(0.f, friction));
			b2Shape_SetRestitution(_shape, std::max(0.f, restitution));
		}
		b2Body_SetGravityScale(_body, gravityScale);
		b2Body_SetAwake(_body, true);
	}
	applied = { stiffness, damping, friction, restitution, gravityScale };
}

void Krampus::SoftBodyComponent::Clear()
{
	for (const b2BodyId& _body : particles)
		if (b2Body_IsValid(_body)) b2DestroyBody(_body);	// the springs go with the bodies
	particles.clear();
	springs.clear();
	nodes.clear();
	ring.clear();
	triangles.clear();
	grounded = landed = hit = false;
}
