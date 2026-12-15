#include "TestFramework.h"
#include "McpProtocol.h"

using namespace Krampus;
using nlohmann::json;

namespace
{
	PropertyInfo Prop(const PropertyType _type, std::vector<std::string> _names = {})
	{
		PropertyInfo _info;
		_info.name = "p";
		_info.type = _type;
		_info.flagNames = std::move(_names);
		return _info;
	}

	std::string RawFrame(const std::string& _text)
	{
		const std::uint32_t _size = static_cast<std::uint32_t>(_text.size());
		std::string _out(4, '\0');
		for (int _i = 0; _i < 4; ++_i)
			_out[_i] = static_cast<char>((_size >> (8 * _i)) & 0xFF);
		return _out + _text;
	}
}

TEST(McpFrameRoundTrip)
{
	const std::string _bytes = Mcp::Frame(json{ { "a", 1 } }) + Mcp::Frame(json{ { "b", "two" } });
	Mcp::FrameReader _reader;
	std::vector<json> _got;
	for (size_t _i = 0; _i < _bytes.size(); _i += 3)
	{
		_reader.Push(_bytes.data() + _i, std::min<size_t>(3, _bytes.size() - _i));
		while (auto _m = _reader.Next())
			_got.push_back(*_m);
	}
	CHECK(_got.size() == 2);
	CHECK(_got.size() == 2 && _got[0]["a"] == 1 && _got[1]["b"] == "two");
	CHECK(!_reader.Next().has_value());
	CHECK(!_reader.Failed());
}

TEST(McpFrameTooBig)
{
	const std::uint32_t _size = static_cast<std::uint32_t>(Mcp::MAX_MESSAGE + 1);
	char _header[4];
	for (int _i = 0; _i < 4; ++_i)
		_header[_i] = static_cast<char>((_size >> (8 * _i)) & 0xFF);
	Mcp::FrameReader _reader;
	_reader.Push(_header, 4);
	CHECK(!_reader.Next().has_value());
	CHECK(_reader.Failed());
}

TEST(McpFrameBadJson)
{
	const std::string _bytes = RawFrame("{oops");
	Mcp::FrameReader _reader;
	_reader.Push(_bytes.data(), _bytes.size());
	CHECK(!_reader.Next().has_value());
	CHECK(_reader.Failed());
}

TEST(McpValueConversions)
{
	std::string _error;
	auto _v = Mcp::ValueFromJson(Prop(PropertyType::Bool), json(true), _error);
	CHECK(_v && std::get<bool>(*_v));
	_v = Mcp::ValueFromJson(Prop(PropertyType::Int), json(3), _error);
	CHECK(_v && std::get<int>(*_v) == 3);
	_v = Mcp::ValueFromJson(Prop(PropertyType::Float), json(1.5), _error);
	CHECK(_v && std::get<float>(*_v) == 1.5f);
	_v = Mcp::ValueFromJson(Prop(PropertyType::Vector2), json::array({ 2, 4 }), _error);
	CHECK(_v && std::get<FVector2>(*_v).x == 2.f && std::get<FVector2>(*_v).y == 4.f);
	_v = Mcp::ValueFromJson(Prop(PropertyType::Color), json::array({ 255, 0, 0, 255 }), _error);
	CHECK(_v && std::get<Color>(*_v).r == 255 && std::get<Color>(*_v).g == 0 && std::get<Color>(*_v).a == 255);
	_v = Mcp::ValueFromJson(Prop(PropertyType::String), json("a"), _error);
	CHECK(_v && std::get<std::string>(*_v) == "a");

	const PropertyInfo _enum = Prop(PropertyType::Enum, { "First", "Second" });
	_v = Mcp::ValueFromJson(_enum, json("Second"), _error);
	CHECK(_v && std::get<int>(*_v) == 1);
	CHECK(!Mcp::ValueFromJson(_enum, json("Nope"), _error).has_value());

	const PropertyInfo _flags = Prop(PropertyType::Flags, { "A", "B", "C" });
	_v = Mcp::ValueFromJson(_flags, json::array({ "A", "C" }), _error);
	CHECK(_v && std::get<int>(*_v) == 5);

	_error.clear();
	CHECK(!Mcp::ValueFromJson(Prop(PropertyType::Float), json("x"), _error).has_value());
	CHECK(!_error.empty());
	CHECK(!Mcp::ValueFromJson(Prop(PropertyType::Color), json::array({ 256, 0, 0, 0 }), _error).has_value());
	CHECK(!Mcp::ValueFromJson(Prop(PropertyType::Vector2), json::array({ 1 }), _error).has_value());

	CHECK(Mcp::ValueToJson(Prop(PropertyType::Vector2), FVector2(2.f, 4.f)) == json::array({ 2.0, 4.0 }));
	CHECK(Mcp::ValueToJson(Prop(PropertyType::Color), Color(255, 0, 0, 255)) == json::array({ 255, 0, 0, 255 }));
	CHECK(Mcp::ValueToJson(_enum, 1) == json(1));
	CHECK(Mcp::ValueToJson(Prop(PropertyType::Bool), true) == json(true));
	CHECK(!Mcp::ValueFromJson(Prop(PropertyType::Int), json(5000000000LL), _error).has_value());
	CHECK(!Mcp::ValueFromJson(_enum, json(5000000000LL), _error).has_value());
	CHECK(!Mcp::ValueFromJson(_flags, json(5000000000LL), _error).has_value());
	CHECK(Mcp::Error("c", "m")["details"].is_object());
	CHECK(Mcp::PropertyTypeName(PropertyType::Vector2) == "Vector2");
	CHECK(Mcp::Error("bad", "msg")["retryable"] == false);
}

TEST(McpFrameInvalidUtf8)
{
	std::string _bytes;
	try { _bytes = Mcp::Frame(json{ { "s", "\xff" } }); }
	catch (...) { CHECK(false); return; }
	Mcp::FrameReader _reader;
	_reader.Push(_bytes.data(), _bytes.size());
	const auto _m = _reader.Next();
	CHECK(_m.has_value() && !_reader.Failed());
}

TEST(McpBase64KnownVectors)
{
	auto _encode = [](const std::string& _text) { return Mcp::Base64(std::vector<std::uint8_t>(_text.begin(), _text.end())); };
	CHECK(_encode("") == "");
	CHECK(_encode("f") == "Zg==");
	CHECK(_encode("fo") == "Zm8=");
	CHECK(_encode("foo") == "Zm9v");
	CHECK(_encode("foob") == "Zm9vYg==");
	CHECK(_encode("foobar") == "Zm9vYmFy");
	CHECK(Mcp::Base64({ 0xFF, 0xFE }) == "//4=");
	CHECK(Mcp::Base64({ 0x00, 0x10, 0x83, 0xFB }) == "ABCD+w==");
}

TEST(McpPipeName)
{
	CHECK(Mcp::Fnv1a("") == "cbf29ce484222325");
	CHECK(Mcp::Fnv1a("a") == "af63dc4c8601ec8c");
	CHECK(Mcp::PipeName(std::filesystem::path("C:\\Krampus\\Game")) == "krampus-mcp-a0debf71ce848659");	// FNV-1a of "c:\krampus\game"
	CHECK(Mcp::PipeName(std::filesystem::path("c:\\KRAMPUS\\game")) == Mcp::PipeName(std::filesystem::path("C:\\Krampus\\Game")));
	CHECK(Mcp::PipeName(std::filesystem::path("C:\\Krampus\\Other")) != Mcp::PipeName(std::filesystem::path("C:\\Krampus\\Game")));
}

TEST(McpBridgeFileShape)
{
	const std::string _text = Mcp::BridgeFileText("krampus-mcp-0123456789abcdef", "tok", 42, std::filesystem::path("C:\\Krampus\\Game"), "Game", "1.1");
	const json _file = json::parse(_text, nullptr, false);
	CHECK(_file.is_object() && _file.size() == 7);
	CHECK(_file.value("pipe", "") == "\\\\.\\pipe\\krampus-mcp-0123456789abcdef");
	CHECK(_file.value("token", "") == "tok");
	CHECK(_file.value("pid", 0) == 42);
	CHECK(_file.value("project", "") == "C:\\Krampus\\Game");
	CHECK(_file.value("projectName", "") == "Game");
	CHECK(_file.value("engineVersion", "") == "1.1");
	CHECK(_file.value("bridgeProtocol", 0) == 1);

	// A .kproject name in the ANSI code page (not UTF-8) is replaced, never thrown.
	std::string _ansi;
	try { _ansi = Mcp::BridgeFileText("p", "t", 1, std::filesystem::path("C:\\G"), "Caf\xE9", "1.1"); }
	catch (...) { CHECK(false); return; }
	CHECK(json::parse(_ansi, nullptr, false).is_object());
}
