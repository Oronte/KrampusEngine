#include "AnimationAsset.h"
#include "Core/TextAssets.h"
#include "Reflection/EngineClassHelpers.h"
#include <sstream>

using namespace Krampus;
using namespace Krampus::EngineClassHelpers;

namespace
{
	std::string Trim(const std::string& _text)
	{
		const size_t _start = _text.find_first_not_of(" \t\r");
		if (_start == std::string::npos) return "";
		return _text.substr(_start, _text.find_last_not_of(" \t\r") - _start + 1);
	}

	// "key = value" lines; # starts a comment. _rest gets everything after the line of _restKey (a multi-line value).
	std::vector<std::pair<std::string, std::string>> Lines(const std::string& _text, const char* _restKey, std::string& _rest)
	{
		std::vector<std::pair<std::string, std::string>> _values;
		std::istringstream _in(_text);
		std::string _line;
		while (std::getline(_in, _line))
		{
			const std::string _clean = Trim(_line);
			if (_clean.empty() || _clean[0] == '#') continue;
			const size_t _equal = _clean.find('=');
			if (_equal == std::string::npos) continue;
			const std::string _key = Trim(_clean.substr(0, _equal));
			if (_restKey && _key == _restKey)
			{
				_rest.assign(std::istreambuf_iterator<char>(_in), std::istreambuf_iterator<char>());
				break;
			}
			_values.push_back({ _key, Trim(_clean.substr(_equal + 1)) });
		}
		return _values;
	}
}

std::string AnimationAsset::Encode() const
{
	return "# Krampus animation (Animation Editor)\ntexture = " + texture + "\nstart = " + startAnimation + "\nclips = " + AnimationClips::Encode(clips) + "\n";
}

bool AnimationAsset::Decode(const std::string& _text, AnimationAsset& _out)
{
	_out = AnimationAsset();
	std::string _rest;
	for (const auto& [_key, _value] : Lines(_text, nullptr, _rest))
	{
		if (_key == "texture")		_out.texture = _value;
		else if (_key == "start")	_out.startAnimation = _value;
		else if (_key == "clips")	_out.clips = AnimationClips::Decode(_value);
	}
	return true;
}

bool AnimationAsset::Load(const std::string& _name, AnimationAsset& _out)
{
	const std::string* _text = TextAssets::Read(_name, EXTENSION);
	return _text && Decode(*_text, _out);
}

bool AnimationAsset::Save(const std::string& _name, const AnimationAsset& _asset)
{
	return TextAssets::Save(_name, EXTENSION, _asset.Encode());
}

void AnimationAsset::ApplyTexture(ShapeObject& _shape) const
{
	if (texture.empty() || TextureToString(_shape) == texture) return;
	TextureExtensionType _type = TextureExtensionType::PNG;
	const std::string _path = SplitTexture(texture, _type);
	// Like the "texture" property: the picture keeps how the old one was filtered, and shows all of itself.
	const Bool _smooth = _shape.GetTextureRef().IsSmooth();
	const Bool _repeated = _shape.GetTextureRef().IsRepeated();
	_shape.SetTexture(_path, _type, IRect(), _repeated, _smooth);
	_shape.GetShape()->SetTexture(&_shape.GetTextureRef(), true);
}

std::string AnimationGraphAsset::Encode() const
{
	return "# Krampus animation graph (Animation Graph)\nanimation = " + animation + "\ngraph =\n" + AnimationGraph::Encode(graph);
}

bool AnimationGraphAsset::Decode(const std::string& _text, AnimationGraphAsset& _out)
{
	_out = AnimationGraphAsset();
	std::string _graph;
	for (const auto& [_key, _value] : Lines(_text, "graph", _graph))
		if (_key == "animation") _out.animation = _value;
	_out.graph = AnimationGraph::Decode(_graph);
	return true;
}

bool AnimationGraphAsset::Load(const std::string& _name, AnimationGraphAsset& _out)
{
	const std::string* _text = TextAssets::Read(_name, EXTENSION);
	return _text && Decode(*_text, _out);
}

bool AnimationGraphAsset::Save(const std::string& _name, const AnimationGraphAsset& _asset)
{
	return TextAssets::Save(_name, EXTENSION, _asset.Encode());
}
