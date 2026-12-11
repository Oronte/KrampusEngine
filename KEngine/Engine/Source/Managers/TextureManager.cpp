#include "TextureManager.h"
#include "Core/AssetPack.h"
#include "Core/ContentPath.h"

using namespace Krampus;

Krampus::TextureManager::TextureManager()
{
	LoadDefaultTexture();
}

void Krampus::TextureManager::LoadDefaultTexture()
{
	const std::string _finalPath = defaultTexturePath + "." + defaultTextureExtension;
	std::shared_ptr<sf::Texture> _shared = LoadOrGetSharedTexture(_finalPath);
	if (_shared) defaultTexture.SetSharedTexture(_shared);
	else LOG(VerbosityType::Error, "Cannot load default texture : " + _finalPath);
}

void Krampus::TextureManager::SetTextureToDefault(Texture& _texture)
{
	_texture = defaultTexture;
}

std::shared_ptr<sf::Texture> Krampus::TextureManager::LoadOrGetSharedTexture(const String& _path, const IRect& _rect)
{
	const std::string _finalPath = ContentPath::Resolve("Textures", _path).generic_string();	// anywhere in Content

	auto _it = cache.find(_finalPath);
	if (_it != cache.end()) return _it->second;


	std::shared_ptr<sf::Texture> _texture = std::make_shared<sf::Texture>();
	bool _loaded = false;

	const std::uint8_t* _bytes = nullptr;
	std::size_t _length = 0;
	if (AssetPack::Find(_finalPath, _bytes, _length))	// a packed game has its files in its exe
		_loaded = _rect == IRect() ? _texture->loadFromMemory(_bytes, _length) : _texture->loadFromMemory(_bytes, _length, false, _rect);
	else if (_rect == IRect()) _loaded = _texture->loadFromFile(AssetPack::DiskPath(_finalPath));
	else _loaded = _texture->loadFromFile(AssetPack::DiskPath(_finalPath), false, _rect);

	if (!_loaded)
	{
		LOG(VerbosityType::Error, "Cannot open file with the following path : '" + _finalPath + "' !");
		return nullptr;
	}

	cache.emplace(_finalPath, _texture);
	return _texture;
}

void Krampus::TextureManager::SetTexture(Shape* _shape, const Texture* _texture)
{
	if (!_shape)
	{
		LOG(VerbosityType::Error, "You try to set the texture of a nullptr shape");
		return;
	}
	_shape->SetTexture(_texture);
}

String Krampus::TextureManager::GetExtensionNameByType(const TextureExtensionType& _textureType)
{
	const std::string _extensionNames[] =
	{
		"png",
		"jpg",
		"gif",
		"bmp",
		"tga",
		"psd",
		"hdr",
		"pic",
		"pnm"
	};

	return _extensionNames[static_cast<int>(_textureType)];
}

void Krampus::TextureManager::Load(ShapeObject* _shapeObject, const String& _path, const TextureExtensionType& _textureType, const IRect& _rect, const Bool& _isRepeated, const Bool& _smooth)
{
	if (!_shapeObject)
	{
		LOG(VerbosityType::Error, "ShapeObject is nullptr in TextureManager::Load");
		return;
	}

	Texture& texRef = _shapeObject->GetTextureRef();

	if (_path.empty())
	{
		LOG(VerbosityType::Error, "Cannot open file with an empty path !");
		SetTextureToDefault(texRef);
		return;
	}

	const std::string textureRelative = _path + "." + GetExtensionNameByType(_textureType);
	auto sharedTex = LoadOrGetSharedTexture(textureRelative, _rect);

	if (!sharedTex)
	{
		// set default if load failed
		SetTextureToDefault(texRef);
	}
	else
	{
		// assign shared pointer into the actor's Texture wrapper (cheap -> shares pixels)
		texRef.SetSharedTexture(sharedTex);

		// apply flags
		texRef.SetRepeated(_isRepeated);
		texRef.SetSmooth(_smooth);
	}

	// A missing picture is a problem the user must see; a loaded one is only detail.
	LOG(sharedTex ? VerbosityType::Verbose : VerbosityType::Warning, "Texture: " + textureRelative + (sharedTex ? " applied" : " not found, default texture used"));

	// finally link shape to the texture pointer
	SetTexture(_shapeObject->GetShape(), &texRef);
}

void Krampus::TextureManager::SetTextureRect(Shape* _shape, const IVector2& _start, const IVector2& _size)
{
	SetTextureRect(_shape, IRect(_start, _size));
}

void Krampus::TextureManager::SetTextureRect(Shape* _shape, const IRect& _rect)
{
	if (!_shape)
	{
		LOG(VerbosityType::Error, "You try to set the texture rect of a nullptr shape");
		return;
	}
	_shape->SetTextureRect(_rect);
}

bool Krampus::TextureManager::Reload(const std::filesystem::path& _file)
{
	// The keys are the paths ContentPath::Resolve gave (absolute or not): compare the files themselves.
	std::error_code _error;
	const auto _it = std::find_if(cache.begin(), cache.end(), [&](const auto& _entry) { return std::filesystem::equivalent(AssetPack::DiskPath(_entry.first), AssetPack::DiskPath(_file), _error); });
	if (_it == cache.end()) return false;
	sf::Texture _fresh;
	if (!_fresh.loadFromFile(AssetPack::DiskPath(_it->first))) return false;
	_fresh.setSmooth(_it->second->isSmooth());
	_fresh.setRepeated(_it->second->isRepeated());
	*_it->second = std::move(_fresh);
	return true;
}
