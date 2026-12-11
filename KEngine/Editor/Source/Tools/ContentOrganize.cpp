#include "ContentOrganize.h"
#include <sstream>

using namespace Krampus;

std::vector<std::string> ContentInternal::BatchRename(const std::vector<std::string>& _names, const BatchRenameRule& _rule)
{
	std::vector<std::string> _result;
	_result.reserve(_names.size());
	for (std::size_t _i = 0; _i < _names.size(); ++_i)
	{
		std::string _name = _names[_i];
		if (!_rule.find.empty())
			for (std::size_t _at = _name.find(_rule.find); _at != std::string::npos; _at = _name.find(_rule.find, _at + _rule.replace.size()))
				_name.replace(_at, _rule.find.size(), _rule.replace);
		_name = _rule.prefix + _name + _rule.suffix;
		if (_rule.number)
		{
			std::string _number = std::to_string(_rule.start + static_cast<int>(_i));
			if (static_cast<int>(_number.size()) < _rule.digits) _number.insert(0, static_cast<std::size_t>(_rule.digits) - _number.size(), '0');
			_name += "_" + _number;
		}
		_result.push_back(std::move(_name));
	}
	return _result;
}

std::string ContentInternal::NameError(const std::string& _name)
{
	if (_name.empty()) return "empty name";
	if (_name.find_first_of("<>:\"/\\|?*") != std::string::npos) return "Windows refuses < > : \" / \\ | ? *";
	if (_name.back() == '.' || _name.back() == ' ') return "a name cannot end with a dot or a space";
	return "";
}

std::string ContentInternal::EncodeCollections(const std::vector<Collection>& _collections)
{
	std::string _text = "# Collections of the Content browser: lists of assets, shared with the project (the files stay where they are).\n";
	for (const Collection& _collection : _collections)
	{
		_text += "[Collection]\nname = " + _collection.name + "\n";
		for (const std::string& _item : _collection.items) _text += "item = " + _item + "\n";
	}
	return _text;
}

std::vector<ContentInternal::Collection> ContentInternal::DecodeCollections(const std::string& _text)
{
	std::vector<Collection> _collections;
	std::istringstream _stream(_text);
	for (std::string _line; std::getline(_stream, _line);)
	{
		if (!_line.empty() && _line.back() == '\r') _line.pop_back();
		if (_line == "[Collection]") { _collections.emplace_back(); continue; }
		const std::size_t _equal = _line.find(" = ");
		if (_collections.empty() || _line.starts_with('#') || _equal == std::string::npos) continue;
		const std::string _key = _line.substr(0, _equal), _value = _line.substr(_equal + 3);
		if (_key == "name") _collections.back().name = _value;
		else if (_key == "item" && !_value.empty()) _collections.back().items.push_back(_value);
	}
	std::erase_if(_collections, [](const Collection& _c) { return _c.name.empty(); });
	return _collections;
}

bool ContentInternal::FollowMove(std::vector<std::string>& _items, const std::string& _from, const std::string& _to)
{
	bool _changed = false;
	for (std::string& _item : _items)
	{
		if (_item == _from) _item = _to;
		else if (_item.starts_with(_from + "/")) _item = _to + _item.substr(_from.size());
		else continue;
		_changed = true;
	}
	return _changed;
}
