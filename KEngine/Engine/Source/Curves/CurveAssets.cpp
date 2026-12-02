#include "CurveAssets.h"
#include "Core/AssetPack.h"
#include <unordered_map>
#include <set>

using namespace Krampus;

namespace
{
	std::unordered_map<std::string, CurveAsset>& Cache()
	{
		static std::unordered_map<std::string, CurveAsset> _cache;
		return _cache;
	}

	std::set<std::string>& Warned()
	{
		static std::set<std::string> _warned;
		return _warned;
	}

	const CurveAsset& Empty()
	{
		static const CurveAsset _empty;
		return _empty;
	}

	bool Read(const std::string& _name, CurveAsset& _out)
	{
		std::unique_ptr<std::istream> _file = AssetPack::OpenStream(CurveAssets::PathOf(_name));
		if (!_file) return false;
		const std::string _text((std::istreambuf_iterator<char>(*_file)), std::istreambuf_iterator<char>());
		return CurveAsset::Decode(_text, _out);
	}

	size_t KeyCount(const CurveAsset& _curve)
	{
		size_t _count = 0;
		for (const RichCurve& _channel : _curve.channels) _count += _channel.keys.size();
		return _count;
	}

	std::uint8_t ToByte(const float _value)
	{
		return static_cast<std::uint8_t>(std::lround(std::clamp(_value, 0.f, 1.f) * 255.f));
	}
}

std::filesystem::path CurveAssets::Folder()
{
	return std::filesystem::path(CONTENT_PATH) / "Curves";
}

std::filesystem::path CurveAssets::PathOf(const std::string& _name)
{
	return Folder() / (_name + EXTENSION);
}

const CurveAsset& CurveAssets::Get(const std::string& _name)
{
	if (const auto _found = Cache().find(_name); _found != Cache().end())
		return _found->second;

	CurveAsset _curve;
	if (_name.empty()) return Empty();
	if (!Read(_name, _curve))
	{
		if (Warned().insert(_name).second)
			LOG_WARNING("Curves: no valid curve \"" + _name + "\" (" + PathOf(_name).generic_string() + "): it gives 0");
		return Cache()[_name] = CurveAsset();	// kept: a missing curve read every frame must not open the file every frame (Save replaces it)
	}
	LOG(VerbosityType::Verbose, "Curves: loaded " + _name + " (" + std::to_string(KeyCount(_curve)) + " keys)");
	return Cache()[_name] = std::move(_curve);
}

bool CurveAssets::Exists(const std::string& _name)
{
	return !_name.empty() && AssetPack::Exists(PathOf(_name));
}

bool CurveAssets::Save(const std::string& _name, const CurveAsset& _curve)
{
	if (_name.empty())
	{
		LOG_ERROR("Curves: cannot save a curve without a name");
		return false;
	}

	const std::filesystem::path _path = PathOf(_name);
	std::error_code _error;
	std::filesystem::create_directories(_path.parent_path(), _error);
	std::ofstream _file(_path, std::ios::trunc);
	if (!_file)
	{
		LOG_ERROR("Curves: cannot write " + _path.generic_string());
		return false;
	}
	_file << "# KrampusEngine curve (" << CurveAsset::NameOf(_curve.type) << "), made in the Curve Editor (Tools > Curve Editor).\n";
	_file << "# key = time, value, interpolation (Constant Linear Cubic), tangents (Auto User Break), arrive slope, leave slope\n";
	_file << _curve.Encode();
	_file.close();
	if (!_file)
	{
		LOG_ERROR("Curves: cannot write " + _path.generic_string());
		return false;
	}

	Cache()[_name] = _curve;
	Warned().erase(_name);
	LOG_MSG("Curves: saved " + _name + " (" + std::to_string(KeyCount(_curve)) + " keys)");
	const std::string _copy = _name;
	OnChanged().Broadcast(_copy);
	return true;
}

bool CurveAssets::Delete(const std::string& _name)
{
	std::error_code _error;
	const bool _removed = std::filesystem::remove(PathOf(_name), _error);
	Cache().erase(_name);
	if (_removed)
	{
		LOG_MSG("Curves: deleted " + _name);
		const std::string _copy = _name;
		OnChanged().Broadcast(_copy);
	}
	return _removed;
}

bool CurveAssets::Rename(const std::string& _from, const std::string& _to)
{
	if (_to.empty() || Exists(_to)) return false;
	std::error_code _error;
	std::filesystem::create_directories(PathOf(_to).parent_path(), _error);
	std::filesystem::rename(PathOf(_from), PathOf(_to), _error);
	if (_error) return false;

	Cache().erase(_from);
	LOG_MSG("Curves: renamed " + _from + " to " + _to + " (the properties that used the old name give 0 until they are given the new one)");
	const std::string _old = _from, _new = _to;
	OnChanged().Broadcast(_old);
	OnChanged().Broadcast(_new);
	return true;
}

std::vector<std::string> CurveAssets::List()
{
	std::vector<std::string> _names;
	std::error_code _error;
	for (const std::filesystem::directory_entry& _entry : std::filesystem::recursive_directory_iterator(Folder(), _error))
	{
		if (!_entry.is_regular_file() || _entry.path().extension() != EXTENSION) continue;
		std::filesystem::path _relative = std::filesystem::relative(_entry.path(), Folder(), _error);
		_relative.replace_extension();
		_names.push_back(_relative.generic_string());
	}
	std::sort(_names.begin(), _names.end());
	return _names;
}

void CurveAssets::ClearCache()
{
	Cache().clear();
	Warned().clear();
}

Event<const std::string&>& CurveAssets::OnChanged()
{
	static Event<const std::string&> _event;
	return _event;
}

const RichCurve& CurveFloat::GetCurve() const
{
	return (name.empty() ? Empty() : CurveAssets::Get(name)).channels.front();
}

void CurveLinearColor::GetLinearValues(const float _time, float& _r, float& _g, float& _b, float& _a) const
{
	if (name.empty())
	{
		_r = _g = _b = _a = 1.f;
		return;
	}
	const CurveAsset& _curve = CurveAssets::Get(name);
	_r = _curve.Eval(0, _time);
	_g = _curve.Eval(1, _time);
	_b = _curve.Eval(2, _time);
	_a = _curve.Eval(3, _time, 1.f);
}

Color CurveLinearColor::GetColorValue(const float _time) const
{
	float _r = 1.f, _g = 1.f, _b = 1.f, _a = 1.f;
	GetLinearValues(_time, _r, _g, _b, _a);
	return Color(ToByte(_r), ToByte(_g), ToByte(_b), ToByte(_a));
}
