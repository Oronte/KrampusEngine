#pragma once
#include <algorithm>
#include <cctype>
#include <string_view>

namespace Krampus
{
	/// <summary>
	/// How well _pattern matches _text when its letters come in order, not necessarily side by side ("cmp" in "Compile"), case
	/// ignored. More points for letters at the start of a word or right after the previous one, and when _text starts with _pattern;
	/// fewer for the letters skipped in between.
	/// </summary>
	/// <returns>-1 when some letter of _pattern is missing; otherwise a score, higher is better (an empty pattern gives 0).</returns>
	inline int FuzzyScore(const std::string_view& _pattern, const std::string_view& _text)
	{
		const auto _lower = [](const char _c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(_c))); };
		const auto _wordStart = [&_text](const size_t _i)
		{
			if (_i == 0) return true;
			const unsigned char _previous = static_cast<unsigned char>(_text[_i - 1]), _current = static_cast<unsigned char>(_text[_i]);
			return !std::isalnum(_previous) || (std::islower(_previous) && std::isupper(_current));	// "Save Scene", "SaveScene"
		};

		int _score = 0;
		size_t _p = 0;
		size_t _last = std::string_view::npos;	// index in _text of the previous matched letter
		for (size_t _i = 0; _i < _text.size() && _p < _pattern.size(); ++_i)
		{
			if (_lower(_text[_i]) != _lower(_pattern[_p])) continue;
			_score += 1;
			if (_wordStart(_i)) _score += 8;
			if (_last != std::string_view::npos)
			{
				if (_i == _last + 1) _score += 5;
				else _score -= static_cast<int>(std::min<size_t>(_i - _last - 1, 3));	// a gap costs a little, a long one no more
			}
			_last = _i;
			++_p;
		}
		if (_p < _pattern.size()) return -1;

		bool _prefix = _pattern.size() <= _text.size();
		for (size_t _i = 0; _prefix && _i < _pattern.size(); ++_i)
			_prefix = _lower(_pattern[_i]) == _lower(_text[_i]);
		if (_prefix && !_pattern.empty()) _score += 10;
		return std::max(_score, 0);
	}
}
