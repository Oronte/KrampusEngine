#pragma once
#include "Core/TextAssets.h"
#include "Utilities/Debug/Logger.h"
#include <format>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Krampus
{

	/// <summary>
	/// The asset of that name (T::EXTENSION, read with T::Decode(text, out, errors)), decoded once and shared read-only by every
	/// user; decoded again after any TextAssets save. A broken file gives null and is reported once per version, not every frame.
	/// Main thread only, like TextAssets.
	/// </summary>
	template <typename T>
	std::shared_ptr<const T> SharedTextAsset(const std::string& _name)
	{
		struct Cached { bool read = false; unsigned version = 0; std::shared_ptr<const T> asset; };
		static std::unordered_map<std::string, Cached> _cache;
		Cached& _cached = _cache[_name];
		if (_cached.read && _cached.version == TextAssets::Version()) return _cached.asset;
		_cached = { true, TextAssets::Version(), nullptr };
		const std::string* _text = TextAssets::Read(_name, T::EXTENSION);
		if (!_text) return nullptr;
		auto _asset = std::make_shared<T>();
		std::vector<std::string> _errors;
		if (!T::Decode(*_text, *_asset, &_errors))
		{
			for (const std::string& _error : _errors) LOG_ERROR(std::format("{}{}: {}", _name, T::EXTENSION, _error));
			return nullptr;
		}
		_cached.asset = std::move(_asset);
		return _cached.asset;
	}

}
