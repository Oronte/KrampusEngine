#include "McpProtocol.h"
#include <cstdio>

using namespace Krampus;
using nlohmann::json;

namespace
{
	/// <summary>Index of a name in flagNames, or -1.</summary>
	int IndexOf(const PropertyInfo& _property, const std::string& _name)
	{
		for (size_t _i = 0; _i < _property.flagNames.size(); ++_i)
			if (_property.flagNames[_i] == _name)
				return static_cast<int>(_i);
		return -1;
	}

	bool IsNumber(const json& _value) { return _value.is_number(); }

	/// <summary>An integer that fits an int (a 64-bit value would wrap silently).</summary>
	bool IsInt(const json& _value)
	{
		return _value.is_number_integer() && _value.get<long long>() >= std::numeric_limits<int>::min() && _value.get<long long>() <= std::numeric_limits<int>::max()
			&& (!_value.is_number_unsigned() || _value.get<unsigned long long>() <= static_cast<unsigned long long>(std::numeric_limits<int>::max()));
	}
}

std::string Mcp::Frame(const json& _message)
{
	const std::string _text = _message.dump(-1, ' ', false, json::error_handler_t::replace);	// user strings may hold invalid UTF-8
	const std::uint32_t _size = static_cast<std::uint32_t>(_text.size());
	std::string _out(4, '\0');
	for (int _i = 0; _i < 4; ++_i)
		_out[_i] = static_cast<char>((_size >> (8 * _i)) & 0xFF);
	return _out + _text;
}

void Mcp::FrameReader::Push(const char* _data, const size_t _size)
{
	if (!m_failed)
		m_buffer.append(_data, _size);
}

std::optional<json> Mcp::FrameReader::Next()
{
	if (m_failed || m_buffer.size() < 4)
		return std::nullopt;
	std::uint32_t _size = 0;
	for (int _i = 0; _i < 4; ++_i)
		_size |= static_cast<std::uint32_t>(static_cast<unsigned char>(m_buffer[_i])) << (8 * _i);
	if (_size > MAX_MESSAGE)
	{
		m_failed = true;
		return std::nullopt;
	}
	if (m_buffer.size() < 4 + static_cast<size_t>(_size))
		return std::nullopt;
	json _message = json::parse(m_buffer.begin() + 4, m_buffer.begin() + 4 + _size, nullptr, false);
	m_buffer.erase(0, 4 + static_cast<size_t>(_size));
	if (_message.is_discarded())
	{
		m_failed = true;
		return std::nullopt;
	}
	return _message;
}

json Mcp::Error(const std::string_view _code, std::string _message, const bool _retryable, json _details)
{
	return json{ { "code", std::string(_code) }, { "message", std::move(_message) }, { "retryable", _retryable }, { "details", std::move(_details) } };
}

std::optional<PropertyValue> Mcp::ValueFromJson(const PropertyInfo& _property, const json& _value, std::string& _error)
{
	const std::string _what = "'" + _property.name + "' (" + PropertyTypeName(_property.type) + "): ";
	switch (_property.type)
	{
	case PropertyType::Bool:
		if (_value.is_boolean())
			return PropertyValue(_value.get<bool>());
		_error = _what + "expected a boolean";
		return std::nullopt;
	case PropertyType::Int:
		if (IsInt(_value))
			return PropertyValue(_value.get<int>());
		_error = _what + "expected an integer that fits 32 bits";
		return std::nullopt;
	case PropertyType::Float:
		if (IsNumber(_value))
			return PropertyValue(_value.get<float>());
		_error = _what + "expected a number";
		return std::nullopt;
	case PropertyType::Vector2:
		if (_value.is_array() && _value.size() == 2 && IsNumber(_value[0]) && IsNumber(_value[1]))
			return PropertyValue(FVector2(_value[0].get<float>(), _value[1].get<float>()));
		_error = _what + "expected [x, y] numbers";
		return std::nullopt;
	case PropertyType::Color:
	{
		bool _ok = _value.is_array() && _value.size() == 4;
		for (size_t _i = 0; _ok && _i < 4; ++_i)
			_ok = IsInt(_value[_i]) && _value[_i].get<int>() >= 0 && _value[_i].get<int>() <= 255;
		if (!_ok)
		{
			_error = _what + "expected [r, g, b, a], integers 0-255";
			return std::nullopt;
		}
		return PropertyValue(Color(_value[0].get<std::uint8_t>(), _value[1].get<std::uint8_t>(), _value[2].get<std::uint8_t>(), _value[3].get<std::uint8_t>()));
	}
	case PropertyType::Enum:
		if (IsInt(_value))
			return PropertyValue(_value.get<int>());
		if (_value.is_string())
		{
			const int _index = IndexOf(_property, _value.get<std::string>());
			if (_index >= 0)
				return PropertyValue(_index);
			_error = _what + "unknown name '" + _value.get<std::string>() + "'";
			return std::nullopt;
		}
		_error = _what + "expected an integer (32 bits) or a name";
		return std::nullopt;
	case PropertyType::Flags:
		if (IsInt(_value))
			return PropertyValue(_value.get<int>());
		if (_value.is_array())
		{
			int _mask = 0;
			for (const json& _name : _value)
			{
				const int _index = _name.is_string() ? IndexOf(_property, _name.get<std::string>()) : -1;
				if (_index < 0 || _index >= 31)
				{
					_error = _what + "unknown flag name";
					return std::nullopt;
				}
				_mask |= 1 << _index;
			}
			return PropertyValue(_mask);
		}
		_error = _what + "expected an integer or an array of names";
		return std::nullopt;
	default:	// every other type is stored as a string
		if (_value.is_string())
			return PropertyValue(_value.get<std::string>());
		_error = _what + "expected a string";
		return std::nullopt;
	}
}

json Mcp::ValueToJson(const PropertyInfo&, const PropertyValue& _value)
{
	if (const bool* _b = std::get_if<bool>(&_value))
		return *_b;
	if (const int* _i = std::get_if<int>(&_value))
		return *_i;
	if (const float* _f = std::get_if<float>(&_value))
		return *_f;
	if (const std::string* _s = std::get_if<std::string>(&_value))
		return *_s;
	if (const FVector2* _v = std::get_if<FVector2>(&_value))
		return json::array({ _v->x, _v->y });
	const Color& _c = std::get<Color>(_value);
	return json::array({ _c.r, _c.g, _c.b, _c.a });
}

std::string Mcp::PropertyTypeName(const PropertyType _type)
{
	switch (_type)
	{
	case PropertyType::Bool:					return "Bool";
	case PropertyType::Int:						return "Int";
	case PropertyType::Float:					return "Float";
	case PropertyType::String:					return "String";
	case PropertyType::Vector2:					return "Vector2";
	case PropertyType::Color:					return "Color";
	case PropertyType::Flags:					return "Flags";
	case PropertyType::Enum:					return "Enum";
	case PropertyType::Texture:					return "Texture";
	case PropertyType::Font:					return "Font";
	case PropertyType::Sound:					return "Sound";
	case PropertyType::Scene:					return "Scene";
	case PropertyType::Events:					return "Events";
	case PropertyType::InputBindings:			return "InputBindings";
	case PropertyType::MessageBindings:			return "MessageBindings";
	case PropertyType::GameplayTag:				return "GameplayTag";
	case PropertyType::GameplayTagContainer:	return "GameplayTagContainer";
	case PropertyType::GameplayTagQuery:		return "GameplayTagQuery";
	case PropertyType::Shape:					return "Shape";
	case PropertyType::ActorRef:				return "ActorRef";
	case PropertyType::ComponentRef:			return "ComponentRef";
	case PropertyType::Curve:					return "Curve";
	case PropertyType::CurveVector:				return "CurveVector";
	case PropertyType::CurveColor:				return "CurveColor";
	case PropertyType::InputContexts:			return "InputContexts";
	case PropertyType::Asset:					return "Asset";
	case PropertyType::Array:					return "Array";
	}
	return "Unknown";
}

std::string Mcp::Base64(const std::vector<std::uint8_t>& _bytes)
{
	static constexpr char TABLE[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string _text;
	_text.reserve((_bytes.size() + 2) / 3 * 4);
	for (size_t _i = 0; _i < _bytes.size(); _i += 3)
	{
		const bool _two = _i + 1 < _bytes.size(), _three = _i + 2 < _bytes.size();
		const std::uint32_t _group = (static_cast<std::uint32_t>(_bytes[_i]) << 16) | (_two ? static_cast<std::uint32_t>(_bytes[_i + 1]) << 8 : 0u) | (_three ? _bytes[_i + 2] : 0u);
		_text += TABLE[(_group >> 18) & 63];
		_text += TABLE[(_group >> 12) & 63];
		_text += _two ? TABLE[(_group >> 6) & 63] : '=';
		_text += _three ? TABLE[_group & 63] : '=';
	}
	return _text;
}

std::string Mcp::Fnv1a(const std::string& _text)
{
	std::uint64_t _hash = 14695981039346656037ull;
	for (const char _c : _text)
	{
		_hash ^= static_cast<unsigned char>(_c);
		_hash *= 1099511628211ull;
	}
	char _hex[17];
	std::snprintf(_hex, sizeof(_hex), "%016llx", static_cast<unsigned long long>(_hash));
	return _hex;
}

std::string Mcp::PipeName(const std::filesystem::path& _root)
{
	const std::u8string _utf8 = _root.u8string();
	std::string _lower(_utf8.begin(), _utf8.end());
	for (char& _c : _lower)
		if (_c >= 'A' && _c <= 'Z') _c = static_cast<char>(_c - 'A' + 'a');
	return "krampus-mcp-" + Fnv1a(_lower);
}

std::string Mcp::BridgeFileText(const std::string& _pipeName, const std::string& _token, const int _pid, const std::filesystem::path& _root, const std::string& _projectName, const std::string& _engineVersion)
{
	const std::u8string _rootText = _root.u8string();
	const json _file =
	{
		{ "pipe", "\\\\.\\pipe\\" + _pipeName },
		{ "token", _token },
		{ "pid", _pid },
		{ "project", std::string(_rootText.begin(), _rootText.end()) },
		{ "projectName", _projectName },
		{ "engineVersion", _engineVersion },
		{ "bridgeProtocol", PROTOCOL_VERSION },
	};
	return _file.dump(2, ' ', false, json::error_handler_t::replace);	// a .kproject name in the ANSI code page is not UTF-8
}
