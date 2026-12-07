#include "InputAsset.h"

using namespace Krampus;

// Files: "key = value" lines, # comments. A binding: "binding = Action | Source | scale=x,y | deadzone=d".
namespace
{
	constexpr const char* ValueTypeNames[] = { "Bool", "Axis1D", "Axis2D" };
	constexpr const char* AggregationNames[] = { "SumClamped", "Sum", "MaxMagnitude", "FirstActive", "LastActive" };
	constexpr const char* EventNames[] = { "None", "Started", "Ongoing", "Triggered", "Completed", "Canceled" };

	std::string Trim(const std::string& _text)
	{
		const size_t _first = _text.find_first_not_of(" \t\r\n");
		if (_first == std::string::npos) return "";
		return _text.substr(_first, _text.find_last_not_of(" \t\r\n") - _first + 1);
	}

	std::vector<std::string> Split(const std::string& _text, const char _separator)
	{
		std::vector<std::string> _parts;
		size_t _start = 0;
		while (true)
		{
			const size_t _end = _text.find(_separator, _start);
			_parts.push_back(Trim(_text.substr(_start, _end == std::string::npos ? std::string::npos : _end - _start)));
			if (_end == std::string::npos) return _parts;
			_start = _end + 1;
		}
	}

	// A one-line text: line breaks and | would break the file.
	std::string OneLine(std::string _text)
	{
		for (char& _c : _text) if (_c == '\n' || _c == '\r' || _c == '|') _c = ' ';
		return _text;
	}

	bool ParseBool(const std::string& _text, Bool& _out)
	{
		if (_text == "true" || _text == "1") { _out = true; return true; }
		if (_text == "false" || _text == "0") { _out = false; return true; }
		return false;
	}

	bool ParseFloat(const std::string& _text, Float& _out)
	{
		char* _end = nullptr;
		const Float _value = std::strtof(_text.c_str(), &_end);
		if (_end == _text.c_str() || *_end != '\0' || !std::isfinite(_value)) return false;
		_out = _value;
		return true;
	}

	std::string FormatFloat(const Float _value) { return std::format("{}", _value); }

	// Calls _line(key, value, lineNumber) for each "key = value" line; returns false when no line had a key.
	template<typename F>
	void ForEachLine(const std::string& _text, F&& _line)
	{
		std::istringstream _stream(_text);
		std::string _raw;
		int _number = 0;
		while (std::getline(_stream, _raw))
		{
			++_number;
			const std::string _trimmed = Trim(_raw);
			if (_trimmed.empty() || _trimmed[0] == '#') continue;
			const size_t _equal = _trimmed.find('=');
			if (_equal == std::string::npos) { _line(std::string(), _trimmed, _number); continue; }
			_line(Trim(_trimmed.substr(0, _equal)), Trim(_trimmed.substr(_equal + 1)), _number);
		}
	}

	void Warn(std::vector<std::string>* _warnings, const int _line, const std::string& _message)
	{
		if (_warnings) _warnings->push_back("line " + std::to_string(_line) + ": " + _message);
	}

	void CheckVersion(const std::string& _value, const int _current, const int _line, std::vector<std::string>* _warnings)
	{
		Float _version = 0.f;
		if (!ParseFloat(_value, _version)) Warn(_warnings, _line, "bad version \"" + _value + "\"");
		else if (static_cast<int>(_version) > _current)
			Warn(_warnings, _line, "made by a newer engine (version " + _value + "): what is not understood is skipped");
	}

	bool ParseBinding(const std::string& _value, InputBinding& _out, const int _line, std::vector<std::string>* _warnings)
	{
		const std::vector<std::string> _parts = Split(_value, '|');
		if (_parts.size() < 2 || _parts[0].empty())
		{
			Warn(_warnings, _line, "a binding needs \"Action | Source\"");
			return false;
		}
		_out.action = _parts[0];
		_out.source = InputSource::Parse(_parts[1]);
		if (!_out.source.IsValid())
		{
			Warn(_warnings, _line, "unknown input \"" + _parts[1] + "\": binding skipped");
			return false;
		}
		for (size_t _i = 2; _i < _parts.size(); ++_i)
		{
			const size_t _equal = _parts[_i].find('=');
			const std::string _key = Trim(_parts[_i].substr(0, _equal));
			const std::string _arg = _equal == std::string::npos ? "" : Trim(_parts[_i].substr(_equal + 1));
			if (_key == "scale")
			{
				const std::vector<std::string> _xy = Split(_arg, ',');
				Float _x = 0.f, _y = 0.f;
				if (_xy.size() == 2 && ParseFloat(_xy[0], _x) && ParseFloat(_xy[1], _y)) _out.scale = FVector2(_x, _y);
				else Warn(_warnings, _line, "bad scale \"" + _arg + "\"");
			}
			else if (_key == "deadzone")
			{
				Float _deadZone = 0.f;
				if (ParseFloat(_arg, _deadZone) && _deadZone >= 0.f && _deadZone < 1.f) _out.deadZone = _deadZone;
				else Warn(_warnings, _line, "bad dead zone \"" + _arg + "\" (0 to 1)");
			}
			else if (_key == "fixed") _out.mappable = false;
			else Warn(_warnings, _line, "unknown binding option \"" + _key + "\"");
		}
		return true;
	}
}

namespace
{
	template<typename T>
	std::shared_ptr<const T> ParseExtension(const std::string& _text, std::vector<std::string>* _warnings, const char* _family)
	{
		const std::vector<std::string> _parts = Split(_text, '|');
		std::unique_ptr<T> _object = T::Registry::Create(_parts[0]);
		if (!_object)
		{
			if (_warnings) _warnings->push_back(std::string("unknown ") + _family + " \"" + _parts[0] + "\"");
			return nullptr;
		}
		_object->ParseParams(std::vector<std::string>(_parts.begin() + 1, _parts.end()), _warnings);
		return std::shared_ptr<const T>(std::move(_object));
	}

	template<typename T>
	std::string EncodeExtensions(const char* _key, const std::vector<std::shared_ptr<const T>>& _list)
	{
		std::string _text;
		for (const std::shared_ptr<const T>& _object : _list)
			if (_object) _text += std::string(_key) + " = " + _object->GetKindName() + _object->EncodeParams() + "\n";
		return _text;
	}

	template<typename T>
	bool SameExtensions(const std::vector<std::shared_ptr<const T>>& _a, const std::vector<std::shared_ptr<const T>>& _b)
	{
		if (_a.size() != _b.size()) return false;
		for (size_t _i = 0; _i < _a.size(); ++_i)
		{
			if (_a[_i] == _b[_i]) continue;
			if (!_a[_i] || !_b[_i] || _a[_i]->GetKindName() != _b[_i]->GetKindName() || _a[_i]->GetParamTexts() != _b[_i]->GetParamTexts()) return false;
		}
		return true;
	}
}

std::shared_ptr<const InputTrigger> Krampus::ParseTrigger(const std::string& _text, std::vector<std::string>* _warnings)
{
	return ParseExtension<InputTrigger>(_text, _warnings, "trigger");
}

std::shared_ptr<const InputModifier> Krampus::ParseModifier(const std::string& _text, std::vector<std::string>* _warnings)
{
	return ParseExtension<InputModifier>(_text, _warnings, "modifier");
}

bool InputBinding::operator==(const InputBinding& _other) const
{
	return action == _other.action && source == _other.source && scale == _other.scale && deadZone == _other.deadZone
		&& mappable == _other.mappable && SameExtensions(modifiers, _other.modifiers);
}

const char* Krampus::ToString(const InputTriggerEvent _event) { return EventNames[static_cast<size_t>(_event)]; }

bool Krampus::Parse(const std::string& _text, InputTriggerEvent& _out)
{
	for (size_t _i = 0; _i < std::size(EventNames); ++_i)
		if (_text == EventNames[_i]) { _out = static_cast<InputTriggerEvent>(_i); return true; }
	return false;
}

const char* Krampus::ToString(const InputValueType _type) { return ValueTypeNames[static_cast<size_t>(_type)]; }
const char* Krampus::ToString(const InputAggregation _aggregation) { return AggregationNames[static_cast<size_t>(_aggregation)]; }

bool Krampus::Parse(const std::string& _text, InputValueType& _out)
{
	for (size_t _i = 0; _i < std::size(ValueTypeNames); ++_i)
		if (_text == ValueTypeNames[_i]) { _out = static_cast<InputValueType>(_i); return true; }
	return false;
}

bool Krampus::Parse(const std::string& _text, InputAggregation& _out)
{
	for (size_t _i = 0; _i < std::size(AggregationNames); ++_i)
		if (_text == AggregationNames[_i]) { _out = static_cast<InputAggregation>(_i); return true; }
	return false;
}

std::string InputAction::Encode() const
{
	std::string _text = "version = " + std::to_string(VERSION) + "\n";
	_text += std::string("type = ") + ToString(valueType) + "\n";
	_text += std::string("aggregation = ") + ToString(aggregation) + "\n";
	_text += std::string("consume = ") + (consumeInput ? "true" : "false") + "\n";
	if (!category.empty()) _text += "category = " + OneLine(category) + "\n";
	if (!description.empty()) _text += "description = " + OneLine(description) + "\n";
	if (bufferTime > 0.f) _text += "buffer = " + FormatFloat(bufferTime) + "\nbufferEvent = " + ToString(bufferEvent) + "\n";
	_text += EncodeExtensions("modifier", modifiers);
	_text += EncodeExtensions("trigger", triggers);
	return _text;
}

bool InputAction::Decode(const std::string& _text, InputAction& _out, std::vector<std::string>* _warnings)
{
	InputAction _action;
	_action.name = _out.name;
	bool _understood = false;
	ForEachLine(_text, [&](const std::string& _key, const std::string& _value, const int _line)
		{
			bool _ok = true;
			if (_key == "version") CheckVersion(_value, VERSION, _line, _warnings);
			else if (_key == "type") _ok = Parse(_value, _action.valueType);
			else if (_key == "aggregation") _ok = Parse(_value, _action.aggregation);
			else if (_key == "consume") _ok = ParseBool(_value, _action.consumeInput);
			else if (_key == "category") _action.category = _value;
			else if (_key == "description") _action.description = _value;
			else if (_key == "buffer")
			{
				Float _time = 0.f;
				_ok = ParseFloat(_value, _time) && _time >= 0.f;
				if (_ok) _action.bufferTime = std::min(_time, 60.f);
			}
			else if (_key == "bufferEvent") _ok = Parse(_value, _action.bufferEvent);
			else if (_key == "trigger" || _key == "modifier")
			{
				std::vector<std::string> _local;
				if (_key == "trigger") { if (auto _trigger = ParseTrigger(_value, &_local)) _action.triggers.push_back(std::move(_trigger)); }
				else if (auto _modifier = ParseModifier(_value, &_local)) _action.modifiers.push_back(std::move(_modifier));
				for (const std::string& _warning : _local) Warn(_warnings, _line, _warning);
			}
			else { Warn(_warnings, _line, "unknown line \"" + _key + "\""); return; }
			if (_ok) _understood = true;
			else Warn(_warnings, _line, "bad value \"" + _value + "\" for " + _key);
		});
	if (_understood) _out = std::move(_action);
	return _understood;
}

std::string InputContext::Encode() const
{
	std::string _text = "version = " + std::to_string(VERSION) + "\n";
	_text += "priority = " + std::to_string(priority) + "\n";
	_text += std::string("exclusive = ") + (exclusive ? "true" : "false") + "\n";
	_text += std::string("requireRelease = ") + (requireReleaseOnActivate ? "true" : "false") + "\n";
	if (!description.empty()) _text += "description = " + OneLine(description) + "\n";
	const InputBinding _default;
	for (const InputBinding& _binding : bindings)
	{
		_text += "binding = " + OneLine(_binding.action) + " | " + _binding.source.ToString();
		if (_binding.scale != _default.scale) _text += " | scale=" + FormatFloat(_binding.scale.x) + "," + FormatFloat(_binding.scale.y);
		if (_binding.deadZone != _default.deadZone) _text += " | deadzone=" + FormatFloat(_binding.deadZone);
		if (!_binding.mappable) _text += " | fixed";
		_text += "\n";
		_text += EncodeExtensions("modifier", _binding.modifiers);	// a modifier line belongs to the binding above it
	}
	return _text;
}

bool InputContext::Decode(const std::string& _text, InputContext& _out, std::vector<std::string>* _warnings)
{
	InputContext _context;
	_context.name = _out.name;
	bool _understood = false;
	ForEachLine(_text, [&](const std::string& _key, const std::string& _value, const int _line)
		{
			bool _ok = true;
			if (_key == "version") CheckVersion(_value, VERSION, _line, _warnings);
			else if (_key == "priority")
			{
				Float _priority = 0.f;
				_ok = ParseFloat(_value, _priority);
				if (_ok) _context.priority = static_cast<int>(_priority);
			}
			else if (_key == "exclusive") _ok = ParseBool(_value, _context.exclusive);
			else if (_key == "requireRelease") _ok = ParseBool(_value, _context.requireReleaseOnActivate);
			else if (_key == "description") _context.description = _value;
			else if (_key == "binding")
			{
				InputBinding _binding;
				if (ParseBinding(_value, _binding, _line, _warnings)) _context.bindings.push_back(std::move(_binding));
				_understood = true;	// a skipped binding is reported, the file is still a context
				return;
			}
			else if (_key == "modifier")
			{
				std::vector<std::string> _local;
				std::shared_ptr<const InputModifier> _modifier = ParseModifier(_value, &_local);
				for (const std::string& _warning : _local) Warn(_warnings, _line, _warning);
				if (_context.bindings.empty()) Warn(_warnings, _line, "a modifier needs a binding above it");
				else if (_modifier) _context.bindings.back().modifiers.push_back(std::move(_modifier));
				return;
			}
			else { Warn(_warnings, _line, "unknown line \"" + _key + "\""); return; }
			if (_ok) _understood = true;
			else Warn(_warnings, _line, "bad value \"" + _value + "\" for " + _key);
		});
	if (_understood) _out = std::move(_context);
	return _understood;
}
