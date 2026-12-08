#include "FontManager.h"
#include "Core/ContentPath.h"

Krampus::FontManager::FontManager()
{
	LoadDefaultFont();
}

void Krampus::FontManager::LoadDefaultFont()
{
	SetFontToDefault(defaultFont);
}

void Krampus::FontManager::SetFontToDefault(Font& _font)
{
	const std::string& _finalPath = defaultFontPath + "." + defaultFontExtension;
	LoadFont(_font, _finalPath);
}

String Krampus::FontManager::GetExtensionNameByType(const FontExtensionType& _fontType) const
{
	const String _extensionNames[] =
	{
		"otf",
		"ttf",
	};

	return _extensionNames[(int)_fontType];
}

void Krampus::FontManager::LoadFont(Font& _font, const String& _fullName)
{
	const std::string _finalPath = ContentPath::Resolve("Fonts", _fullName).generic_string();

	if (!_font.Open(_finalPath))
	{
		LOG(VerbosityType::Error, "Cannot open file with the following path : \'" + _finalPath + "\' !");
		SetFontToDefault(_font);
	}
	else
		LOG(VerbosityType::Log, "Font: loaded " + _finalPath);
}

void Krampus::FontManager::LoadFont(Font& _font, const String& _fileName, const FontExtensionType& _fontType)
{
	const std::string _finalPath = ContentPath::Resolve("Fonts", _fileName + "." + GetExtensionNameByType(_fontType)).generic_string();

	if (!_font.Open(_finalPath))
	{
		LOG(VerbosityType::Error, "Cannot open file with the following path : \'" + _finalPath + "\' !");
		SetFontToDefault(_font);
	}
	else
		LOG(VerbosityType::Log, "Font: loaded " + _finalPath);
}
