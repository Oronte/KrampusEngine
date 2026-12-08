#include "TestFramework.h"
#include "Input/InputAssets.h"
#include "Input/InputPlayer.h"
#include "Managers/InputState.h"
#include "InputTestHelpers.h"

using namespace Krampus;
using Key = sf::Keyboard::Key;
using Scan = sf::Keyboard::Scan;
using Ev = InputTriggerEvent;
using namespace InputTestHelpers;

TEST(InputSource_Names)
{
	CHECK(InputSource::Parse("Key.Space").ToString() == "Key.Space");
	CHECK(InputSource::Parse("Scan.W").kind == InputSource::Kind::Scancode);
	CHECK(InputSource::Parse("Pad.A").kind == InputSource::Kind::GamepadButton);
	CHECK(InputSource::Parse("Pad.LeftX").kind == InputSource::Kind::GamepadAxis);
	CHECK(InputSource::Parse("Pad.LeftStick").Is2D());
	CHECK(InputSource::Parse("Wheel.Horizontal").ToString() == "Wheel.Horizontal");
	CHECK(!InputSource::Parse("Key.Nope").IsValid());
	CHECK(!InputSource::Parse("Space").IsValid());
	for (const std::string& _name : InputSource::AllNames()) CHECK(InputSource::Parse(_name).ToString() == _name);
}

TEST(InputAsset_EncodeDecode)
{
	InputAction _action;
	_action.name = "Move";
	_action.valueType = InputValueType::Axis2D;
	_action.aggregation = InputAggregation::MaxMagnitude;
	_action.consumeInput = false;
	_action.category = "Movement";
	_action.description = "Walk | run\nanywhere";
	InputAction _readAction;
	CHECK(InputAction::Decode(_action.Encode(), _readAction));
	CHECK(_readAction.valueType == InputValueType::Axis2D && _readAction.aggregation == InputAggregation::MaxMagnitude);
	CHECK(!_readAction.consumeInput && _readAction.category == "Movement");
	CHECK(_readAction.description == "Walk   run anywhere");	// one line, no separator

	InputContext _context;
	_context.priority = 5;
	_context.exclusive = true;
	_context.bindings = { Bind("Move", "Key.Z", FVector2(0.f, -1.f)), Bind("Move", "Pad.LeftStick") };
	_context.bindings[1].deadZone = 0.25f;
	InputContext _readContext;
	CHECK(InputContext::Decode(_context.Encode(), _readContext));
	CHECK(_readContext.priority == 5 && _readContext.exclusive);
	CHECK(_readContext.bindings == _context.bindings);

	// Broken lines are reported and skipped, the rest is kept.
	std::vector<std::string> _warnings;
	CHECK(InputContext::Decode("version = 99\nbinding = Jump | Key.Space\nbinding = Jump | Key.Nope\nfoo = 1\npriority = x\n", _readContext, &_warnings));
	CHECK(_readContext.bindings.size() == 1);
	CHECK(_warnings.size() == 4);
	CHECK(!InputAction::Decode("# nothing here\n", _readAction));
}

TEST(InputPlayer_BoolLifecycle)
{
	SetAction("T_Jump", InputValueType::Bool);
	SetContext("T_Bool", { Bind("T_Jump", "Key.Space") });
	InputState _state;
	InputPlayer _player(0);
	CHECK(_player.AddContext("T_Bool"));
	InputActionInstance* _jump = _player.FindAction("T_Jump");
	std::vector<Ev> _events;
	auto _handle = _jump->onEvent.AddListener([&](const InputActionEventData& _data) { _events.push_back(_data.event); });

	{ Frame _f(_state, _player); _state.PressKey(Key::Space, Scan::Space); }
	CHECK((_events == std::vector<Ev>{ Ev::Started, Ev::Triggered }));
	CHECK(_jump->GetValue<Bool>() && _jump->Happened(Ev::Started));
	_events.clear();
	{ Frame _f(_state, _player); }	// held
	CHECK((_events == std::vector<Ev>{ Ev::Triggered }));
	CHECK_NEAR(_jump->GetElapsedTime(), 0.1f, 1e-5f);
	_events.clear();
	{ Frame _f(_state, _player); _state.ReleaseKey(Key::Space, Scan::Space); }
	CHECK((_events == std::vector<Ev>{ Ev::Completed }));
	CHECK(!_jump->GetValue<Bool>());

	// A tap inside one frame is not lost.
	_events.clear();
	{ Frame _f(_state, _player); _state.PressKey(Key::Space, Scan::Space); _state.ReleaseKey(Key::Space, Scan::Space); }
	{ Frame _f(_state, _player); }
	CHECK((_events == std::vector<Ev>{ Ev::Started, Ev::Triggered, Ev::Completed }));
	_events.clear();
	{ Frame _f(_state, _player); }
	CHECK(_events.empty());
}

TEST(InputPlayer_Axis2DKeyboard)
{
	SetAction("T_Move", InputValueType::Axis2D);
	SetContext("T_Move", { Bind("T_Move", "Key.Z", FVector2(0.f, -1.f)), Bind("T_Move", "Key.S", FVector2(0.f, 1.f)),
		Bind("T_Move", "Key.Q", FVector2(-1.f, 0.f)), Bind("T_Move", "Key.D", FVector2(1.f, 0.f)) });
	InputState _state;
	InputPlayer _player(0);
	_player.AddContext("T_Move");

	{ Frame _f(_state, _player); _state.PressKey(Key::Z, Scan::W); _state.PressKey(Key::D, Scan::D); }
	const FVector2 _diagonal = _player.GetActionValue<FVector2>("T_Move");
	CHECK_NEAR(_diagonal.Length(), 1.f, 1e-5f);	// not faster on a diagonal
	CHECK(_diagonal.x > 0.f && _diagonal.y < 0.f);
	{ Frame _f(_state, _player); _state.ReleaseKey(Key::Z, Scan::W); _state.PressKey(Key::Q, Scan::A); }
	CHECK(_player.GetActionValue<FVector2>("T_Move") == FVector2());	// opposite keys cancel
	CHECK(!_player.FindAction("T_Move")->IsTriggered());
}

TEST(InputPlayer_PriorityConsumeExclusive)
{
	SetAction("T_Walk", InputValueType::Axis1D);
	SetAction("T_MenuUp", InputValueType::Bool);
	SetAction("T_Pause", InputValueType::Bool);
	SetContext("T_Game", { Bind("T_Walk", "Key.Z"), Bind("T_Pause", "Key.Escape") }, 0);
	SetContext("T_Menu", { Bind("T_MenuUp", "Key.Z") }, 10);
	SetContext("T_Global", { Bind("T_Pause", "Key.Escape") }, 100);
	InputState _state;
	InputPlayer _player(0);
	_player.AddContext("T_Game");
	{ Frame _f(_state, _player); _state.PressKey(Key::Z, Scan::W); }
	CHECK(_player.GetActionValue<Float>("T_Walk") == 1.f);

	// The menu takes Z: the walk ends (Completed), the menu does not start on the held key.
	_player.AddContext("T_Menu");
	{ Frame _f(_state, _player); }
	CHECK(_player.GetActionValue<Float>("T_Walk") == 0.f && _player.FindAction("T_Walk")->Happened(Ev::Completed));
	CHECK(!_player.GetActionValue<Bool>("T_MenuUp"));
	{ Frame _f(_state, _player); _state.ReleaseKey(Key::Z, Scan::W); _state.PressKey(Key::Z, Scan::W); }
	CHECK(_player.GetActionValue<Bool>("T_MenuUp"));
	CHECK(_player.GetActionValue<Float>("T_Walk") == 0.f);

	// Exclusive menu: nothing below it, but Pause stays above.
	SetContext("T_Menu", { Bind("T_MenuUp", "Key.Z") }, 10, true);	// OnAssetChanged is the InputManager's job: re-add
	_player.RemoveContext("T_Menu");
	_player.AddContext("T_Menu");
	_player.AddContext("T_Global");
	{ Frame _f(_state, _player); _state.PressKey(Key::Escape, Scan::Escape); }
	CHECK(_player.GetActionValue<Bool>("T_Pause"));
	_player.RemoveContext("T_Global");
	{ Frame _f(_state, _player); _state.ReleaseKey(Key::Escape, Scan::Escape); }
	{ Frame _f(_state, _player); _state.PressKey(Key::Escape, Scan::Escape); }
	CHECK(!_player.GetActionValue<Bool>("T_Pause"));	// T_Game is under the exclusive menu

	auto _contexts = _player.GetContexts();
	CHECK(_contexts.size() == 2 && std::get<0>(_contexts[0]) == "T_Menu");
}

TEST(InputPlayer_GamepadDeadZoneAndAggregation)
{
	SetAction("T_Steer", InputValueType::Axis1D, InputAggregation::MaxMagnitude);
	SetContext("T_Steer", { Bind("T_Steer", "Pad.LeftX"), Bind("T_Steer", "Key.D") });
	InputState _state;
	InputPlayer _player(0);
	_player.AddContext("T_Steer");
	_state.SetGamepadConnected(0, true, "Pad");

	{ Frame _f(_state, _player); _state.SetGamepadAxis(0, GamepadAxis::LeftX, -0.1f); }
	CHECK(_player.GetActionValue<Float>("T_Steer") == 0.f);	// inside the dead zone: no noise
	{ Frame _f(_state, _player); _state.SetGamepadAxis(0, GamepadAxis::LeftX, -0.575f); }
	CHECK_NEAR(_player.GetActionValue<Float>("T_Steer"), -0.5f, 1e-4f);	// rescaled past the dead zone
	{ Frame _f(_state, _player); _state.PressKey(Key::D, Scan::D); }
	CHECK(_player.GetActionValue<Float>("T_Steer") == 1.f);	// the key is the larger magnitude
	CHECK(_player.FindAction("T_Steer")->GetSource().ToString() == "Key.D");

	// A player that reads only another pad sees nothing.
	InputPlayer _other(1);
	_other.devices.keyboardMouse = false;
	_other.devices.gamepads = 1u << 1;
	_other.AddContext("T_Steer");
	_other.Evaluate(_state, 0.1f);
	CHECK(_other.GetActionValue<Float>("T_Steer") == 0.f);
	CHECK(_player.GetActionValue<Float>("T_Steer") == 1.f);	// players do not share their actions
}

TEST(InputPlayer_ChangeContextsInCallback)
{
	SetAction("T_Open", InputValueType::Bool);
	SetContext("T_Open", { Bind("T_Open", "Key.I") });
	InputState _state;
	InputPlayer _player(0);
	_player.AddContext("T_Open");
	InputActionInstance* _open = _player.FindAction("T_Open");
	int _triggered = 0;
	auto _handle = _open->onEvent.AddListener([&](const InputActionEventData& _data)
		{
			if (_data.event != Ev::Triggered) return;
			++_triggered;
			_player.ClearContexts();		// safe during the dispatch
			_player.FindAction("T_New");	// a new action during the dispatch too (missing file: a warning)
		});
	{ Frame _f(_state, _player); _state.PressKey(Key::I, Scan::I); }
	{ Frame _f(_state, _player); }
	CHECK(_triggered == 1);
	CHECK(_open->Happened(Ev::Completed));
	CHECK(_player.GetContexts().empty());
	InputAssets::ClearCache();
}
