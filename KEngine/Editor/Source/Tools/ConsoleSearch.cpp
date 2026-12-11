#include "ConsoleSearch.h"
#include <charconv>

using namespace Krampus;

namespace
{
	struct Token
	{
		std::string	text;
		size_t		quoteAt	= std::string::npos;	// where the first quoted part starts in text: a colon after it is not a field
	};

	/// <summary>Words separated by spaces; "quoted parts" keep their spaces (\" for a quote inside).</summary>
	std::vector<Token> Tokenize(std::string_view _text)
	{
		std::vector<Token> _tokens;
		Token _current;
		bool _quoted = false, _inToken = false;
		for (size_t _i = 0; _i < _text.size(); ++_i)
		{
			const char _c = _text[_i];
			if (_quoted && _c == '\\' && _i + 1 < _text.size() && _text[_i + 1] == '"') { _current.text.push_back('"'); ++_i; continue; }
			if (_c == '"')
			{
				if (!_quoted && _current.quoteAt == std::string::npos) _current.quoteAt = _current.text.size();
				_quoted = !_quoted;
				_inToken = true;
				continue;
			}
			if (!_quoted && (_c == ' ' || _c == '\t'))
			{
				if (_inToken) _tokens.push_back(std::move(_current));
				_current = Token();
				_inToken = false;
				continue;
			}
			_current.text.push_back(_c);
			_inToken = true;
		}
		if (_inToken) _tokens.push_back(std::move(_current));
		return _tokens;
	}

	std::string Lower(std::string_view _text)
	{
		std::string _lower(_text);
		for (char& _c : _lower) _c = static_cast<char>(std::tolower(static_cast<unsigned char>(_c)));
		return _lower;
	}

	/// <returns>Where _needle is in _haystack (npos when not); _needle is already lowercase when !_caseSensitive.</returns>
	size_t Find(std::string_view _haystack, std::string_view _needle, bool _caseSensitive, size_t _from = 0)
	{
		if (_needle.empty() || _from > _haystack.size()) return std::string_view::npos;
		const auto _begin = _haystack.begin() + static_cast<std::ptrdiff_t>(_from);
		const auto _found = _caseSensitive ? std::search(_begin, _haystack.end(), _needle.begin(), _needle.end())
			: std::search(_begin, _haystack.end(), _needle.begin(), _needle.end(),
				[](char _a, char _b) { return std::tolower(static_cast<unsigned char>(_a)) == _b; });
		return _found == _haystack.end() ? std::string_view::npos : static_cast<size_t>(_found - _haystack.begin());
	}

	bool Search(const std::regex& _pattern, std::string_view _text)
	{
		const std::string_view _span = _text.substr(0, LogQuery::REGEX_SPAN);
		try { return std::regex_search(_span.begin(), _span.end(), _pattern); }
		catch (const std::regex_error&) { return false; }	// too complex for the engine of std::regex: no match rather than a stall
	}

	std::optional<uint64_t> Number(std::string_view _text)
	{
		uint64_t _value = 0;
		const auto [_end, _error] = std::from_chars(_text.data(), _text.data() + _text.size(), _value);
		if (_error != std::errc() || _end != _text.data() + _text.size()) return std::nullopt;
		return _value;
	}

	/// <summary>"1500", "100..200", ">=100", "<=100" into [_from, _to].</summary>
	bool ParseRange(std::string_view _text, uint64_t& _from, uint64_t& _to)
	{
		if (_text.starts_with(">=")) { const auto _n = Number(_text.substr(2)); if (!_n) return false; _from = *_n; return true; }
		if (_text.starts_with("<=")) { const auto _n = Number(_text.substr(2)); if (!_n) return false; _to = *_n; return true; }
		if (const size_t _dots = _text.find(".."); _dots != std::string_view::npos)
		{
			const auto _a = Number(_text.substr(0, _dots)), _b = Number(_text.substr(_dots + 2));
			if (!_a || !_b || *_b < *_a) return false;
			_from = *_a;
			_to = *_b;
			return true;
		}
		const auto _n = Number(_text);
		if (!_n) return false;
		_from = _to = *_n;
		return true;
	}

	std::optional<LogQuery::Field> FieldOf(std::string_view _name)
	{
		const std::string _lower = Lower(_name);
		static const std::pair<const char*, LogQuery::Field> FIELDS[] =
		{
			{ "level", LogQuery::Field::Level }, { "category", LogQuery::Field::Category }, { "cat", LogQuery::Field::Category },
			{ "file", LogQuery::Field::File }, { "function", LogQuery::Field::Function }, { "func", LogQuery::Field::Function },
			{ "thread", LogQuery::Field::Thread }, { "frame", LogQuery::Field::Frame }, { "message", LogQuery::Field::Message },
			{ "msg", LogQuery::Field::Message }, { "actor", LogQuery::Field::Actor }, { "asset", LogQuery::Field::Asset },
		};
		for (const auto& [_field, _value] : FIELDS)
			if (_lower == _field) return _value;
		return std::nullopt;
	}

	std::vector<std::string> SplitCommas(std::string_view _text)
	{
		std::vector<std::string> _parts;
		size_t _start = 0;
		while (_start <= _text.size())
		{
			const size_t _comma = _text.find(',', _start);
			const std::string_view _part = _text.substr(_start, _comma == std::string_view::npos ? std::string_view::npos : _comma - _start);
			if (!_part.empty()) _parts.emplace_back(_part);
			if (_comma == std::string_view::npos) break;
			_start = _comma + 1;
		}
		return _parts;
	}
}

int LogQuery::ParseLevel(std::string_view _name)
{
	const std::string _lower = Lower(_name);
	static const std::pair<const char*, VerbosityType> LEVELS[] =
	{
		{ "veryverbose", VerbosityType::VeryVerbose }, { "verbose", VerbosityType::Verbose }, { "log", VerbosityType::Log },
		{ "display", VerbosityType::Display }, { "info", VerbosityType::Display }, { "message", VerbosityType::Display }, { "messages", VerbosityType::Display },
		{ "warning", VerbosityType::Warning }, { "warnings", VerbosityType::Warning }, { "warn", VerbosityType::Warning },
		{ "error", VerbosityType::Error }, { "errors", VerbosityType::Error }, { "err", VerbosityType::Error }, { "fatal", VerbosityType::Fatal },
	};
	for (const auto& [_level, _type] : LEVELS)
		if (_lower == _level) return static_cast<int>(_type);
	return -1;
}

void LogQuery::Parse(std::string_view _text, bool _caseSensitive, bool _regex)
{
	terms.clear();
	error.clear();
	caseSensitive = _caseSensitive;
	regex = _regex;

	const auto _fail = [this](std::string _message) { terms.clear(); error = std::move(_message); };
	for (Token& _token : Tokenize(_text))
	{
		Term _term;
		std::string_view _body = _token.text;
		if (_body.size() > 1 && _body[0] == '-' && _token.quoteAt != 0)
		{
			_term.negate = true;
			_body.remove_prefix(1);
			if (_token.quoteAt != std::string::npos) --_token.quoteAt;
		}

		const size_t _colon = _body.find(':');
		if (_colon != std::string_view::npos && _colon > 0 && _colon < _token.quoteAt && _colon + 1 < _body.size())
			if (const std::optional<Field> _field = FieldOf(_body.substr(0, _colon)))
			{
				_term.field = *_field;
				_body.remove_prefix(_colon + 1);
			}

		switch (_term.field)
		{
		case Field::Level:
			if (_body.starts_with(">="))
			{
				_term.minLevel = ParseLevel(_body.substr(2));
				if (_term.minLevel < 0) return _fail("Unknown level \"" + std::string(_body.substr(2)) + "\": VeryVerbose, Verbose, Log, Display (Info), Warning, Error, Fatal.");
				break;
			}
			for (const std::string& _name : SplitCommas(_body))
			{
				const int _level = ParseLevel(_name);
				if (_level < 0) return _fail("Unknown level \"" + _name + "\": VeryVerbose, Verbose, Log, Display (Info), Warning, Error, Fatal.");
				_term.levelMask |= 1u << _level;
			}
			break;
		case Field::Thread:
			if (Lower(_body) == "main") { _term.from = _term.to = 0; break; }
			if (!ParseRange(_body.starts_with('#') ? _body.substr(1) : _body, _term.from, _term.to))
				return _fail("Thread: \"main\", a number (#3), or a range (1..4).");
			break;
		case Field::Frame:
			if (!ParseRange(_body, _term.from, _term.to)) return _fail("Frame: a number (1500), a range (100..200), >=100 or <=100.");
			break;
		default:
			_term.values = SplitCommas(_body);
			if (_term.values.empty()) continue;
			if (regex && _term.field == Field::Any)
				for (const std::string& _value : _term.values)
				{
					if (_value.size() > MAX_PATTERN) return _fail("Regular expression longer than " + std::to_string(MAX_PATTERN) + " characters.");
					try
					{
						_term.patterns.emplace_back(_value, std::regex::ECMAScript | std::regex::optimize | (caseSensitive ? std::regex::flag_type{ } : std::regex::icase));
					}
					catch (const std::regex_error& _exception) { return _fail("Invalid regular expression \"" + _value + "\": " + _exception.what()); }
				}
			if (!caseSensitive) for (std::string& _value : _term.values) _value = Lower(_value);
			break;
		}
		terms.push_back(std::move(_term));
	}
}

bool LogQuery::Matches(const LogEntry& _entry, std::string_view _category) const
{
	const std::string_view _file = _entry.file ? _entry.file : "", _function = _entry.function ? _entry.function : "";
	for (const Term& _term : terms)
	{
		bool _hit = false;
		switch (_term.field)
		{
		case Field::Level:
			if (_term.minLevel >= 0) _hit = static_cast<int>(_entry.type) >= _term.minLevel;
			else _hit = (_term.levelMask >> static_cast<int>(_entry.type)) & 1u;
			break;
		case Field::Thread:	_hit = _entry.thread >= _term.from && _entry.thread <= _term.to; break;
		case Field::Frame:	_hit = _entry.frame >= _term.from && _entry.frame <= _term.to; break;
		default:
			for (size_t _i = 0; _i < _term.values.size() && !_hit; ++_i)
			{
				const auto _has = [&](std::string_view _text)
				{
					return _term.patterns.empty() ? Find(_text, _term.values[_i], caseSensitive) != std::string_view::npos : Search(_term.patterns[_i], _text);
				};
				switch (_term.field)
				{
				case Field::Message:	_hit = _has(_entry.message); break;
				case Field::Category:	_hit = _has(_category); break;
				case Field::File:		_hit = _has(_file); break;
				case Field::Function:	_hit = _has(_function); break;
				case Field::Actor:		_hit = _entry.objectId != 0 && (_has(_entry.objectName) || _term.values[_i] == std::to_string(_entry.objectId)); break;
				case Field::Asset:		_hit = !_entry.asset.empty() && _has(_entry.asset); break;
				default:				_hit = _has(_entry.message) || _has(_category) || _has(_file) || _has(_function); break;
				}
			}
			break;
		}
		if (_hit == _term.negate) return false;
	}
	return true;
}

void LogQuery::Highlights(std::string_view _text, std::vector<std::pair<size_t, size_t>>& _out) const
{
	_out.clear();
	constexpr size_t MAX = 64;
	for (const Term& _term : terms)
	{
		if (_term.negate || (_term.field != Field::Any && _term.field != Field::Message)) continue;
		for (size_t _i = 0; _i < _term.values.size() && _out.size() < MAX; ++_i)
		{
			if (!_term.patterns.empty())
			{
				const std::string_view _span = _text.substr(0, REGEX_SPAN);
				try
				{
					for (std::cregex_iterator _match(_span.data(), _span.data() + _span.size(), _term.patterns[_i]), _end; _match != _end && _out.size() < MAX; ++_match)
						if (_match->length() > 0) _out.emplace_back(static_cast<size_t>(_match->position()), static_cast<size_t>(_match->length()));
				}
				catch (const std::regex_error&) { }
				continue;
			}
			for (size_t _at = Find(_text, _term.values[_i], caseSensitive); _at != std::string_view::npos && _out.size() < MAX;
				_at = Find(_text, _term.values[_i], caseSensitive, _at + _term.values[_i].size()))
				_out.emplace_back(_at, _term.values[_i].size());
		}
	}
	std::sort(_out.begin(), _out.end());
	// Overlaps merged: "net" and "network" in the same place are one mark.
	std::vector<std::pair<size_t, size_t>> _merged;
	for (const auto& _range : _out)
	{
		if (!_merged.empty() && _range.first <= _merged.back().first + _merged.back().second)
			_merged.back().second = std::max(_merged.back().first + _merged.back().second, _range.first + _range.second) - _merged.back().first;
		else _merged.push_back(_range);
	}
	_out = std::move(_merged);
}

LogChannel Krampus::ChannelOf(const LogEntry& _entry, std::string_view _category)
{
	if (_category == "Build") return LogChannel::Build;
	if (_category.starts_with("Net") || _category.starts_with("Steam")) return LogChannel::Network;
	std::string _file = _entry.file ? _entry.file : "";
	for (char& _c : _file) _c = _c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(_c)));
	if (_file.find("/plugins/") != std::string::npos) return LogChannel::Plugins;
	if (_file.find("/content/scripts/") != std::string::npos) return LogChannel::Gameplay;
	if (_file.find("/kengine/editor/") != std::string::npos) return LogChannel::Editor;
	if (_file.find("/kengine/engine/") != std::string::npos) return LogChannel::Engine;
	return LogChannel::Other;
}

const char* Krampus::ChannelName(LogChannel _channel)
{
	static constexpr const char* NAMES[] = { "All", "Engine", "Gameplay", "Editor", "Build", "Network", "Plugins", "Other" };
	return NAMES[static_cast<int>(_channel)];
}
