#include "InputTriggers.h"
#include "Input/InputPlayer.h"

using namespace Krampus;

namespace
{
	std::vector<std::string> SplitNames(const std::string& _text)
	{
		std::vector<std::string> _names;
		std::stringstream _stream(_text);
		std::string _name;
		while (std::getline(_stream, _name, ','))
		{
			const size_t _first = _name.find_first_not_of(' ');
			if (_first == std::string::npos) continue;
			_names.push_back(_name.substr(_first, _name.find_last_not_of(' ') - _first + 1));
		}
		return _names;
	}

	// ---- Fundamental triggers

	class DownTrigger final : public InputTrigger
	{
	public:
		InputTriggerState Update(InputTriggerMemory&, const InputTriggerContext& _context) const override
		{
			return IsActuated(_context) ? InputTriggerState::Triggered : InputTriggerState::None;
		}
	};

	class PressedTrigger final : public InputTrigger
	{
	public:
		InputTriggerState Update(InputTriggerMemory& _memory, const InputTriggerContext& _context) const override
		{
			const Bool _actuated = IsActuated(_context);
			const Bool _rising = _actuated && !_memory.wasActuated;
			_memory.wasActuated = _actuated;
			return _rising ? InputTriggerState::Triggered : InputTriggerState::None;
		}
	};

	class ReleasedTrigger final : public InputTrigger
	{
	public:
		InputTriggerState Update(InputTriggerMemory& _memory, const InputTriggerContext& _context) const override
		{
			const Bool _actuated = IsActuated(_context);
			const Bool _released = !_actuated && _memory.wasActuated;
			_memory.wasActuated = _actuated;
			if (_actuated) return InputTriggerState::Ongoing;
			return _released ? InputTriggerState::Triggered : InputTriggerState::None;
		}
	};

	class HoldTrigger final : public InputTrigger
	{
	public:
		Float	holdTime	= 0.5f;
		Bool	oneShot		= false;

		HoldTrigger(const Float _holdTime = 0.5f, const Bool _oneShot = false) : holdTime(_holdTime), oneShot(_oneShot) { }

		void VisitParams(InputParamVisitor& _visitor) override
		{
			InputTrigger::VisitParams(_visitor);
			_visitor.FloatParam("holdTime", "Seconds to hold before it triggers.", holdTime, 0.f, 60.f);
			_visitor.BoolParam("oneShot", "Triggers once per hold (else every frame after the hold time).", oneShot);
		}

		InputTriggerState Update(InputTriggerMemory& _memory, const InputTriggerContext& _context) const override
		{
			if (!IsActuated(_context))
			{
				_memory.time = 0.f;
				_memory.flag = false;
				return InputTriggerState::None;
			}
			_memory.time += _context.deltaTime;
			if (_memory.time < holdTime) return InputTriggerState::Ongoing;
			if (oneShot && _memory.flag) return InputTriggerState::None;	// fired: Completed until released
			_memory.flag = true;
			return InputTriggerState::Triggered;
		}
	};

	class HoldAndReleaseTrigger final : public InputTrigger
	{
	public:
		Float	holdTime	= 0.5f;

		void VisitParams(InputParamVisitor& _visitor) override
		{
			InputTrigger::VisitParams(_visitor);
			_visitor.FloatParam("holdTime", "Seconds to hold before a release triggers.", holdTime, 0.f, 60.f);
		}

		InputTriggerState Update(InputTriggerMemory& _memory, const InputTriggerContext& _context) const override
		{
			if (IsActuated(_context))
			{
				_memory.time += _context.deltaTime;
				_memory.wasActuated = true;
				return InputTriggerState::Ongoing;
			}
			const Bool _released = _memory.wasActuated && _memory.time >= holdTime;
			_memory.wasActuated = false;
			_memory.time = 0.f;
			return _released ? InputTriggerState::Triggered : InputTriggerState::None;
		}
	};

	class TapTrigger final : public InputTrigger
	{
	public:
		Float	maxTime		= 0.2f;

		void VisitParams(InputParamVisitor& _visitor) override
		{
			InputTrigger::VisitParams(_visitor);
			_visitor.FloatParam("maxTime", "Longest press, in seconds, that still counts as a tap.", maxTime, 0.f, 10.f);
		}

		InputTriggerState Update(InputTriggerMemory& _memory, const InputTriggerContext& _context) const override
		{
			if (IsActuated(_context))
			{
				if (!_memory.wasActuated) { _memory.time = 0.f; _memory.flag = false; }
				else _memory.time += _context.deltaTime;
				_memory.wasActuated = true;
				if (_memory.time > maxTime) _memory.flag = true;	// too long: no tap for this press
				return _memory.flag ? InputTriggerState::None : InputTriggerState::Ongoing;
			}
			const Bool _tap = _memory.wasActuated && !_memory.flag;
			_memory.wasActuated = false;
			return _tap ? InputTriggerState::Triggered : InputTriggerState::None;
		}
	};

	class MultiTapTrigger final : public InputTrigger
	{
	public:
		int		tapCount	= 2;
		Float	interval	= 0.3f;

		explicit MultiTapTrigger(const int _count = 2) : tapCount(_count) { }

		void VisitParams(InputParamVisitor& _visitor) override
		{
			InputTrigger::VisitParams(_visitor);
			_visitor.IntParam("tapCount", "Presses needed (2: double tap).", tapCount, 2, 10);
			_visitor.FloatParam("interval", "Most seconds between two presses.", interval, 0.01f, 5.f);
		}

		InputTriggerState Update(InputTriggerMemory& _memory, const InputTriggerContext& _context) const override
		{
			const Bool _actuated = IsActuated(_context);
			const Bool _rising = _actuated && !_memory.wasActuated;
			_memory.wasActuated = _actuated;
			if (_rising)
			{
				_memory.count = _memory.count > 0 && _memory.time <= interval ? _memory.count + 1 : 1;
				_memory.time = 0.f;
				if (_memory.count >= tapCount)
				{
					_memory.count = 0;
					return InputTriggerState::Triggered;
				}
			}
			else if (_memory.count > 0)
			{
				_memory.time += _context.deltaTime;
				if (_memory.time > interval) _memory.count = 0;	// too slow: start again
			}
			return _memory.count > 0 ? InputTriggerState::Ongoing : InputTriggerState::None;
		}
	};

	class PulseTrigger final : public InputTrigger
	{
	public:
		Float	interval		= 0.5f;
		Bool	triggerOnStart	= true;
		int		limit			= 0;

		void VisitParams(InputParamVisitor& _visitor) override
		{
			InputTrigger::VisitParams(_visitor);
			_visitor.FloatParam("interval", "Seconds between two triggers while held.", interval, 0.01f, 60.f);
			_visitor.BoolParam("triggerOnStart", "Also triggers at the press.", triggerOnStart);
			_visitor.IntParam("limit", "Most triggers per hold (0: no limit).", limit, 0, 1000);
		}

		InputTriggerState Update(InputTriggerMemory& _memory, const InputTriggerContext& _context) const override
		{
			const Bool _actuated = IsActuated(_context);
			const Bool _rising = _actuated && !_memory.wasActuated;
			_memory.wasActuated = _actuated;
			if (!_actuated) return InputTriggerState::None;
			if (_rising)
			{
				_memory.time = 0.f;
				_memory.count = 0;
				if (triggerOnStart) { ++_memory.count; return InputTriggerState::Triggered; }
				return InputTriggerState::Ongoing;
			}
			_memory.time += _context.deltaTime;
			if (_memory.time >= interval && (limit == 0 || _memory.count < limit))
			{
				_memory.time -= interval;
				++_memory.count;
				return InputTriggerState::Triggered;
			}
			return InputTriggerState::Ongoing;
		}
	};

	class ToggleTrigger final : public InputTrigger
	{
	public:
		InputTriggerState Update(InputTriggerMemory& _memory, const InputTriggerContext& _context) const override
		{
			const Bool _actuated = IsActuated(_context);
			if (_actuated && !_memory.wasActuated) _memory.flag = !_memory.flag;
			_memory.wasActuated = _actuated;
			return _memory.flag ? InputTriggerState::Triggered : InputTriggerState::None;
		}
	};

	class ThresholdTrigger final : public InputTrigger
	{
	public:
		Float	minimum	= 0.5f;
		Float	maximum	= 1.f;

		void VisitParams(InputParamVisitor& _visitor) override
		{
			_visitor.FloatParam("minimum", "Triggered from this magnitude...", minimum, 0.f, 100.f);
			_visitor.FloatParam("maximum", "...up to this one (a trigger half pressed: 0.2 to 0.8).", maximum, 0.f, 100.f);
		}

		InputTriggerState Update(InputTriggerMemory&, const InputTriggerContext& _context) const override
		{
			const Float _magnitude = _context.value.Magnitude();
			return _magnitude >= minimum && _magnitude <= maximum && _magnitude > 0.f ? InputTriggerState::Triggered : InputTriggerState::None;
		}
	};

	// ---- Triggers that watch other actions or inputs

	// Chord (implicit), Blocker, ActionDependency: the state of another action.
	class ActionStateTrigger final : public InputTrigger
	{
	public:
		std::string				action;
		Bool					requireTriggered	= true;
		InputTriggerCategory	category;

		explicit ActionStateTrigger(const InputTriggerCategory _category = InputTriggerCategory::Implicit) : category(_category) { }

		InputTriggerCategory GetCategory() const override { return category; }

		void VisitParams(InputParamVisitor& _visitor) override
		{
			_visitor.TextParam("action", "The other action.", action);
			if (category == InputTriggerCategory::Implicit)
				_visitor.BoolParam("requireTriggered", "True: the other action must be triggered. False: it must not be.", requireTriggered);
		}

		void Resolve(InputTriggerMemory& _memory, InputPlayer& _player) const override
		{
			_memory.actions[0] = action.empty() ? nullptr : _player.FindAction(action);
			_memory.actionCount = _memory.actions[0] ? 1 : 0;
		}

		InputTriggerState Update(InputTriggerMemory& _memory, const InputTriggerContext&) const override
		{
			const Bool _triggered = _memory.actions[0] && _memory.actions[0]->IsTriggered();
			return _triggered == requireTriggered ? InputTriggerState::Triggered : InputTriggerState::None;
		}
	};

	// Combo (actions in order) and Sequence (inputs in order), each step within `interval` of the last.
	class OrderedTrigger final : public InputTrigger
	{
	public:
		std::string		steps;
		Float			interval	= 0.5f;
		Bool			inputs		= false;	// Sequence: the steps are inputs ("Key.Down, Key.Right"), else actions

		explicit OrderedTrigger(const Bool _inputs = false) : inputs(_inputs) { }

		void VisitParams(InputParamVisitor& _visitor) override
		{
			_visitor.TextParam("steps", inputs ? "Inputs to press in this order: \"Key.Down, Key.Right, Key.J\"." : "Actions to trigger in this order: \"Punch, Punch, Kick\".", steps);
			_visitor.FloatParam("interval", "Most seconds between two steps.", interval, 0.01f, 10.f);
		}

		void Resolve(InputTriggerMemory& _memory, InputPlayer& _player) const override
		{
			_memory.actionCount = _memory.sourceCount = 0;
			for (const std::string& _name : SplitNames(steps))
			{
				if (inputs && _memory.sourceCount < static_cast<int>(InputTriggerMemory::MAX_REFERENCES))
				{
					const InputSource _source = InputSource::Parse(_name);
					if (_source.IsValid()) _memory.sources[_memory.sourceCount++] = _source;
					else LOG_WARNING("Input: Sequence trigger, unknown input \"" + _name + "\"");
				}
				else if (!inputs && _memory.actionCount < static_cast<int>(InputTriggerMemory::MAX_REFERENCES))
					_memory.actions[_memory.actionCount++] = _player.FindAction(_name);
			}
		}

		InputTriggerState Update(InputTriggerMemory& _memory, const InputTriggerContext& _context) const override
		{
			const int _stepCount = inputs ? _memory.sourceCount : _memory.actionCount;
			if (_stepCount == 0) return InputTriggerState::None;
			if (_memory.count > 0)
			{
				_memory.time += _context.deltaTime;
				if (_memory.time > interval) _memory.count = 0;	// too slow
			}

			const auto _happened = [&](const int _step)
				{
					if (inputs) return WasSourcePressed(_context.state, _memory.sources[_step], _context.devices);
					return _memory.actions[_step] && _memory.actions[_step]->JustTriggered();
				};
			if (_happened(_memory.count))
			{
				++_memory.count;
				_memory.time = 0.f;
				if (_memory.count >= _stepCount)
				{
					_memory.count = 0;
					return InputTriggerState::Triggered;
				}
			}
			else
			{
				// A wrong step breaks the combo (it may start a new one).
				for (int _step = 0; _step < _stepCount; ++_step)
					if (_happened(_step))
					{
						_memory.count = _step == 0 ? 1 : 0;
						_memory.time = 0.f;
						break;
					}
			}
			return _memory.count > 0 ? InputTriggerState::Ongoing : InputTriggerState::None;
		}
	};
}

void InputTrigger::VisitParams(InputParamVisitor& _visitor)
{
	_visitor.FloatParam("actuation", "Magnitude from which the input counts as pressed (0 to 1).", actuationThreshold, 0.f, 1.f);
}

std::unique_ptr<InputExtension> InputTrigger::CreateDefault() const
{
	return Registry::Create(GetKindName());
}

void InputTrigger::RegisterBuiltIns()
{
	const auto _add = [](const char* _name, const char* _tooltip, std::function<std::unique_ptr<InputTrigger>()> _create)
		{
			Registry::Register(_name, _tooltip, std::move(_create), true);
		};
	_add("Down", "Triggered every frame while pressed.", []() { return std::make_unique<DownTrigger>(); });
	_add("Pressed", "Triggered once, at the press.", []() { return std::make_unique<PressedTrigger>(); });
	_add("Released", "Triggered once, at the release.", []() { return std::make_unique<ReleasedTrigger>(); });
	_add("Hold", "Triggered once held long enough.", []() { return std::make_unique<HoldTrigger>(); });
	_add("LongPress", "Triggered once after a long hold (1 s by default).", []() { return std::make_unique<HoldTrigger>(1.f, true); });
	_add("HoldAndRelease", "Triggered at the release of a hold long enough.", []() { return std::make_unique<HoldAndReleaseTrigger>(); });
	_add("Tap", "Triggered at the release of a short press.", []() { return std::make_unique<TapTrigger>(); });
	_add("DoubleTap", "Triggered at the second of two quick presses.", []() { return std::make_unique<MultiTapTrigger>(2); });
	_add("MultiTap", "Triggered at the last of several quick presses.", []() { return std::make_unique<MultiTapTrigger>(3); });
	_add("Pulse", "Triggered again and again while held.", []() { return std::make_unique<PulseTrigger>(); });
	_add("Toggle", "Each press turns it on or off.", []() { return std::make_unique<ToggleTrigger>(); });
	_add("Threshold", "Triggered while the magnitude is between two values.", []() { return std::make_unique<ThresholdTrigger>(); });
	_add("Chord", "Needs another action triggered at the same time (Ctrl + S).", []() { return std::make_unique<ActionStateTrigger>(InputTriggerCategory::Implicit); });
	_add("ActionDependency", "Needs another action triggered (or not triggered).", []() { return std::make_unique<ActionStateTrigger>(InputTriggerCategory::Implicit); });
	_add("Blocker", "Blocks this action while another action is triggered.", []() { return std::make_unique<ActionStateTrigger>(InputTriggerCategory::Blocker); });
	_add("Combo", "Triggered when other actions trigger in order, quickly enough.", []() { return std::make_unique<OrderedTrigger>(false); });
	_add("Sequence", "Triggered when inputs are pressed in order, quickly enough.", []() { return std::make_unique<OrderedTrigger>(true); });
}

void InputTriggerResult::Add(const InputTriggerCategory _category, const InputTriggerState _state)
{
	if (_state == InputTriggerState::Ongoing) anyOngoing = true;
	switch (_category)
	{
	case InputTriggerCategory::Explicit:
		anyExplicit = true;
		if (_state == InputTriggerState::Triggered) explicitTriggered = true;
		break;
	case InputTriggerCategory::Implicit:
		anyImplicit = true;
		if (_state != InputTriggerState::Triggered) implicitAllTriggered = false;
		break;
	case InputTriggerCategory::Blocker:
		if (_state == InputTriggerState::Triggered) blocked = true;
		break;
	}
}

InputTriggerState InputTriggerResult::Get() const
{
	if (blocked) return InputTriggerState::None;
	if (explicitTriggered && implicitAllTriggered) return InputTriggerState::Triggered;
	return anyOngoing || explicitTriggered ? InputTriggerState::Ongoing : InputTriggerState::None;	// pressed, but the chord is missing: Ongoing
}
