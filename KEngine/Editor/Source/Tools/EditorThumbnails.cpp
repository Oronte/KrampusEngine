#include "EditorThumbnails.h"
#include "Core/AssetPack.h"
#include <chrono>

using namespace Krampus;

// The pictures of image files for the editor. Kept until the memory budget is reached, then the least recently drawn go first; a
// picture drawn during this frame is never freed before the frame is rendered (ImGui draws the texture at the end of the frame).

namespace
{
	constexpr std::size_t	MEMORY_BUDGET		= 256u * 1024u * 1024u;	// bytes of pixels kept (RGBA)
	constexpr std::uintmax_t	MAX_FILE_SIZE	= 16u * 1024u * 1024u;	// bigger files are not shown
	constexpr int			LOADS_PER_FRAME		= 4;					// Budget mode: a folder of big pictures fills in over a few frames
	constexpr double		LOAD_MILLISECONDS	= 6.0;

	struct Entry
	{
		std::unique_ptr<sf::Texture>	texture;	// null: could not be loaded
		std::size_t						bytes		= 0;
		int								lastFrame	= 0;
	};

	struct ThumbnailsState
	{
		std::unordered_map<std::string, Entry>		cache;
		std::size_t									bytes		= 0;
		int											loadFrame	= -1;
		int											loads		= 0;
		double										loadTime	= 0.0;
		std::vector<std::unique_ptr<sf::Texture>>	retired;		// forgotten during a frame: freed at the next one
		int											retiredFrame = -1;
	} state;

	int Frame() { return ImGui::GetCurrentContext() ? ImGui::GetFrameCount() : 0; }

	void FreeRetired()
	{
		if (!state.retired.empty() && state.retiredFrame != Frame()) state.retired.clear();
	}

	void Retire(Entry& _entry)
	{
		state.bytes -= std::min(state.bytes, _entry.bytes);
		if (_entry.texture)
		{
			state.retired.push_back(std::move(_entry.texture));
			state.retiredFrame = Frame();
		}
	}

	// Over the budget: the pictures not drawn this frame, the oldest first.
	void Evict()
	{
		while (state.bytes > MEMORY_BUDGET)
		{
			auto _oldest = state.cache.end();
			for (auto _it = state.cache.begin(); _it != state.cache.end(); ++_it)
				if (_it->second.lastFrame < Frame() && (_oldest == state.cache.end() || _it->second.lastFrame < _oldest->second.lastFrame)) _oldest = _it;
			if (_oldest == state.cache.end()) return;	// everything is on screen: kept for this frame
			Retire(_oldest->second);
			state.cache.erase(_oldest);
		}
	}
}

sf::Texture* Krampus::ThumbnailOf(const std::filesystem::path& _contentPath, const ThumbnailLoad& _load)
{
	FreeRetired();
	const std::filesystem::path _path = AssetPack::DiskPath(_contentPath);	// Content/Textures/_internal/X = KEngine/Content/Textures/X
	const std::string _key = _path.string();

	if (const auto _found = state.cache.find(_key); _found != state.cache.end())
	{
		_found->second.lastFrame = Frame();
		return _found->second.texture.get();
	}

	if (state.loadFrame != Frame())
	{
		state.loadFrame = Frame();
		state.loads = 0;
		state.loadTime = 0.0;
	}
	if (_load == ThumbnailLoad::Budget && (state.loads >= LOADS_PER_FRAME || state.loadTime >= LOAD_MILLISECONDS)) return nullptr;	// next frame

	const auto _start = std::chrono::steady_clock::now();
	Entry _entry;
	_entry.lastFrame = Frame();
	std::error_code _error;
	if (std::filesystem::file_size(_path, _error) < MAX_FILE_SIZE && !_error)
	{
		_entry.texture = std::make_unique<sf::Texture>();
		if (!_entry.texture->loadFromFile(_path))
			_entry.texture.reset();
		else
		{
			_entry.texture->setSmooth(true);
			_entry.bytes = static_cast<std::size_t>(_entry.texture->getSize().x) * _entry.texture->getSize().y * 4u;
		}
	}
	++state.loads;
	state.loadTime += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - _start).count();

	state.bytes += _entry.bytes;
	sf::Texture* _texture = (state.cache[_key] = std::move(_entry)).texture.get();
	Evict();
	return _texture;
}

bool Krampus::IsThumbnailPending(const std::filesystem::path& _contentPath)
{
	return !state.cache.contains(AssetPack::DiskPath(_contentPath).string());
}

void Krampus::InvalidateThumbnail(const std::filesystem::path& _contentPath)
{
	const auto _found = state.cache.find(AssetPack::DiskPath(_contentPath).string());
	if (_found == state.cache.end()) return;
	Retire(_found->second);
	state.cache.erase(_found);
}

ImTextureID Krampus::TextureId(const sf::Texture& _texture)
{
	return reinterpret_cast<ImTextureID>(static_cast<std::intptr_t>(_texture.getNativeHandle()));
}

void Krampus::ClearThumbnails()
{
	state.cache.clear();
	state.retired.clear();
	state.bytes = 0;
}
