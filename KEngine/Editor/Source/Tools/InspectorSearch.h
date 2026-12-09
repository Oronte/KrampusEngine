#pragma once
#include "Utilities/System/FuzzySearch.h"
#include <string>
#include <string_view>
#include <vector>

// The property search of the Inspector: which properties a typed text finds. No ImGui, no engine object: tested by EngineTests.
namespace Krampus::InspectorSearch
{
	/// <returns>The words of _text, lower case ("Physics  Gravity" -> "physics", "gravity").</returns>
	inline std::vector<std::string> Words(const std::string_view& _text)
	{
		std::vector<std::string> _words;
		std::string _word;
		for (const char _c : _text)
		{
			if (_c == ' ' || _c == '\t') { if (!_word.empty()) _words.push_back(std::move(_word)); _word.clear(); continue; }
			_word += static_cast<char>(std::tolower(static_cast<unsigned char>(_c)));
		}
		if (!_word.empty()) _words.push_back(std::move(_word));
		return _words;
	}

	/// <returns>True when _haystack (any case) contains _word (lower case).</returns>
	inline bool Contains(const std::string_view& _haystack, const std::string& _word)
	{
		const auto _found = std::search(_haystack.begin(), _haystack.end(), _word.begin(), _word.end(),
			[](const char _a, const char _b) { return std::tolower(static_cast<unsigned char>(_a)) == _b; });
		return _found != _haystack.end();
	}

	/// <summary>
	/// How well a property matches the words: every word must be found somewhere. A word found in the name (its letters in order,
	/// closely enough: "grvty" finds Gravity, not a letter here and there) counts most; then the component it belongs to
	/// (_context: "Physics Component"), its category and keywords (_tags), and last its tooltip (_tooltip, the whole word).
	/// </summary>
	/// <returns>-1 when some word is nowhere; else a score, higher is better. No words: 0.</returns>
	inline int Score(const std::vector<std::string>& _words, const std::string_view& _name, const std::string_view& _cppName,
		const std::string_view& _tags, const std::string_view& _tooltip, const std::string_view& _context)
	{
		int _total = 0;
		for (const std::string& _word : _words)
		{
			const int _minimum = static_cast<int>(_word.size()) * 2;	// below that the letters are scattered: not a real match
			const int _name1 = FuzzyScore(_word, _name), _name2 = FuzzyScore(_word, _cppName);
			const int _nameScore = std::max(_name1, _name2);
			if (_nameScore >= _minimum)						_total += _nameScore + 20;
			else if (Contains(_context, _word))				_total += 6;
			else if (Contains(_tags, _word))				_total += 5;
			else if (_word.size() >= 3 && Contains(_tooltip, _word))	_total += 1;
			else return -1;
		}
		return _total;
	}
}
