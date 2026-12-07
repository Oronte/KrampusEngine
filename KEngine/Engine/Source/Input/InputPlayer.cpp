#include "InputPlayer.h"
#include "Input/InputAssets.h"
#include "Managers/InputState.h"
#include "Managers/SaveManager.h"

using namespace Krampus;

namespace
{
	Float Magnitude(const InputValueType _type, const FVector2& _value)
	{
		return _type == InputValueType::Axis2D ? _value.Length() : std::abs(_value.x);
	}

	// Dead zone of an analog source: 0 below it, rescaled to [0, 1] above it (radial for a stick).
	FVector2 ApplyDeadZone(const InputSource& _source, const FVector2& _raw, const Float _deadZone)
	{
		if (!_source.IsAnalog()) return _raw;
		const Float _zone = std::clamp(_deadZone, 0.f, 0.99f);
		if (_source.Is2D())
		{
			const Float _length = _raw.Length();
			if (_length <= _zone) return FVector2();
			const Float _scaled = std::min((_length - _zone) / (1.f - _zone), 1.f);	// square pads go past 1 in the corners
			return FVector2(_raw.x / _length * _scaled, _raw.y / _length * _scaled);
		}
		const Float _amount = std::abs(_raw.x);
		if (_amount <= _zone) return FVector2();
		return FVector2(std::copysign(std::min((_amount - _zone) / (1.f - _zone), 1.f), _raw.x), 0.f);
	}

	// The value a binding gives: a one-value source fills both axes (scale picks), a stick is scaled per axis.
	FVector2 Scale(const InputSource& _source, const FVector2& _value, const FVector2& _scale)
	{
		if (_source.Is2D()) return FVector2(_value.x * _scale.x, _value.y * _scale.y);
		return FVector2(_value.x * _scale.x, _value.x * _scale.y);
	}
}

// ---- Contexts

InputPlayer::ContextEntry* InputPlayer::FindContext(const std::string& _name)
{
	for (ContextEntry& _entry : contexts)
		if (_entry.name == _name) return &_entry;
	return nullptr;
}

bool InputPlayer::AddContext(const std::string& _name, const std::optional<int> _priority)
{
	if (std::shared_ptr<const InputContext> _context = InputAssets::GetContext(_name)) return AddContext(std::move(_context), _priority);
	LOG_WARNING("Input: player " + std::to_string(index) + " cannot add the context \"" + _name + "\" (no such file)");
	return false;
}

bool InputPlayer::AddContext(std::shared_ptr<const InputContext> _context, const std::optional<int> _priority)
{
	if (!_context) return false;
	if (ContextEntry* _existing = FindContext(_context->name))
		return SetContextPriority(_context->name, _priority.value_or(_existing->priority));

	ContextEntry _entry;
	_entry.name = _context->name;
	_entry.priority = _priority.value_or(_context->priority);
	_entry.order = nextOrder++;
	_entry.original = std::move(_context);
	ApplyOverrides(_entry);
	ResolveBindings(_entry, _entry.asset->requireReleaseOnActivate);
	contexts.push_back(std::move(_entry));
	SortContexts();
	LOG(VerbosityType::Verbose, "Input: player " + std::to_string(index) + " + context " + contexts.back().name);
	return true;
}

bool InputPlayer::RemoveContext(const std::string& _name)
{
	const auto _found = std::find_if(contexts.begin(), contexts.end(), [&](const ContextEntry& _entry) { return _entry.name == _name; });
	if (_found == contexts.end()) return false;
	contexts.erase(_found);	// its actions read 0 next frame: Completed or Canceled, never stuck
	LOG(VerbosityType::Verbose, "Input: player " + std::to_string(index) + " - context " + _name);
	return true;
}

void InputPlayer::ClearContexts()
{
	contexts.clear();
	contextOwners.clear();
}

bool InputPlayer::AcquireContext(const std::string& _name)
{
	if (!AddContext(_name)) return false;
	++contextOwners[_name];
	return true;
}

void InputPlayer::ReleaseContext(const std::string& _name)
{
	const auto _it = contextOwners.find(_name);
	if (_it == contextOwners.end()) return;	// cleared (editor Stop) or never acquired
	if (--_it->second > 0) return;
	contextOwners.erase(_it);
	RemoveContext(_name);
}

bool InputPlayer::HasContext(const std::string& _name) const
{
	return std::any_of(contexts.begin(), contexts.end(), [&](const ContextEntry& _entry) { return _entry.name == _name; });
}

bool InputPlayer::SetContextEnabled(const std::string& _name, const Bool _enabled)
{
	ContextEntry* _entry = FindContext(_name);
	if (!_entry) return false;
	if (_enabled && !_entry->enabled && _entry->asset->requireReleaseOnActivate)
		for (BindingRuntime& _binding : _entry->bindings) _binding.waitRelease = true;
	_entry->enabled = _enabled;
	return true;
}

bool InputPlayer::SetContextPriority(const std::string& _name, const int _priority)
{
	ContextEntry* _entry = FindContext(_name);
	if (!_entry) return false;
	_entry->priority = _priority;
	SortContexts();
	return true;
}

std::vector<std::tuple<std::string, int, Bool>> InputPlayer::GetContexts() const
{
	std::vector<std::tuple<std::string, int, Bool>> _list;
	for (const ContextEntry& _entry : contexts) _list.emplace_back(_entry.name, _entry.priority, _entry.enabled);
	return _list;
}

void InputPlayer::SortContexts()
{
	std::sort(contexts.begin(), contexts.end(), [](const ContextEntry& _a, const ContextEntry& _b)
		{
			return _a.priority != _b.priority ? _a.priority > _b.priority : _a.order < _b.order;
		});
}

void InputPlayer::ResolveBindings(ContextEntry& _entry, const Bool _waitRelease)
{
	_entry.bindings.assign(_entry.asset->bindings.size(), BindingRuntime{});
	for (size_t _i = 0; _i < _entry.bindings.size(); ++_i)
	{
		InputActionInstance* _instance = FindAction(_entry.asset->bindings[_i].action);
		_entry.bindings[_i].instance = _instance && _instance->action ? _instance : nullptr;
		_entry.bindings[_i].waitRelease = _waitRelease;
		_entry.bindings[_i].modifierMemories.assign(_entry.asset->bindings[_i].modifiers.size(), InputModifierMemory{});
	}
}

// ---- Actions

InputActionInstance* InputPlayer::FindAction(const std::string& _name)
{
	if (_name.empty()) return nullptr;
	if (const auto _found = instancesByName.find(_name); _found != instancesByName.end()) return _found->second;

	auto _instance = std::make_unique<InputActionInstance>();
	_instance->name = _name;
	_instance->action = InputAssets::GetAction(_name);	// nullptr: the warning is given once by InputAssets
	InputActionInstance* _pointer = _instance.get();
	instances.push_back(std::move(_instance));
	instancesByName[_name] = _pointer;	// before SetupInstance: two actions that watch each other find each other
	SetupInstance(*_pointer);
	return _pointer;
}

void InputPlayer::SetupInstance(InputActionInstance& _instance)
{
	orderDirty = true;
	_instance.triggerMemories.clear();
	_instance.modifierMemories.clear();
	if (!_instance.action) return;
	_instance.value.type = _instance.previousValue.type = _instance.action->valueType;
	_instance.modifierMemories.assign(_instance.action->modifiers.size(), InputModifierMemory{});
	_instance.triggerMemories.assign(_instance.action->triggers.size(), InputTriggerMemory{});
	for (size_t _i = 0; _i < _instance.action->triggers.size(); ++_i)
		_instance.action->triggers[_i]->Resolve(_instance.triggerMemories[_i], *this);	// may create the watched actions
}

void InputPlayer::ComputeOrder()
{
	// Depth first: an action comes after the actions its triggers watch (Chord, Combo...), so it sees their state of
	// this frame. A cycle cannot be ordered: it is reported and the action sees last frame's state.
	enum class Mark : std::uint8_t { None, Visiting, Done };
	std::unordered_map<const InputActionInstance*, Mark> _marks;
	order.clear();
	const std::function<void(InputActionInstance*)> _visit = [&](InputActionInstance* _instance)
		{
			Mark& _mark = _marks[_instance];
			if (_mark == Mark::Done) return;
			if (_mark == Mark::Visiting)
			{
				LOG_WARNING("Input: the triggers of \"" + _instance->name + "\" depend on themselves through other actions (cycle): it uses their state of the last frame");
				return;
			}
			_mark = Mark::Visiting;
			for (const InputTriggerMemory& _memory : _instance->triggerMemories)
				for (int _i = 0; _i < _memory.actionCount; ++_i)
					if (_memory.actions[_i] && _memory.actions[_i] != _instance)
						_visit(const_cast<InputActionInstance*>(_memory.actions[_i]));
			_marks[_instance] = Mark::Done;
			order.push_back(_instance);
		};
	for (const std::unique_ptr<InputActionInstance>& _instance : instances) _visit(_instance.get());
	orderDirty = false;
}

InputActionValue InputPlayer::GetActionValue(const std::string& _name) const
{
	const auto _found = instancesByName.find(_name);
	return _found == instancesByName.end() ? InputActionValue() : _found->second->value;
}

void InputPlayer::OnAssetChanged(const std::string& _name)
{
	if (const auto _found = instancesByName.find(_name); _found != instancesByName.end())
	{
		InputActionInstance& _instance = *_found->second;
		_instance.action = InputAssets::GetAction(_name);
		SetupInstance(_instance);
		for (ContextEntry& _entry : contexts) ResolveBindings(_entry, false);	// a binding to a missing action may now work
	}
	if (ContextEntry* _entry = FindContext(_name))
	{
		std::shared_ptr<const InputContext> _asset = InputAssets::GetContext(_name);
		if (!_asset) { RemoveContext(_name); return; }	// deleted or broken: its actions end next frame
		_entry->original = std::move(_asset);
		ApplyOverrides(*_entry);
		ResolveBindings(*_entry, false);
	}
}

// ---- Frame

void InputPlayer::Accumulate(InputActionInstance& _instance, BindingRuntime& _runtime, const FVector2& _value, const InputSource& _source)
{
	const InputValueType _type = _instance.action->valueType;
	const Float _magnitude = Magnitude(_type, _value);
	const Bool _active = _magnitude > 0.f;
	if (_active && !_runtime.wasActive) _runtime.activeSince = frame;
	_runtime.wasActive = _active;
	if (!_active) return;

	_instance.sum += _value;
	if (_magnitude > _instance.bestMagnitude) _instance.source = _source;	// the strongest binding is the source of the events

	switch (_instance.action->aggregation)
	{
	case InputAggregation::MaxMagnitude:
		if (_magnitude > _instance.bestMagnitude) _instance.chosen = _value;
		break;
	case InputAggregation::FirstActive:
		if (!_instance.hasChosen) _instance.chosen = _value;
		break;
	case InputAggregation::LastActive:
		if (!_instance.hasChosen || _runtime.activeSince > _instance.chosenSince) { _instance.chosen = _value; _instance.chosenSince = _runtime.activeSince; }
		break;
	default:
		break;
	}
	_instance.hasChosen = true;
	_instance.bestMagnitude = std::max(_instance.bestMagnitude, _magnitude);
}

void InputPlayer::Evaluate(const InputState& _state, const Float _deltaTime)
{
	const Float _delta = std::isfinite(_deltaTime) && _deltaTime > 0.f ? _deltaTime : 0.f;
	++frame;
	time += _delta;
	UpdateActiveDevice(_state);
	const Bool _capturing = rebind.has_value();	// the frame a rebind ends included: its key must not do the action
	if (_capturing) UpdateRebind(_state, _delta);

	for (const std::unique_ptr<InputActionInstance>& _instance : instances)
	{
		_instance->sum = _instance->chosen = FVector2();
		_instance->bestMagnitude = 0.f;
		_instance->hasChosen = false;
		_instance->chosenSince = 0;
		_instance->events = 0;
		_instance->source = InputSource();
	}

	consumed.clear();
	for (ContextEntry& _entry : contexts)
	{
		if (!_entry.enabled || _capturing) continue;
		const std::vector<InputBinding>& _bindings = _entry.asset->bindings;
		const size_t _consumedBefore = consumed.size();	// a context does not hide keys from itself
		for (size_t _i = 0; _i < _bindings.size(); ++_i)
		{
			BindingRuntime& _runtime = _entry.bindings[_i];
			if (!_runtime.instance) continue;
			const InputBinding& _binding = _bindings[_i];
			if (!_binding.source.IsValid()) continue;	// unbound by the player
			if (std::find(consumed.begin(), consumed.begin() + static_cast<std::ptrdiff_t>(_consumedBefore), _binding.source) != consumed.begin() + static_cast<std::ptrdiff_t>(_consumedBefore))
			{
				_runtime.wasActive = false;
				continue;
			}
			if (_runtime.instance->action->consumeInput) consumed.push_back(_binding.source);

			if (_runtime.waitRelease)
			{
				if (IsSourceHeld(_state, _binding.source, devices)) continue;
				_runtime.waitRelease = false;
			}
			const FVector2 _raw = ApplyDeadZone(_binding.source, ReadSource(_state, _binding.source, devices), _binding.deadZone);
			FVector2 _value = Scale(_binding.source, _raw, _binding.scale);
			if (!_binding.modifiers.empty())
				_value = ApplyModifiers(_binding.modifiers, _value, _runtime.instance->action->valueType, _runtime.modifierMemories.data(), _delta);
			Accumulate(*_runtime.instance, _runtime, _value, _binding.source);
		}
		if (_entry.asset->exclusive) break;
	}

	pending.clear();
	if (orderDirty) ComputeOrder();
	for (InputActionInstance* _instance : order) Finish(*_instance, _state, _delta);
}

void InputPlayer::Finish(InputActionInstance& _instance, const InputState& _state, const Float _deltaTime)
{
	_instance.previousValue = _instance.value;
	InputActionValue& _value = _instance.value;
	if (!_instance.action)
		_value.value = FVector2();
	else
	{
		_value.type = _instance.action->valueType;
		FVector2 _result = _instance.action->aggregation == InputAggregation::Sum || _instance.action->aggregation == InputAggregation::SumClamped
			? _instance.sum : _instance.chosen;
		if (_instance.action->aggregation == InputAggregation::SumClamped)
		{
			if (_value.type == InputValueType::Axis2D)
			{
				const Float _length = _result.Length();
				if (_length > 1.f) _result = FVector2(_result.x / _length, _result.y / _length);
			}
			else _result.x = std::clamp(_result.x, -1.f, 1.f);
		}
		if (!_instance.action->modifiers.empty())
			_result = ApplyModifiers(_instance.action->modifiers, _result, _value.type, _instance.modifierMemories.data(), _deltaTime);
		if (_value.type == InputValueType::Bool) _result = FVector2(Magnitude(_value.type, _result) > 0.f ? 1.f : 0.f, 0.f);
		else if (_value.type == InputValueType::Axis1D) _result.y = 0.f;
		_value.value = _result;
	}

	// The triggers. Without an explicit trigger, the implicit one: Triggered while the value is not 0.
	InputTriggerState _now = _value.IsNonZero() ? InputTriggerState::Triggered : InputTriggerState::None;
	if (_instance.action && !_instance.action->triggers.empty())
	{
		InputTriggerResult _result;
		const InputTriggerContext _context{ _value, _deltaTime, _state, devices };
		Bool _anyExplicit = false;
		for (size_t _i = 0; _i < _instance.action->triggers.size(); ++_i)
		{
			const InputTrigger& _trigger = *_instance.action->triggers[_i];
			_anyExplicit = _anyExplicit || _trigger.GetCategory() == InputTriggerCategory::Explicit;
			_result.Add(_trigger.GetCategory(), _trigger.Update(_instance.triggerMemories[_i], _context));
		}
		if (!_anyExplicit) _result.Add(InputTriggerCategory::Explicit, _now);
		_now = _result.Get();
	}
	const InputTriggerState _previous = _instance.state;
	_instance.previousState = _previous;
	_instance.state = _now;

	if (_previous == InputTriggerState::None) _instance.elapsedTime = _instance.triggeredTime = 0.f;
	else _instance.elapsedTime += _deltaTime;
	if (_now == InputTriggerState::Triggered && _previous == InputTriggerState::Triggered) _instance.triggeredTime += _deltaTime;

	const auto _emit = [&](const InputTriggerEvent _event)
		{
			_instance.events |= static_cast<std::uint8_t>(1u << static_cast<unsigned>(_event));
			pending.push_back(PendingEvent{ &_instance, _event });
			if (_instance.action && _instance.action->bufferTime > 0.f && _event == _instance.action->bufferEvent)
				buffer.Push(InputBuffer::Entry{ &_instance, _event, _instance.value, time, _instance.action->bufferTime, false });
		};
	using State = InputTriggerState;
	using Ev = InputTriggerEvent;
	if (_previous == State::None && _now != State::None) _emit(Ev::Started);
	if (_now == State::Ongoing) _emit(Ev::Ongoing);
	if (_now == State::Triggered) _emit(Ev::Triggered);
	if (_previous == State::Triggered && _now == State::None) _emit(Ev::Completed);
	if (_previous == State::Ongoing && _now == State::None) _emit(Ev::Canceled);
}

void InputPlayer::DispatchEvents()
{
	// pending is not touched by listeners (Evaluate is not re-entered), instances are never destroyed: safe to iterate.
	for (const PendingEvent& _pending : pending)
	{
		const InputActionInstance& _instance = *_pending.instance;
		InputActionEventData _data;
		_data.action = _instance.action.get();
		_data.event = _pending.event;
		_data.value = _instance.value;
		_data.previousValue = _instance.previousValue;
		_data.elapsedTime = _instance.elapsedTime;
		_data.triggeredTime = _instance.triggeredTime;
		_data.timestamp = time;
		_data.player = index;
		_data.source = _instance.source;
		_pending.instance->onEvent.Broadcast(_data);
	}
	if (!rebindResults.empty())
	{
		const std::vector<RebindResult> _results = std::move(rebindResults);	// a listener may start another rebind
		rebindResults.clear();
		for (const RebindResult& _result : _results) onRebind.Broadcast(_result);
	}
	if (bindingsChanged)
	{
		bindingsChanged = false;
		onBindingsChanged.Broadcast();
	}
	if (deviceChanged)
	{
		deviceChanged = false;
		onActiveDeviceChanged.Broadcast(activeDevice);
	}
}

void InputPlayer::UpdateActiveDevice(const InputState& _state)
{
	InputDeviceKind _device = activeDevice;
	int _pad = activeGamepad;
	if (devices.keyboardMouse && _state.WasKeyboardMouseUsed()) _device = InputDeviceKind::KeyboardMouse;
	for (unsigned int _slot = 0; _slot < InputState::MaxGamepads; ++_slot)
		if (devices.HasGamepad(_slot) && _state.WasGamepadUsed(_slot))
		{
			_device = InputDeviceKind::Gamepad;
			_pad = static_cast<int>(_slot);
			break;
		}
	if (_device == InputDeviceKind::Gamepad && !_state.GetGamepad(static_cast<unsigned>(_pad)).connected)	// unplugged
		_device = devices.keyboardMouse ? InputDeviceKind::KeyboardMouse : InputDeviceKind::None;
	if (_device != activeDevice || (_device == InputDeviceKind::Gamepad && _pad != activeGamepad)) deviceChanged = true;
	activeDevice = _device;
	activeGamepad = _pad;
}

// ---- Rebinding

std::string InputPlayer::OverrideKey(const std::string& _context, const std::string& _action, const int _slot)
{
	return _context + "|" + _action + "|" + std::to_string(_slot);
}

std::shared_ptr<const InputContext> InputPlayer::OriginalContext(const std::string& _context) const
{
	for (const ContextEntry& _entry : contexts)
		if (_entry.name == _context) return _entry.original;
	return InputAssets::GetContext(_context);
}

void InputPlayer::ApplyOverrides(ContextEntry& _entry)
{
	_entry.asset = _entry.original;
	const std::string _prefix = _entry.name + "|";
	const auto _first = overrides.lower_bound(_prefix);
	if (!_entry.original || _first == overrides.end() || !_first->first.starts_with(_prefix)) return;

	auto _copy = std::make_shared<InputContext>(*_entry.original);
	std::unordered_map<std::string, int> _slots;
	for (InputBinding& _binding : _copy->bindings)
	{
		const int _slot = _slots[_binding.action]++;
		if (!_binding.mappable) continue;
		if (const auto _found = overrides.find(OverrideKey(_entry.name, _binding.action, _slot)); _found != overrides.end())
			_binding.source = _found->second;
	}
	_entry.asset = std::move(_copy);
}

void InputPlayer::RefreshContext(const std::string& _context)
{
	bindingsChanged = true;
	if (ContextEntry* _entry = FindContext(_context))
	{
		ApplyOverrides(*_entry);
		ResolveBindings(*_entry, true);	// a key held now (the one just captured) waits for its release
	}
}

std::vector<MappableBinding> InputPlayer::GetMappableBindings(const std::string& _context) const
{
	std::vector<MappableBinding> _list;
	const std::shared_ptr<const InputContext> _asset = OriginalContext(_context);
	if (!_asset) return _list;
	std::unordered_map<std::string, int> _slots;
	for (const InputBinding& _binding : _asset->bindings)
	{
		MappableBinding _entry;
		_entry.context = _context;
		_entry.action = _binding.action;
		_entry.slot = _slots[_binding.action]++;
		_entry.defaultSource = _binding.source;
		_entry.source = _binding.source;
		_entry.mappable = _binding.mappable;
		if (const auto _found = overrides.find(OverrideKey(_context, _binding.action, _entry.slot)); _found != overrides.end() && _binding.mappable)
		{
			_entry.source = _found->second;
			_entry.overridden = true;
		}
		_list.push_back(std::move(_entry));
	}
	return _list;
}

bool InputPlayer::SetBindingOverride(const std::string& _context, const std::string& _action, const int _slot, const InputSource& _source)
{
	for (const MappableBinding& _binding : GetMappableBindings(_context))
	{
		if (_binding.action != _action || _binding.slot != _slot) continue;
		if (!_binding.mappable) return false;
		const std::string _key = OverrideKey(_context, _action, _slot);
		if (_source == _binding.defaultSource) overrides.erase(_key);	// back to the file: nothing to save
		else overrides[_key] = _source;
		RefreshContext(_context);
		return true;
	}
	return false;
}

bool InputPlayer::ClearBindingOverride(const std::string& _context, const std::string& _action, const int _slot)
{
	if (overrides.erase(OverrideKey(_context, _action, _slot)) == 0) return false;
	RefreshContext(_context);
	return true;
}

void InputPlayer::ClearBindingOverrides(const std::string& _context)
{
	std::vector<std::string> _touched;
	for (auto _it = overrides.begin(); _it != overrides.end();)
	{
		const std::string _name = _it->first.substr(0, _it->first.find('|'));
		if (!_context.empty() && _name != _context) { ++_it; continue; }
		_touched.push_back(_name);
		_it = overrides.erase(_it);
	}
	for (const std::string& _name : _touched) RefreshContext(_name);
}

std::vector<MappableBinding> InputPlayer::FindConflicts(const std::string& _context, const InputSource& _source, const std::string& _exceptAction, const int _exceptSlot) const
{
	std::vector<MappableBinding> _conflicts;
	if (!_source.IsValid()) return _conflicts;
	for (const MappableBinding& _binding : GetMappableBindings(_context))
		if (_binding.source == _source && !(_binding.action == _exceptAction && _binding.slot == _exceptSlot)) _conflicts.push_back(_binding);
	return _conflicts;
}

bool InputPlayer::StartRebind(const std::string& _context, const std::string& _action, const int _slot, RebindOptions _options)
{
	for (const MappableBinding& _binding : GetMappableBindings(_context))
	{
		if (_binding.action != _action || _binding.slot != _slot) continue;
		if (!_binding.mappable) return false;
		if (_options.keepDevice && _binding.defaultSource.IsValid())
		{
			using Kind = InputSource::Kind;
			const Kind _kind = _binding.defaultSource.kind;
			const Bool _pad = _kind == Kind::GamepadButton || _kind == Kind::GamepadAxis || _kind == Kind::GamepadStick;
			_options.capture.keyboard = _options.capture.mouse = !_pad;
			_options.capture.gamepad = _pad;
			_options.capture.scancodes = _kind == Kind::Scancode;
			_options.capture.sticks = _kind == Kind::GamepadStick;
		}
		if (rebind) CancelRebind();
		rebind = RebindState{ _context, _action, _slot, _options, frame, 0.f };
		return true;
	}
	return false;
}

void InputPlayer::CancelRebind()
{
	if (!rebind) return;
	RebindResult _result;
	_result.status = RebindResult::Status::Canceled;
	for (const MappableBinding& _binding : GetMappableBindings(rebind->context))
		if (_binding.action == rebind->action && _binding.slot == rebind->slot) _result.binding = _binding;
	_result.previous = _result.binding.source;
	rebind.reset();
	rebindResults.push_back(std::move(_result));
	for (ContextEntry& _entry : contexts) ResolveBindings(_entry, true);
}

void InputPlayer::UpdateRebind(const InputState& _state, const Float _deltaTime)
{
	RebindState& _rebind = *rebind;
	_rebind.elapsed += _deltaTime;

	const auto _current = [this, &_rebind]()
	{
		for (const MappableBinding& _binding : GetMappableBindings(_rebind.context))
			if (_binding.action == _rebind.action && _binding.slot == _rebind.slot) return _binding;
		return MappableBinding{ _rebind.context, _rebind.action, _rebind.slot };
	};
	const auto _finish = [this](RebindResult _result)
	{
		rebind.reset();
		rebindResults.push_back(std::move(_result));
		for (ContextEntry& _entry : contexts) ResolveBindings(_entry, true);	// the keys held now (Escape, the new key) wait for their release
	};

	RebindResult _result;
	_result.binding = _current();
	_result.previous = _result.binding.source;

	if (_rebind.options.cancel.IsValid() && WasSourcePressed(_state, _rebind.options.cancel, devices))
	{
		_result.status = RebindResult::Status::Canceled;
		_finish(std::move(_result));
		return;
	}
	const InputSource _captured = FindPressedSource(_state, devices, _rebind.options.capture);
	if (!_captured.IsValid())
	{
		if (_rebind.options.timeout > 0.f && _rebind.elapsed >= _rebind.options.timeout)
		{
			_result.status = RebindResult::Status::TimedOut;
			_finish(std::move(_result));
		}
		return;
	}

	const std::string _context = _rebind.context, _action = _rebind.action;
	const int _slot = _rebind.slot;
	const RebindConflictPolicy _policy = _rebind.options.conflicts;
	_result.conflicts = FindConflicts(_context, _captured, _action, _slot);
	const Bool _fixedConflict = std::any_of(_result.conflicts.begin(), _result.conflicts.end(), [](const MappableBinding& _b) { return !_b.mappable; });
	if (!_result.conflicts.empty() && (_policy == RebindConflictPolicy::Refuse || (_policy != RebindConflictPolicy::Allow && _fixedConflict)))
	{
		_result.status = RebindResult::Status::Refused;
		_finish(std::move(_result));
		return;
	}
	if (_policy == RebindConflictPolicy::Swap || _policy == RebindConflictPolicy::Unbind)
		for (const MappableBinding& _other : _result.conflicts)
		{
			SetBindingOverride(_context, _other.action, _other.slot, _policy == RebindConflictPolicy::Swap ? _result.previous : InputSource());
			MappableBinding _changed = _other;
			_changed.source = _policy == RebindConflictPolicy::Swap ? _result.previous : InputSource();
			_result.changed.push_back(std::move(_changed));
		}
	SetBindingOverride(_context, _action, _slot, _captured);
	_result.status = RebindResult::Status::Bound;
	_result.binding = _current();
	_finish(std::move(_result));
}

std::string InputPlayer::EncodeBindingOverrides() const
{
	std::string _text = "version = 1\n";
	for (const auto& [_key, _source] : overrides)
	{
		const size_t _a = _key.find('|'), _b = _key.rfind('|');
		_text += "override = " + _key.substr(0, _a) + " | " + _key.substr(_a + 1, _b - _a - 1) + " | " + _key.substr(_b + 1) + " | "
			+ (_source.IsValid() ? _source.ToString() : std::string("None")) + "\n";
	}
	return _text;
}

bool InputPlayer::DecodeBindingOverrides(const std::string& _text, std::vector<std::string>* _warnings)
{
	const auto _trim = [](const std::string& _part)
	{
		const size_t _first = _part.find_first_not_of(" \t\r"), _last = _part.find_last_not_of(" \t\r");
		return _first == std::string::npos ? std::string() : _part.substr(_first, _last - _first + 1);
	};
	const auto _warn = [_warnings](const std::string& _message) { if (_warnings) _warnings->push_back(_message); };

	std::map<std::string, InputSource> _read;
	std::stringstream _stream(_text);
	std::string _line;
	int _number = 0;
	while (std::getline(_stream, _line))
	{
		++_number;
		_line = _trim(_line);
		if (_line.empty() || _line[0] == '#') continue;
		const size_t _equal = _line.find('=');
		const std::string _key = _trim(_line.substr(0, _equal));
		const std::string _value = _equal == std::string::npos ? "" : _trim(_line.substr(_equal + 1));
		if (_key == "version")
		{
			if (_value != "1") _warn("line " + std::to_string(_number) + ": version " + _value + " is newer than this engine (1)");
			continue;
		}
		if (_key != "override") { _warn("line " + std::to_string(_number) + ": unknown \"" + _key + "\""); continue; }

		std::vector<std::string> _parts;
		std::stringstream _fields(_value);
		for (std::string _part; std::getline(_fields, _part, '|');) _parts.push_back(_trim(_part));
		int _slot = -1;
		if (_parts.size() == 4) { try { _slot = std::stoi(_parts[2]); } catch (const std::exception&) { } }
		const InputSource _source = _parts.size() == 4 ? InputSource::Parse(_parts[3]) : InputSource();
		if (_parts.size() != 4 || _parts[0].empty() || _parts[1].empty() || _slot < 0 || (!_source.IsValid() && _parts[3] != "None"))
		{
			_warn("line " + std::to_string(_number) + ": unreadable override \"" + _value + "\"");
			continue;
		}
		_read[OverrideKey(_parts[0], _parts[1], _slot)] = _source;
	}

	overrides = std::move(_read);
	bindingsChanged = true;
	for (ContextEntry& _entry : contexts)
	{
		ApplyOverrides(_entry);
		ResolveBindings(_entry, true);
	}
	return true;
}

std::filesystem::path InputPlayer::GetBindingsPath() const
{
	return SaveManager::GetSavePath("InputBindings_P" + std::to_string(index)).replace_extension(".kinputsave");
}

bool InputPlayer::SaveBindings() const
{
	const std::filesystem::path _path = GetBindingsPath();
	std::error_code _error;
	std::filesystem::create_directories(_path.parent_path(), _error);
	std::ofstream _file(_path, std::ios::binary | std::ios::trunc);
	if (!_file)
	{
		LOG_WARNING("Input: cannot write the keys of player " + std::to_string(index) + " (" + _path.string() + ")");
		return false;
	}
	_file << EncodeBindingOverrides();
	return static_cast<bool>(_file);
}

bool InputPlayer::LoadBindings()
{
	const std::filesystem::path _path = GetBindingsPath();
	std::error_code _error;
	if (!std::filesystem::exists(_path, _error)) return true;
	std::ifstream _file(_path, std::ios::binary);
	if (!_file)
	{
		LOG_WARNING("Input: cannot read " + _path.string());
		return false;
	}
	std::stringstream _buffer;
	_buffer << _file.rdbuf();
	std::vector<std::string> _warnings;
	DecodeBindingOverrides(_buffer.str(), &_warnings);
	for (const std::string& _warning : _warnings) LOG_WARNING("Input: " + _path.filename().string() + ": " + _warning);
	LOG(VerbosityType::Log, "Input: keys of player " + std::to_string(index) + " loaded (" + std::to_string(overrides.size()) + " changed)");
	return true;
}
