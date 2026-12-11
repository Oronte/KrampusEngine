#include "ContentSearch.h"
#include <algorithm>

using namespace Krampus;

namespace
{
	std::string Lower(std::string_view _text)
	{
		std::string _lower(_text);
		std::ranges::transform(_lower, _lower.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		return _lower;
	}

	// The words of a query: spaces split, quotes keep a phrase (and say it is exact). Commas stay in the word (OR, split later).
	struct Word
	{
		std::string		text;
		bool			quoted	= false;
	};

	std::vector<Word> Split(std::string_view _text)
	{
		std::vector<Word> _words;
		Word _word;
		bool _inQuotes = false, _any = false;
		for (const char _c : _text)
		{
			if (_c == '"') { _inQuotes = !_inQuotes; _word.quoted = true; _any = true; continue; }
			if (!_inQuotes && (_c == ' ' || _c == '\t'))
			{
				if (_any) _words.push_back(std::move(_word));
				_word = Word();
				_any = false;
				continue;
			}
			_word.text += _c;
			_any = true;
		}
		if (_any) _words.push_back(std::move(_word));
		return _words;
	}

	std::vector<std::string> SplitOr(const std::string& _text)
	{
		std::vector<std::string> _values;
		size_t _start = 0;
		while (_start <= _text.size())
		{
			const size_t _comma = std::min(_text.find(',', _start), _text.size());
			if (_comma > _start) _values.push_back(_text.substr(_start, _comma - _start));
			_start = _comma + 1;
		}
		return _values;
	}

	bool MatchName(const std::string& _lowerName, const std::string& _value, const bool& _exact)
	{
		if (_lowerName.find(_value) != std::string::npos) return true;
		return !_exact && FuzzyMatch(_lowerName, _value);
	}
}

bool Krampus::FuzzyMatch(const std::string_view _text, const std::string_view _pattern)
{
	size_t _at = 0;
	for (const char _c : _pattern)
	{
		_at = _text.find(_c, _at);
		if (_at == std::string_view::npos) return false;
		++_at;
	}
	return true;
}

void ContentQuery::Parse(const std::string_view _text)
{
	terms.clear();
	error.clear();
	for (Word& _word : Split(_text))
	{
		Term _term;
		std::string _body = _word.text;
		if (_body.size() > 1 && _body.front() == '-') { _term.negate = true; _body.erase(0, 1); }

		// "field:value" (the field is never quoted: "a:b" in quotes is a name).
		if (const size_t _colon = _body.find(':'); _colon != std::string::npos && _colon > 0)
		{
			const std::string _field = Lower(_body.substr(0, _colon));
			if (_field == "type")		_term.field = Field::Type;
			else if (_field == "ext")	_term.field = Field::Ext;
			else if (_field == "name")	_term.field = Field::Name;
			else if (_field == "path")	_term.field = Field::Path;
			else
			{
				error = "Unknown filter \"" + _field + ":\" (type, ext, name, path)";
				terms.clear();
				return;
			}
			_body = _body.substr(_colon + 1);
		}
		_term.exact = _word.quoted;
		for (std::string& _value : SplitOr(Lower(_body)))
		{
			if (_term.field == Field::Ext && !_value.empty() && _value.front() != '.') _value.insert(_value.begin(), '.');	// ext:png = .png
			_term.values.push_back(std::move(_value));
		}
		if (!_term.values.empty()) terms.push_back(std::move(_term));
	}
}

bool ContentQuery::Matches(const AssetRecord& _record, const std::string_view _typeId, const std::string_view _typeLabel) const
{
	if (!error.empty()) return false;
	const std::string _id = Lower(_typeId), _label = Lower(_typeLabel);
	std::string _path;	// lower case, only built when a path term needs it
	for (const Term& _term : terms)
	{
		bool _any = false;
		for (const std::string& _value : _term.values)
		{
			switch (_term.field)
			{
			case Field::Name:	_any = MatchName(_record.lowerName, _value, _term.exact || _term.negate); break;	// "-old" removes the names with "old", not every name with an o, an l and a d
			case Field::Type:	_any = (!_id.empty() && _id.starts_with(_value)) || (!_label.empty() && _label.starts_with(_value)) || _label == _value; break;
			case Field::Ext:	_any = _record.extension == _value; break;
			case Field::Path:
				if (_path.empty()) _path = Lower(_record.path);
				_any = _path.find(_value) != std::string::npos;
				break;
			}
			if (_any) break;
		}
		if (_any == _term.negate) return false;
	}
	return true;
}
