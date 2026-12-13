#include "SkeletalAnimation.h"
#include "Skeletal/SharedAsset.h"
#include "Skeletal/SkeletonInstance.h"
#include "Skeletal/TextParse.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <set>
#include <sstream>

using namespace Krampus;
using namespace Krampus::TextParse;

namespace
{
	/// <returns>Index of the last key at or before _time, -1 when _time is before every key.</returns>
	template <typename Key>
	int KeyAt(const std::vector<Key>& _keys, float _time)
	{
		const auto _after = std::upper_bound(_keys.begin(), _keys.end(), _time, [](float _t, const Key& _k) { return _t < _k.time; });
		return static_cast<int>(_after - _keys.begin()) - 1;
	}

	template <typename Key>
	void SortKeys(std::vector<Key>& _keys)
	{
		std::stable_sort(_keys.begin(), _keys.end(), [](const Key& _a, const Key& _b) { return _a.time < _b.time; });
	}

	float& Channel(BoneTransform& _t, BoneChannel _channel)
	{
		switch (_channel)
		{
		case BoneChannel::X:		return _t.position.x;
		case BoneChannel::Y:		return _t.position.y;
		case BoneChannel::Rotation:	return _t.rotation;
		case BoneChannel::ScaleX:	return _t.scale.x;
		case BoneChannel::ScaleY:	return _t.scale.y;
		default:					return _t.shear;
		}
	}

	std::uint32_t LerpColor(std::uint32_t _a, std::uint32_t _b, float _t)
	{
		std::uint32_t _out = 0;
		for (int _shift = 0; _shift < 32; _shift += 8)
		{
			const float _x = static_cast<float>((_a >> _shift) & 0xFF), _y = static_cast<float>((_b >> _shift) & 0xFF);
			_out |= static_cast<std::uint32_t>(std::clamp(std::lround(_x + (_y - _x) * _t), 0L, 255L)) << _shift;
		}
		return _out;
	}
}

float Krampus::UnwrapNear(float _value, float _reference)
{
	return _reference + std::remainder(_value - _reference, 360.f);
}

// ---- Asset

void SkeletalAnimation::Sort()
{
	for (BoneTrack& _track : boneTracks) _track.curve.Sort();
	for (AttachmentTrack& _track : attachmentTracks) SortKeys(_track.keys);
	for (ColorTrack& _track : colorTracks) SortKeys(_track.keys);
	SortKeys(drawOrder.keys);
	SortKeys(events);
}

bool SkeletalAnimation::Validate(std::vector<std::string>* _errors) const
{
	size_t _found = 0;
	const auto _report = [&](std::string _line) { ++_found; if (_errors) _errors->push_back(std::move(_line)); };
	const auto _time = [](float _t) { return std::isfinite(_t); };

	if (!std::isfinite(duration) || duration <= 0.f) _report("duration must be above 0");
	if (!std::isfinite(fps) || fps <= 0.f) _report("fps must be above 0");
	std::set<std::pair<std::uint32_t, int>> _channels;
	for (const BoneTrack& _track : boneTracks)
	{
		const std::string _label = std::format("Track bone {} channel {}", _track.bone, static_cast<int>(_track.channel));
		if (static_cast<int>(_track.channel) > static_cast<int>(BoneChannel::Shear)) _report(_label + ": unknown channel");
		if (!_channels.insert({ _track.bone, static_cast<int>(_track.channel) }).second) _report(_label + ": twice");
		for (const CurveKey& _key : _track.curve.keys)
			if (!_time(_key.time) || !std::isfinite(_key.value) || !std::isfinite(_key.arriveTangent) || !std::isfinite(_key.leaveTangent)) { _report(_label + ": key not finite"); break; }
		if (!std::is_sorted(_track.curve.keys.begin(), _track.curve.keys.end(), [](const CurveKey& _a, const CurveKey& _b) { return _a.time < _b.time; })) _report(_label + ": keys not sorted");
	}
	const auto _checkKeys = [&](const auto& _keys, const std::string& _label)
	{
		for (const auto& _key : _keys) if (!_time(_key.time)) { _report(_label + ": key time not finite"); return; }
		if (!std::is_sorted(_keys.begin(), _keys.end(), [](const auto& _a, const auto& _b) { return _a.time < _b.time; })) _report(_label + ": keys not sorted");
	};
	for (const AttachmentTrack& _track : attachmentTracks) _checkKeys(_track.keys, std::format("Attachment track of slot {}", _track.slot));
	for (const ColorTrack& _track : colorTracks) _checkKeys(_track.keys, std::format("Color track of slot {}", _track.slot));
	_checkKeys(drawOrder.keys, "Draw order track");
	_checkKeys(events, "Events");
	for (const AnimationEvent& _event : events)
	{
		if (_event.name.empty()) _report("An event has no name");
		if (!std::isfinite(_event.duration) || _event.duration < 0.f) _report(std::format("Event \"{}\": duration must be 0 or more", _event.name));
		if (_event.time < 0.f || _event.time > duration) _report(std::format("Event \"{}\": time outside the animation", _event.name));
	}
	return _found == 0;
}

std::string SkeletalAnimation::Encode() const
{
	std::string _text = std::format("# Krampus skeletal animation\nversion = {}\nskeleton = {}\nduration = {}\nfps = {}\n", VERSION, skeleton, duration, fps);
	for (const BoneTrack& _track : boneTracks)
		_text += std::format("track = {} | {}\n", _track.bone, static_cast<int>(_track.channel)) + _track.curve.Encode();
	for (const AttachmentTrack& _track : attachmentTracks)
		for (const AttachmentTrack::Key& _key : _track.keys) _text += std::format("attachment = {} | {} | {}\n", _track.slot, _key.time, _key.name);
	for (const ColorTrack& _track : colorTracks)
		for (const ColorTrack::Key& _key : _track.keys) _text += std::format("color = {} | {} | {:08X} | {}\n", _track.slot, _key.time, _key.rgba, _key.linear ? 1 : 0);
	for (const DrawOrderTrack::Key& _key : drawOrder.keys)
	{
		_text += std::format("draworder = {} |", _key.time);
		for (const std::uint32_t _slot : _key.slots) _text += std::format(" {}", _slot);
		_text += "\n";
	}
	for (const AnimationEvent& _event : events)
		_text += std::format("event = {} | {} | {} | {}\n", _event.time, _event.duration, _event.name, _event.payload);
	return _text;
}

bool SkeletalAnimation::Decode(const std::string& _text, SkeletalAnimation& _out, std::vector<std::string>* _errors)
{
	_out = SkeletalAnimation();
	SkeletalAnimation _animation;
	std::vector<std::string> _problems;
	std::string _curveText;			// lines of the curve of the last "track"
	bool _inTrack = false;
	const auto _closeTrack = [&]()
	{
		if (_inTrack && !RichCurve::Decode(_curveText, _animation.boneTracks.back().curve) && !_curveText.empty())
			_problems.push_back(std::format("Track of bone {}: broken curve", _animation.boneTracks.back().bone));
		_inTrack = false;
		_curveText.clear();
	};
	const auto _attachment = [&](std::uint32_t _slot) -> AttachmentTrack&
	{
		for (AttachmentTrack& _t : _animation.attachmentTracks) if (_t.slot == _slot) return _t;
		_animation.attachmentTracks.push_back({ _slot, {} });
		return _animation.attachmentTracks.back();
	};
	const auto _color = [&](std::uint32_t _slot) -> ColorTrack&
	{
		for (ColorTrack& _t : _animation.colorTracks) if (_t.slot == _slot) return _t;
		_animation.colorTracks.push_back({ _slot, {} });
		return _animation.colorTracks.back();
	};

	std::istringstream _in(_text);
	std::string _line;
	for (int _number = 1; std::getline(_in, _line); ++_number)
	{
		const std::string_view _clean = Trim(_line);
		if (_clean.empty() || _clean[0] == '#') continue;
		const size_t _equal = _clean.find('=');
		if (_equal == std::string_view::npos) continue;
		const std::string_view _key = Trim(_clean.substr(0, _equal)), _value = Trim(_clean.substr(_equal + 1));
		const std::string _where = std::format("Line {}", _number);

		if (_key == "pre" || _key == "post" || _key == "key")
		{
			if (!_inTrack) { _problems.push_back(_where + ": curve line outside a track"); continue; }
			_curveText += std::string(_clean) + "\n";
			continue;
		}
		_closeTrack();
		const std::vector<std::string_view> _f = Split(_value, '|');
		if (_key == "version")
		{
			int _version = 0;
			if (!Parse(_value, _version) || _version < 1) _problems.push_back(_where + ": bad version");
			else if (_version > VERSION) _problems.push_back(std::format("{}: made by a newer engine (version {})", _where, _version));
		}
		else if (_key == "skeleton") _animation.skeleton = CleanName(_value);
		else if (_key == "duration") { if (!Parse(_value, _animation.duration)) _problems.push_back(_where + ": bad duration"); }
		else if (_key == "fps") { if (!Parse(_value, _animation.fps)) _problems.push_back(_where + ": bad fps"); }
		else if (_key == "track")
		{
			BoneTrack _track;
			int _channel = 0;
			if (_f.size() != 2 || !Parse(_f[0], _track.bone) || !Parse(_f[1], _channel) || _channel < 0 || _channel > static_cast<int>(BoneChannel::Shear))
			{
				_problems.push_back(_where + ": broken track");
				continue;
			}
			_track.channel = static_cast<BoneChannel>(_channel);
			_animation.boneTracks.push_back(std::move(_track));
			_inTrack = true;
		}
		else if (_key == "attachment")
		{
			std::uint32_t _slot = 0;
			AttachmentTrack::Key _k;
			if (_f.size() != 3 || !Parse(_f[0], _slot) || !Parse(_f[1], _k.time)) { _problems.push_back(_where + ": broken attachment key"); continue; }
			_k.name = CleanName(_f[2]);
			_attachment(_slot).keys.push_back(std::move(_k));
		}
		else if (_key == "color")
		{
			std::uint32_t _slot = 0;
			ColorTrack::Key _k;
			int _linear = 1;
			if (_f.size() != 4 || !Parse(_f[0], _slot) || !Parse(_f[1], _k.time) || !Parse(_f[2], _k.rgba, 16) || !Parse(_f[3], _linear))
			{
				_problems.push_back(_where + ": broken color key");
				continue;
			}
			_k.linear = _linear != 0;
			_color(_slot).keys.push_back(_k);
		}
		else if (_key == "draworder")
		{
			DrawOrderTrack::Key _k;
			bool _ok = _f.size() == 2 && Parse(_f[0], _k.time);
			for (std::string_view _id : Split(_ok ? _f[1] : std::string_view(), ' '))
			{
				if (_id.empty()) continue;
				std::uint32_t _slot = 0;
				_ok = _ok && Parse(_id, _slot);
				_k.slots.push_back(_slot);
			}
			if (!_ok) { _problems.push_back(_where + ": broken draw order key"); continue; }
			_animation.drawOrder.keys.push_back(std::move(_k));
		}
		else if (_key == "event")
		{
			AnimationEvent _event;
			if (_f.size() != 4 || !Parse(_f[0], _event.time) || !Parse(_f[1], _event.duration)) { _problems.push_back(_where + ": broken event"); continue; }
			_event.name = CleanName(_f[2]);
			_event.payload = CleanName(_f[3]);
			_animation.events.push_back(std::move(_event));
		}
	}
	_closeTrack();
	if (_problems.empty())
	{
		_animation.Sort();
		_animation.Validate(&_problems);
	}
	if (!_problems.empty())
	{
		if (_errors) _errors->insert(_errors->end(), _problems.begin(), _problems.end());
		return false;
	}
	_out = std::move(_animation);
	return true;
}

bool SkeletalAnimation::Load(const std::string& _name, SkeletalAnimation& _out)
{
	const std::string* _text = TextAssets::Read(_name, EXTENSION);
	return _text && Decode(*_text, _out);
}

bool SkeletalAnimation::Save(const std::string& _name, const SkeletalAnimation& _animation)
{
	return _animation.Validate() && TextAssets::Save(_name, EXTENSION, _animation.Encode());
}

std::shared_ptr<const SkeletalAnimation> SkeletalAnimation::Shared(const std::string& _name)
{
	return SharedTextAsset<SkeletalAnimation>(_name);
}

// ---- Binding

void AnimationBinding::Bind(std::shared_ptr<const SkeletalAnimation> _animation, const SkeletonAsset* _skeleton)
{
	animation = std::move(_animation);
	skeleton = _skeleton;
	bones.clear();
	attachments.clear();
	colors.clear();
	drawOrders.clear();
	missing = 0;
	if (!animation || !skeleton) return;

	const auto _slotOf = [&](std::uint32_t _id)
	{
		for (size_t _i = 0; _i < skeleton->slots.size(); ++_i) if (skeleton->slots[_i].id == _id) return static_cast<int>(_i);
		return -1;
	};
	for (const BoneTrack& _track : animation->boneTracks)
		if (const int _bone = skeleton->FindBoneById(_track.bone); _bone >= 0 && !_track.curve.keys.empty()) bones.push_back({ _bone, _track.channel, &_track.curve });
		else if (_bone < 0) ++missing;
	for (const AttachmentTrack& _track : animation->attachmentTracks)
		if (const int _slot = _slotOf(_track.slot); _slot >= 0) attachments.push_back({ _slot, &_track });
		else ++missing;
	for (const ColorTrack& _track : animation->colorTracks)
		if (const int _slot = _slotOf(_track.slot); _slot >= 0) colors.push_back({ _slot, &_track });
		else ++missing;
	for (const DrawOrderTrack::Key& _key : animation->drawOrder.keys)
	{
		std::vector<int> _order;
		std::vector<bool> _used(skeleton->slots.size());
		for (const std::uint32_t _id : _key.slots)
			if (const int _slot = _slotOf(_id); _slot >= 0 && !_used[_slot]) { _order.push_back(_slot); _used[_slot] = true; }
		for (size_t _i = 0; _i < _used.size(); ++_i) if (!_used[_i]) _order.push_back(static_cast<int>(_i));
		drawOrders.push_back(std::move(_order));
	}
}

void AnimationBinding::SampleBones(float _time, std::vector<BoneTransform>& _pose) const
{
	for (const Bone& _b : bones)
		if (_b.bone < static_cast<int>(_pose.size())) Channel(_pose[_b.bone], _b.channel) = _b.curve->Eval(_time);
}

void AnimationBinding::ApplySlots(float _time, SkeletonInstance& _instance) const
{
	if (!IsBound()) return;
	for (const Attachment& _a : attachments)
	{
		const int _k = KeyAt(_a.track->keys, _time);
		_instance.SetAttachment(_a.slot, _k >= 0 ? _a.track->keys[_k].name : skeleton->slots[_a.slot].attachment);
	}
	for (const ColorT& _c : colors)
	{
		const std::vector<ColorTrack::Key>& _keys = _c.track->keys;
		const int _k = KeyAt(_keys, _time);
		std::uint32_t _rgba = 0xFFFFFFFF;
		if (_k >= 0)
		{
			_rgba = _keys[_k].rgba;
			if (_keys[_k].linear && _k + 1 < static_cast<int>(_keys.size()) && _keys[_k + 1].time > _keys[_k].time)
				_rgba = LerpColor(_rgba, _keys[_k + 1].rgba, (_time - _keys[_k].time) / (_keys[_k + 1].time - _keys[_k].time));
		}
		_instance.SetAnimationColor(_c.slot, _rgba);
	}
	if (!drawOrders.empty())
	{
		const int _k = KeyAt(animation->drawOrder.keys, _time);
		if (_k >= 0) _instance.GetDrawOrder() = drawOrders[_k];
		else _instance.ResetDrawOrder();
	}
}
