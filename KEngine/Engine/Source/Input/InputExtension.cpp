#include "InputExtension.h"

using namespace Krampus;

namespace
{
	std::string FormatFloat(const Float _value) { return std::format("{}", _value); }

	// Every parameter as text.
	class WriteVisitor final : public InputParamVisitor
	{
	public:
		std::vector<std::pair<std::string, std::string>> params;

		void FloatParam(const char* _name, const char*, Float& _value, const Float, const Float) override { params.emplace_back(_name, FormatFloat(_value)); }
		void IntParam(const char* _name, const char*, int& _value, const int, const int) override { params.emplace_back(_name, std::to_string(_value)); }
		void BoolParam(const char* _name, const char*, Bool& _value) override { params.emplace_back(_name, _value ? "true" : "false"); }
		void TextParam(const char* _name, const char*, std::string& _value) override { params.emplace_back(_name, _value); }
	};

	// Sets one parameter from its text.
	class ReadVisitor final : public InputParamVisitor
	{
	public:
		std::string		key, text;
		Bool			found	= false;
		Bool			valid	= false;

		void FloatParam(const char* _name, const char*, Float& _value, const Float _min, const Float _max) override
		{
			if (key != _name) return;
			found = true;
			char* _end = nullptr;
			const Float _read = std::strtof(text.c_str(), &_end);
			valid = _end != text.c_str() && *_end == '\0' && std::isfinite(_read);
			if (valid) _value = std::clamp(_read, _min, _max);
		}
		void IntParam(const char* _name, const char*, int& _value, const int _min, const int _max) override
		{
			if (key != _name) return;
			found = true;
			char* _end = nullptr;
			const long _read = std::strtol(text.c_str(), &_end, 10);
			valid = _end != text.c_str() && *_end == '\0';
			if (valid) _value = static_cast<int>(std::clamp<long>(_read, _min, _max));
		}
		void BoolParam(const char* _name, const char*, Bool& _value) override
		{
			if (key != _name) return;
			found = true;
			valid = text == "true" || text == "false" || text == "1" || text == "0";
			if (valid) _value = text == "true" || text == "1";
		}
		void TextParam(const char* _name, const char*, std::string& _value) override
		{
			if (key != _name) return;
			found = valid = true;
			_value = text;
		}
	};

	std::string Trim(const std::string& _text)
	{
		const size_t _first = _text.find_first_not_of(" \t\r\n");
		if (_first == std::string::npos) return "";
		return _text.substr(_first, _text.find_last_not_of(" \t\r\n") - _first + 1);
	}
}

std::vector<std::pair<std::string, std::string>> InputExtension::GetParamTexts() const
{
	WriteVisitor _visitor;
	const_cast<InputExtension*>(this)->VisitParams(_visitor);	// the write visitor only reads the values
	return std::move(_visitor.params);
}

std::string InputExtension::EncodeParams() const
{
	// Only what differs from a new object of the same kind: the file stays short and follows new defaults.
	std::vector<std::pair<std::string, std::string>> _defaults;
	if (const std::unique_ptr<InputExtension> _fresh = CreateDefault()) _defaults = _fresh->GetParamTexts();
	std::string _text;
	for (const auto& [_name, _value] : GetParamTexts())
	{
		const auto _default = std::find_if(_defaults.begin(), _defaults.end(), [&](const auto& _pair) { return _pair.first == _name; });
		if (_default != _defaults.end() && _default->second == _value) continue;
		std::string _clean = _value;
		for (char& _c : _clean) if (_c == '|' || _c == '\n' || _c == '\r') _c = ' ';
		_text += " | " + _name + "=" + _clean;
	}
	return _text;
}

void InputExtension::ParseParams(const std::vector<std::string>& _parts, std::vector<std::string>* _warnings)
{
	for (const std::string& _part : _parts)
	{
		const size_t _equal = _part.find('=');
		ReadVisitor _visitor;
		_visitor.key = Trim(_part.substr(0, _equal));
		_visitor.text = _equal == std::string::npos ? "" : Trim(_part.substr(_equal + 1));
		if (_visitor.key.empty()) continue;
		VisitParams(_visitor);
		if (!_warnings) continue;
		if (!_visitor.found) _warnings->push_back(kindName + ": unknown parameter \"" + _visitor.key + "\"");
		else if (!_visitor.valid) _warnings->push_back(kindName + ": bad value \"" + _visitor.text + "\" for " + _visitor.key);
	}
}
