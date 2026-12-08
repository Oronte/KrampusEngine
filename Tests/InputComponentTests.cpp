#include "TestFramework.h"
#include "Components/InputComponent.h"
#include "Reflection/Reflection.h"
#include "InputTestHelpers.h"

using namespace Krampus;
using Key = sf::Keyboard::Key;
using Scan = sf::Keyboard::Scan;
using Ev = InputTriggerEvent;
using namespace InputTestHelpers;

// A call can take the value of the event (an input action) instead of its fixed argument; old lists read the same.
TEST(EventList_EventValue)
{
	EventList _list;
	_list.calls.push_back(EventCall{ "A:Door", "", "Open", 2.f, true });
	_list.calls.push_back(EventCall{ "", "", "Close", std::string("x"), false });
	const std::string _text = _list.Encode();
	const EventList _read = EventList::Decode(_text);
	CHECK(_read.calls.size() == 2 && _read.calls[0].useEventValue && !_read.calls[1].useEventValue);
	CHECK(EventList::Decode("|Actor|Jump|b1").calls.size() == 1 && !EventList::Decode("|Actor|Jump|b1").calls[0].useEventValue);	// a list of before

	PropertyValue _out;
	CHECK(EventList::ConvertEventValue(FVector2(0.5f, -1.f), PropertyType::Float, _out) && std::get<float>(_out) == 0.5f);
	CHECK(EventList::ConvertEventValue(FVector2(0.f, -1.f), PropertyType::Bool, _out) && std::get<bool>(_out));
	CHECK(EventList::ConvertEventValue(true, PropertyType::Vector2, _out) && std::get<FVector2>(_out) == FVector2(1.f, 0.f));
	CHECK(EventList::ConvertEventValue(0.6f, PropertyType::Int, _out) && std::get<int>(_out) == 1);
	CHECK(!EventList::ConvertEventValue(0.6f, PropertyType::String, _out));
	CHECK(!EventList::ConvertEventValue(std::string("a"), PropertyType::Float, _out));
}

// The binding of an action in a scene is a source like the old ones: "Action:Name:Event".
TEST(InputComponent_ActionSource)
{
	const std::string _source = InputComponent::ActionSource("Folder/Jump", Ev::Completed);
	std::string _action;
	Ev _event = Ev::None;
	CHECK(InputComponent::ParseActionSource(_source, _action, _event));
	CHECK(_action == "Folder/Jump" && _event == Ev::Completed);
	CHECK(!InputComponent::ParseActionSource("Space.Press", _action, _event));		// an old input event
	CHECK(!InputComponent::ParseActionSource("Action:Jump:Nope", _action, _event));
	CHECK(!InputComponent::ParseActionSource("Action::Started", _action, _event));

	std::vector<InputComponent::Binding> _bindings = { { "Space.Press", EventList() }, { _source, EventList() } };
	CHECK(InputComponent::DecodeBindings(InputComponent::EncodeBindings(_bindings)).size() == 2);
	CHECK(InputComponent::DecodeBindings(InputComponent::EncodeBindings(_bindings))[1].source == _source);
}

// Two owners of one context (two InputComponents): it stays until the last one lets it go.
TEST(InputPlayer_AcquireReleaseContext)
{
	SetAction("T_Use", InputValueType::Bool);
	SetContext("T_Shared", { Bind("T_Use", "Key.E") });
	InputPlayer _player(0);
	CHECK(_player.AcquireContext("T_Shared"));
	CHECK(_player.AcquireContext("T_Shared"));
	CHECK(_player.GetContexts().size() == 1);
	_player.ReleaseContext("T_Shared");
	CHECK(_player.HasContext("T_Shared"));
	_player.ReleaseContext("T_Shared");
	CHECK(!_player.HasContext("T_Shared"));
	_player.ReleaseContext("T_Shared");	// once too many: nothing
	CHECK(!_player.AcquireContext("T_Missing"));

	// Held by a component, cleared by the editor's Stop, then the component is destroyed: nothing to remove.
	{
		HeldInputContext _held;
		_held.Acquire(_player, "T_Shared");
		CHECK(_held.acquired && _player.HasContext("T_Shared"));
		_player.ClearContexts();
		_player.AddContext("T_Shared");	// added again by something else: the old owner must not take it away
	}
	CHECK(_player.HasContext("T_Shared"));
	{
		HeldInputContext _held;
		_held.Acquire(_player, "T_Shared");
	}
	CHECK(!_player.HasContext("T_Shared"));	// the count went 1 then 0: removed (AddContext alone does not count)
	InputAssets::ClearCache();
}

// What a component does with its listeners: a handle destroyed (component destroyed) stops the calls, even one removed
// from inside its own callback or another's.
TEST(InputPlayer_ListenerLifetime)
{
	SetAction("T_Fire", InputValueType::Bool);
	SetContext("T_Fire", { Bind("T_Fire", "Key.K") });
	InputState _state;
	InputPlayer _player(0);
	_player.AddContext("T_Fire");
	InputActionInstance* _fire = _player.FindAction("T_Fire");

	int _first = 0, _second = 0;
	std::optional<Event<const InputActionEventData&>::ListenerHandle> _secondHandle;
	auto _firstHandle = std::make_optional(_fire->onEvent.AddListener([&](const InputActionEventData& _data)
		{
			if (_data.event != Ev::Started) return;
			++_first;
			_secondHandle.reset();	// the other component is destroyed during the dispatch
		}));
	_secondHandle = _fire->onEvent.AddListener([&](const InputActionEventData& _data) { if (_data.event == Ev::Started) ++_second; });

	{ Frame _f(_state, _player); _state.PressKey(Key::K, Scan::K); }
	CHECK(_first == 1);
	CHECK(_second <= 1);	// called or not this time, never after
	const int _secondBefore = _second;
	{ Frame _f(_state, _player); _state.ReleaseKey(Key::K, Scan::K); }
	_firstHandle.reset();	// this one too
	{ Frame _f(_state, _player); _state.PressKey(Key::K, Scan::K); }
	CHECK(_first == 1 && _second == _secondBefore);
	InputAssets::ClearCache();
}

// The default keys of PlayerMovement / VehicleMovement are real files (KEngine/Content/Input): they read without a warning
// and give the old behavior.
TEST(InputAssets_DefaultMovementContexts)
{
	InputAssets::ClearCache();
	for (const char* _name : { "_internal/PlayerDefault", "_internal/VehicleDefault" })
	{
		const std::shared_ptr<const InputContext> _context = InputAssets::GetContext(_name);
		CHECK(_context != nullptr);
		if (!_context) continue;
		CHECK(_context->bindings.size() == (std::string(_name) == "_internal/PlayerDefault" ? 19u : 17u));	// no line refused
		for (const InputBinding& _binding : _context->bindings)
		{
			CHECK(_binding.source.IsValid());
			CHECK(InputAssets::GetAction(_binding.action) != nullptr);
		}
	}

	InputState _state;
	InputPlayer _player(0);
	CHECK(_player.AddContext("_internal/PlayerDefault"));
	CHECK(_player.AddContext("_internal/VehicleDefault"));	// both at once: Space jumps AND brakes (consume = false), as before
	{ Frame _f(_state, _player); _state.PressKey(Key::Q, Scan::A); _state.PressKey(Key::Z, Scan::W); _state.PressKey(Key::Space, Scan::Space); }
	const FVector2 _move = _player.GetActionValue<FVector2>("_internal/PlayerMove");
	CHECK_NEAR(_move.Length(), 1.f, 1e-4f);
	CHECK(_move.x < 0.f && _move.y < 0.f);
	CHECK(_player.GetActionValue<Bool>("_internal/PlayerJump"));
	CHECK(_player.GetActionValue<Bool>("_internal/VehicleHandbrake"));
	CHECK(_player.GetActionValue<Float>("_internal/VehicleThrottle") == 1.f);
	CHECK(_player.GetActionValue<Float>("_internal/VehicleSteer") == -1.f);

	_state.SetGamepadConnected(0, true, "Pad");
	{ Frame _f(_state, _player); _state.ReleaseKey(Key::Q, Scan::A); _state.ReleaseKey(Key::Z, Scan::W); _state.SetGamepadAxis(0, GamepadAxis::RT, 1.f); }
	CHECK(_player.GetActionValue<Float>("_internal/VehicleThrottle") == 1.f);	// RT
	CHECK(_player.GetActionValue<Float>("_internal/VehicleBrake") == 0.f);
	InputAssets::ClearCache();
}

// Every form of BindAction compiles (not run: a component needs an engine).
namespace
{
	struct BindActionUser
	{
		void Jump() { }
		void Move(const FVector2&) { }
		void Fire(Bool) const { }
		void Event(const InputActionEventData&) { }
	};

	[[maybe_unused]] void CompileBindAction(InputComponent& _input, BindActionUser& _user)
	{
		_input.BindAction("Jump", Ev::Started, [] { });
		_input.BindAction("Jump", Ev::Started, [](Bool) { });
		_input.BindAction("Throttle", Ev::Triggered, [](Float) { });
		_input.BindAction("Move", Ev::Triggered, [](FVector2) { });
		_input.BindAction("Move", Ev::Triggered, [](const InputActionEventData&) { });
		_input.BindAction("Jump", Ev::Started, &_user, &BindActionUser::Jump);
		_input.BindAction("Move", Ev::Triggered, &_user, &BindActionUser::Move);
		_input.BindAction("Fire", Ev::Triggered, static_cast<const BindActionUser*>(&_user), &BindActionUser::Fire);
		_input.BindAction("Move", Ev::Triggered, &_user, &BindActionUser::Event);
	}
}
