#pragma once
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

// What the Inspector reads from typed text: calculations in number fields, hex colors. No ImGui: tested by EngineTests.
namespace Krampus::InspectorValues
{
	namespace Detail
	{
		// Recursive descent: sum = product (+|- product)*, product = unary (*|/ unary)*, unary = -unary | +unary | number | (sum).
		struct Parser
		{
			std::string_view text;
			size_t at = 0;
			bool failed = false;

			void Spaces() { while (at < text.size() && (text[at] == ' ' || text[at] == '\t')) ++at; }
			bool Take(const char _c) { Spaces(); if (at < text.size() && text[at] == _c) { ++at; return true; } return false; }

			double Number()
			{
				Spaces();
				std::string _digits;
				for (; at < text.size() && (std::isdigit(static_cast<unsigned char>(text[at])) || text[at] == '.' || text[at] == ','); ++at)
					_digits += text[at] == ',' ? '.' : text[at];
				if (_digits.empty() || _digits == ".") { failed = true; return 0.0; }
				char* _end = nullptr;
				const double _value = std::strtod(_digits.c_str(), &_end);
				if (*_end != '\0') failed = true;	// "1.2.3"
				return _value;
			}

			double Unary()
			{
				if (Take('-')) return -Unary();
				if (Take('+')) return Unary();
				if (Take('('))
				{
					const double _value = Sum();
					if (!Take(')')) failed = true;
					return _value;
				}
				return Number();
			}

			double Product()
			{
				double _value = Unary();
				while (!failed)
				{
					if (Take('*')) _value *= Unary();
					else if (Take('/')) _value /= Unary();
					else break;
				}
				return _value;
			}

			double Sum()
			{
				double _value = Product();
				while (!failed)
				{
					if (Take('+')) _value += Product();
					else if (Take('-')) _value -= Product();
					else break;
				}
				return _value;
			}
		};
	}

	/// <summary>A number or a calculation typed in a number field: "256/2", "10*3 + 4", "-(1+2)*3", "1,5" (a comma is a decimal point).</summary>
	/// <returns>The result, or nothing for text that is not a calculation or a result that is not a number (1/0).</returns>
	inline std::optional<double> Evaluate(const std::string_view& _text)
	{
		Detail::Parser _parser{ _text };
		const double _value = _parser.Sum();
		_parser.Spaces();
		if (_parser.failed || _parser.at != _text.size() || !std::isfinite(_value)) return std::nullopt;
		return _value;
	}

	struct Rgba { std::uint8_t r = 0, g = 0, b = 0, a = 255; };

	/// <returns>The color of "#RRGGBB" or "#RRGGBBAA" ('#' optional, any case; alpha 255 when absent), nothing otherwise.</returns>
	inline std::optional<Rgba> ParseHexColor(std::string_view _text)
	{
		while (!_text.empty() && _text.front() == ' ') _text.remove_prefix(1);
		while (!_text.empty() && _text.back() == ' ') _text.remove_suffix(1);
		if (!_text.empty() && _text.front() == '#') _text.remove_prefix(1);
		if (_text.size() != 6 && _text.size() != 8) return std::nullopt;
		std::uint8_t _bytes[4] = { 0, 0, 0, 255 };
		for (size_t _i = 0; _i < _text.size(); _i += 2)
		{
			int _byte = 0;
			for (size_t _j = _i; _j < _i + 2; ++_j)
			{
				const char _c = static_cast<char>(std::tolower(static_cast<unsigned char>(_text[_j])));
				const int _digit = _c >= '0' && _c <= '9' ? _c - '0' : _c >= 'a' && _c <= 'f' ? _c - 'a' + 10 : -1;
				if (_digit < 0) return std::nullopt;
				_byte = _byte * 16 + _digit;
			}
			_bytes[_i / 2] = static_cast<std::uint8_t>(_byte);
		}
		return Rgba{ _bytes[0], _bytes[1], _bytes[2], _bytes[3] };
	}

	/// <returns>"#RRGGBBAA", upper case.</returns>
	inline std::string HexOfColor(const Rgba& _color)
	{
		char _text[10];
		std::snprintf(_text, sizeof(_text), "#%02X%02X%02X%02X", _color.r, _color.g, _color.b, _color.a);
		return _text;
	}
}
