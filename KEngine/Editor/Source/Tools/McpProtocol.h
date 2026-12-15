#pragma once
#include "Reflection/Reflection.h"
#include "Reflection/EventList.h"
#include <nlohmann/json.hpp>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <string_view>

namespace Krampus::Mcp
{
	/// <summary>Pure protocol code of the local MCP bridge (no window, no ImGui: EngineTests checks it).</summary>
	constexpr int PROTOCOL_VERSION = 1;
	constexpr size_t MAX_MESSAGE = 16 * 1024 * 1024;

	/// <summary>4-byte little-endian size + the JSON text.</summary>
	std::string Frame(const nlohmann::json& _message);

	/// <summary>Cuts a byte stream into messages. Failed() once a size is above MAX_MESSAGE or a text is not JSON.</summary>
	class FrameReader
	{
	public:
		void Push(const char* _data, size_t _size);
		std::optional<nlohmann::json> Next();
		bool Failed() const { return m_failed; }

	private:
		std::string	m_buffer;
		bool		m_failed = false;
	};

	nlohmann::json Error(std::string_view _code, std::string _message, bool _retryable = false, nlohmann::json _details = nlohmann::json::object());

	/// <summary>Checks the JSON type and shape only (not min/max nor readOnly).</summary>
	std::optional<PropertyValue> ValueFromJson(const PropertyInfo& _property, const nlohmann::json& _value, std::string& _error);
	nlohmann::json ValueToJson(const PropertyInfo& _property, const PropertyValue& _value);
	std::string PropertyTypeName(PropertyType _type);

	/// <summary>Standard base64 with '=' padding (viewport_capture's PNG).</summary>
	std::string Base64(const std::vector<std::uint8_t>& _bytes);
	/// <summary>FNV-1a 64 bits, 16 lowercase hex characters.</summary>
	std::string Fnv1a(const std::string& _text);
	/// <summary>One pipe per project folder: "krampus-mcp-" + the hash of its absolute path in lower case (ASCII letters).</summary>
	std::string PipeName(const std::filesystem::path& _root);
	/// <summary>The text of Saved/MCP/bridge.json (invalid UTF-8 in a name is replaced, never thrown).</summary>
	std::string BridgeFileText(const std::string& _pipeName, const std::string& _token, int _pid, const std::filesystem::path& _root, const std::string& _projectName, const std::string& _engineVersion);
}
