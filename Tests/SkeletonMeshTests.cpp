#include "TestFramework.h"
#include "Skeletal/SkeletonInstance.h"
#include <SFML/Graphics/Image.hpp>
#include <cmath>

using namespace Krampus;

namespace
{
	constexpr float EPS = 1e-3f;

	bool Near(FVector2 _a, FVector2 _b, float _eps = EPS) { return std::abs(_a.x - _b.x) < _eps && std::abs(_a.y - _b.y) < _eps; }

	BoneTransform At(float _x, float _y, float _rot = 0.f)
	{
		BoneTransform _t;
		_t.position = FVector2(_x, _y);
		_t.rotation = _rot;
		return _t;
	}

	// Root -> Body (length 100 along X) -> Arm (at the end of Body, turned 90 degrees, length 50); LegL is added before Arm so
	// removing it moves Arm's index. One slot on Arm showing "Arm" (10 x 20, moved and turned on the bone).
	struct Rig
	{
		SkeletonAsset s;
		int root, body, leg, arm, slot, skin;
		Rig()
		{
			root = s.AddBone("Root", -1, {});
			body = s.AddBone("Body", root, At(0, 0), 100.f);
			leg = s.AddBone("LegL", root, At(0, 50), 30.f);
			arm = s.AddBone("Arm", body, At(100, 0, 90), 50.f);
			slot = s.AddSlot("Arm", arm, "Arm");
			skin = s.AddSkin(SkeletonAsset::DEFAULT_SKIN);
			RegionAttachment _r;
			_r.name = "Arm";
			_r.texture = "Arm.png";
			_r.x = 4.f; _r.y = 8.f; _r.w = 10.f; _r.h = 20.f;
			_r.local = At(25, 3, 30);
			s.SetRegion(skin, slot, _r);
		}
		RegionAttachment& Region() { return s.skins[skin].entries[0].region; }
	};

	SkeletonInstance Instance(const SkeletonAsset& _s)
	{
		SkeletonInstance _instance;
		_instance.SetAsset(std::make_shared<SkeletonAsset>(_s));
		_instance.UpdateWorld({});
		return _instance;
	}
}

TEST(Mesh_GridLooksLikeTheRegion)
{
	Rig _rig;
	const SkeletonInstance _plain = Instance(_rig.s);
	FVector2 _q[4];
	CHECK(_plain.RegionQuad(_rig.slot, {}, _q));

	_rig.Region().mesh = GridMesh(_rig.s, _rig.slot, _rig.Region(), {}, 2, 3);
	CHECK(_rig.Region().mesh.vertices.size() == 12);
	CHECK(_rig.Region().mesh.triangles.size() == 36);
	CHECK(_rig.s.Validate());
	const SkeletonInstance _meshed = Instance(_rig.s);
	std::vector<FVector2> _p;
	CHECK(_meshed.MeshPositions(_rig.slot, _p));
	// Vertex (column i, row j) sits at the same place of the picture as the plain rectangle (bilinear in the quad).
	for (size_t _k = 0; _k < _p.size(); ++_k)
	{
		const FVector2 _uv = _rig.Region().mesh.vertices[_k].uv;
		const FVector2 _expected(_q[0].x + (_q[1].x - _q[0].x) * _uv.x + (_q[3].x - _q[0].x) * _uv.y, _q[0].y + (_q[1].y - _q[0].y) * _uv.x + (_q[3].y - _q[0].y) * _uv.y);
		CHECK(Near(_p[_k], _expected));
	}
	// Drawn as triangles with the texture rectangle mapped by uv.
	std::vector<sf::Vertex> _v;
	std::vector<SkeletonInstance::Batch> _batches;
	_meshed.BuildVertices(_v, _batches, {});
	CHECK(_v.size() == 36);
	CHECK(_batches.size() == 1 && _batches[0].count == 36);
	const int _last = _rig.Region().mesh.triangles[2];		// first triangle's third vertex: (1, 1) of the first cell
	CHECK(std::abs(_v[2].texCoords.x - (4.f + 10.f * _rig.Region().mesh.vertices[_last].uv.x)) < EPS);
	CHECK(std::abs(_v[2].texCoords.y - (8.f + 20.f * _rig.Region().mesh.vertices[_last].uv.y)) < EPS);
}

TEST(Mesh_WithoutWeightsFollowsTheSlotBone)
{
	Rig _rig;
	_rig.Region().mesh = GridMesh(_rig.s, _rig.slot, _rig.Region(), {}, 1, 1);
	SkeletonInstance _i = Instance(_rig.s);
	_i.GetPose()[_rig.body].rotation = 40.f;
	_i.GetPose()[_rig.arm].rotation = 10.f;
	_i.UpdateWorld(Affine2D::Translation({ 7.f, -3.f }));
	FVector2 _q[4];
	std::vector<FVector2> _p;
	CHECK(_i.RegionQuad(_rig.slot, {}, _q));
	CHECK(_i.MeshPositions(_rig.slot, _p));
	CHECK(_p.size() == 4 && Near(_p[0], _q[0]) && Near(_p[1], _q[1]) && Near(_p[3], _q[3]) && Near(_p[2], _q[2]));
}

TEST(Mesh_WeightsBlendTheBones)
{
	Rig _rig;
	MeshData& _mesh = _rig.Region().mesh;
	_mesh.vertices = { { FVector2(100, 10), {}, { { _rig.body, 0.25f }, { _rig.arm, 0.75f } } }, { FVector2(0, 0), {}, {} }, { FVector2(1, 0), {}, {} } };
	_mesh.triangles = { 0, 1, 2 };
	CHECK(_rig.s.Validate());
	SkeletonInstance _i = Instance(_rig.s);
	_i.GetPose()[_rig.arm].rotation = 180.f;		// Arm turns from +Y to -X: (100, 10), 10 along Arm, goes to (90, 0)
	_i.UpdateWorld({});
	std::vector<FVector2> _p;
	CHECK(_i.MeshPositions(_rig.slot, _p));
	CHECK(Near(_p[0], FVector2(0.25f * 100.f + 0.75f * 90.f, 0.25f * 10.f)));
}

TEST(Mesh_IsSkinnedAgainstTheBindPose)
{
	Rig _rig;
	_rig.Region().mesh = GridMesh(_rig.s, _rig.slot, _rig.Region(), {}, 1, 1);
	const FVector2 _bound = _rig.Region().mesh.vertices[0].position;
	_rig.s.bones[_rig.arm].rest.position.x = 120.f;		// rest moved, bind kept: the picture moves with the bone
	std::vector<FVector2> _p;
	CHECK(Instance(_rig.s).MeshPositions(_rig.slot, _p));
	CHECK(Near(_p[0], FVector2(_bound.x + 20.f, _bound.y)));
	_rig.s.SaveBindPose();								// a new bind pose: the stored points are read against it
	CHECK(Instance(_rig.s).MeshPositions(_rig.slot, _p));
	CHECK(Near(_p[0], _bound));
}

TEST(Mesh_AutoWeightsFavorTheNearestBone)
{
	Rig _rig;
	MeshData _mesh;
	_mesh.vertices = { { FVector2(50, 2), {}, {} }, { FVector2(102, 40), {}, {} }, { FVector2(100, 0), {}, {} } };
	const int _bones[] = { _rig.body, _rig.arm, _rig.leg };
	AutoWeights(_rig.s, _mesh, _bones, 2);
	for (const MeshVertex& _v : _mesh.vertices)
	{
		CHECK(!_v.weights.empty() && _v.weights.size() <= 2);
		float _sum = 0.f;
		for (const BoneWeight& _w : _v.weights) _sum += _w.weight;
		CHECK(std::abs(_sum - 1.f) < EPS);
	}
	CHECK(_mesh.vertices[0].weights[0].bone == _rig.body && _mesh.vertices[0].weights[0].weight > 0.9f);
	CHECK(_mesh.vertices[1].weights[0].bone == _rig.arm && _mesh.vertices[1].weights[0].weight > 0.9f);
	// At the joint both bones are at distance 0: shared evenly.
	CHECK(std::abs(VertexWeight(_mesh.vertices[2], _rig.body, -1) - 0.5f) < EPS && std::abs(VertexWeight(_mesh.vertices[2], _rig.arm, -1) - 0.5f) < EPS);
}

TEST(Mesh_SetVertexWeightKeepsTheSum)
{
	MeshVertex _v;
	CHECK(VertexWeight(_v, 3, 3) == 1.f && VertexWeight(_v, 4, 3) == 0.f);
	SetVertexWeight(_v, 4, 0.3f, 3);
	CHECK(std::abs(VertexWeight(_v, 4, 3) - 0.3f) < EPS && std::abs(VertexWeight(_v, 3, 3) - 0.7f) < EPS);
	SetVertexWeight(_v, 5, 0.5f, 3);		// the others shrink in proportion
	CHECK(std::abs(VertexWeight(_v, 3, 3) - 0.35f) < EPS && std::abs(VertexWeight(_v, 4, 3) - 0.15f) < EPS);
	SetVertexWeight(_v, 3, 0.f, 3);
	CHECK(_v.weights.size() == 2 && std::abs(VertexWeight(_v, 5, 3) + VertexWeight(_v, 4, 3) - 1.f) < EPS);
	SetVertexWeight(_v, 4, 0.f, 3);
	CHECK(_v.weights.size() == 1 && VertexWeight(_v, 5, 3) == 1.f);
	SetVertexWeight(_v, 5, 0.2f, 3);		// the only bone keeps everything
	CHECK(VertexWeight(_v, 5, 3) == 1.f);
}

TEST(Mesh_FileRoundTripAndBrokenMeshes)
{
	Rig _rig;
	_rig.Region().mesh = GridMesh(_rig.s, _rig.slot, _rig.Region(), {}, 2, 1);
	const int _bones[] = { _rig.body, _rig.arm };
	AutoWeights(_rig.s, _rig.Region().mesh, _bones);
	_rig.Region().mesh.vertices[1].weights.clear();		// one vertex rigid
	const std::string _text = _rig.s.Encode();
	SkeletonAsset _back;
	std::vector<std::string> _errors;
	CHECK(SkeletonAsset::Decode(_text, _back, &_errors));
	CHECK(_errors.empty());
	// Decode puts the bones depth first (Arm before LegL here): the mesh line, by ids, is unchanged, and the file is then stable.
	const auto _meshLine = [](const std::string& _t) { const size_t _at = _t.find("mesh = "); return _t.substr(_at, _t.find('\n', _at) - _at); };
	CHECK(_meshLine(_back.Encode()) == _meshLine(_text));
	SkeletonAsset _again;
	CHECK(SkeletonAsset::Decode(_back.Encode(), _again) && _again.Encode() == _back.Encode());
	const MeshData& _mesh = _back.skins[0].entries[0].region.mesh;
	CHECK(_mesh.vertices.size() == 6 && _mesh.triangles.size() == 12 && _mesh.vertices[1].weights.empty());
	CHECK(_mesh.vertices[0].weights.size() == 2);

	SkeletonAsset _bad = _rig.s;
	_bad.skins[0].entries[0].region.mesh.triangles[0] = 99;
	CHECK(!_bad.Validate());
	_bad = _rig.s;
	_bad.skins[0].entries[0].region.mesh.vertices[0].weights = { { _rig.body, 0.7f } };		// sum is not 1
	CHECK(!_bad.Validate());
	_bad.skins[0].entries[0].region.mesh.vertices[0].weights = { { _rig.body, 0.5f }, { _rig.body, 0.5f } };		// same bone twice
	CHECK(!_bad.Validate());
	_bad.skins[0].entries[0].region.mesh.vertices[0].weights = { { 42, 1.f } };		// no such bone
	CHECK(!_bad.Validate());

	std::string _orphan = _text;
	_orphan.replace(_orphan.find("mesh = default | ") + 17, 0, "999");		// slot id that does not exist
	_errors.clear();
	CHECK(!SkeletonAsset::Decode(_orphan, _back, &_errors));
	CHECK(!_errors.empty() && _back.bones.empty());
	std::string _broken = _text;
	_broken.replace(_broken.find(" ; "), 3, " ; x ");
	CHECK(!SkeletonAsset::Decode(_broken, _back));
}

TEST(Mesh_WeightsFollowBoneRemoval)
{
	Rig _rig;
	MeshData& _mesh = _rig.Region().mesh;
	_mesh.vertices = { { FVector2(100, 10), {}, { { _rig.body, 0.5f }, { _rig.arm, 0.5f } } }, { FVector2(0, 0), {}, { { _rig.leg, 1.f } } },
		{ FVector2(1, 0), {}, { { _rig.arm, 1.f } } } };
	_mesh.triangles = { 0, 1, 2 };
	CHECK(_rig.s.RemoveBone(_rig.leg));		// Arm's index moves down by one
	const int _arm = _rig.s.FindBone("Arm"), _body = _rig.s.FindBone("Body");
	const MeshData& _after = _rig.s.skins[0].entries[0].region.mesh;
	CHECK(std::abs(VertexWeight(_after.vertices[0], _arm, -1) - 0.5f) < EPS && std::abs(VertexWeight(_after.vertices[0], _body, -1) - 0.5f) < EPS);
	CHECK(_after.vertices[1].weights.empty());		// all its weight was on the removed bone: follows the slot's bone
	CHECK(VertexWeight(_after.vertices[2], _arm, -1) == 1.f);
	CHECK(_rig.s.Validate());
	CHECK(_rig.s.RemoveBone(_rig.s.FindBone("Body")));		// Arm and its slot go with it
	CHECK(_rig.s.slots.empty() && _rig.s.Validate());
}

TEST(Mesh_GridCanFollowThePictureShape)
{
	Rig _rig;
	sf::Image _image({ 4, 4 }, sf::Color::Transparent);
	_image.setPixel({ 0, 0 }, sf::Color::White);
	_image.setPixel({ 1, 1 }, sf::Color::White);
	RegionAttachment _whole = _rig.Region();
	_whole.x = _whole.y = _whole.w = _whole.h = 0.f;		// the whole 4 x 4 texture
	const MeshData _mesh = GridMesh(_rig.s, _rig.slot, _whole, { 4.f, 4.f }, 2, 2, &_image);
	CHECK(_mesh.vertices.size() == 4 && _mesh.triangles.size() == 6);		// only the top-left cell
	for (const MeshVertex& _v : _mesh.vertices) CHECK(_v.uv.x <= 0.5f + EPS && _v.uv.y <= 0.5f + EPS);
	CHECK(GridMesh(_rig.s, _rig.slot, _whole, { 4.f, 4.f }, 2, 2).triangles.size() == 24);
	CHECK(GridMesh(_rig.s, _rig.slot, _whole, { 0.f, 0.f }, 2, 2).Empty());		// size unknown
	sf::Image _empty({ 4, 4 }, sf::Color::Transparent);
	CHECK(GridMesh(_rig.s, _rig.slot, _whole, { 4.f, 4.f }, 2, 2, &_empty).Empty());
}
