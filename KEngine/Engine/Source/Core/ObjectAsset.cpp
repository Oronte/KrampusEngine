#include "ObjectAsset.h"
#include "Core/TextAssets.h"
#include "Reflection/Reflection.h"
#include <algorithm>
#include <sstream>

using namespace Krampus;

namespace
{
	bool Contains(const std::vector<std::string>& _names, const std::string& _name)
	{
		return std::ranges::find(_names, _name) != _names.end();
	}

	// One line a value: a new line (event lists...) is written \n, a backslash \\.
	std::string Escape(const std::string& _text)
	{
		std::string _out;
		for (const char _c : _text)
			if (_c == '\\') _out += "\\\\";
			else if (_c == '\n') _out += "\\n";
			else if (_c != '\r') _out += _c;
		return _out;
	}

	std::string Unescape(const std::string& _text)
	{
		std::string _out;
		for (size_t _i = 0; _i < _text.size(); ++_i)
			if (_text[_i] == '\\' && _i + 1 < _text.size()) _out += _text[++_i] == 'n' ? '\n' : _text[_i];
			else _out += _text[_i];
		return _out;
	}

	std::string ToText(const PropertyValue& _value)
	{
		return std::visit([](const auto& _v) -> std::string
		{
			using V = std::decay_t<decltype(_v)>;
			if constexpr (std::is_same_v<V, bool>)				return _v ? "true" : "false";
			else if constexpr (std::is_same_v<V, int>)			return std::to_string(_v);
			else if constexpr (std::is_same_v<V, float>)		return std::format("{}", _v);
			else if constexpr (std::is_same_v<V, std::string>)	return Escape(_v);
			else if constexpr (std::is_same_v<V, FVector2>)		return std::format("{}, {}", _v.x, _v.y);
			else												return std::format("{}, {}, {}, {}", _v.r, _v.g, _v.b, _v.a);
		}, _value);
	}

	// The text read as a value of the same kind as _current (what the property holds now).
	PropertyValue FromText(const std::string& _text, const PropertyValue& _current)
	{
		auto _numbers = [&_text]
		{
			std::vector<float> _list;
			std::stringstream _stream(_text);
			std::string _part;
			while (std::getline(_stream, _part, ','))
				try { _list.push_back(std::stof(_part)); } catch (...) { _list.push_back(0.f); }
			_list.resize(4, 0.f);
			return _list;
		};
		return std::visit([&](const auto& _v) -> PropertyValue
		{
			using V = std::decay_t<decltype(_v)>;
			if constexpr (std::is_same_v<V, bool>)				return _text == "true";
			else if constexpr (std::is_same_v<V, int>)			return static_cast<int>(_numbers()[0]);
			else if constexpr (std::is_same_v<V, float>)		return _numbers()[0];
			else if constexpr (std::is_same_v<V, std::string>)	return Unescape(_text);
			else if constexpr (std::is_same_v<V, FVector2>)		{ const auto _n = _numbers(); return FVector2(_n[0], _n[1]); }
			else
			{
				const auto _n = _numbers();
				auto _byte = [](const float _f) { return static_cast<std::uint8_t>(std::clamp(_f, 0.f, 255.f)); };
				return Color(_byte(_n[0]), _byte(_n[1]), _byte(_n[2]), _byte(_n[3]));
			}
		}, _current);
	}

	// Calls _line(key, value) for each "key = value" line of the text.
	template <typename F>
	void ForEachLine(const std::string& _text, F&& _line)
	{
		std::stringstream _stream(_text);
		std::string _row;
		while (std::getline(_stream, _row))
		{
			if (!_row.empty() && _row.back() == '\r') _row.pop_back();
			const size_t _equal = _row.find(" = ");
			if (_equal != std::string::npos) _line(_row.substr(0, _equal), _row.substr(_equal + 3));
		}
	}
}

std::string ObjectAsset::Encode(IGameObject& _object, const std::vector<std::string>& _only)
{
	std::string _text = "class = " + ClassNameOf(_object) + "\n";
	if (const ClassInfo* _class = ClassRegistry::Find(ClassNameOf(_object)))
		for (const PropertyInfo* _property : _class->GetProperties())
			if (!_property->HasReferences() && (_only.empty() || Contains(_only, _property->name)))
				_text += _property->name + " = " + ToText(_property->get(&_object)) + "\n";
	return _text;
}

std::string ObjectAsset::ClassOf(const std::string& _text)
{
	std::string _class;
	ForEachLine(_text, [&_class](const std::string& _key, const std::string& _value) { if (_key == "class" && _class.empty()) _class = _value; });
	return _class;
}

std::string ObjectAsset::ValueOf(const std::string& _text, const std::string& _name)
{
	std::string _found;
	ForEachLine(_text, [&](const std::string& _key, const std::string& _value) { if (_key == _name) _found = Unescape(_value); });
	return _found;
}

void ObjectAsset::Decode(const std::string& _text, IGameObject& _object, const std::vector<std::string>& _skip)
{
	const ClassInfo* _class = ClassRegistry::Find(ClassNameOf(_object));
	if (!_class) return;
	const std::vector<const PropertyInfo*> _properties = _class->GetProperties();
	ForEachLine(_text, [&](const std::string& _key, const std::string& _value)
	{
		if (Contains(_skip, _key)) return;
		const auto _property = std::ranges::find_if(_properties, [&_key](const PropertyInfo* _p) { return _p->name == _key; });
		if (_property != _properties.end() && !(*_property)->HasReferences() && !(*_property)->readOnly)
			(*_property)->set(&_object, FromText(_value, (*_property)->get(&_object)));
	});
}

bool ObjectAsset::Apply(const std::string& _name, const char* _extension, IGameObject& _object, const std::vector<std::string>& _skip)
{
	const std::string* _text = TextAssets::Read(_name, _extension);
	if (!_text) return false;
	Decode(*_text, _object, _skip);
	return true;
}
