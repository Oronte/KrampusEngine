#include "TestFramework.h"
#include "Skeletal/SkeletonInstance.h"
#include <SFML/Graphics/Image.hpp>
#include <SFML/Graphics/RenderTexture.hpp>
#include <SFML/Graphics/Texture.hpp>

using namespace Krampus;

namespace
{
	constexpr float EPS = 1e-3f;

	BoneTransform At(float _x, float _y, float _rot = 0.f)
	{
		BoneTransform _t;
		_t.position = FVector2(_x, _y);
		_t.rotation = _rot;
		return _t;
	}

	RegionAttachment Region(const std::string& _name, const std::string& _texture, float _w = 10.f, float _h = 20.f)
	{
		RegionAttachment _r;
		_r.name = _name;
		_r.texture = _texture;
		_r.w = _w;
		_r.h = _h;
		return _r;
	}

	// Root -> Body -> Arm; slots Body (behind) and Arm (front); skins default (body, arm), Knight (arm only), Gold (body only).
	SkeletonAsset Character()
	{
		SkeletonAsset _s;
		const int _root = _s.AddBone("Root", -1, {});
		const int _body = _s.AddBone("Body", _root, At(0, 0));
		const int _arm = _s.AddBone("Arm", _body, At(100, 0, 90));
		const int _bodySlot = _s.AddSlot("Body", _body, "Body");
		const int _armSlot = _s.AddSlot("Arm", _arm, "Arm");
		const int _default = _s.AddSkin(SkeletonAsset::DEFAULT_SKIN);
		const int _knight = _s.AddSkin("Knight");
		const int _gold = _s.AddSkin("Gold");
		_s.SetRegion(_default, _bodySlot, Region("Body", "Body.png"));
		_s.SetRegion(_default, _armSlot, Region("Arm", "Arm.png"));
		_s.SetRegion(_knight, _armSlot, Region("Arm", "KnightArm.png"));
		_s.SetRegion(_gold, _bodySlot, Region("Body", "GoldBody.png"));
		return _s;
	}

	SkeletonInstance Instance(const SkeletonAsset& _s)
	{
		SkeletonInstance _instance;
		_instance.SetAsset(std::make_shared<SkeletonAsset>(_s));
		_instance.UpdateWorld({});
		return _instance;
	}
}

// ---- Asset: slots and skins

TEST(SkeletonSlots_MoveSlotKeepsSkinEntries)
{
	SkeletonAsset _s = Character();
	CHECK(_s.Validate());
	CHECK(_s.MoveSlot(1, 0));		// Arm behind Body
	CHECK(_s.slots[0].name == "Arm" && _s.slots[1].name == "Body");
	CHECK(_s.FindRegion(_s.FindSkin("default"), 0, "Arm") != nullptr);
	CHECK(_s.FindRegion(_s.FindSkin("default"), 1, "Body") != nullptr);
	CHECK(_s.FindRegion(_s.FindSkin("Knight"), 0, "Arm")->texture == "KnightArm.png");
	CHECK(_s.Validate());
}

TEST(SkeletonSlots_RemovingABoneRemovesItsSlotsAndEntries)
{
	SkeletonAsset _s = Character();
	CHECK(_s.RemoveBone(_s.FindBone("Arm")));
	CHECK(_s.slots.size() == 1 && _s.slots[0].name == "Body");
	CHECK(_s.skins[_s.FindSkin("Knight")].entries.empty());
	CHECK(_s.skins[_s.FindSkin("default")].entries.size() == 1);
	CHECK(_s.Validate());

	SkeletonAsset _t = Character();
	CHECK(_t.RemoveSlot(0));		// Body slot: Arm becomes slot 0, entries follow
	CHECK(_t.FindRegion(_t.FindSkin("default"), 0, "Arm") != nullptr);
	CHECK(_t.skins[_t.FindSkin("Gold")].entries.empty());
	CHECK(_t.Validate());
}

TEST(SkeletonSlots_SkinOperations)
{
	SkeletonAsset _s = Character();
	const int _copy = _s.DuplicateSkin(_s.FindSkin("Knight"), "Knight");
	CHECK(_s.skins[_copy].name == "Knight_2");
	CHECK(_s.skins[_copy].entries.size() == 1);
	CHECK(!_s.RenameSkin(_copy, "Gold"));
	CHECK(_s.RenameSkin(_copy, "Paladin"));
	CHECK(_s.SetRegion(_copy, 1, Region("Arm", "PaladinArm.png")));		// same name on the slot: replaced
	CHECK(_s.skins[_copy].entries.size() == 1 && _s.skins[_copy].entries[0].region.texture == "PaladinArm.png");
	CHECK(!_s.SetRegion(_copy, 9, Region("Arm", "x.png")));
	CHECK(!_s.SetRegion(_copy, 1, Region("", "x.png")));
	CHECK(_s.RemoveSkin(_copy));
	CHECK(_s.FindSkin("Paladin") == -1);
	CHECK(_s.Validate());
}

TEST(SkeletonSlots_EncodeDecodeRoundTrip)
{
	SkeletonAsset _s = Character();
	_s.slots[1].blend = SlotBlend::Additive;
	_s.slots[1].color = 0x80FF40C0;
	RegionAttachment _r = Region("Sword", "Weapons/Sword Big.png", 0.f, 0.f);	// whole texture, a space in the path
	_r.local = At(3.5f, -2.f, 45.f);
	_r.pivot = FVector2(0.1f, 0.9f);
	_r.color = 0x11223344;
	CHECK(_s.SetRegion(_s.FindSkin("Knight"), 1, _r));

	SkeletonAsset _read;
	std::vector<std::string> _errors;
	CHECK(SkeletonAsset::Decode(_s.Encode(), _read, &_errors));
	CHECK(_errors.empty());
	CHECK(_read.slots.size() == 2 && _read.skins.size() == 3);
	CHECK(_read.slots[1].blend == SlotBlend::Additive && _read.slots[1].color == 0x80FF40C0 && _read.slots[1].attachment == "Arm");
	const RegionAttachment* _sword = _read.FindRegion(_read.FindSkin("Knight"), 1, "Sword");
	CHECK(_sword != nullptr);
	if (_sword)
	{
		CHECK(_sword->texture == "Weapons/Sword Big.png");
		CHECK(_sword->w == 0.f && _sword->pivot.y == 0.9f && _sword->color == 0x11223344);
		CHECK(_sword->local.rotation == 45.f);
	}
	CHECK(_read.Encode() == _s.Encode());		// stable: saving what was read changes nothing
}

TEST(SkeletonSlots_DecodeRefusesRegionOfUnknownSlot)
{
	SkeletonAsset _s = Character();
	std::string _text = _s.Encode() + "region = default | 999 | Ghost | g.png | 0 0 1 1 | 0 0 0 1 1 0 | 0.5 0.5 | FFFFFFFF\n";
	SkeletonAsset _read;
	std::vector<std::string> _errors;
	CHECK(!SkeletonAsset::Decode(_text, _read, &_errors));
	CHECK(!_errors.empty() && _read.slots.empty());
}

// ---- Instance

TEST(SkeletonInstance_SkinLookupOrder)
{
	const SkeletonAsset _s = Character();
	SkeletonInstance _i = Instance(_s);
	CHECK(_i.GetRegion(0)->texture == "Body.png");		// only default
	CHECK(_i.GetRegion(1)->texture == "Arm.png");

	std::vector<std::string> _unknown;
	_i.SetSkins({ "Knight", "Gold", "Nope" }, &_unknown);
	CHECK(_unknown.size() == 1 && _unknown[0] == "Nope");
	CHECK(_i.GetRegion(0)->texture == "GoldBody.png");		// Gold has it
	CHECK(_i.GetRegion(1)->texture == "KnightArm.png");	// Gold has no arm: Knight, before default

	CHECK(_i.SetAttachment(1, ""));
	CHECK(_i.GetRegion(1) == nullptr);
	CHECK(_i.SetAttachment(1, "Missing"));
	CHECK(_i.GetRegion(1) == nullptr);
	CHECK(!_i.SetAttachment(5, "Arm"));
	_i.ResetSlots();
	CHECK(_i.GetRegion(1)->texture == "KnightArm.png");
}

TEST(SkeletonInstance_InstancesDoNotShareState)
{
	auto _asset = std::make_shared<SkeletonAsset>(Character());
	const std::string _before = _asset->Encode();
	SkeletonInstance _a, _b;
	_a.SetAsset(_asset);
	_b.SetAsset(_asset);
	_a.GetPose()[1].rotation = 77.f;
	_a.SetSkins({ "Knight" });
	_a.SetAttachment(0, "");
	CHECK(_b.GetPose()[1].rotation == 0.f);
	CHECK(_b.GetRegion(1)->texture == "Arm.png");
	CHECK(_b.GetRegion(0) != nullptr);
	CHECK(_asset->Encode() == _before);
}

TEST(SkeletonInstance_VerticesFollowBonesAndDrawOrder)
{
	SkeletonAsset _s = Character();
	SkeletonInstance _i = Instance(_s);
	std::vector<sf::Vertex> _v;
	std::vector<SkeletonInstance::Batch> _batches;
	_i.BuildVertices(_v, _batches, {});
	CHECK(_v.size() == 12 && _batches.size() == 2);
	CHECK(_batches[0].texture == "Body.png" && _batches[1].texture == "Arm.png");

	// Arm bone at (100, 0) turned 90: its 10x20 region centered on it, turned: x spans 100 +- 10, y spans -5..5.
	float _minX = 1e9f, _maxX = -1e9f, _minY = 1e9f, _maxY = -1e9f;
	for (size_t _k = _batches[1].first; _k < _batches[1].first + _batches[1].count; ++_k)
	{
		_minX = std::min(_minX, _v[_k].position.x); _maxX = std::max(_maxX, _v[_k].position.x);
		_minY = std::min(_minY, _v[_k].position.y); _maxY = std::max(_maxY, _v[_k].position.y);
	}
	CHECK_NEAR(_minX, 90.f, EPS);
	CHECK_NEAR(_maxX, 110.f, EPS);
	CHECK_NEAR(_minY, -5.f, EPS);
	CHECK_NEAR(_maxY, 5.f, EPS);
	CHECK_NEAR(_v[_batches[1].first].texCoords.x, 0.f, EPS);

	// Arm behind the body now: the order of the batches follows, the bones do not change.
	_i.GetDrawOrder() = { 1, 0 };
	_i.BuildVertices(_v, _batches, {});
	CHECK(_batches.size() == 2 && _batches[0].texture == "Arm.png");
}

TEST(SkeletonInstance_BatchesMergeAndColorsMultiply)
{
	SkeletonAsset _s = Character();
	_s.skins[0].entries[1].region.texture = "Body.png";		// both slots on one texture: one batch
	_s.slots[1].color = 0xFF000080;							// red, half transparent
	SkeletonInstance _i = Instance(_s);
	CHECK(_i.SetSlotColor(1, 0x00FF00FF));					// times green: black, alpha kept
	std::vector<sf::Vertex> _v;
	std::vector<SkeletonInstance::Batch> _batches;
	_i.BuildVertices(_v, _batches, {});
	CHECK(_batches.size() == 1 && _batches[0].count == 12);
	CHECK(_v[6].color == sf::Color(0, 0, 0, 128));

	_i.SetSlotColor(1, 0xFFFFFF00);							// fully transparent: not drawn
	_i.BuildVertices(_v, _batches, {});
	CHECK(_v.size() == 6);
	CHECK(MultiplyColor(0xFFFFFFFF, 0x12345678) == 0x12345678);
}

TEST(SkeletonInstance_WholeTextureRegions)
{
	SkeletonAsset _s = Character();
	_s.skins[0].entries[0].region.w = 0.f;		// whole Body.png
	SkeletonInstance _i = Instance(_s);
	std::vector<sf::Vertex> _v;
	std::vector<SkeletonInstance::Batch> _batches;
	_i.BuildVertices(_v, _batches, {});			// size unknown: skipped
	CHECK(_v.size() == 6);
	_i.BuildVertices(_v, _batches, [](const std::string& _t) { return _t == "Body.png" ? FVector2(64.f, 32.f) : FVector2(0.f, 0.f); });
	CHECK(_v.size() == 12);
	CHECK_NEAR(_v[2].texCoords.x, 64.f, EPS);
	CHECK_NEAR(_v[2].texCoords.y, 32.f, EPS);
}

TEST(SkeletonInstance_DrawsRealPixels)
{
	// The whole path to the GPU: a 4x4 red texture on the Arm bone, drawn into an offscreen target, read back.
	sf::RenderTexture _target;
	if (!_target.resize({ 200, 100 }))
	{
		std::printf("    (skipped: no OpenGL context for a render texture)\n");
		return;
	}
	sf::Image _red({ 4, 4 }, sf::Color::Red);
	sf::Texture _texture;
	CHECK(_texture.loadFromImage(_red));

	SkeletonAsset _s = Character();
	_s.skins[0].entries[1].region.w = 0.f;		// whole texture
	_s.skins[0].entries[1].region.local.scale = FVector2(5.f, 5.f);	// 20x20 pixels
	SkeletonInstance _i = Instance(_s);
	_i.SetAttachment(0, "");
	BoneTransform _place;
	_place.position = FVector2(0.f, 50.f);
	_i.UpdateWorld(Affine2D::FromBone(_place));	// arm at (100, 50)
	std::vector<sf::Vertex> _v;
	std::vector<SkeletonInstance::Batch> _batches;
	_i.BuildVertices(_v, _batches, [](const std::string&) { return FVector2(4.f, 4.f); });
	CHECK(_batches.size() == 1);

	_target.clear(sf::Color::Black);
	sf::RenderStates _states;
	_states.texture = &_texture;
	if (!_batches.empty()) _target.draw(_v.data() + _batches[0].first, _batches[0].count, sf::PrimitiveType::Triangles, _states);
	_target.display();
	const sf::Image _out = _target.getTexture().copyToImage();
	CHECK(_out.getPixel({ 100, 50 }) == sf::Color::Red);	// center of the region
	CHECK(_out.getPixel({ 108, 58 }) == sf::Color::Red);	// inside (20x20)
	CHECK(_out.getPixel({ 115, 50 }) == sf::Color::Black);	// outside
	CHECK(_out.getPixel({ 10, 10 }) == sf::Color::Black);
}
