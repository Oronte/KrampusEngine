#include "TestFramework.h"
#include "Components/MovementBody.h"

using namespace Krampus;

namespace
{
	// A world without gravity with one static box, in pixels (center, half size).
	struct TestWorld
	{
		b2WorldId world;

		TestWorld() { b2WorldDef _def = b2DefaultWorldDef(); _def.gravity = { 0.f, 0.f }; world = b2CreateWorld(&_def); }
		~TestWorld() { b2DestroyWorld(world); }

		void AddBox(const FVector2& _center, const FVector2& _half)
		{
			b2BodyDef _bodyDef = b2DefaultBodyDef();
			_bodyDef.position = { _center.x / PX_TO_M, _center.y / PX_TO_M };
			const b2BodyId _body = b2CreateBody(world, &_bodyDef);
			const b2Polygon _box = b2MakeBox(_half.x / PX_TO_M, _half.y / PX_TO_M);
			const b2ShapeDef _shapeDef = b2DefaultShapeDef();
			b2CreatePolygonShape(_body, &_shapeDef, &_box);
		}
	};

	// A wall whose left face is at x = 90 px.
	MovementBody CircleNearWall(TestWorld& _test, const Float _radius)
	{
		_test.AddBox(FVector2(100.f, 0.f), FVector2(10.f, 100.f));
		MovementBody _body(_test.world, CollisionChannel::All);
		_body.radius = _radius;
		return _body;
	}
}

TEST(MovementBody_SweepStopsAtWall)
{
	TestWorld _test;
	const MovementBody _body = CircleNearWall(_test, 10.f);
	Float _fraction = 1.f;
	const RaycastHitInfo _hit = _body.Sweep(FVector2(0.f, 0.f), FVector2(200.f, 0.f), _fraction);
	CHECK(_hit.hit);
	CHECK_NEAR(_fraction, 0.4f, 0.01f);			// the circle's edge reaches x = 90 at center x = 80
	CHECK_NEAR(_hit.normal.x, -1.f, 1e-3f);
}

TEST(MovementBody_RayStopsAtFace)
{
	TestWorld _test;
	const MovementBody _body = CircleNearWall(_test, 10.f);
	Float _fraction = 1.f;
	CHECK(_body.Ray(FVector2(0.f, 0.f), FVector2(200.f, 0.f), _fraction).hit);
	CHECK_NEAR(_fraction, 0.45f, 0.01f);
}

TEST(MovementBody_CenterOffsetMovesTheShape)
{
	TestWorld _test;
	MovementBody _body = CircleNearWall(_test, 10.f);
	_body.centerOffset = FVector2(40.f, 0.f);
	Float _fraction = 1.f;
	CHECK(_body.Sweep(FVector2(0.f, 0.f), FVector2(200.f, 0.f), _fraction).hit);
	CHECK_NEAR(_fraction, 0.2f, 0.01f);			// center starts at x = 40
}

TEST(MovementBody_FindPenetration)
{
	TestWorld _test;
	const MovementBody _body = CircleNearWall(_test, 10.f);
	const MovementBody::Penetration _inside = _body.FindPenetration(FVector2(85.f, 0.f));
	CHECK(_inside.found);
	CHECK_NEAR(_inside.depth, 5.f, 0.1f);
	CHECK_NEAR(_inside.normal.x, -1.f, 1e-3f);
	CHECK(!_body.FindPenetration(FVector2(50.f, 0.f)).found);
}

TEST(MovementBody_LeavingAnOverlapIsNoHit)
{
	TestWorld _test;
	const MovementBody _body = CircleNearWall(_test, 10.f);
	Float _fraction = 1.f;
	CHECK(!_body.Sweep(FVector2(85.f, 0.f), FVector2(-50.f, 0.f), _fraction).hit);
	CHECK_NEAR(_fraction, 1.f, 1e-6f);
}

TEST(MovementBody_MinUpNormalSkipsWalls)
{
	TestWorld _test;
	MovementBody _body = CircleNearWall(_test, 10.f);
	_body.minUpNormal = 0.3f;	// a wheel: the wall's face (normal . up = 0) is not ground
	Float _fraction = 1.f;
	CHECK(!_body.Sweep(FVector2(0.f, 0.f), FVector2(200.f, 0.f), _fraction).hit);
}

TEST(MovementBody_ChannelsFilter)
{
	TestWorld _test;
	_test.AddBox(FVector2(100.f, 0.f), FVector2(10.f, 100.f));	// default shape: category 1 (Wall)
	const MovementBody _body(_test.world, CollisionChannel::Player);
	Float _fraction = 1.f;
	CHECK(!_body.Ray(FVector2(0.f, 0.f), FVector2(200.f, 0.f), _fraction).hit);
}
