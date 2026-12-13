#include "TestFramework.h"
#include "Skeletal/AnimationPlayback.h"
#include "Skeletal/PoseOps.h"
#include "Skeletal/SkeletonInstance.h"
#include "Components/SkeletalComponent.h"
#include "Actors/EmptyActor.h"
#include "GameFramework/Level.h"
#include "Core/ContentPath.h"
#include <filesystem>

using namespace Krampus;

namespace
{
	constexpr float EPS = 1e-3f;

	// Root(1) -> Arm(2); slot Hand(4) on Arm with attachments Open / Fist; slot Body(5) on Root.
	SkeletonAsset Rig()
	{
		SkeletonAsset _s;
		_s.AddBone("Root", -1, {});
		BoneTransform _arm;
		_arm.position = FVector2(10.f, 0.f);
		_arm.rotation = 30.f;
		_s.AddBone("Arm", 0, _arm, 50.f);
		const int _hand = _s.AddSlot("Hand", 1, "Open");
		const int _body = _s.AddSlot("Body", 0, "Body");
		const int _skin = _s.AddSkin(SkeletonAsset::DEFAULT_SKIN);
		RegionAttachment _r;
		_r.w = 4.f; _r.h = 4.f;
		for (const char* _name : { "Open", "Fist" }) { _r.name = _name; _r.texture = std::string(_name) + ".png"; _s.SetRegion(_skin, _hand, _r); }
		_r.name = "Body"; _r.texture = "Body.png";
		_s.SetRegion(_skin, _body, _r);
		return _s;
	}

	BoneTrack Track(std::uint32_t _bone, BoneChannel _channel, std::initializer_list<std::pair<float, float>> _keys, CurveInterp _interp = CurveInterp::Linear)
	{
		BoneTrack _t;
		_t.bone = _bone;
		_t.channel = _channel;
		for (const auto& [_time, _value] : _keys) _t.curve.AddKey(_time, _value, _interp);
		return _t;
	}

	std::shared_ptr<SkeletalAnimation> Events(float _duration, std::initializer_list<AnimationEvent> _events)
	{
		auto _a = std::make_shared<SkeletalAnimation>();
		_a->duration = _duration;
		_a->events = _events;
		_a->Sort();
		return _a;
	}

	AnimationEvent Notify(float _time, const char* _name) { AnimationEvent _e; _e.time = _time; _e.name = _name; return _e; }
	AnimationEvent State(float _time, float _duration, const char* _name) { AnimationEvent _e = Notify(_time, _name); _e.duration = _duration; return _e; }

	// "Name" for a notify, "+Name" / "-Name" for a state's Begin / End.
	std::vector<std::string> Names(const std::vector<FiredEvent>& _fired)
	{
		std::vector<std::string> _names;
		for (const FiredEvent& _f : _fired)
			_names.push_back((_f.kind == FiredEvent::Kind::Begin ? "+" : _f.kind == FiredEvent::Kind::End ? "-" : "") + _f.event->name);
		return _names;
	}

	using Strings = std::vector<std::string>;
}

// ---- Asset and sampling

TEST(SkeletalAnimation_EncodeDecodeRoundTrip)
{
	SkeletalAnimation _a;
	_a.skeleton = "Characters/Hero";
	_a.duration = 1.5f;
	_a.fps = 24.f;
	_a.boneTracks.push_back(Track(2, BoneChannel::Rotation, { { 0.f, 0.f }, { 1.f, 720.f } }, CurveInterp::Cubic));
	_a.attachmentTracks.push_back({ 4, { { 0.f, "Open" }, { 0.5f, "Fist" }, { 1.f, "" } } });
	_a.colorTracks.push_back({ 4, { { 0.f, 0xFF0000FF, true }, { 1.f, 0x0000FFFF, false } } });
	_a.drawOrder.keys.push_back({ 0.25f, { 5, 4 } });
	_a.events.push_back(State(0.2f, 0.3f, "Hitbox"));
	_a.events.push_back(Notify(0.1f, "Footstep"));
	_a.events.back().payload = "surface=grass";
	_a.Sort();
	CHECK(_a.Validate());

	SkeletalAnimation _read;
	std::vector<std::string> _errors;
	CHECK(SkeletalAnimation::Decode(_a.Encode(), _read, &_errors));
	CHECK(_errors.empty());
	CHECK(_read.Encode() == _a.Encode());
	CHECK(_read.boneTracks.size() == 1 && _read.boneTracks[0].curve == _a.boneTracks[0].curve);
	CHECK(_read.attachmentTracks[0].keys[2].name.empty());
	CHECK(_read.events[0].name == "Footstep" && _read.events[0].payload == "surface=grass");
}

TEST(SkeletalAnimation_DecodeRefusesBrokenFiles)
{
	for (const char* _text : { "duration = 0\n", "duration = 1\nkey = 0, 1, Linear, Auto, 0, 0\n", "duration = 1\ntrack = 1 | 9\n",
							   "duration = 1\nevent = 2 | 0 | Late | \n", "duration = 1\ntrack = 1 | 0\ntrack = 1 | 0\n", "version = 7\n" })
	{
		SkeletalAnimation _read;
		std::vector<std::string> _errors;
		CHECK(!SkeletalAnimation::Decode(_text, _read, &_errors));
		CHECK(!_errors.empty());
	}
}

TEST(SkeletalAnimation_SamplingKeepsTurnsAndRest)
{
	const SkeletonAsset _s = Rig();
	auto _a = std::make_shared<SkeletalAnimation>();
	_a->boneTracks.push_back(Track(2, BoneChannel::Rotation, { { 0.f, 0.f }, { 1.f, 720.f } }));
	AnimationBinding _b;
	_b.Bind(_a, &_s);
	CHECK(_b.missing == 0 && _b.bones.size() == 1);
	std::vector<BoneTransform> _pose;
	RestPose(_s, _pose);
	_b.SampleBones(0.5f, _pose);
	CHECK_NEAR(_pose[1].rotation, 360.f, EPS);		// half of two turns: a whole turn, not wrapped to 0
	CHECK_NEAR(_pose[1].position.x, 10.f, EPS);		// no track: rest value
	CHECK_NEAR(UnwrapNear(-170.f, 170.f), 190.f, EPS);
	CHECK_NEAR(UnwrapNear(725.f, 0.f), 5.f, EPS);

	_a->boneTracks.push_back(Track(99, BoneChannel::X, { { 0.f, 1.f } }));
	_b.Bind(_a, &_s);
	CHECK(_b.missing == 1);
}

TEST(SkeletalAnimation_SlotTracksAreStepsOrLinear)
{
	const SkeletonAsset _s = Rig();
	auto _a = std::make_shared<SkeletalAnimation>();
	_a->attachmentTracks.push_back({ _s.slots[0].id, { { 0.5f, "Fist" } } });
	_a->colorTracks.push_back({ _s.slots[0].id, { { 0.f, 0x000000FF, true }, { 1.f, 0xFF0000FF, true } } });
	_a->drawOrder.keys.push_back({ 0.5f, { _s.slots[1].id } });		// Body listed alone: Hand follows (setup order)
	SkeletonInstance _i;
	_i.SetAsset(std::make_shared<SkeletonAsset>(_s));
	AnimationBinding _b;
	_b.Bind(_a, _i.GetAsset());

	_b.ApplySlots(0.25f, _i);
	CHECK(_i.GetAttachment(0) == "Open");		// before the first key: setup attachment
	CHECK(_i.GetDrawOrder()[0] == 0);
	_b.ApplySlots(0.75f, _i);
	CHECK(_i.GetAttachment(0) == "Fist");		// a step, never in between
	CHECK(_i.GetDrawOrder()[0] == 1 && _i.GetDrawOrder()[1] == 0);

	std::vector<sf::Vertex> _v;
	std::vector<SkeletonInstance::Batch> _batches;
	_b.ApplySlots(0.5f, _i);
	_i.UpdateWorld({});
	_i.BuildVertices(_v, _batches, {});
	CHECK(_batches.size() == 2 && _batches[1].texture == "Fist.png");
	CHECK(_v[_batches[1].first].color == sf::Color(128, 0, 0, 255));		// half way from black to red
}

// ---- Playback

TEST(AnimationPlayback_ForwardLoopEvents)
{
	AnimationPlayback _p;
	std::vector<FiredEvent> _f;
	_p.Start(Events(1.f, { Notify(0.f, "A"), Notify(0.5f, "B"), Notify(1.f, "C") }), PlayMode::Loop, 0.f, _f);
	_p.Advance(0.25f, _f);
	CHECK(Names(_f) == Strings({ "A" }));		// the start time is included once
	_f.clear();
	_p.Advance(0.25f, _f);
	CHECK(Names(_f) == Strings({ "B" }));		// exactly on B: (from, to]
	_f.clear();
	_p.Advance(0.75f, _f);						// 0.5 -> 1.25: C, wrap, A
	CHECK(Names(_f) == Strings({ "C", "A" }));
	CHECK_NEAR(_p.GetTime(), 0.25f, EPS);
	_f.clear();
	_p.Advance(0.f, _f);
	CHECK(_f.empty());
}

TEST(AnimationPlayback_ReverseAndPingPong)
{
	AnimationPlayback _p;
	std::vector<FiredEvent> _f;
	_p.Start(Events(1.f, { Notify(0.2f, "A"), Notify(0.8f, "B") }), PlayMode::Loop, 1.f, _f);
	_p.speed = -1.f;
	_p.Advance(0.5f, _f);
	CHECK(Names(_f) == Strings({ "B" }));
	CHECK_NEAR(_p.GetTime(), 0.5f, EPS);
	_f.clear();
	_p.Advance(0.6f, _f);						// 0.5 -> -0.1: A, wrap to the end, nothing between 1 and 0.9
	CHECK(Names(_f) == Strings({ "A" }));
	CHECK_NEAR(_p.GetTime(), 0.9f, EPS);

	AnimationPlayback _pp;
	_f.clear();
	_pp.Start(Events(1.f, { Notify(1.f, "End"), Notify(0.5f, "Mid") }), PlayMode::PingPong, 0.f, _f);
	_pp.Advance(1.75f, _f);					// up to 1, back to 0.25
	CHECK(Names(_f) == Strings({ "Mid", "End", "Mid" }));	// the turning end fires once
	CHECK_NEAR(_pp.GetTime(), 0.25f, EPS);
	CHECK(_pp.GetDirection() == -1);
}

TEST(AnimationPlayback_OnceFinishes)
{
	AnimationPlayback _p;
	std::vector<FiredEvent> _f;
	_p.Start(Events(1.f, { Notify(1.f, "Last") }), PlayMode::Once, 0.f, _f);
	_p.Advance(5.f, _f);
	CHECK(Names(_f) == Strings({ "Last" }));
	CHECK(_p.IsFinished() && !_p.IsPlaying());
	CHECK_NEAR(_p.GetTime(), 1.f, EPS);
	CHECK_NEAR(_p.GetNormalizedTime(), 1.f, EPS);
	_f.clear();
	_p.Advance(1.f, _f);
	CHECK(_f.empty());
}

TEST(AnimationPlayback_FrameRateIndependent)
{
	// 120 small steps or 3 big ones: same time, same events.
	const auto _run = [](int _steps, float _dt)
	{
		AnimationPlayback _p;
		std::vector<FiredEvent> _f;
		_p.Start(Events(0.75f, { Notify(0.1f, "A"), Notify(0.6f, "B") }), PlayMode::Loop, 0.f, _f);
		for (int _i = 0; _i < _steps; ++_i) _p.Advance(_dt, _f);
		return std::make_pair(_p.GetTime(), Names(_f));
	};
	const auto [_t1, _e1] = _run(120, 2.f / 120.f);
	const auto [_t2, _e2] = _run(3, 2.f / 3.f);
	CHECK_NEAR(_t1, _t2, 1e-3f);
	CHECK(_e1 == _e2);
	CHECK(_e1.size() == 5);		// 2 s over 0.75 s cycles: A B, A B, A (no event near 2 s: float steps cannot flip one)
}

TEST(AnimationPlayback_HugeDeltaIsBounded)
{
	AnimationPlayback _p;
	std::vector<FiredEvent> _f;
	_p.Start(Events(1.f, { Notify(0.5f, "A") }), PlayMode::Loop, 0.f, _f);
	_p.Advance(100000.25f, _f);
	CHECK(_f.size() <= static_cast<size_t>(AnimationPlayback::MAX_SEGMENTS));
	CHECK(_p.GetTime() >= 0.f && _p.GetTime() <= 1.f);
	_p.Advance(std::nanf(""), _f);
	CHECK(std::isfinite(_p.GetTime()));
}

TEST(AnimationPlayback_NotifyStatesAlwaysEnd)
{
	std::vector<FiredEvent> _f;
	AnimationPlayback _p;
	_p.Start(Events(1.f, { State(0.2f, 0.4f, "Hit") }), PlayMode::Loop, 0.f, _f);
	_p.Advance(0.3f, _f);
	CHECK(Names(_f) == Strings({ "+Hit" }));
	_f.clear();
	_p.Advance(0.4f, _f);
	CHECK(Names(_f) == Strings({ "-Hit" }));

	// Interrupted: Seek outside ends it, Seek inside keeps it, Stop and Start end it.
	_f.clear();
	_p.Seek(0.f, _f);
	_p.Advance(0.3f, _f);
	CHECK(Names(_f) == Strings({ "+Hit" }));
	_f.clear();
	_p.Seek(0.4f, _f);
	CHECK(_f.empty());
	_p.Seek(0.9f, _f);
	CHECK(Names(_f) == Strings({ "-Hit" }));
	_f.clear();
	_p.Seek(0.f, _f);
	_p.Advance(0.3f, _f);
	_p.Start(Events(1.f, {}), PlayMode::Loop, 0.f, _f);
	CHECK(Names(_f) == Strings({ "+Hit", "-Hit" }));

	// Backward: begins at its end edge, ends at its start edge. Starting inside a state does not begin it.
	AnimationPlayback _back;
	_f.clear();
	_back.Start(Events(1.f, { State(0.2f, 0.4f, "S") }), PlayMode::Once, 1.f, _f);
	_back.speed = -1.f;
	_back.Advance(1.f, _f);
	CHECK(Names(_f) == Strings({ "+S", "-S" }));
	CHECK(_f.size() == 2 && _f[0].time > _f[1].time);
	AnimationPlayback _inside;
	_f.clear();
	_inside.Start(Events(1.f, { State(0.2f, 0.4f, "S") }), PlayMode::Once, 0.3f, _f);
	_inside.Advance(0.1f, _f);
	CHECK(_f.empty());
}

TEST(AnimationPlayback_SeekFiresNothing)
{
	AnimationPlayback _p;
	std::vector<FiredEvent> _f;
	_p.Start(Events(1.f, { Notify(0.5f, "A") }), PlayMode::Loop, 0.f, _f);
	for (float _t = 0.f; _t <= 1.f; _t += 0.05f) _p.Seek(_t, _f);		// scrubbing
	CHECK(_f.empty());
	_p.Seek(0.5f, _f);
	_p.Advance(0.01f, _f);		// landed exactly on A: it fires on the next advance, once
	CHECK(Names(_f) == Strings({ "A" }));
}

// ---- Blending

TEST(PoseOps_BlendShortestAndMask)
{
	const SkeletonAsset _s = Rig();
	std::vector<BoneTransform> _a(2), _b(2), _out;
	_a[1].rotation = 170.f;
	_b[1].rotation = -170.f;
	_b[1].position = FVector2(10.f, 20.f);
	_b[1].scale = FVector2(-1.f, 3.f);
	BlendPose(_a, _b, 0.5f, _out);
	CHECK_NEAR(_out[1].rotation, 180.f, EPS);		// through 180, not through 0
	CHECK_NEAR(_out[1].position.x, 5.f, EPS);
	CHECK_NEAR(_out[1].scale.x, 0.f, EPS);
	CHECK_NEAR(_out[1].scale.y, 2.f, EPS);

	BoneMask _mask = BoneMask::Uniform(_s, 0.f);
	_mask.Set(_s, 1, 1.f);
	_b[0].position = FVector2(100.f, 0.f);
	BlendPose(_a, _b, 1.f, _out, &_mask);
	CHECK_NEAR(_out[0].position.x, 0.f, EPS);		// masked out
	CHECK_NEAR(_out[1].position.x, 10.f, EPS);

	BlendPose(_a, _b, 0.25f, _a);					// in place
	CHECK_NEAR(_a[1].position.y, 5.f, EPS);
}

TEST(PoseOps_BranchMaskAndWeightedBlend)
{
	SkeletonAsset _s = Rig();
	_s.AddBone("Hand", 1, {});
	_s.AddBone("Leg", 0, {});
	BoneMask _upper = BoneMask::Uniform(_s, 0.f);
	_upper.Set(_s, _s.FindBone("Arm"), 0.75f);
	CHECK_NEAR(_upper.Of(_s.FindBone("Hand")), 0.75f, EPS);
	CHECK_NEAR(_upper.Of(_s.FindBone("Leg")), 0.f, EPS);

	std::vector<BoneTransform> _p0(1), _p1(1), _p2(1), _out;
	_p0[0].rotation = 350.f;
	_p1[0].rotation = 10.f;
	_p2[0].position = FVector2(30.f, 0.f);
	BlendPoses({ &_p0, &_p1, &_p2 }, { 1.f, 1.f, 0.f }, _out);
	CHECK_NEAR(_out[0].rotation, 360.f, EPS);		// the mean of 350 and 10 the short way
	CHECK_NEAR(_out[0].position.x, 0.f, EPS);
	BlendPoses({ &_p0, &_p2 }, { 0.f, 0.f }, _out);
	CHECK_NEAR(_out[0].rotation, 350.f, EPS);		// all weights 0: the first pose
}

TEST(PoseOps_Additive)
{
	std::vector<BoneTransform> _base(1), _add(1), _ref(1);
	_base[0].position = FVector2(5.f, 5.f);
	_base[0].rotation = 90.f;
	_base[0].scale = FVector2(2.f, 2.f);
	_ref[0].rotation = 170.f;
	_add[0].rotation = -170.f;						// +20 from the reference, the short way
	_add[0].position = FVector2(1.f, 0.f);
	_add[0].scale = FVector2(1.5f, 1.f);			// +50% of the reference
	AddPose(_base, _add, _ref, 0.5f);
	CHECK_NEAR(_base[0].rotation, 100.f, EPS);
	CHECK_NEAR(_base[0].position.x, 5.5f, EPS);
	CHECK_NEAR(_base[0].scale.x, 2.5f, EPS);		// 2 * (1 + 0.5 * 0.5)
	CHECK_NEAR(_base[0].scale.y, 2.f, EPS);
	_ref[0].scale = FVector2(0.f, 1.f);
	AddPose(_base, _add, _ref, 1.f);
	CHECK(std::isfinite(_base[0].scale.x));
}

// ---- Component (real files, in the tests' temporary folder)

TEST(SkeletalComponent_PlaysCrossfadesAndSendsEvents)
{
	struct TestLevel : Level { TestLevel() : Level(nullptr) {} };
	// Assets are saved in the real Content: in a folder of the test's own, removed at the end.
	const std::filesystem::path _folder = ContentPath::Root() / "_SkeletalTests";
	struct Cleanup { std::filesystem::path folder; ~Cleanup() { std::error_code _e; std::filesystem::remove_all(folder, _e); } } _cleanup{ _folder };
	SkeletonAsset _rig = Rig();
	CHECK(SkeletonAsset::Save("_SkeletalTests/Rig", _rig));

	SkeletalAnimation _up;					// Arm rotation 0 -> 100 over 1 s, a footstep at 0.5
	_up.skeleton = "_SkeletalTests/Rig";
	_up.boneTracks.push_back(Track(_rig.bones[1].id, BoneChannel::Rotation, { { 0.f, 0.f }, { 1.f, 100.f } }));
	_up.events.push_back(Notify(0.5f, "Footstep"));
	_up.events.push_back(State(0.1f, 0.8f, "Swing"));
	CHECK(!_up.Validate());					// events out of order are refused...
	_up.Sort();								// ...until sorted
	CHECK(SkeletalAnimation::Save("_SkeletalTests/Up", _up));
	SkeletalAnimation _hold;				// Arm held at 200
	_hold.boneTracks.push_back(Track(_rig.bones[1].id, BoneChannel::Rotation, { { 0.f, 200.f } }));
	CHECK(SkeletalAnimation::Save("_SkeletalTests/Hold", _hold));

	TestLevel _level;
	SkeletalComponent* _c = _level.SpawnActor<EmptyActor>()->AddComponent<SkeletalComponent>();
	_c->SetSkeleton("_SkeletalTests/Rig");
	CHECK(_c->GetAsset() != nullptr);
	Strings _heard;
	const ListenerHandle _eventHandle = _c->onAnimationEvent.AddListener([&](const FiredEvent& _e) { _heard.push_back((_e.kind == FiredEvent::Kind::Begin ? "+" : _e.kind == FiredEvent::Kind::End ? "-" : "") + _e.event->name); });

	CHECK(!_c->PlayAnimation("_SkeletalTests/Missing"));
	CHECK(_c->PlayAnimation("_SkeletalTests/Up"));
	_c->UpdateAnimation(0.6f);
	CHECK_NEAR(_c->GetPose()[1].rotation, 60.f, EPS);
	CHECK(_heard == Strings({ "+Swing", "Footstep" }));

	// Crossfade 0.5 s to Hold: the Swing state ends at once, the pose blends.
	_heard.clear();
	CHECK(_c->PlayAnimation("_SkeletalTests/Hold", 0.5f));
	CHECK(_heard == Strings({ "-Swing" }));
	_c->UpdateAnimation(0.25f);				// Up at 0.85 (85), Hold 200, half way: 142.5 (short way, they are 115 apart)
	CHECK_NEAR(_c->GetPose()[1].rotation, 142.5f, 0.01f);
	CHECK(_heard.size() == 1);				// the fading animation is not heard
	_c->UpdateAnimation(0.5f);
	CHECK_NEAR(_c->GetPose()[1].rotation, 200.f, EPS);

	// Once: finished is sent once; the shared assets were not changed by playing.
	int _finished = 0;
	const ListenerHandle _finishedHandle = _c->onAnimationFinished.AddListener([&]() { ++_finished; });
	CHECK(_c->PlayAnimation("_SkeletalTests/Up", 0.f, PlayMode::Once));
	_c->UpdateAnimation(2.f);
	_c->UpdateAnimation(1.f);
	CHECK(_finished == 1);
	CHECK(SkeletonAsset::Shared("_SkeletalTests/Rig")->bones[1].rest.rotation == 30.f);
}

TEST(SkeletalAssets_NamesDropTheirExtension)
{
	// Pickers and the Content browser name assets with ContentPath: a skeleton is "Chars/Hero", as SkeletonAsset::Shared expects.
	CHECK(ContentPath::AssetNameOf(ContentPath::Root() / "Chars/Hero.kskel") == "Chars/Hero");
	CHECK(ContentPath::AssetNameOf(ContentPath::Root() / "Chars/Walk.kskanim") == "Chars/Walk");
}
