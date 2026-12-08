#include "TestFramework.h"
#include "Managers/SaveManager.h"
#include "InputTestHelpers.h"

using namespace Krampus;
using Key = sf::Keyboard::Key;
using Scan = sf::Keyboard::Scan;
using Ev = InputTriggerEvent;
using Status = RebindResult::Status;
using namespace InputTestHelpers;

namespace
{
	// Jump: Space and Pad.A; Fire: F; Pause: Escape, fixed.
	void SetRebindContext()
	{
		SetAction("R_Jump", InputValueType::Bool, InputAggregation::SumClamped, false);
		SetAction("R_Fire", InputValueType::Bool, InputAggregation::SumClamped, false);
		SetAction("R_Pause", InputValueType::Bool, InputAggregation::SumClamped, false);
		InputBinding _pause = Bind("R_Pause", "Key.Escape");
		_pause.mappable = false;
		SetContext("R_Game", { Bind("R_Jump", "Key.Space"), Bind("R_Jump", "Pad.A"), Bind("R_Fire", "Key.F"), _pause });
	}

	InputSource Source(const char* _text) { return InputSource::Parse(_text); }
}

TEST(InputRebind_FixedFlagInFile)
{
	InputContext _context;
	InputBinding _binding = Bind("Pause", "Key.Escape");
	_binding.mappable = false;
	_context.bindings = { _binding, Bind("Jump", "Key.Space") };
	InputContext _read;
	CHECK(InputContext::Decode(_context.Encode(), _read));
	CHECK(_read.bindings.size() == 2 && !_read.bindings[0].mappable && _read.bindings[1].mappable);
}

// The player's keys replace the file's, binding by binding; a fixed one stays.
TEST(InputRebind_Overrides)
{
	SetRebindContext();
	InputState _state;
	InputPlayer _player(0);
	_player.AddContext("R_Game");
	int _changes = 0;
	auto _handle = _player.onBindingsChanged.AddListener([&]() { ++_changes; });

	CHECK(_player.SetBindingOverride("R_Game", "R_Jump", 0, Source("Key.W")));
	CHECK(!_player.SetBindingOverride("R_Game", "R_Pause", 0, Source("Key.P")));	// fixed
	CHECK(!_player.SetBindingOverride("R_Game", "R_Jump", 5, Source("Key.P")));	// no such slot
	{ Frame _f(_state, _player); _state.PressKey(Key::Space, Scan::Space); }
	CHECK(!_player.GetActionValue<Bool>("R_Jump"));
	{ Frame _f(_state, _player); _state.ReleaseKey(Key::Space, Scan::Space); _state.PressKey(Key::W, Scan::W); }
	CHECK(_player.GetActionValue<Bool>("R_Jump"));
	CHECK(_changes == 1);

	const std::vector<MappableBinding> _list = _player.GetMappableBindings("R_Game");
	CHECK(_list.size() == 4 && _list[0].overridden && _list[0].source == Source("Key.W") && _list[0].defaultSource == Source("Key.Space"));
	CHECK(_list[1].slot == 1 && !_list[1].overridden && !_list[3].mappable);

	// Unbound: nothing drives it. Set back to the file's key: no override left.
	CHECK(_player.SetBindingOverride("R_Game", "R_Jump", 0, InputSource()));
	{ Frame _f(_state, _player); }
	CHECK(!_player.GetActionValue<Bool>("R_Jump"));
	CHECK(_player.SetBindingOverride("R_Game", "R_Jump", 0, Source("Key.Space")));
	CHECK(!_player.GetMappableBindings("R_Game")[0].overridden);
	CHECK(_player.EncodeBindingOverrides() == "version = 1\n");
	InputAssets::ClearCache();
}

// Press a key to rebind: the captured key does not do the action until it is pressed again.
TEST(InputRebind_Interactive)
{
	SetRebindContext();
	InputState _state;
	InputPlayer _player(0);
	_player.AddContext("R_Game");
	std::vector<RebindResult> _results;
	auto _handle = _player.onRebind.AddListener([&](const RebindResult& _result) { _results.push_back(_result); });
	int _jumps = 0;
	auto _jumpHandle = _player.FindAction("R_Jump")->onEvent.AddListener([&](const InputActionEventData& _data) { if (_data.event == Ev::Started) ++_jumps; });

	CHECK(!_player.StartRebind("R_Game", "R_Pause", 0));	// fixed
	CHECK(_player.StartRebind("R_Game", "R_Jump", 0));
	CHECK(_player.IsRebinding());
	{ Frame _f(_state, _player); }	// nothing pressed: still waiting
	CHECK(_player.IsRebinding() && _results.empty());
	{ Frame _f(_state, _player); _state.PressKey(Key::E, Scan::E); }
	CHECK(!_player.IsRebinding() && _results.size() == 1);
	CHECK(_results[0].status == Status::Bound && _results[0].binding.source == Source("Key.E") && _results[0].previous == Source("Key.Space"));
	{ Frame _f(_state, _player); }	// E still held
	CHECK(_jumps == 0);
	{ Frame _f(_state, _player); _state.ReleaseKey(Key::E, Scan::E); }
	{ Frame _f(_state, _player); _state.PressKey(Key::E, Scan::E); }
	CHECK(_jumps == 1);
	{ Frame _f(_state, _player); _state.ReleaseKey(Key::E, Scan::E); }

	// A pad binding takes only a pad input.
	_state.SetGamepadConnected(0, true, "Pad");
	CHECK(_player.StartRebind("R_Game", "R_Jump", 1));
	{ Frame _f(_state, _player); _state.PressKey(Key::K, Scan::K); }
	CHECK(_player.IsRebinding());
	{ Frame _f(_state, _player); _state.ReleaseKey(Key::K, Scan::K); _state.PressGamepadButton(0, GamepadButton::Y); }
	CHECK(_results.size() == 2 && _results[1].binding.source == Source("Pad.Y"));
	{ Frame _f(_state, _player); _state.ReleaseGamepadButton(0, GamepadButton::Y); }

	// Escape cancels (it is also Pause's key: Pause does not fire), the time runs out.
	CHECK(_player.StartRebind("R_Game", "R_Fire", 0));
	{ Frame _f(_state, _player); _state.PressKey(Key::Escape, Scan::Escape); }
	CHECK(_results.size() == 3 && _results[2].status == Status::Canceled && _player.GetMappableBindings("R_Game")[2].source == Source("Key.F"));
	{ Frame _f(_state, _player); }
	CHECK(!_player.GetActionValue<Bool>("R_Pause"));	// waits for Escape's release
	{ Frame _f(_state, _player); _state.ReleaseKey(Key::Escape, Scan::Escape); }
	RebindOptions _options;
	_options.timeout = 0.25f;
	CHECK(_player.StartRebind("R_Game", "R_Fire", 0, _options));
	for (int _i = 0; _i < 3; ++_i) { Frame _f(_state, _player); }
	CHECK(_results.size() == 4 && _results[3].status == Status::TimedOut);
	InputAssets::ClearCache();
}

// A key another binding uses: swapped by default, or refused; never taken from a fixed binding.
TEST(InputRebind_Conflicts)
{
	SetRebindContext();
	InputState _state;
	InputPlayer _player(0);
	_player.AddContext("R_Game");
	std::vector<RebindResult> _results;
	auto _handle = _player.onRebind.AddListener([&](const RebindResult& _result) { _results.push_back(_result); });
	CHECK(_player.FindConflicts("R_Game", Source("Key.F")).size() == 1);
	CHECK(_player.FindConflicts("R_Game", Source("Key.F"), "R_Fire", 0).empty());

	CHECK(_player.StartRebind("R_Game", "R_Jump", 0));
	{ Frame _f(_state, _player); _state.PressKey(Key::F, Scan::F); }
	{ Frame _f(_state, _player); _state.ReleaseKey(Key::F, Scan::F); }
	CHECK(_results.size() == 1 && _results[0].status == Status::Bound && _results[0].changed.size() == 1);
	std::vector<MappableBinding> _list = _player.GetMappableBindings("R_Game");
	CHECK(_list[0].source == Source("Key.F") && _list[2].source == Source("Key.Space"));	// swapped

	RebindOptions _refuse;
	_refuse.conflicts = RebindConflictPolicy::Refuse;
	CHECK(_player.StartRebind("R_Game", "R_Jump", 0, _refuse));
	{ Frame _f(_state, _player); _state.PressKey(Key::Space, Scan::Space); }
	{ Frame _f(_state, _player); _state.ReleaseKey(Key::Space, Scan::Space); }
	CHECK(_results.size() == 2 && _results[1].status == Status::Refused && _player.GetMappableBindings("R_Game")[0].source == Source("Key.F"));

	// Escape is fixed (and here not the cancel key): swapping would take it, refused.
	RebindOptions _noCancel;
	_noCancel.cancel = InputSource();
	CHECK(_player.StartRebind("R_Game", "R_Fire", 0, _noCancel));
	{ Frame _f(_state, _player); _state.PressKey(Key::Escape, Scan::Escape); }
	CHECK(_results.size() == 3 && _results[2].status == Status::Refused);

	_player.ClearBindingOverrides();
	CHECK(_player.GetMappableBindings("R_Game")[0].source == Source("Key.Space"));
	InputAssets::ClearCache();
}

// Saved as text in the save folder, read back; broken lines are reported, not fatal.
TEST(InputRebind_SaveAndLoad)
{
	SetRebindContext();
	SaveManager::SetSaveDirectory("RebindTest");	// the tests run in a temporary folder
	{
		InputPlayer _player(1);
		_player.AddContext("R_Game");
		_player.SetBindingOverride("R_Game", "R_Jump", 0, Source("Key.W"));
		_player.SetBindingOverride("R_Game", "R_Fire", 0, InputSource());
		CHECK(_player.GetBindingsPath().filename() == "InputBindings_P1.kinputsave");
		CHECK(_player.SaveBindings());
	}
	InputPlayer _again(1);
	CHECK(_again.LoadBindings());
	std::vector<MappableBinding> _list = _again.GetMappableBindings("R_Game");
	CHECK(_list[0].source == Source("Key.W") && _list[2].overridden && !_list[2].source.IsValid());

	std::vector<std::string> _warnings;
	CHECK(_again.DecodeBindingOverrides("version = 1\noverride = R_Game | R_Jump | 1 | Pad.B\noverride = R_Game | R_Jump | x | Key.A\nfoo = 2\noverride = A | B | 0 | Key.Nope\n", &_warnings));
	CHECK(_warnings.size() == 3);
	_list = _again.GetMappableBindings("R_Game");
	CHECK(_list[0].source == Source("Key.Space") && _list[1].source == Source("Pad.B"));	// replaced, not merged

	InputPlayer _nobody(3);
	CHECK(_nobody.LoadBindings());	// no file: fine
	SaveManager::SetSaveDirectory(SaveManager::SAVE_DIRECTORY);
	InputAssets::ClearCache();
}

TEST(InputCapture_FindPressedSource)
{
	InputState _state;
	InputDeviceFilter _all;
	InputCaptureFilter _capture;
	_state.SetGamepadConnected(2, true, "Pad");
	_state.BeginFrame(0.1f);
	CHECK(!FindPressedSource(_state, _all, _capture).IsValid());
	_state.SetGamepadAxis(2, GamepadAxis::LeftY, 0.8f);
	CHECK(FindPressedSource(_state, _all, _capture) == Source("Pad.LeftY"));
	_capture.sticks = true;
	CHECK(FindPressedSource(_state, _all, _capture) == Source("Pad.LeftStick"));
	_state.PressKey(Key::Z, Scan::W);
	CHECK(FindPressedSource(_state, _all, _capture) == Source("Key.Z"));
	_capture.scancodes = true;
	CHECK(FindPressedSource(_state, _all, _capture) == Source("Scan.W"));
	_all.keyboardMouse = false;
	_all.gamepads = 1u << 1;	// not pad 2
	CHECK(!FindPressedSource(_state, _all, _capture).IsValid());
}
