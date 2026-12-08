#include "TestFramework.h"
#include "InputTestHelpers.h"

using namespace Krampus;
using namespace InputTestHelpers;
using Key = sf::Keyboard::Key;
using Scan = sf::Keyboard::Scan;
using State = InputTriggerState;
using Ev = InputTriggerEvent;

namespace
{
	// One action bound to one key, with these triggers, on a fresh player. Frames last 0.1 s.
	struct TriggerFixture
	{
		InputState		state;
		InputPlayer		player{ 0 };
		InputActionInstance* action = nullptr;

		TriggerFixture(const std::string& _name, const std::vector<std::string>& _triggers, const std::string& _key = "Key.Space")
		{
			SetActionWith(_name, InputValueType::Bool, _triggers);
			SetContext(_name + "_Ctx", { Bind(_name, _key) });
			player.AddContext(_name + "_Ctx");
			action = player.FindAction(_name);
		}

		// Runs one frame: _press 1 presses Space, -1 releases it, 0 nothing. Returns the trigger state.
		State Step(const int _press = 0)
		{
			Frame _frame(state, player);
			if (_press > 0) state.PressKey(Key::Space, Scan::Space);
			if (_press < 0) state.ReleaseKey(Key::Space, Scan::Space);
			return State::None;	// read after the frame (the Frame destructor evaluates)
		}
		State Run(const int _press = 0) { Step(_press); return action->GetTriggerState(); }
	};

	// A trigger made by a "script", to check that the registry takes one.
	class AlwaysTrigger final : public InputTrigger
	{
	public:
		InputTriggerState Update(InputTriggerMemory&, const InputTriggerContext&) const override { return InputTriggerState::Triggered; }
	};

	class BrokenModifier final : public InputModifier
	{
	public:
		FVector2 Modify(const FVector2&, const InputValueType, InputModifierMemory&, const Float) const override
		{
			return FVector2(std::numeric_limits<Float>::quiet_NaN(), std::numeric_limits<Float>::infinity());
		}
	};
}
KRAMPUS_INPUT_TRIGGER(AlwaysTrigger, "TestAlways", "Always triggered (test).");
KRAMPUS_INPUT_MODIFIER(BrokenModifier, "TestBroken", "Gives NaN (test).");

TEST(InputTrigger_PressedReleasedDown)
{
	TriggerFixture _pressed("T_Pressed", { "Pressed" });
	CHECK(_pressed.Run(1) == State::Triggered);
	CHECK(_pressed.action->Happened(Ev::Started));
	CHECK(_pressed.Run() == State::None);			// once
	CHECK(_pressed.action->Happened(Ev::Completed));

	TriggerFixture _released("T_Released", { "Released" });
	CHECK(_released.Run(1) == State::Ongoing);
	CHECK(_released.Run() == State::Ongoing);
	CHECK(_released.Run(-1) == State::Triggered);
	CHECK(_released.Run() == State::None);

	TriggerFixture _down("T_Down", { "Down" });
	CHECK(_down.Run(1) == State::Triggered);
	CHECK(_down.Run() == State::Triggered);			// every frame
	CHECK(_down.Run(-1) == State::None);
}

TEST(InputTrigger_HoldAndHoldRelease)
{
	TriggerFixture _hold("T_Hold", { "Hold | holdTime=0.25 | oneShot=true" });
	CHECK(_hold.Run(1) == State::Ongoing);			// 0.1 s
	CHECK(_hold.Run() == State::Ongoing);			// 0.2 s
	CHECK(_hold.Run() == State::Triggered);			// 0.3 s
	CHECK(_hold.Run() == State::None);				// one shot
	CHECK(_hold.Run(-1) == State::None);
	CHECK(_hold.Run(1) == State::Ongoing);			// a released hold that was too short is Canceled
	CHECK(_hold.Run(-1) == State::None);
	CHECK(_hold.action->Happened(Ev::Canceled));

	TriggerFixture _release("T_HoldRelease", { "HoldAndRelease | holdTime=0.25" });
	_release.Run(1);
	CHECK(_release.Run(-1) == State::None);			// too short
	CHECK(_release.action->Happened(Ev::Canceled));
	_release.Run(1); _release.Run(); _release.Run();
	CHECK(_release.Run(-1) == State::Triggered);
}

TEST(InputTrigger_TapAndDoubleTap)
{
	TriggerFixture _tap("T_Tap", { "Tap | maxTime=0.15" });
	CHECK(_tap.Run(1) == State::Ongoing);
	CHECK(_tap.Run(-1) == State::Triggered);
	_tap.Run(1); _tap.Run();
	CHECK(_tap.Run() == State::None);				// held too long
	CHECK(_tap.Run(-1) == State::None);				// no tap at the release

	TriggerFixture _double("T_Double", { "DoubleTap | interval=0.3" });
	CHECK(_double.Run(1) == State::Ongoing);
	_double.Run(-1);
	CHECK(_double.Run(1) == State::Triggered);		// second press in time
	_double.Run(-1);
	_double.Run(1); _double.Run(-1); _double.Run(); _double.Run();
	CHECK(_double.Run() == State::None);			// too slow: sequence dropped
	CHECK(_double.Run(1) == State::Ongoing);		// starts again from one press
}

TEST(InputTrigger_PulseToggleThreshold)
{
	TriggerFixture _pulse("T_Pulse", { "Pulse | interval=0.19 | limit=2" });
	CHECK(_pulse.Run(1) == State::Triggered);		// at the press
	CHECK(_pulse.Run() == State::Ongoing);
	CHECK(_pulse.Run() == State::Triggered);		// 0.2 s
	CHECK(_pulse.Run() == State::Ongoing);
	CHECK(_pulse.Run() == State::Ongoing);			// limit of 2 reached
	CHECK(_pulse.Run() == State::Ongoing);

	TriggerFixture _toggle("T_Toggle", { "Toggle" });
	CHECK(_toggle.Run(1) == State::Triggered);
	CHECK(_toggle.Run(-1) == State::Triggered);
	CHECK(_toggle.Run(1) == State::None);

	// Threshold on an analog trigger: half pressed only.
	SetActionWith("T_Half", InputValueType::Axis1D, { "Threshold | minimum=0.2 | maximum=0.8" });
	SetContext("T_Half_Ctx", { Bind("T_Half", "Pad.LT") });
	InputState _state;
	InputPlayer _player(0);
	_player.AddContext("T_Half_Ctx");
	_state.SetGamepadConnected(0, true, "Pad");
	{ Frame _f(_state, _player); _state.SetGamepadAxis(0, GamepadAxis::LT, 0.5f); }
	CHECK(_player.FindAction("T_Half")->IsTriggered());
	{ Frame _f(_state, _player); _state.SetGamepadAxis(0, GamepadAxis::LT, 1.f); }
	CHECK(!_player.FindAction("T_Half")->IsTriggered());
}

TEST(InputTrigger_ChordAndBlocker)
{
	SetAction("T_Ctrl", InputValueType::Bool);
	SetActionWith("T_Save", InputValueType::Bool, { "Chord | action=T_Ctrl" });
	SetActionWith("T_Fire", InputValueType::Bool, { "Blocker | action=T_Ctrl" });
	SetContext("T_Chord_Ctx", { Bind("T_Ctrl", "Key.LControl"), Bind("T_Save", "Key.S"), Bind("T_Fire", "Key.F") });
	InputState _state;
	InputPlayer _player(0);
	_player.AddContext("T_Chord_Ctx");
	InputActionInstance* _save = _player.FindAction("T_Save");
	InputActionInstance* _fire = _player.FindAction("T_Fire");

	{ Frame _f(_state, _player); _state.PressKey(Key::S, Scan::S); _state.PressKey(Key::F, Scan::F); }
	CHECK(_save->GetTriggerState() == State::Ongoing);	// S without Ctrl
	CHECK(_fire->IsTriggered());
	{ Frame _f(_state, _player); _state.PressKey(Key::LControl, Scan::LControl); }
	CHECK(_save->IsTriggered());	// Ctrl + S, in the same frame as Ctrl (T_Ctrl is evaluated first)
	CHECK(!_fire->IsTriggered());	// blocked by Ctrl
}

TEST(InputTrigger_ComboAndSequence)
{
	SetAction("T_Punch", InputValueType::Bool);
	SetAction("T_Kick", InputValueType::Bool);
	SetActionWith("T_Special", InputValueType::Bool, { "Combo | steps=T_Punch, T_Punch, T_Kick | interval=0.3" });
	SetActionWith("T_Fireball", InputValueType::Bool, { "Sequence | steps=Key.Down, Key.Right, Key.J | interval=0.3" });
	SetContext("T_Combo_Ctx", { Bind("T_Punch", "Key.J"), Bind("T_Kick", "Key.K") });
	InputState _state;
	InputPlayer _player(0);
	_player.AddContext("T_Combo_Ctx");
	InputActionInstance* _special = _player.FindAction("T_Special");
	InputActionInstance* _fireball = _player.FindAction("T_Fireball");

	const auto _tap = [&](const Key _key, const Scan _scan)
		{
			{ Frame _f(_state, _player); _state.PressKey(_key, _scan); }
			const Bool _triggered = _special->IsTriggered() || _fireball->IsTriggered();
			{ Frame _f(_state, _player); _state.ReleaseKey(_key, _scan); }
			return _triggered;
		};
	CHECK(!_tap(Key::J, Scan::J));
	CHECK(!_tap(Key::J, Scan::J));
	CHECK(_special->GetTriggerState() == State::Ongoing);
	CHECK(_tap(Key::K, Scan::K));		// J, J, K
	CHECK(_special->Happened(Ev::Completed) || !_special->IsTriggered());

	CHECK(!_tap(Key::J, Scan::J));
	CHECK(!_tap(Key::K, Scan::K));		// wrong order: broken
	CHECK(!_tap(Key::K, Scan::K));

	CHECK(!_tap(Key::Down, Scan::Down));
	CHECK(!_tap(Key::Right, Scan::Right));
	CHECK(_tap(Key::J, Scan::J));		// the fireball (J is also a punch: the combo only starts)
}

TEST(InputTrigger_CycleAndPlayersApart)
{
	// A watches B and B watches A: reported, no crash, no infinite loop.
	SetActionWith("T_CycleA", InputValueType::Bool, { "Chord | action=T_CycleB" });
	SetActionWith("T_CycleB", InputValueType::Bool, { "Chord | action=T_CycleA" });
	SetContext("T_Cycle_Ctx", { Bind("T_CycleA", "Key.A"), Bind("T_CycleB", "Key.B") });
	InputState _state;
	InputPlayer _player(0);
	_player.AddContext("T_Cycle_Ctx");
	{ Frame _f(_state, _player); _state.PressKey(Key::A, Scan::A); _state.PressKey(Key::B, Scan::B); }
	{ Frame _f(_state, _player); }
	// Each waits for the other (it sees the other's state of the last frame): both stay Ongoing, never stuck in a loop.
	CHECK(_player.FindAction("T_CycleA")->GetTriggerState() == State::Ongoing);
	CHECK(_player.FindAction("T_CycleB")->GetTriggerState() == State::Ongoing);

	// Two players, one asset: their hold timers are their own.
	SetActionWith("T_SharedHold", InputValueType::Bool, { "Hold | holdTime=0.15" });
	SetContext("T_SharedHold_Ctx", { Bind("T_SharedHold", "Key.Space") });
	InputState _state2;
	InputPlayer _one(0), _two(1);
	_one.AddContext("T_SharedHold_Ctx");
	_two.AddContext("T_SharedHold_Ctx");
	_two.devices.keyboardMouse = false;		// player two does not read the keyboard
	{ Frame _f(_state2, _one); _state2.PressKey(Key::Space, Scan::Space); }
	_two.Evaluate(_state2, 0.1f);
	{ Frame _f(_state2, _one); }
	_two.Evaluate(_state2, 0.1f);
	CHECK(_one.FindAction("T_SharedHold")->IsTriggered());
	CHECK(_two.FindAction("T_SharedHold")->GetTriggerState() == State::None);
}

TEST(InputModifier_Values)
{
	const auto _apply = [](const std::string& _text, const FVector2 _value, const InputValueType _type = InputValueType::Axis2D)
		{
			InputModifierMemory _memory;
			return ParseModifier(_text)->Modify(_value, _type, _memory, 0.1f);
		};
	CHECK(_apply("Negate", FVector2(0.5f, -1.f)) == FVector2(-0.5f, 1.f));
	CHECK(_apply("InvertAxis", FVector2(0.5f, -1.f)) == FVector2(0.5f, 1.f));
	CHECK(_apply("Swizzle", FVector2(1.f, 0.f)) == FVector2(0.f, 1.f));
	CHECK(_apply("Scalar | x=2 | y=3", FVector2(1.f, 1.f)) == FVector2(2.f, 3.f));
	CHECK(_apply("Sensitivity | sensitivity=2", FVector2(1.f, -1.f)) == FVector2(2.f, -2.f));
	CHECK(_apply("Clamp | minimum=0 | maximum=0.5", FVector2(-1.f, 1.f)) == FVector2(0.f, 0.5f));
	CHECK_NEAR(_apply("Normalize", FVector2(3.f, 4.f)).Length(), 1.f, 1e-5f);
	CHECK(_apply("Normalize", FVector2()) == FVector2());	// no division by zero
	CHECK(_apply("DeadZone | lower=0.2", FVector2(0.1f, 0.1f)) == FVector2());
	CHECK_NEAR(_apply("DeadZone | lower=0.2", FVector2(0.6f, 0.f)).x, 0.5f, 1e-5f);
	CHECK_NEAR(_apply("AxialDeadZone | lower=0.2", FVector2(0.6f, 0.1f)).y, 0.f, 1e-6f);
	CHECK(_apply("DeadZone | lower=0.5 | upper=0.2", FVector2(0.6f, 0.f)).x == 1.f);	// inconsistent bounds: a step
	CHECK_NEAR(_apply("ExponentialResponse | exponent=2", FVector2(-0.5f, 0.f)).x, -0.25f, 1e-6f);
	CHECK_NEAR(_apply("DeltaTimeScale", FVector2(1.f, 0.f)).x, 0.1f, 1e-6f);
	CHECK(_apply("AxisToVector | toY=true", FVector2(0.7f, 0.f)) == FVector2(0.f, 0.7f));
	CHECK_NEAR(_apply("VectorToAxis", FVector2(3.f, 4.f)).x, 5.f, 1e-5f);

	// Smoothing keeps its state per memory (= per player): two memories, two histories.
	std::shared_ptr<const InputModifier> _smooth = ParseModifier("Smoothing | speed=10");
	InputModifierMemory _a, _b;
	(void)_smooth->Modify(FVector2(), InputValueType::Axis1D, _a, 0.1f);
	(void)_smooth->Modify(FVector2(1.f, 0.f), InputValueType::Axis1D, _b, 0.1f);
	const Float _x = _smooth->Modify(FVector2(1.f, 0.f), InputValueType::Axis1D, _a, 0.1f).x;
	CHECK(_x > 0.f && _x < 1.f);
	CHECK(_smooth->Modify(FVector2(1.f, 0.f), InputValueType::Axis1D, _b, 0.1f).x == 1.f);

	// A broken custom modifier never gives NaN to the game.
	InputModifierMemory _memory;
	const std::vector<std::shared_ptr<const InputModifier>> _broken = { ParseModifier("TestBroken") };
	CHECK(ApplyModifiers(_broken, FVector2(1.f, 1.f), InputValueType::Axis2D, &_memory, 0.1f) == FVector2());
}

TEST(InputModifier_OnBindingAndAction)
{
	// A stick Move with Y inverted on the binding, and a 0.5 scale on the action.
	SetActionWith("T_Look", InputValueType::Axis2D, {}, { "Scalar | x=0.5 | y=0.5" });
	InputBinding _stick = Bind("T_Look", "Pad.RightStick");
	_stick.deadZone = 0.f;
	_stick.modifiers.push_back(ParseModifier("InvertAxis"));
	SetContext("T_Look_Ctx", { _stick });
	InputState _state;
	InputPlayer _player(0);
	_player.AddContext("T_Look_Ctx");
	_state.SetGamepadConnected(0, true, "Pad");
	{ Frame _f(_state, _player); _state.SetGamepadAxis(0, GamepadAxis::RightX, 0.4f); _state.SetGamepadAxis(0, GamepadAxis::RightY, 0.6f); }
	const FVector2 _look = _player.GetActionValue<FVector2>("T_Look");
	CHECK_NEAR(_look.x, 0.2f, 1e-5f);
	CHECK_NEAR(_look.y, -0.3f, 1e-5f);
}

TEST(InputTriggerModifier_TextAndRegistry)
{
	InputAction _action;
	_action.triggers = { ParseTrigger("Hold | holdTime=1 | oneShot=true"), ParseTrigger("Chord | action=Ctrl") };
	_action.modifiers = { ParseModifier("DeadZone | lower=0.3") };
	_action.bufferTime = 0.2f;
	InputAction _read;
	CHECK(InputAction::Decode(_action.Encode(), _read));
	CHECK(_read.triggers.size() == 2 && _read.modifiers.size() == 1);
	CHECK(_read.triggers[0]->GetKindName() == "Hold" && _read.triggers[0]->GetParamTexts() == _action.triggers[0]->GetParamTexts());
	CHECK(_read.triggers[1]->GetCategory() == InputTriggerCategory::Implicit);
	CHECK_NEAR(_read.bufferTime, 0.2f, 1e-6f);
	CHECK(_action.Encode().find("actuation") == std::string::npos);	// defaults are not written

	InputContext _context;
	_context.bindings = { Bind("Look", "Pad.RightStick") };
	_context.bindings[0].modifiers = { ParseModifier("InvertAxis"), ParseModifier("Scalar | x=2") };
	InputContext _readContext;
	CHECK(InputContext::Decode(_context.Encode(), _readContext));
	CHECK(_readContext.bindings == _context.bindings);

	std::vector<std::string> _warnings;
	CHECK(InputAction::Decode("trigger = Nope\ntrigger = Hold | holdTime=abc | foo=1\nmodifier = Clamp | minimum=-1e30\n", _read, &_warnings));
	CHECK(_warnings.size() == 3);		// unknown trigger, bad value, unknown parameter (the huge minimum is clamped, not refused)
	CHECK(_read.triggers.size() == 1);

	CHECK(InputTrigger::Registry::Create("TestAlways") != nullptr);	// a "script" trigger
	CHECK(InputTrigger::Registry::Create("Hold") != nullptr);
	CHECK(InputModifier::Registry::All().size() >= 16);
}

TEST(InputBuffer_JumpBeforeLanding)
{
	SetActionWith("T_BufJump", InputValueType::Bool, {}, {}, 0.25f);
	SetContext("T_BufJump_Ctx", { Bind("T_BufJump", "Key.Space") });
	InputState _state;
	InputPlayer _player(0);
	_player.AddContext("T_BufJump_Ctx");
	InputActionInstance* _jump = _player.FindAction("T_BufJump");

	{ Frame _f(_state, _player); _state.PressKey(Key::Space, Scan::Space); }
	{ Frame _f(_state, _player); _state.ReleaseKey(Key::Space, Scan::Space); }
	CHECK(_player.GetBuffer().GetEntries(_player.GetTime()).size() == 1);
	CHECK(_player.ConsumeBuffered(_jump));		// landed 0.1 s later: the jump still counts
	CHECK(!_player.ConsumeBuffered(_jump));	// used once

	{ Frame _f(_state, _player); _state.PressKey(Key::Space, Scan::Space); }
	{ Frame _f(_state, _player); _state.ReleaseKey(Key::Space, Scan::Space); }
	{ Frame _f(_state, _player); }
	{ Frame _f(_state, _player); }
	CHECK(!_player.ConsumeBuffered(_jump));	// 0.3 s: expired

	// Bounded: past the capacity the oldest goes.
	InputBuffer _buffer;
	_buffer.SetCapacity(2);
	for (int _i = 0; _i < 3; ++_i) _buffer.Push(InputBuffer::Entry{ _jump, Ev::Started, {}, static_cast<double>(_i), 10.f, false });
	CHECK(_buffer.GetEntries(3.0).size() == 2);
	CHECK(_buffer.Peek(_jump, 3.0)->timestamp == 1.0);
	_buffer.Clear();
	CHECK(_buffer.GetEntries(3.0).empty());
	InputAssets::ClearCache();
}
