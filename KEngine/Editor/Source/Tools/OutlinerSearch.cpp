#include "OutlinerInternal.h"
#include "Actors/Actor.h"
#include "Components/GameplayTagComponent.h"
#include "Components/NetworkSyncComponent.h"
#include "Reflection/Reflection.h"
#include "UI/Widgets/Widget.h"
#include "Utilities/System/FuzzySearch.h"
#include <bit>
#include <optional>

// The search and the Filters menu of the World Outliner: which actors and widgets match. Never changes the level.

using namespace Krampus;
using namespace Krampus::Outliner;

namespace
{
	char Lower(const char _c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(_c))); }

	std::string ToLower(std::string _text)
	{
		for (char& _c : _text) _c = Lower(_c);
		return _text;
	}

	bool ContainsNoCase(const std::string& _text, const std::string& _needle)
	{
		return std::search(_text.begin(), _text.end(), _needle.begin(), _needle.end(), [](const char _a, const char _b) { return Lower(_a) == Lower(_b); }) != _text.end();
	}

	bool EqualNoCase(const std::string& _a, const std::string& _b)
	{
		return _a.size() == _b.size() && ContainsNoCase(_a, _b);
	}

	/// <returns>The typos forgiven in a word of the search: none under 4 letters (too many false matches), 1, then 2 from 8.</returns>
	int Tolerance(const std::string& _pattern) { return _pattern.size() >= 8 ? 2 : _pattern.size() >= 4 ? 1 : 0; }

	/// <returns>True when a name word of the search finds the name: in it, its letters in order ("plyr": PlayerActor), or with a typo.</returns>
	bool NameMatches(const std::string& _name, const std::string& _pattern)
	{
		if (ContainsNoCase(_name, _pattern)) return true;
		if (FuzzyScore(_pattern, _name) >= static_cast<int>(_pattern.size()) * 2) return true;	// scattered letters score low: not a match
		const int _errors = Tolerance(_pattern);
		return _errors > 0 && ApproxContains(_name, _pattern, _errors);
	}

	/// <returns>The class or one of its parent classes passes _test (classes of scripts too: the reflection knows them all).</returns>
	bool ClassOrParent(const std::string& _class, const std::function<bool(const std::string&)>& _test)
	{
		std::string _name = _class;
		for (int _guard = 0; !_name.empty() && _guard < 32; ++_guard)
		{
			if (_test(_name)) return true;
			const ClassInfo* _info = ClassRegistry::Find(_name);
			_name = _info ? _info->parentName : std::string();
		}
		return false;
	}

	std::optional<bool> ParseBool(const std::string& _value)
	{
		const std::string _v = ToLower(_value);
		if (_v == "true" || _v == "yes" || _v == "1" || _v == "on") return true;
		if (_v == "false" || _v == "no" || _v == "0" || _v == "off") return false;
		return std::nullopt;
	}

	// What a search word and the filters look at, the same for an actor and a widget.
	template <typename T>
	struct Subject
	{
		const T& object;

		const GameplayTagContainer* Tags() const
		{
			if constexpr (std::is_same_v<T, Actor>)
			{
				const GameplayTagComponent* _tags = GameplayTagComponent::Of(&object);
				return _tags ? &_tags->GetTags() : nullptr;
			}
			else return nullptr;	// widgets have no tags
		}

		std::string Folder() const
		{
			if constexpr (std::is_same_v<T, Actor>)
			{
				const Actor* _root = &object;
				while (_root->GetParent()) _root = _root->GetParent();
				return _root->editorFolder;
			}
			else return "";
		}

		std::string Path() const	// "Gameplay/Player/Gun"
		{
			std::string _path = object.GetName();
			for (const T* _parent = object.GetParent(); _parent; _parent = _parent->GetParent()) _path = _parent->GetName() + "/" + _path;
			const std::string _folder = Folder();
			return _folder.empty() ? _path : _folder + "/" + _path;
		}

		bool AnyComponent(const std::function<bool(const std::string&)>& _test) const
		{
			for (const auto& _component : object.GetComponents())
				if (_test(ClassNameOf(*_component))) return true;
			return false;
		}

		bool AnyTag(const std::function<bool(const std::string&)>& _test) const
		{
			if (const GameplayTagContainer* _tags = Tags())
				for (const GameplayTag& _tag : *_tags)
					if (_test(_tag.GetName())) return true;
			return false;
		}

		bool MatchesTerm(const Outliner::Term& _term) const
		{
			const std::string& _v = _term.value;
			const auto _has = [&_v](const std::string& _text) { return ContainsNoCase(_text, _v); };
			const std::string& _k = _term.key;
			if (_k.empty())
				return NameMatches(object.GetName(), _v) || ClassOrParent(ClassNameOf(object), _has) || AnyComponent(_has) || AnyTag(_has) || _has(Path());
			if (_k == "name")		return NameMatches(object.GetName(), _v);
			if (_k == "class")		return ClassOrParent(ClassNameOf(object), _has);
			if (_k == "component")	return AnyComponent(_has);
			if (_k == "tag")		return AnyTag(_has);
			if (_k == "folder")		return _has(Folder());
			if (_k == "parent")		return object.GetParent() && _has(object.GetParent()->GetName());
			const bool _wanted = ParseBool(_v).value_or(true);	// ParseQuery refused other values
			if (_k == "active")		return object.IsActive() == _wanted;
			if (_k == "visible")	return !object.IsHiddenInEditor() == _wanted;
			if (_k == "locked")		return object.IsLockedInEditor() == _wanted;
			return false;
		}

		bool Matches(const View& _view) const
		{
			for (const Outliner::Term& _term : _view.query.terms)
				if (MatchesTerm(_term) == _term.negated) return false;

			const Filters& _filters = _view.filters;
			if (!_filters.classes.empty() && !ClassOrParent(ClassNameOf(object), [&](const std::string& _c) { return _filters.classes.contains(_c); })) return false;
			if (!_filters.components.empty() && !AnyComponent([&](const std::string& _c) { return _filters.components.contains(_c); })) return false;
			if (!_filters.tags.empty())
			{
				const GameplayTagContainer* _tags = Tags();
				if (!_tags || std::none_of(_filters.tags.begin(), _filters.tags.end(), [&](const GameplayTag& _tag) { return _tags->HasTag(_tag); })) return false;
			}

			const std::uint32_t _s = _filters.states;
			if (_s == 0) return true;
			const auto _need = [_s](const StateFilter& _flag) { return (_s & _flag) != 0; };
			if (_need(Filter_Active) && !object.IsActive()) return false;
			if (_need(Filter_Inactive) && object.IsActive()) return false;
			if (_need(Filter_Visible) && object.IsHiddenInEditor()) return false;
			if (_need(Filter_Hidden) && !object.IsHiddenInEditor()) return false;
			if (_need(Filter_Locked) && !object.IsLockedInEditor()) return false;
			if (_need(Filter_Unlocked) && object.IsLockedInEditor()) return false;
			if (_need(Filter_Selected) && !(_view.isSelected && _view.isSelected(&object))) return false;
			if (_need(Filter_Root) && object.GetParent()) return false;
			if (_need(Filter_Child) && !object.GetParent()) return false;
			if (_need(Filter_NoComponents) && !object.GetComponents().empty()) return false;
			return true;
		}
	};

	const char* const KEYS[] = { "name", "class", "component", "tag", "folder", "parent", "active", "visible", "locked" };
}

Query Outliner::ParseQuery(const std::string& _text)
{
	Query _query;
	size_t _i = 0;
	while (_i < _text.size())
	{
		if (std::isspace(static_cast<unsigned char>(_text[_i]))) { ++_i; continue; }

		// One word: up to a space outside quotes.
		std::string _word;
		bool _quoted = false;
		for (; _i < _text.size() && (_quoted || !std::isspace(static_cast<unsigned char>(_text[_i]))); ++_i)
		{
			if (_text[_i] == '"') _quoted = !_quoted;
			else _word += _text[_i];
		}

		Term _term;
		if (_word.size() > 1 && _word[0] == '-') { _term.negated = true; _word.erase(0, 1); }
		const size_t _colon = _word.find(':');
		if (_colon != std::string::npos && _colon > 0)
		{
			_term.key = ToLower(_word.substr(0, _colon));
			_term.value = _word.substr(_colon + 1);
			if (_term.key == "comp") _term.key = "component";
			if (std::find(std::begin(KEYS), std::end(KEYS), _term.key) == std::end(KEYS))
			{
				_query.error = "Unknown \"" + _term.key + ":\" (name, class, component, tag, folder, parent, active, visible, locked)";
				continue;
			}
			if ((_term.key == "active" || _term.key == "visible" || _term.key == "locked") && !ParseBool(_term.value))
			{
				_query.error = "\"" + _term.key + ":\" wants true or false";
				continue;
			}
		}
		else _term.value = _word;
		if (!_term.value.empty()) _query.terms.push_back(_term);
	}
	return _query;
}

int Filters::Count() const
{
	return static_cast<int>(classes.size() + components.size() + tags.size()) + std::popcount(states);
}

bool Outliner::Matches(const View& _view, const Actor& _actor) { return Subject<Actor>{ _actor }.Matches(_view); }
bool Outliner::Matches(const View& _view, const Widget& _widget) { return Subject<Widget>{ _widget }.Matches(_view); }

std::string Outliner::ViewKey(const View& _view)
{
	std::string _key;
	for (const Term& _term : _view.query.terms) _key += (_term.negated ? "-" : "+") + _term.key + ":" + _term.value + "\x1F";
	for (const std::string& _class : _view.filters.classes) _key += "c" + _class + "\x1F";
	for (const std::string& _component : _view.filters.components) _key += "o" + _component + "\x1F";
	for (const GameplayTag& _tag : _view.filters.tags) _key += "t" + _tag.GetName() + "\x1F";
	return _key + "s" + std::to_string(_view.filters.states);
}

namespace
{
	void Mix(std::size_t& _hash, const std::size_t& _value) { _hash ^= _value + 0x9E3779B97F4A7C15ull + (_hash << 6) + (_hash >> 2); }

	template <typename T>
	std::size_t Signature(const View& _view, const T& _object)
	{
		std::size_t _hash = 0;
		for (const T* _up = &_object; _up; _up = _up->GetParent()) Mix(_hash, std::hash<std::string_view>{}(_up->GetName()));	// the name and the path
		if constexpr (std::is_same_v<T, Actor>)
		{
			const Actor* _root = &_object;
			while (_root->GetParent()) _root = _root->GetParent();
			Mix(_hash, std::hash<std::string_view>{}(_root->editorFolder));
			if (const GameplayTagComponent* _tags = GameplayTagComponent::Of(&_object))
				for (const GameplayTag& _tag : _tags->GetTags()) Mix(_hash, reinterpret_cast<std::size_t>(&_tag.GetName()));	// one name per tag
		}
		for (const auto& _component : _object.GetComponents()) Mix(_hash, reinterpret_cast<std::size_t>(_component.get()));
		Mix(_hash, (_object.IsActive() ? 1u : 0u) | (_object.IsHiddenInEditor() ? 2u : 0u) | (_object.IsLockedInEditor() ? 4u : 0u)
			| (_object.GetParent() ? 8u : 0u) | (_view.isSelected && _view.isSelected(&_object) ? 16u : 0u));
		return _hash;
	}
}

std::size_t Outliner::MatchSignature(const View& _view, const Actor& _actor) { return Signature(_view, _actor); }
std::size_t Outliner::MatchSignature(const View& _view, const Widget& _widget) { return Signature(_view, _widget); }

std::vector<bool> Outliner::NameHighlight(const Query& _query, const std::string& _name)
{
	std::vector<bool> _mask(_name.size(), false);
	const std::string _lower = ToLower(_name);
	for (const Term& _term : _query.terms)
	{
		if (_term.negated || !(_term.key.empty() || _term.key == "name")) continue;
		const std::string _pattern = ToLower(_term.value);
		if (const size_t _at = _lower.find(_pattern); _at != std::string::npos)
		{
			std::fill(_mask.begin() + _at, _mask.begin() + _at + _pattern.size(), true);
			continue;
		}
		if (FuzzyScore(_pattern, _name) < static_cast<int>(_pattern.size()) * 2) continue;	// a typo match: nothing exact to show
		for (size_t _i = 0, _p = 0; _i < _lower.size() && _p < _pattern.size(); ++_i)	// the letters in order, like FuzzyScore
			if (_lower[_i] == _pattern[_p]) { _mask[_i] = true; ++_p; }
	}
	return _mask;
}

bool Outliner::ApproxContains(const std::string& _text, const std::string& _pattern, const int& _errors)
{
	// Sellers: edit distance of _pattern to the best substring of _text, one column at a time.
	const size_t _m = _pattern.size();
	if (_m == 0) return true;
	std::vector<int> _column(_m + 1), _previous(_m + 1);
	for (size_t _j = 0; _j <= _m; ++_j) _previous[_j] = static_cast<int>(_j);
	if (_previous[_m] <= _errors) return true;
	for (const char _c : _text)
	{
		_column[0] = 0;	// a match may start anywhere
		for (size_t _j = 1; _j <= _m; ++_j)
		{
			const int _cost = Lower(_pattern[_j - 1]) == Lower(_c) ? 0 : 1;
			_column[_j] = std::min({ _previous[_j - 1] + _cost, _previous[_j] + 1, _column[_j - 1] + 1 });
		}
		if (_column[_m] <= _errors) return true;
		_column.swap(_previous);
	}
	return false;
}

std::string Outliner::ColumnText(const Actor& _actor, const Column& _column)
{
	switch (_column)
	{
	case Column::Class:	return ClassNameOf(_actor);
	case Column::Components:
	{
		const auto& _components = _actor.GetComponents();
		if (_components.empty()) return "";
		std::string _text = std::to_string(_components.size()) + ":";
		for (size_t _i = 0; _i < _components.size(); ++_i) _text += (_i == 0 ? " " : ", ") + std::string(ClassNameOf(*_components[_i]));
		return _text;
	}
	case Column::Tags:
	{
		const GameplayTagComponent* _tags = GameplayTagComponent::Of(&_actor);
		std::string _text;
		if (_tags)
			for (const GameplayTag& _tag : _tags->GetTags()) _text += (_text.empty() ? "" : ", ") + _tag.GetName();
		return _text;
	}
	case Column::Active:	return _actor.IsActive() ? "On" : "Off";
	case Column::Network:
		for (const auto& _component : _actor.GetComponents())
			if (dynamic_cast<const NetworkSyncComponent*>(_component.get())) return "Synced";
		return "";
	}
	return "";
}

std::string Outliner::ColumnText(const Widget& _widget, const Column& _column)
{
	if (_column == Column::Class) return ClassNameOf(_widget);
	if (_column == Column::Active) return _widget.IsActive() ? "On" : "Off";
	return "";
}
