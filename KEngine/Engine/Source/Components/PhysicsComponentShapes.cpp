// PhysicsComponent: the box2d shapes of the body (every kind, its offset and angle) and their debug outline.
#include "PhysicsComponent.h"
#include "GameFramework/Level.h"
#include "Utilities/Debug/Debug.h"

bool Krampus::PhysicsComponent::BeginShape(const BodyShape& _shape)
{
    if (!b2Body_IsValid(bodyId)) return false;
    DestroyShapes();
    capsuleOverride = false;	// a shape set by hand replaces the override (a movement component sets it again)
    bodyShape = _shape;
    builtScale = GetScale();
    return true;
}

b2Vec2 Krampus::PhysicsComponent::ToBody(const FVector2& _local) const
{
    const float _radians = static_cast<float>(shapeAngle) * 3.14159265f / 180.f;
    const float _c = std::cos(_radians), _s = std::sin(_radians);
    const float _x = (_local.x * _c - _local.y * _s + shapeOffset.x) * builtScale.x;
    const float _y = (_local.x * _s + _local.y * _c + shapeOffset.y) * builtScale.y;
    return b2Vec2(_x / PX_TO_M, _y / PX_TO_M);
}

void Krampus::PhysicsComponent::MakeCircle(const Float& _radius)
{
    if (!BeginShape(BodyShape::Circle)) return;
    debugRadius = _radius;
    b2Circle _circle = { ToBody(FVector2()), 0.f };
    const float _scale = std::max(std::abs(builtScale.x), std::abs(builtScale.y));	// like the sprite's outline
    _circle.radius = std::max(0.5f, static_cast<float>(_radius) * _scale) / PX_TO_M;
    b2ShapeDef _shape = ShapeDef();
    AddShape(b2CreateCircleShape(bodyId, &_shape, &_circle));
    b2Body_ApplyMassFromShapes(bodyId);
}

void Krampus::PhysicsComponent::MakeRectangle(const FVector2& _size)
{
    if (!BeginShape(BodyShape::Box)) return;
    debugSize = _size;
    const FVector2 _scaled = FVector2(std::max(1.f, _size.x * std::abs(builtScale.x)), std::max(1.f, _size.y * std::abs(builtScale.y)));
    // The rounding is added around the box by box2d: the box is made smaller by it, so the whole keeps its size.
    const float _radius = std::clamp(static_cast<float>(cornerRadius) * std::min(std::abs(builtScale.x), std::abs(builtScale.y)), 0.f, std::min(_scaled.x, _scaled.y) * 0.5f - 0.5f);
    const float _radians = static_cast<float>(shapeAngle) * 3.14159265f / 180.f;
    b2Polygon _polygon = b2MakeOffsetRoundedBox((_scaled.x * 0.5f - _radius) / PX_TO_M, (_scaled.y * 0.5f - _radius) / PX_TO_M, ToBody(FVector2()),
        b2MakeRot(_radians), _radius / PX_TO_M);
    b2ShapeDef _shape = ShapeDef();
    AddShape(b2CreatePolygonShape(bodyId, &_shape, &_polygon));
    b2Body_ApplyMassFromShapes(bodyId);
}

void Krampus::PhysicsComponent::MakePolygon(const std::string& _shapeName)
{
    if (!BeginShape(BodyShape::Polygon)) return;
    polygonName = _shapeName.empty() ? std::string(ShapeAssets::DEFAULT_NAME) : _shapeName;

    // box2d takes convex polygons of at most B2_MAX_POLYGON_VERTICES points: a concave shape becomes several of them on the body.
    const Polygon2D& _polygon = ShapeAssets::Get(polygonName);
    debugSize = _polygon.Bounds().GetSize();
    b2ShapeDef _shape = ShapeDef();
    for (const std::vector<FVector2>& _part : _polygon.ConvexParts(B2_MAX_POLYGON_VERTICES))
    {
        // Scaled like the sprite (a convex piece stays convex, even mirrored by a negative scale).
        std::vector<b2Vec2> _points;
        for (const FVector2& _point : _part) _points.push_back(ToBody(_point));
        const b2Hull _hull = b2ComputeHull(_points.data(), static_cast<int>(_points.size()));
        if (_hull.count < 3) continue;	// a sliver too thin for box2d
        const b2Polygon _box2dPolygon = b2MakePolygon(&_hull, 0.f);
        AddShape(b2CreatePolygonShape(bodyId, &_shape, &_box2dPolygon));
    }
    if (shapeIds.empty())
    {
        LOG_WARNING("PhysicsComponent: the shape \"" + polygonName + "\" gave box2d nothing it can use (too small or flat?): a box is used");
        MakeRectangle(FVector2(std::max(1.f, static_cast<float>(debugSize.x)), std::max(1.f, static_cast<float>(debugSize.y))));
        return;
    }
    b2Body_ApplyMassFromShapes(bodyId);
}

void Krampus::PhysicsComponent::MakeCapsuleShape(const FVector2& _size)
{
    if (!BeginShape(BodyShape::Capsule)) return;
    debugSize = FVector2(std::max(1.f, static_cast<float>(_size.x)), std::max(1.f, static_cast<float>(_size.y)));
    // The round ends on the short sides: a tall box gives a standing capsule. Same width and height: a circle.
    const bool _tall = debugSize.y >= debugSize.x;
    const float _radius = static_cast<float>(_tall ? debugSize.x : debugSize.y) * 0.5f;
    const float _half = std::max(0.f, static_cast<float>(_tall ? debugSize.y : debugSize.x) * 0.5f - _radius);
    const FVector2 _axis = _tall ? FVector2(0.f, _half) : FVector2(_half, 0.f);
    const float _scale = _tall ? std::abs(builtScale.x) : std::abs(builtScale.y);
    b2ShapeDef _shape = ShapeDef();
    if (_half < 0.01f)
    {
        b2Circle _circle = { ToBody(FVector2()), std::max(0.5f, _radius * _scale) / PX_TO_M };
        AddShape(b2CreateCircleShape(bodyId, &_shape, &_circle));
    }
    else
    {
        b2Capsule _capsule = { ToBody(FVector2() - _axis), ToBody(_axis), std::max(0.5f, _radius * _scale) / PX_TO_M };
        AddShape(b2CreateCapsuleShape(bodyId, &_shape, &_capsule));
    }
    b2Body_ApplyMassFromShapes(bodyId);
}

void Krampus::PhysicsComponent::MakeSegment(const Float& _length)
{
    if (!BeginShape(BodyShape::Segment)) return;
    debugSize = FVector2(std::max(1.f, static_cast<float>(_length)), 0.f);
    const FVector2 _half(debugSize.x * 0.5f, 0.f);
    b2Segment _segment = { ToBody(FVector2() - _half), ToBody(_half) };
    b2ShapeDef _shape = ShapeDef();
    AddShape(b2CreateSegmentShape(bodyId, &_shape, &_segment));
    b2Body_ApplyMassFromShapes(bodyId);
}

void Krampus::PhysicsComponent::MakeChain(const std::string& _shapeName)
{
    if (!BeginShape(BodyShape::Chain)) return;
    polygonName = _shapeName.empty() ? std::string(ShapeAssets::DEFAULT_NAME) : _shapeName;
    const Polygon2D& _polygon = ShapeAssets::Get(polygonName);
    debugSize = _polygon.Bounds().GetSize();
    if (trigger) LOG_WARNING("PhysicsComponent: \"" + GetOwner()->GetName() + "\" is a chain: box2d cannot make a chain a trigger, it collides");

    std::vector<b2Vec2> _points;
    for (const FVector2& _point : _polygon.points) _points.push_back(ToBody(_point));
    // box2d collides on the right of each segment: counterclockwise (in box2d's axes), a loop collides on its outside.
    float _area = 0.f;
    for (size_t _i = 0; _i < _points.size(); ++_i) _area += b2Cross(_points[_i], _points[(_i + 1) % _points.size()]);
    if ((chainLoop && _area < 0.f) != chainFlip) std::reverse(_points.begin(), _points.end());
    if (_points.size() < 3)
    {
        LOG_WARNING("PhysicsComponent: the shape \"" + polygonName + "\" has less than 3 points: no chain, a box is used");
        MakeRectangle(FVector2(std::max(1.f, static_cast<float>(debugSize.x)), std::max(1.f, static_cast<float>(debugSize.y))));
        return;
    }
    if (chainLoop)
        while (_points.size() < 4) _points.insert(_points.end(), b2Lerp(_points.back(), _points.front(), 0.5f));	// box2d needs 4 points
    else
    {
        // The first and last points of an open chain are only guides for box2d (no collision): one more at each end, straight on.
        _points.insert(_points.begin(), b2Sub(b2MulSV(2.f, _points[0]), _points[1]));
        _points.push_back(b2Sub(b2MulSV(2.f, _points.back()), _points[_points.size() - 2]));
    }

    b2ChainDef _chain = b2DefaultChainDef();
    _chain.userData = this;
    _chain.points = _points.data();
    _chain.count = static_cast<int>(_points.size());
    _chain.materials = &material;
    _chain.materialCount = 1;
    _chain.filter = filter;
    _chain.isLoop = chainLoop;
    _chain.enableSensorEvents = true;
    chainId = b2CreateChain(bodyId, &_chain);
    if (!b2Chain_IsValid(chainId)) { LOG_ERROR("PhysicsComponent: box2d could not make the chain of \"" + GetOwner()->GetName() + "\""); return; }

    std::vector<b2ShapeId> _segments(static_cast<size_t>(b2Chain_GetSegmentCount(chainId)));
    b2Chain_GetSegments(chainId, _segments.data(), static_cast<int>(_segments.size()));
    for (const b2ShapeId _segment : _segments)
    {
        b2Shape_EnablePreSolveEvents(_segment, oneWay);
        b2Shape_EnableContactEvents(_segment, true);
        b2Shape_EnableHitEvents(_segment, hitEvents);
        AddShape(_segment);
    }
    b2Body_ApplyMassFromShapes(bodyId);
}

void Krampus::PhysicsComponent::SetShapeBox(const FVector2& _size)
{
    matchSprite = false;
    MakeRectangle(_size);
}

void Krampus::PhysicsComponent::SetShapeCircle(const Float& _radius)
{
    matchSprite = false;
    MakeCircle(_radius);
}

void Krampus::PhysicsComponent::SetShapePolygon(const std::string& _shapeName)
{
    matchSprite = false;
    MakePolygon(_shapeName);
}

void Krampus::PhysicsComponent::SetShapeCapsule(const FVector2& _size)
{
    matchSprite = false;
    MakeCapsuleShape(_size);
}

void Krampus::PhysicsComponent::SetShapeSegment(const Float& _length)
{
    matchSprite = false;
    MakeSegment(_length);
}

void Krampus::PhysicsComponent::SetShapeChain(const std::string& _shapeName)
{
    matchSprite = false;
    MakeChain(_shapeName);
}

void Krampus::PhysicsComponent::SetShapeType(const ShapeType& _type)
{
    SetBodyShape(_type == ShapeType::Circle ? BodyShape::Circle : (_type == ShapeType::Polygon ? BodyShape::Polygon : BodyShape::Box));
}

void Krampus::PhysicsComponent::SetBodyShape(const BodyShape& _shape)
{
    if (_shape == bodyShape) return;
    matchSprite = false;
    const FVector2 _oldSize = bodyShape == BodyShape::Circle ? FVector2(debugRadius * 2.f, debugRadius * 2.f)
        : FVector2(std::max(1.f, static_cast<float>(debugSize.x)), std::max(1.f, static_cast<float>(bodyShape == BodyShape::Segment ? debugSize.x : debugSize.y)));
    switch (_shape)
    {
    case BodyShape::Box:		MakeRectangle(_oldSize); break;
    case BodyShape::Circle:		MakeCircle(std::max(1.f, std::min(_oldSize.x, _oldSize.y) * 0.5f)); break;
    case BodyShape::Polygon:	MakePolygon(polygonName); break;
    case BodyShape::Capsule:	MakeCapsuleShape(_oldSize); break;
    case BodyShape::Segment:	MakeSegment(_oldSize.x); break;
    case BodyShape::Chain:		MakeChain(polygonName); break;
    }
}

Krampus::ShapeType Krampus::PhysicsComponent::GetShapeType() const
{
    if (bodyShape == BodyShape::Circle) return ShapeType::Circle;
    if (bodyShape == BodyShape::Polygon || bodyShape == BodyShape::Chain) return ShapeType::Polygon;
    return ShapeType::Rectangle;
}

void Krampus::PhysicsComponent::SetChainLoop(const bool& _loop)
{
    if (_loop == chainLoop) return;
    chainLoop = _loop;
    if (bodyShape == BodyShape::Chain && !capsuleOverride) Rebuild();
}

void Krampus::PhysicsComponent::SetChainFlip(const bool& _flip)
{
    if (_flip == chainFlip) return;
    chainFlip = _flip;
    if (bodyShape == BodyShape::Chain && !capsuleOverride) Rebuild();
}

void Krampus::PhysicsComponent::SetShapeOffset(const FVector2& _offset)
{
    if (_offset == shapeOffset) return;
    shapeOffset = _offset;
    if (!capsuleOverride) Rebuild();
}

void Krampus::PhysicsComponent::SetShapeAngle(const Float& _degrees)
{
    if (static_cast<float>(_degrees) == static_cast<float>(shapeAngle)) return;
    shapeAngle = _degrees;
    if (!capsuleOverride) Rebuild();
}

void Krampus::PhysicsComponent::SetCornerRadius(const Float& _radius)
{
    const Float _clamped = std::max(0.f, static_cast<float>(_radius));
    if (static_cast<float>(_clamped) == static_cast<float>(cornerRadius)) return;
    cornerRadius = _clamped;
    if (bodyShape == BodyShape::Box && !capsuleOverride) Rebuild();
}

void Krampus::PhysicsComponent::DrawDebug()
{
#ifdef DEBUG
	if (!b2Body_IsValid(bodyId)) return;
	SyncWithSprite();	// the editor does not tick the level: the outline follows the sprite there too

	// The shapes as box2d has them (it is what collides), not where the actor is drawn: every kind, the capsule of a movement too.
	const b2Transform _transform = b2Body_GetTransform(bodyId);
	const auto _world = [&](const b2Vec2& _point) { const b2Vec2 _p = b2TransformPoint(_transform, _point); return FVector2(_p.x, _p.y) * PX_TO_M; };
	const auto _capsule = [&](const b2Vec2& _a, const b2Vec2& _b, const float _radius)
	{
		Debug::DrawDebugCircle(GetLevel(), _world(_a), _radius * PX_TO_M, 20, Color::Cyan());
		Debug::DrawDebugCircle(GetLevel(), _world(_b), _radius * PX_TO_M, 20, Color::Cyan());
		const b2Vec2 _side = b2MulSV(_radius, b2LeftPerp(b2Normalize(b2Sub(_b, _a))));
		Debug::DrawDebugSegment(GetLevel(), _world(b2Add(_a, _side)), _world(b2Add(_b, _side)), Color::Cyan());
		Debug::DrawDebugSegment(GetLevel(), _world(b2Sub(_a, _side)), _world(b2Sub(_b, _side)), Color::Cyan());
	};
	for (const b2ShapeId _shape : shapeIds)
	{
		if (!b2Shape_IsValid(_shape)) continue;
		switch (b2Shape_GetType(_shape))
		{
		case b2_circleShape:
		{
			const b2Circle _circle = b2Shape_GetCircle(_shape);
			Debug::DrawDebugCircle(GetLevel(), _world(_circle.center), _circle.radius * PX_TO_M, 20, Color::Cyan());
			break;
		}
		case b2_capsuleShape:
		{
			const b2Capsule _c = b2Shape_GetCapsule(_shape);
			_capsule(_c.center1, _c.center2, _c.radius);
			break;
		}
		case b2_polygonShape:	// a rounded box: its points pushed out by the rounding (the corners drawn square)
		{
			const b2Polygon _polygon = b2Shape_GetPolygon(_shape);
			std::vector<FVector2> _points;
			for (int _i = 0; _i < _polygon.count; ++_i) _points.push_back(_world(b2MulAdd(_polygon.vertices[_i], _polygon.radius, _polygon.normals[_i])));
			Debug::DrawDebugPolygon(GetLevel(), _points, Color::Cyan());
			break;
		}
		case b2_segmentShape:
		{
			const b2Segment _segment = b2Shape_GetSegment(_shape);
			Debug::DrawDebugSegment(GetLevel(), _world(_segment.point1), _world(_segment.point2), Color::Cyan());
			break;
		}
		case b2_chainSegmentShape:	// with a tick on the side that collides
		{
			const b2Segment _segment = b2Shape_GetChainSegment(_shape).segment;
			const FVector2 _a = _world(_segment.point1), _b = _world(_segment.point2);
			Debug::DrawDebugSegment(GetLevel(), _a, _b, Color::Cyan());
			const b2Vec2 _normal = b2RightPerp(b2Normalize(b2Sub(_segment.point2, _segment.point1)));
			const b2Vec2 _turned = b2RotateVector(_transform.q, _normal);
			const FVector2 _middle = (_a + _b) * 0.5f;
			Debug::DrawDebugSegment(GetLevel(), _middle, _middle + FVector2(_turned.x, _turned.y) * 10.f, Color::Cyan());
			break;
		}
		default: break;
		}
	}

	// Center of mass: a yellow cross in a circle (it moves with SetMassData, and is off the middle for an uneven polygon).
	const FVector2 _mass = GetWorldCenterOfMass();
	Debug::DrawDebugCircle(GetLevel(), _mass, 6.f, 16, Color::Yellow());
	Debug::DrawDebugSegment(GetLevel(), _mass - FVector2(9.f, 0.f), _mass + FVector2(9.f, 0.f), Color::Yellow());
	Debug::DrawDebugSegment(GetLevel(), _mass - FVector2(0.f, 9.f), _mass + FVector2(0.f, 9.f), Color::Yellow());
#endif
}
