#include "OutlinerInternal.h"
#include "Actors/Actor.h"
#include "Reflection/Reflection.h"
#include "UI/Widgets/Widget.h"
#include "UI/Widgets/WidgetComponents/WidgetComponent.h"
#include <format>

// Renames that keep the event lists working (their calls name their target: "A:Door"), and the names of Batch Rename.

using namespace Krampus;
using namespace Krampus::Outliner;

namespace
{
	// Every event list property of _holder: _edit may change the calls, the list is written back when it returns true.
	void EditEventLists(IGameObject& _holder, const std::function<bool(EventList&)>& _edit)
	{
		const ClassInfo* _class = ClassRegistry::Find(_holder.ClassName());
		if (!_class) return;
		for (const PropertyInfo* _property : _class->GetProperties())
		{
			if (_property->type != PropertyType::Events || !_property->get || !_property->set) continue;
			const PropertyValue _value = _property->get(&_holder);
			const std::string* _text = std::get_if<std::string>(&_value);
			if (!_text) continue;
			EventList _list = EventList::Decode(*_text);
			if (_edit(_list)) _property->set(&_holder, PropertyValue(_list.Encode()));
		}
	}

	void ForEachHolder(Level& _level, const std::function<void(IGameObject&)>& _visit)
	{
		for (const std::unique_ptr<Actor>& _actor : _level.GetActorManager().GetActors())
		{
			_visit(*_actor);
			for (const std::unique_ptr<Component>& _component : _actor->GetComponents()) _visit(*_component);
		}
		for (const std::unique_ptr<Widget>& _widget : _level.GetHUD().GetWidgets())
		{
			_visit(*_widget);
			for (const std::unique_ptr<WidgetComponent>& _component : _widget->GetComponents()) _visit(*_component);
		}
	}

	std::string ReplaceAll(const std::string& _text, const std::string& _find, const std::string& _with, const bool& _matchCase)
	{
		if (_find.empty()) return _text;
		const auto _equal = [_matchCase](const char _a, const char _b)
			{
				return _matchCase ? _a == _b : std::tolower(static_cast<unsigned char>(_a)) == std::tolower(static_cast<unsigned char>(_b));
			};
		std::string _out;
		auto _from = _text.begin();
		while (true)
		{
			const auto _at = std::search(_from, _text.end(), _find.begin(), _find.end(), _equal);
			_out.append(_from, _at);
			if (_at == _text.end()) break;
			_out += _with;
			_from = _at + static_cast<std::ptrdiff_t>(_find.size());
		}
		return _out;
	}
}

RenameResult Outliner::RenameObjects(Level& _level, const std::vector<Renaming>& _renamings)
{
	// How many objects carry each name now: a call naming a shared name cannot say which one it meant.
	std::unordered_map<std::string, int> _actorNames, _widgetNames;
	for (const std::unique_ptr<Actor>& _actor : _level.GetActorManager().GetActors())
		if (!_actor->IsPendingDestroy()) ++_actorNames[_actor->GetName()];
	for (const std::unique_ptr<Widget>& _widget : _level.GetHUD().GetWidgets())
		if (!_widget->IsPendingDestroy()) ++_widgetNames[_widget->GetName()];

	RenameResult _result;
	std::unordered_map<std::string, std::string> _targets;	// "A:Old" -> "A:New"
	std::unordered_set<std::string> _ambiguous;				// "A:Old" that several objects had
	for (const Renaming& _renaming : _renamings)
	{
		IGameObject* _object = _renaming.actor ? static_cast<IGameObject*>(_renaming.actor) : static_cast<IGameObject*>(_renaming.widget);
		if (!_object || _renaming.name.empty() || _object->GetName() == _renaming.name) continue;
		const std::string _old = _object->GetName();
		const std::string _prefix = _renaming.actor ? "A:" : "W:";
		if ((_renaming.actor ? _actorNames : _widgetNames)[_old] == 1) _targets[_prefix + _old] = _prefix + _renaming.name;
		else _ambiguous.insert(_prefix + _old);
		_object->SetName(_renaming.name);
		++_result.renamed;
	}
	if (_targets.empty() && _ambiguous.empty()) return _result;

	ForEachHolder(_level, [&](IGameObject& _holder)
		{
			EditEventLists(_holder, [&](EventList& _list)
				{
					bool _changed = false;
					for (EventCall& _call : _list.calls)
					{
						if (const auto _found = _targets.find(_call.target); _found != _targets.end())
						{
							_call.target = _found->second;
							++_result.retargeted;
							_changed = true;
						}
						else if (_ambiguous.contains(_call.target)) ++_result.ambiguous;
					}
					return _changed;
				});
		});
	return _result;
}

std::string Outliner::BatchName(const BatchRename& _options, const std::string& _name, const std::string& _class, const int& _position)
{
	std::string _base = ReplaceAll(_name, _options.find, _options.replace, _options.matchCase);
	const int _index = _options.start + _position * _options.step;

	// The pattern: {name}, {class}, {index} and {index:0N}; any other text is kept as it is.
	std::string _out;
	const std::string& _pattern = _options.pattern;
	for (size_t _i = 0; _i < _pattern.size(); )
	{
		const size_t _close = _pattern[_i] == '{' ? _pattern.find('}', _i) : std::string::npos;
		if (_close == std::string::npos) { _out += _pattern[_i++]; continue; }
		const std::string _token = _pattern.substr(_i + 1, _close - _i - 1);
		if (_token == "name")				_out += _base;
		else if (_token == "class")			_out += _class;
		else if (_token == "index")			_out += std::to_string(_index);
		else if (_token.starts_with("index:") && _token.size() > 6 && std::all_of(_token.begin() + 6, _token.end(), [](const char _c) { return std::isdigit(static_cast<unsigned char>(_c)); }))
		{
			const int _width = std::min(std::stoi(_token.substr(6)), 12);
			_out += std::format("{:0{}}", _index, _width);
		}
		else { _out += _pattern.substr(_i, _close - _i + 1); }	// not a token: kept
		_i = _close + 1;
	}
	_out = _options.prefix + _out + _options.suffix;

	if (_options.casing == BatchRename::Case::Upper) for (char& _c : _out) _c = static_cast<char>(std::toupper(static_cast<unsigned char>(_c)));
	if (_options.casing == BatchRename::Case::Lower) for (char& _c : _out) _c = static_cast<char>(std::tolower(static_cast<unsigned char>(_c)));
	return _out;
}
