#include "SkeletalEditing.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <type_traits>

using namespace Krampus;
using namespace Krampus::SkeletalEditing;

namespace
{
	template <typename K>
	bool Near(const K& _key, float _time) { return std::fabs(_key.time - _time) < TIME_EPS; }

	template <typename K>
	int IndexAt(const std::vector<K>& _keys, float _time)
	{
		for (size_t _i = 0; _i < _keys.size(); ++_i) if (Near(_keys[_i], _time)) return static_cast<int>(_i);
		return -1;
	}

	// Puts a key in its place by time; a key at the same time is replaced (not for events: several may share a time).
	template <typename K>
	int InsertKey(std::vector<K>& _keys, K _key, bool _replace = true)
	{
		if (_replace) std::erase_if(_keys, [&](const K& _other) { return Near(_other, _key.time); });
		const auto _at = std::upper_bound(_keys.begin(), _keys.end(), _key.time, [](float _t, const K& _k) { return _t < _k.time; });
		return static_cast<int>(_keys.insert(_at, std::move(_key)) - _keys.begin());
	}

	// Calls _f with the keys of one row (bone curves get their Auto tangents again after). False for a bad reference.
	template <typename F>
	bool WithKeys(SkeletalAnimation& _animation, Row _row, int _track, F&& _f)
	{
		const auto _valid = [&](const auto& _vector) { return _track >= 0 && _track < static_cast<int>(_vector.size()); };
		switch (_row)
		{
		case Row::Bone:
			if (!_valid(_animation.boneTracks)) return false;
			_f(_animation.boneTracks[_track].curve.keys);
			_animation.boneTracks[_track].curve.AutoSetTangents();
			return true;
		case Row::Attachment:	if (!_valid(_animation.attachmentTracks)) return false; _f(_animation.attachmentTracks[_track].keys); return true;
		case Row::Color:		if (!_valid(_animation.colorTracks)) return false; _f(_animation.colorTracks[_track].keys); return true;
		case Row::DrawOrder:	if (_track != 0) return false; _f(_animation.drawOrder.keys); return true;
		case Row::Event:		if (_track != 0) return false; _f(_animation.events); return true;
		}
		return false;
	}

	// The selected key indices of each track, sorted.
	std::map<std::pair<Row, int>, std::vector<int>> Group(const std::vector<KeyRef>& _keys)
	{
		std::map<std::pair<Row, int>, std::vector<int>> _groups;
		for (const KeyRef& _key : _keys) _groups[{ _key.row, _key.track }].push_back(_key.key);
		for (auto& [_track, _indices] : _groups)
		{
			std::sort(_indices.begin(), _indices.end());
			_indices.erase(std::unique(_indices.begin(), _indices.end()), _indices.end());
		}
		return _groups;
	}

	// Changes the selected keys of one track with _map(key, rank among the selected), drops the unselected keys they land on, sorts.
	// Returns the new index of each selected key, by rank.
	template <typename K, typename M>
	std::vector<int> Retime(std::vector<K>& _keys, std::vector<int> _selected, M&& _map, bool _replace)
	{
		std::erase_if(_selected, [&](int _i) { return _i < 0 || _i >= static_cast<int>(_keys.size()); });
		struct Item { K key; int rank; };
		std::vector<Item> _items;
		_items.reserve(_keys.size());
		for (K& _key : _keys) _items.push_back({ std::move(_key), -1 });
		std::vector<float> _times;
		for (int _rank = 0; _rank < static_cast<int>(_selected.size()); ++_rank)
		{
			Item& _item = _items[_selected[_rank]];
			_item.rank = _rank;
			_map(_item.key, _rank);
			_times.push_back(_item.key.time);
		}
		if (_replace)
			std::erase_if(_items, [&](const Item& _item)
			{
				return _item.rank < 0 && std::any_of(_times.begin(), _times.end(), [&](float _t) { return Near(_item.key, _t); });
			});
		std::stable_sort(_items.begin(), _items.end(), [](const Item& _a, const Item& _b) { return _a.key.time < _b.key.time; });
		std::vector<int> _placed(_selected.size(), 0);
		_keys.clear();
		for (Item& _item : _items)
		{
			if (_item.rank >= 0) _placed[_item.rank] = static_cast<int>(_keys.size());
			_keys.push_back(std::move(_item.key));
		}
		return _placed;
	}

	// Applies _map to every selected key, track by track; returns the keys at their new places.
	template <typename M>
	std::vector<KeyRef> RetimeAll(SkeletalAnimation& _animation, const std::vector<KeyRef>& _keys, M&& _map)
	{
		std::vector<KeyRef> _result;
		for (const auto& [_track, _indices] : Group(_keys))
		{
			WithKeys(_animation, _track.first, _track.second, [&](auto& _vector)
			{
				const std::vector<int> _placed = Retime(_vector, _indices, [&](auto& _key, int _rank) { _map(_key, _rank, _track.first, _vector.size()); }, _track.first != Row::Event);
				for (int _index : _placed) _result.push_back({ _track.first, _track.second, _index });
			});
		}
		std::sort(_result.begin(), _result.end());
		return _result;
	}

	void DropEmptyTracks(SkeletalAnimation& _animation)
	{
		std::erase_if(_animation.boneTracks, [](const BoneTrack& _t) { return _t.curve.keys.empty(); });
		std::erase_if(_animation.attachmentTracks, [](const AttachmentTrack& _t) { return _t.keys.empty(); });
		std::erase_if(_animation.colorTracks, [](const ColorTrack& _t) { return _t.keys.empty(); });
	}

	template <typename T>
	T& TrackOfSlot(std::vector<T>& _tracks, std::uint32_t _slot)
	{
		for (T& _track : _tracks) if (_track.slot == _slot) return _track;
		T& _new = _tracks.emplace_back();
		_new.slot = _slot;
		return _new;
	}

	BoneTrack& TrackOfBone(SkeletalAnimation& _animation, std::uint32_t _bone, BoneChannel _channel)
	{
		const int _index = FindTrack(_animation, _bone, _channel);
		if (_index >= 0) return _animation.boneTracks[_index];
		BoneTrack& _new = _animation.boneTracks.emplace_back();
		_new.bone = _bone;
		_new.channel = _channel;
		return _new;
	}
}

float SkeletalEditing::ChannelValue(const BoneTransform& _pose, BoneChannel _channel)
{
	switch (_channel)
	{
	case BoneChannel::X:		return _pose.position.x;
	case BoneChannel::Y:		return _pose.position.y;
	case BoneChannel::Rotation:	return _pose.rotation;
	case BoneChannel::ScaleX:	return _pose.scale.x;
	case BoneChannel::ScaleY:	return _pose.scale.y;
	case BoneChannel::Shear:	return _pose.shear;
	}
	return 0.f;
}

void SkeletalEditing::SetChannelValue(BoneTransform& _pose, BoneChannel _channel, float _value)
{
	switch (_channel)
	{
	case BoneChannel::X:		_pose.position.x = _value; break;
	case BoneChannel::Y:		_pose.position.y = _value; break;
	case BoneChannel::Rotation:	_pose.rotation = _value; break;
	case BoneChannel::ScaleX:	_pose.scale.x = _value; break;
	case BoneChannel::ScaleY:	_pose.scale.y = _value; break;
	case BoneChannel::Shear:	_pose.shear = _value; break;
	}
}

const char* SkeletalEditing::ChannelName(BoneChannel _channel)
{
	static const char* const NAMES[] = { "X", "Y", "Rotation", "Scale X", "Scale Y", "Shear" };
	const int _i = static_cast<int>(_channel);
	return _i >= 0 && _i < 6 ? NAMES[_i] : "?";
}

int SkeletalEditing::FindTrack(const SkeletalAnimation& _animation, std::uint32_t _bone, BoneChannel _channel)
{
	for (size_t _i = 0; _i < _animation.boneTracks.size(); ++_i)
		if (_animation.boneTracks[_i].bone == _bone && _animation.boneTracks[_i].channel == _channel) return static_cast<int>(_i);
	return -1;
}

void SkeletalEditing::SetKey(SkeletalAnimation& _animation, std::uint32_t _bone, BoneChannel _channel, float _time, float _value, bool _unwrap)
{
	if (!std::isfinite(_time) || !std::isfinite(_value)) return;
	RichCurve& _curve = TrackOfBone(_animation, _bone, _channel).curve;
	if (_unwrap && _channel == BoneChannel::Rotation && !_curve.keys.empty()) _value = UnwrapNear(_value, _curve.Eval(_time));
	if (const int _existing = IndexAt(_curve.keys, _time); _existing >= 0) _curve.keys[_existing].value = _value;
	else
	{
		CurveInterp _interp = CurveInterp::Cubic;
		for (const CurveKey& _key : _curve.keys) if (_key.time <= _time) _interp = _key.interp;
		CurveKey _key;
		_key.time = std::max(0.f, _time);
		_key.value = _value;
		_key.interp = _interp;
		InsertKey(_curve.keys, _key);
	}
	_curve.AutoSetTangents();
}

int SkeletalEditing::KeyBone(SkeletalAnimation& _animation, std::uint32_t _bone, float _time, const BoneTransform& _pose, unsigned _mask)
{
	int _count = 0;
	for (int _c = 0; _c < 6; ++_c)
	{
		const BoneChannel _channel = static_cast<BoneChannel>(_c);
		if (!(_mask & Bit(_channel))) continue;
		SetKey(_animation, _bone, _channel, _time, ChannelValue(_pose, _channel));
		++_count;
	}
	return _count;
}

int SkeletalEditing::RemoveBoneKeys(SkeletalAnimation& _animation, std::uint32_t _bone, float _time)
{
	int _removed = 0;
	for (BoneTrack& _track : _animation.boneTracks)
	{
		if (_track.bone != _bone) continue;
		_removed += static_cast<int>(std::erase_if(_track.curve.keys, [&](const CurveKey& _k) { return Near(_k, _time); }));
		_track.curve.AutoSetTangents();
	}
	DropEmptyTracks(_animation);
	return _removed;
}

void SkeletalEditing::SetAttachmentKey(SkeletalAnimation& _animation, std::uint32_t _slot, float _time, const std::string& _attachment)
{
	InsertKey(TrackOfSlot(_animation.attachmentTracks, _slot).keys, AttachmentTrack::Key{ std::max(0.f, _time), _attachment });
}

void SkeletalEditing::SetColorKey(SkeletalAnimation& _animation, std::uint32_t _slot, float _time, std::uint32_t _rgba, bool _linear)
{
	InsertKey(TrackOfSlot(_animation.colorTracks, _slot).keys, ColorTrack::Key{ std::max(0.f, _time), _rgba, _linear });
}

void SkeletalEditing::SetDrawOrderKey(SkeletalAnimation& _animation, float _time, std::vector<std::uint32_t> _slots)
{
	InsertKey(_animation.drawOrder.keys, DrawOrderTrack::Key{ std::max(0.f, _time), std::move(_slots) });
}

float SkeletalEditing::TimeOf(const SkeletalAnimation& _animation, const KeyRef& _key)
{
	float _time = 0.f;
	WithKeys(const_cast<SkeletalAnimation&>(_animation), _key.row, _key.track, [&](auto& _keys)
	{
		if (_key.key >= 0 && _key.key < static_cast<int>(_keys.size())) _time = _keys[_key.key].time;
	});
	return _time;
}

std::vector<KeyRef> SkeletalEditing::AllKeys(const SkeletalAnimation& _animation)
{
	std::vector<KeyRef> _all;
	const auto _add = [&](Row _row, int _track, size_t _count) { for (size_t _k = 0; _k < _count; ++_k) _all.push_back({ _row, _track, static_cast<int>(_k) }); };
	for (size_t _t = 0; _t < _animation.boneTracks.size(); ++_t) _add(Row::Bone, static_cast<int>(_t), _animation.boneTracks[_t].curve.keys.size());
	for (size_t _t = 0; _t < _animation.attachmentTracks.size(); ++_t) _add(Row::Attachment, static_cast<int>(_t), _animation.attachmentTracks[_t].keys.size());
	for (size_t _t = 0; _t < _animation.colorTracks.size(); ++_t) _add(Row::Color, static_cast<int>(_t), _animation.colorTracks[_t].keys.size());
	_add(Row::DrawOrder, 0, _animation.drawOrder.keys.size());
	_add(Row::Event, 0, _animation.events.size());
	return _all;
}

std::vector<KeyRef> SkeletalEditing::MoveKeys(SkeletalAnimation& _animation, const std::vector<KeyRef>& _keys, float _delta)
{
	if (!std::isfinite(_delta)) return _keys;
	const float _end = _animation.duration;
	return RetimeAll(_animation, _keys, [&](auto& _key, int, Row _row, size_t)
	{
		_key.time = std::max(0.f, _key.time + _delta);
		if (_row == Row::Event) _key.time = std::min(_key.time, _end);
	});
}

std::vector<KeyRef> SkeletalEditing::ScaleKeys(SkeletalAnimation& _animation, const std::vector<KeyRef>& _keys, float _pivot, float _factor)
{
	if (!std::isfinite(_factor) || _factor <= 0.f || !std::isfinite(_pivot)) return _keys;
	const float _end = _animation.duration;
	return RetimeAll(_animation, _keys, [&](auto& _key, int, Row _row, size_t)
	{
		_key.time = std::max(0.f, _pivot + (_key.time - _pivot) * _factor);
		if constexpr (std::is_same_v<std::decay_t<decltype(_key)>, CurveKey>)
		{
			_key.arriveTangent /= _factor;		// same shape over a longer time: gentler slopes
			_key.leaveTangent /= _factor;
		}
		if constexpr (std::is_same_v<std::decay_t<decltype(_key)>, AnimationEvent>) _key.duration *= _factor;
		if (_row == Row::Event) _key.time = std::min(_key.time, _end);
	});
}

std::vector<KeyRef> SkeletalEditing::ReverseKeys(SkeletalAnimation& _animation, const std::vector<KeyRef>& _keys)
{
	if (_keys.empty()) return _keys;
	float _min = TimeOf(_animation, _keys[0]), _max = _min;
	for (const KeyRef& _key : _keys) { const float _t = TimeOf(_animation, _key); _min = std::min(_min, _t); _max = std::max(_max, _t); }

	// The curve keys as they were, per track, to hand each one the interpolation of its left neighbour.
	std::map<int, std::vector<CurveKey>> _before;
	for (const auto& [_track, _indices] : Group(_keys))
		if (_track.first == Row::Bone && _track.second >= 0 && _track.second < static_cast<int>(_animation.boneTracks.size()))
			for (int _i : _indices)
				if (_i >= 0 && _i < static_cast<int>(_animation.boneTracks[_track.second].curve.keys.size()))
					_before[_track.second].push_back(_animation.boneTracks[_track.second].curve.keys[_i]);

	std::vector<KeyRef> _result;
	for (const auto& [_track, _indices] : Group(_keys))
	{
		WithKeys(_animation, _track.first, _track.second, [&](auto& _vector)
		{
			const auto _placed = Retime(_vector, _indices, [&](auto& _key, int _rank)
			{
				_key.time = _min + _max - _key.time;
				if constexpr (std::is_same_v<std::decay_t<decltype(_key)>, CurveKey>)
				{
					const float _arrive = _key.arriveTangent;
					_key.arriveTangent = -_key.leaveTangent;
					_key.leaveTangent = -_arrive;
					const std::vector<CurveKey>& _old = _before[_track.second];
					if (_rank > 0 && _rank - 1 < static_cast<int>(_old.size())) _key.interp = _old[_rank - 1].interp;
				}
				if constexpr (std::is_same_v<std::decay_t<decltype(_key)>, AnimationEvent>)
					_key.time = std::max(_min, _key.time - _key.duration);		// a state keeps its span, played the other way
			}, _track.first != Row::Event);
			for (int _index : _placed) _result.push_back({ _track.first, _track.second, _index });
		});
	}
	std::sort(_result.begin(), _result.end());
	return _result;
}

void SkeletalEditing::DeleteKeys(SkeletalAnimation& _animation, const std::vector<KeyRef>& _keys)
{
	for (const auto& [_track, _indices] : Group(_keys))
		WithKeys(_animation, _track.first, _track.second, [&](auto& _vector)
		{
			for (auto _it = _indices.rbegin(); _it != _indices.rend(); ++_it)
				if (*_it >= 0 && *_it < static_cast<int>(_vector.size())) _vector.erase(_vector.begin() + *_it);
		});
	DropEmptyTracks(_animation);
}

Clipboard SkeletalEditing::Copy(const SkeletalAnimation& _animation, const std::vector<KeyRef>& _keys)
{
	Clipboard _clip;
	if (_keys.empty()) return _clip;
	float _start = TimeOf(_animation, _keys[0]), _end = _start;
	for (const KeyRef& _key : _keys) { const float _t = TimeOf(_animation, _key); _start = std::min(_start, _t); _end = std::max(_end, _t); }
	SkeletalAnimation& _out = _clip.keys;
	_out.skeleton = _animation.skeleton;
	_out.fps = _animation.fps;
	_out.boneTracks.clear();
	for (const auto& [_track, _indices] : Group(_keys))
	{
		const int _t = _track.second;
		const auto _valid = [&](const auto& _vector, int _i) { return _i >= 0 && _i < static_cast<int>(_vector.size()); };
		switch (_track.first)
		{
		case Row::Bone:
		{
			if (!_valid(_animation.boneTracks, _t)) break;
			const BoneTrack& _from = _animation.boneTracks[_t];
			BoneTrack& _to = _out.boneTracks.emplace_back();
			_to.bone = _from.bone;
			_to.channel = _from.channel;
			for (int _i : _indices) if (_valid(_from.curve.keys, _i)) { CurveKey _k = _from.curve.keys[_i]; _k.time -= _start; _to.curve.keys.push_back(_k); }
			break;
		}
		case Row::Attachment:
		{
			if (!_valid(_animation.attachmentTracks, _t)) break;
			const AttachmentTrack& _from = _animation.attachmentTracks[_t];
			AttachmentTrack& _to = TrackOfSlot(_out.attachmentTracks, _from.slot);
			for (int _i : _indices) if (_valid(_from.keys, _i)) { auto _k = _from.keys[_i]; _k.time -= _start; _to.keys.push_back(_k); }
			break;
		}
		case Row::Color:
		{
			if (!_valid(_animation.colorTracks, _t)) break;
			const ColorTrack& _from = _animation.colorTracks[_t];
			ColorTrack& _to = TrackOfSlot(_out.colorTracks, _from.slot);
			for (int _i : _indices) if (_valid(_from.keys, _i)) { auto _k = _from.keys[_i]; _k.time -= _start; _to.keys.push_back(_k); }
			break;
		}
		case Row::DrawOrder:
			for (int _i : _indices) if (_valid(_animation.drawOrder.keys, _i)) { auto _k = _animation.drawOrder.keys[_i]; _k.time -= _start; _out.drawOrder.keys.push_back(_k); }
			break;
		case Row::Event:
			for (int _i : _indices) if (_valid(_animation.events, _i)) { auto _e = _animation.events[_i]; _e.time -= _start; _out.events.push_back(_e); }
			break;
		}
	}
	_clip.length = _end - _start;
	_clip.empty = false;
	return _clip;
}

std::vector<KeyRef> SkeletalEditing::Paste(SkeletalAnimation& _animation, const Clipboard& _clipboard, float _time)
{
	std::vector<KeyRef> _result;
	if (_clipboard.empty || !std::isfinite(_time)) return _result;
	_time = std::max(0.f, _time);
	const SkeletalAnimation& _clip = _clipboard.keys;

	for (const BoneTrack& _from : _clip.boneTracks)
	{
		RichCurve& _curve = TrackOfBone(_animation, _from.bone, _from.channel).curve;
		for (CurveKey _key : _from.curve.keys) { _key.time += _time; InsertKey(_curve.keys, _key); }
		_curve.AutoSetTangents();
	}
	for (const AttachmentTrack& _from : _clip.attachmentTracks)
		for (auto _key : _from.keys) { _key.time += _time; InsertKey(TrackOfSlot(_animation.attachmentTracks, _from.slot).keys, _key); }
	for (const ColorTrack& _from : _clip.colorTracks)
		for (auto _key : _from.keys) { _key.time += _time; InsertKey(TrackOfSlot(_animation.colorTracks, _from.slot).keys, _key); }
	for (auto _key : _clip.drawOrder.keys) { _key.time += _time; InsertKey(_animation.drawOrder.keys, _key); }

	// The pasted keys, found again once every insertion is done (indices move while inserting).
	for (const BoneTrack& _from : _clip.boneTracks)
	{
		const int _t = FindTrack(_animation, _from.bone, _from.channel);
		for (const CurveKey& _key : _from.curve.keys) _result.push_back({ Row::Bone, _t, IndexAt(_animation.boneTracks[_t].curve.keys, _key.time + _time) });
	}
	const auto _slotTrack = [](const auto& _tracks, std::uint32_t _slot)
	{
		for (size_t _i = 0; _i < _tracks.size(); ++_i) if (_tracks[_i].slot == _slot) return static_cast<int>(_i);
		return -1;
	};
	for (const AttachmentTrack& _from : _clip.attachmentTracks)
	{
		const int _t = _slotTrack(_animation.attachmentTracks, _from.slot);
		for (const auto& _key : _from.keys) _result.push_back({ Row::Attachment, _t, IndexAt(_animation.attachmentTracks[_t].keys, _key.time + _time) });
	}
	for (const ColorTrack& _from : _clip.colorTracks)
	{
		const int _t = _slotTrack(_animation.colorTracks, _from.slot);
		for (const auto& _key : _from.keys) _result.push_back({ Row::Color, _t, IndexAt(_animation.colorTracks[_t].keys, _key.time + _time) });
	}
	for (const auto& _key : _clip.drawOrder.keys) _result.push_back({ Row::DrawOrder, 0, IndexAt(_animation.drawOrder.keys, _key.time + _time) });

	// Events: several may share a time, so they are found as they are put in (an event past the end is put on the end).
	for (AnimationEvent _event : _clip.events)
	{
		_event.time = std::min(_event.time + _time, _animation.duration);
		const int _index = InsertKey(_animation.events, _event, false);
		for (KeyRef& _ref : _result) if (_ref.row == Row::Event && _ref.key >= _index) ++_ref.key;
		_result.push_back({ Row::Event, 0, _index });
	}
	std::sort(_result.begin(), _result.end());
	return _result;
}

std::vector<KeyRef> SkeletalEditing::Duplicate(SkeletalAnimation& _animation, const std::vector<KeyRef>& _keys)
{
	if (_keys.empty()) return {};
	float _start = TimeOf(_animation, _keys[0]);
	for (const KeyRef& _key : _keys) _start = std::min(_start, TimeOf(_animation, _key));
	const Clipboard _clip = Copy(_animation, _keys);
	return Paste(_animation, _clip, _start + _clip.length + 1.f / std::max(1.f, _animation.fps));
}
