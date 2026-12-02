#include "RichCurve.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <sstream>

using namespace Krampus;

namespace
{
	constexpr const char* INTERP_NAMES[]		= { "Constant", "Linear", "Cubic" };
	constexpr const char* TANGENT_NAMES[]		= { "Auto", "User", "Break" };
	constexpr const char* EXTRAPOLATION_NAMES[]	= { "Constant", "Linear", "Cycle", "CycleWithOffset", "Oscillate" };

	template <typename Enum, size_t N>
	bool ParseName(const std::string& _text, const char* const (&_names)[N], Enum& _out)
	{
		for (size_t _i = 0; _i < N; ++_i)
			if (_text == _names[_i])
			{
				_out = static_cast<Enum>(_i);
				return true;
			}
		return false;
	}

	std::string Trim(const std::string& _text)
	{
		const size_t _begin = _text.find_first_not_of(" \t\r\n");
		if (_begin == std::string::npos) return std::string();
		return _text.substr(_begin, _text.find_last_not_of(" \t\r\n") - _begin + 1);
	}

	// Shortest text that reads back to the same float, whatever the locale.
	std::string Number(const float _value)
	{
		char _buffer[32];
		const std::to_chars_result _result = std::to_chars(_buffer, _buffer + sizeof(_buffer), _value);
		return std::string(_buffer, _result.ptr);
	}

	bool ParseNumber(const std::string& _text, float& _out)
	{
		const std::string _trimmed = Trim(_text);
		const char* _end = _trimmed.data() + _trimmed.size();
		const std::from_chars_result _result = std::from_chars(_trimmed.data(), _end, _out);
		return _result.ec == std::errc() && _result.ptr == _end && std::isfinite(_out);
	}

	float Segment(const CurveKey& _a, const CurveKey& _b, const float _time)
	{
		const float _span = _b.time - _a.time;
		if (_span <= 0.f) return _b.value;
		const float _s = (_time - _a.time) / _span;
		switch (_a.interp)
		{
		case CurveInterp::Constant:	return _a.value;
		case CurveInterp::Linear:	return _a.value + (_b.value - _a.value) * _s;
		default:
		{
			// Cubic Hermite: tangents are slopes per unit of time, scaled by the length of the segment.
			const float _s2 = _s * _s, _s3 = _s2 * _s;
			return (2.f * _s3 - 3.f * _s2 + 1.f) * _a.value + (_s3 - 2.f * _s2 + _s) * _a.leaveTangent * _span
				+ (-2.f * _s3 + 3.f * _s2) * _b.value + (_s3 - _s2) * _b.arriveTangent * _span;
		}
		}
	}
}

float RichCurve::Eval(float _time) const
{
	if (keys.empty()) return 0.f;
	const CurveKey& _first = keys.front();
	const CurveKey& _last = keys.back();
	if (keys.size() == 1) return _first.value;

	const float _span = _last.time - _first.time;
	float _offset = 0.f;
	if (_time < _first.time || _time > _last.time)
	{
		const bool _before = _time < _first.time;
		switch (_before ? preInfinity : postInfinity)
		{
		case CurveExtrapolation::Constant:
			return _before ? _first.value : _last.value;
		case CurveExtrapolation::Linear:
		{
			// The slope the curve has at that end: none after a step, the segment's for a line, the tangent for a cubic.
			const CurveKey& _a = _before ? _first : keys[keys.size() - 2];
			const CurveKey& _b = _before ? keys[1] : _last;
			const float _dt = _b.time - _a.time;
			float _slope = 0.f;
			if (_a.interp == CurveInterp::Linear) _slope = _dt > 0.f ? (_b.value - _a.value) / _dt : 0.f;
			else if (_a.interp == CurveInterp::Cubic) _slope = _before ? _first.arriveTangent : _last.leaveTangent;
			return _before ? _first.value + _slope * (_time - _first.time) : _last.value + _slope * (_time - _last.time);
		}
		default:
		{
			if (_span <= 0.f) return _before ? _first.value : _last.value;
			const float _cycles = std::floor((_time - _first.time) / _span);
			float _local = _time - _first.time - _cycles * _span;
			const CurveExtrapolation _mode = _before ? preInfinity : postInfinity;
			if (_mode == CurveExtrapolation::CycleWithOffset) _offset = _cycles * (_last.value - _first.value);
			else if (_mode == CurveExtrapolation::Oscillate && std::fmod(std::abs(_cycles), 2.f) == 1.f) _local = _span - _local;
			_time = _first.time + std::clamp(_local, 0.f, _span);
			break;
		}
		}
	}

	// First key after _time: the segment is the one before it.
	const auto _next = std::upper_bound(keys.begin(), keys.end(), _time, [](const float _t, const CurveKey& _key) { return _t < _key.time; });
	if (_next == keys.end()) return _last.value + _offset;
	if (_next == keys.begin()) return _first.value + _offset;
	return Segment(*(_next - 1), *_next, _time) + _offset;
}

int RichCurve::AddKey(const float _time, const float _value, const CurveInterp _interp)
{
	CurveKey _key;
	_key.time = _time;
	_key.value = _value;
	_key.interp = _interp;
	const auto _at = std::upper_bound(keys.begin(), keys.end(), _time, [](const float _t, const CurveKey& _k) { return _t < _k.time; });
	const int _index = static_cast<int>(_at - keys.begin());
	keys.insert(_at, _key);
	AutoSetTangents();
	return _index;
}

void RichCurve::Sort()
{
	std::stable_sort(keys.begin(), keys.end(), [](const CurveKey& _a, const CurveKey& _b) { return _a.time < _b.time; });
	AutoSetTangents();
}

void RichCurve::AutoSetTangents()
{
	const size_t _count = keys.size();
	for (size_t _i = 0; _i < _count; ++_i)
	{
		CurveKey& _key = keys[_i];
		if (_key.tangentMode != CurveTangentMode::Auto) continue;

		// Flat at both ends and on a peak or a valley; else the slope between the neighbours (Catmull-Rom),
		// limited so the curve does not overshoot the keys (Fritsch-Carlson).
		float _tangent = 0.f;
		if (_i > 0 && _i + 1 < _count)
		{
			const CurveKey& _previous = keys[_i - 1];
			const CurveKey& _next = keys[_i + 1];
			const float _left = _key.time - _previous.time, _right = _next.time - _key.time;
			if (_left > 0.f && _right > 0.f)
			{
				const float _slopeLeft = (_key.value - _previous.value) / _left;
				const float _slopeRight = (_next.value - _key.value) / _right;
				if (_slopeLeft * _slopeRight > 0.f)
				{
					_tangent = (_next.value - _previous.value) / (_left + _right);
					const float _limit = 3.f * std::min(std::abs(_slopeLeft), std::abs(_slopeRight));
					_tangent = std::clamp(_tangent, -_limit, _limit);
				}
			}
		}
		_key.arriveTangent = _key.leaveTangent = _tangent;
	}
}

bool RichCurve::GetTimeRange(float& _min, float& _max) const
{
	if (keys.empty()) return false;
	_min = keys.front().time;
	_max = keys.back().time;
	return true;
}

bool RichCurve::GetValueRange(float& _min, float& _max) const
{
	if (keys.empty()) return false;
	_min = _max = keys.front().value;
	for (size_t _i = 0; _i < keys.size(); ++_i)
	{
		_min = std::min(_min, keys[_i].value);
		_max = std::max(_max, keys[_i].value);
		if (_i + 1 == keys.size() || keys[_i].interp != CurveInterp::Cubic) continue;
		// A cubic segment can go past its keys (hand-made tangents): sample it.
		constexpr int SAMPLES = 24;
		for (int _s = 1; _s < SAMPLES; ++_s)
		{
			const float _value = Segment(keys[_i], keys[_i + 1], keys[_i].time + (keys[_i + 1].time - keys[_i].time) * _s / SAMPLES);
			_min = std::min(_min, _value);
			_max = std::max(_max, _value);
		}
	}
	return true;
}

std::string RichCurve::Encode() const
{
	std::string _text = std::string("pre = ") + NameOf(preInfinity) + "\npost = " + NameOf(postInfinity) + "\n";
	for (const CurveKey& _key : keys)
		_text += "key = " + Number(_key.time) + ", " + Number(_key.value) + ", " + NameOf(_key.interp) + ", " + NameOf(_key.tangentMode)
			+ ", " + Number(_key.arriveTangent) + ", " + Number(_key.leaveTangent) + "\n";
	return _text;
}

bool RichCurve::Decode(const std::string& _text, RichCurve& _out)
{
	_out = RichCurve();
	bool _understood = false;
	std::istringstream _stream(_text);
	std::string _line;
	while (std::getline(_stream, _line))
	{
		_line = Trim(_line);
		if (_line.empty() || _line[0] == '#') continue;
		const size_t _equal = _line.find('=');
		if (_equal == std::string::npos) continue;
		const std::string _name = Trim(_line.substr(0, _equal));
		const std::string _value = Trim(_line.substr(_equal + 1));

		if (_name == "pre") _understood |= ParseName(_value, EXTRAPOLATION_NAMES, _out.preInfinity);
		else if (_name == "post") _understood |= ParseName(_value, EXTRAPOLATION_NAMES, _out.postInfinity);
		else if (_name == "key")
		{
			std::vector<std::string> _parts;
			std::istringstream _fields(_value);
			for (std::string _part; std::getline(_fields, _part, ',');) _parts.push_back(Trim(_part));

			// "time, value" at least; the rest keeps its default when missing (a key typed by hand).
			CurveKey _key;
			if (_parts.size() < 2 || !ParseNumber(_parts[0], _key.time) || !ParseNumber(_parts[1], _key.value)) continue;
			if (_parts.size() > 2) ParseName(_parts[2], INTERP_NAMES, _key.interp);
			if (_parts.size() > 3) ParseName(_parts[3], TANGENT_NAMES, _key.tangentMode);
			if (_parts.size() > 4) ParseNumber(_parts[4], _key.arriveTangent);
			if (_parts.size() > 5) ParseNumber(_parts[5], _key.leaveTangent);
			_out.keys.push_back(_key);
			_understood = true;
		}
	}
	_out.Sort();
	return _understood;
}

namespace
{
	constexpr const char* TYPE_NAMES[]		= { "Float", "Vector", "LinearColor" };
	constexpr const char* CHANNEL_NAMES[3][4] = { { "Value" }, { "X", "Y" }, { "R", "G", "B", "A" } };
}

CurveAsset CurveAsset::Make(const CurveType _type)
{
	CurveAsset _asset;
	_asset.type = _type;
	_asset.channels.assign(ChannelCount(_type), RichCurve());
	return _asset;
}

int CurveAsset::ChannelCount(const CurveType _type)
{
	return _type == CurveType::Vector ? 2 : _type == CurveType::LinearColor ? 4 : 1;
}

const char* CurveAsset::ChannelName(const CurveType _type, const int _channel)
{
	return _channel >= 0 && _channel < ChannelCount(_type) ? CHANNEL_NAMES[static_cast<int>(_type)][_channel] : "";
}

const char* CurveAsset::NameOf(const CurveType _type)
{
	return TYPE_NAMES[static_cast<int>(_type)];
}

float CurveAsset::Eval(const int _channel, const float _time, const float _missing) const
{
	return _channel >= 0 && _channel < static_cast<int>(channels.size()) && !channels[_channel].keys.empty() ? channels[_channel].Eval(_time) : _missing;
}

std::string CurveAsset::Encode() const
{
	std::string _text = std::string("type = ") + NameOf(type) + "\n";
	for (size_t _i = 0; _i < channels.size(); ++_i)
	{
		if (channels.size() > 1) _text += std::string("channel = ") + ChannelName(type, static_cast<int>(_i)) + "\n";
		_text += channels[_i].Encode();
	}
	return _text;
}

bool CurveAsset::Decode(const std::string& _text, CurveAsset& _out)
{
	_out = CurveAsset();
	bool _understood = false;

	// The lines of each channel, in order; "type" may come first.
	std::vector<std::string> _chunks(4);
	int _channel = 0;
	std::istringstream _stream(_text);
	std::string _line;
	while (std::getline(_stream, _line))
	{
		const std::string _trimmed = Trim(_line);
		const size_t _equal = _trimmed.find('=');
		const std::string _name = _equal == std::string::npos ? std::string() : Trim(_trimmed.substr(0, _equal));
		const std::string _value = _equal == std::string::npos ? std::string() : Trim(_trimmed.substr(_equal + 1));
		if (_name == "type") _understood |= ParseName(_value, TYPE_NAMES, _out.type);
		else if (_name == "channel")
		{
			_channel = -1;
			for (int _i = 0; _i < ChannelCount(_out.type); ++_i)
				if (_value == ChannelName(_out.type, _i)) _channel = _i;
		}
		else if (_channel >= 0) _chunks[_channel] += _line + "\n";
	}

	_out.channels.assign(ChannelCount(_out.type), RichCurve());
	for (size_t _i = 0; _i < _out.channels.size(); ++_i)
		_understood |= RichCurve::Decode(_chunks[_i], _out.channels[_i]);
	return _understood;
}

const char* RichCurve::NameOf(const CurveInterp _interp)					{ return INTERP_NAMES[static_cast<int>(_interp)]; }
const char* RichCurve::NameOf(const CurveTangentMode _mode)					{ return TANGENT_NAMES[static_cast<int>(_mode)]; }
const char* RichCurve::NameOf(const CurveExtrapolation _extrapolation)		{ return EXTRAPOLATION_NAMES[static_cast<int>(_extrapolation)]; }
