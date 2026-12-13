#include "AnimationPlayback.h"
#include <algorithm>
#include <cmath>

using namespace Krampus;

float AnimationPlayback::StateEnd(const AnimationEvent& _event) const
{
	return std::min(_event.time + _event.duration, animation->duration);
}

float AnimationPlayback::GetNormalizedTime() const
{
	return animation && animation->duration > 0.f ? std::clamp(time / animation->duration, 0.f, 1.f) : 0.f;
}

void AnimationPlayback::Start(std::shared_ptr<const SkeletalAnimation> _animation, PlayMode _mode, float _startTime, std::vector<FiredEvent>& _out)
{
	EndActive(_out);
	animation = std::move(_animation);
	mode = _mode;
	direction = 1;
	finished = false;
	paused = false;
	stopped = !animation;
	inclusive = true;
	active.assign(animation ? animation->events.size() : 0, 0);
	time = animation ? std::clamp(_startTime, 0.f, animation->duration) : 0.f;
}

void AnimationPlayback::Stop(std::vector<FiredEvent>& _out)
{
	EndActive(_out);
	stopped = true;
}

void AnimationPlayback::Seek(float _time, std::vector<FiredEvent>& _out)
{
	if (!animation) return;
	time = std::clamp(std::isfinite(_time) ? _time : 0.f, 0.f, animation->duration);
	EndActive(_out, time);
	inclusive = true;
	finished = false;
}

void AnimationPlayback::EndActive(std::vector<FiredEvent>& _out, float _keepAt)
{
	if (!animation) return;
	for (size_t _i = 0; _i < active.size() && _i < animation->events.size(); ++_i)
	{
		if (!active[_i]) continue;
		const AnimationEvent& _event = animation->events[_i];
		if (_keepAt >= 0.f && _event.time <= _keepAt && _keepAt <= StateEnd(_event)) continue;
		_out.push_back({ animation, &_event, FiredEvent::Kind::End, StateEnd(_event) });
		active[_i] = 0;
	}
}

void AnimationPlayback::Cross(float _from, float _to, bool _includeFrom, std::vector<FiredEvent>& _out)
{
	const size_t _first = _out.size();
	const bool _forward = _to >= _from;
	const auto _in = [&](float _x)
	{
		if (_forward) return (_includeFrom ? _from <= _x : _from < _x) && _x <= _to;
		return _to <= _x && (_includeFrom ? _x <= _from : _x < _from);
	};
	for (size_t _i = 0; _i < animation->events.size(); ++_i)
	{
		const AnimationEvent& _event = animation->events[_i];
		if (_event.duration <= 0.f)
		{
			if (_in(_event.time)) _out.push_back({ animation, &_event, FiredEvent::Kind::Notify, _event.time });
			continue;
		}
		const float _enter = _forward ? _event.time : StateEnd(_event), _exit = _forward ? StateEnd(_event) : _event.time;
		bool _active = active[_i] != 0;
		if (!_active && _in(_enter)) { _out.push_back({ animation, &_event, FiredEvent::Kind::Begin, _enter }); _active = true; }
		if (_active && _in(_exit)) { _out.push_back({ animation, &_event, FiredEvent::Kind::End, _exit }); _active = false; }
		active[_i] = _active ? 1 : 0;
	}
	// In the order passed (stable: a Begin stays before its End at the same time).
	std::stable_sort(_out.begin() + _first, _out.end(), [_forward](const FiredEvent& _a, const FiredEvent& _b) { return _forward ? _a.time < _b.time : _a.time > _b.time; });
}

void AnimationPlayback::Advance(float _deltaTime, std::vector<FiredEvent>& _out)
{
	if (!animation || stopped || finished || paused || !std::isfinite(_deltaTime)) return;
	const float _duration = animation->duration;
	float _delta = _deltaTime * speed * static_cast<float>(direction);
	if (_delta == 0.f || _duration <= 0.f) return;

	for (int _segment = 0; _delta != 0.f; ++_segment)
	{
		if (_segment >= MAX_SEGMENTS)
		{
			// Too many cycles at once: the rest is skipped without events (see the class comment).
			if (mode == PlayMode::Loop) time = std::fmod(std::fmod(time + _delta, _duration) + _duration, _duration);
			else if (mode == PlayMode::PingPong)
			{
				const float _phase = std::fmod(std::fmod(time + _delta, 2.f * _duration) + 2.f * _duration, 2.f * _duration);
				time = _phase <= _duration ? _phase : 2.f * _duration - _phase;
			}
			inclusive = false;
			return;
		}
		const float _target = time + _delta;
		if (_delta > 0.f && _target < _duration)
		{
			Cross(time, _target, inclusive, _out);
			time = _target;
			break;
		}
		if (_delta < 0.f && _target > 0.f)
		{
			Cross(time, _target, inclusive, _out);
			time = _target;
			break;
		}
		// An end is reached.
		const float _end = _delta > 0.f ? _duration : 0.f;
		Cross(time, _end, inclusive, _out);
		_delta = _target - _end;
		switch (mode)
		{
		case PlayMode::Once:
			time = _end;
			finished = true;
			return;
		case PlayMode::Loop:
			time = _end == _duration ? 0.f : _duration;	// wraps to the other end
			inclusive = true;
			if (_delta == 0.f) return;		// stopped exactly on the end: the events of the other end fire next time
			break;
		case PlayMode::PingPong:
			time = _end;
			direction = -direction;
			_delta = -_delta;
			inclusive = false;
			break;
		}
	}
	inclusive = false;
}
