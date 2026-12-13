#pragma once
#include <algorithm>
#include <charconv>
#include <string>
#include <string_view>
#include <vector>

// Small helpers for the "key = a | b | c" text files of the skeletal assets.
namespace Krampus::TextParse
{
	inline std::string_view Trim(std::string_view _text)
	{
		const size_t _start = _text.find_first_not_of(" \t\r");
		if (_start == std::string_view::npos) return {};
		return _text.substr(_start, _text.find_last_not_of(" \t\r") - _start + 1);
	}

	inline std::vector<std::string_view> Split(std::string_view _text, char _separator)
	{
		std::vector<std::string_view> _parts;
		size_t _from = 0;
		for (size_t _at = _text.find(_separator); _at != std::string_view::npos; _at = _text.find(_separator, _from))
		{
			_parts.push_back(Trim(_text.substr(_from, _at - _from)));
			_from = _at + 1;
		}
		_parts.push_back(Trim(_text.substr(_from)));
		return _parts;
	}

	template <typename T, typename... Base>
	inline bool Parse(std::string_view _text, T& _out, Base... _base)
	{
		const auto [_end, _error] = std::from_chars(_text.data(), _text.data() + _text.size(), _out, _base...);
		return _error == std::errc() && _end == _text.data() + _text.size();
	}

	/// <summary>A name or path safe in these files: trimmed, without | # or line breaks.</summary>
	inline std::string CleanName(std::string_view _name)
	{
		std::string _clean(Trim(_name));
		std::replace_if(_clean.begin(), _clean.end(), [](char _c) { return _c == '|' || _c == '\n' || _c == '\r' || _c == '#'; }, '_');
		return _clean;
	}
}
