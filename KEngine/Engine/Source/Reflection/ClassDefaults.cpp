#include "ClassDefaults.h"
#include "Reflection.h"

namespace
{
	struct Defaults
	{
		std::unordered_map<std::string, Krampus::PropertyValue>	values;
		bool													alone	= false;
	};

	// Plain values only (no resource): safe in a static of the hot-reloaded DLL. Refilled as the reopened scene makes its objects.
	std::unordered_map<std::string, Defaults>& Known()
	{
		static std::unordered_map<std::string, Defaults> s_known;
		return s_known;
	}
}

#ifndef SHIP
void Krampus::ClassDefaults::Note(IGameObject& _object, const bool& _alone)
{
	const std::string _class = _object.ClassName();
	std::unordered_map<std::string, Defaults>& _known = Known();
	if (const auto _found = _known.find(_class); _found != _known.end() && (_found->second.alone || !_alone)) return;
	const ClassInfo* _info = ClassRegistry::Find(_class);
	if (!_info) return;

	Defaults _defaults;
	_defaults.alone = _alone;
	for (const PropertyInfo* _property : _info->GetProperties())
		if (!_property->HasReferences() && _property->get) _defaults.values[_property->name] = _property->get(&_object);
	_known[_class] = std::move(_defaults);
}
#endif

const std::unordered_map<std::string, Krampus::PropertyValue>* Krampus::ClassDefaults::Find(const std::string& _class)
{
	const auto _found = Known().find(_class);
	return _found == Known().end() ? nullptr : &_found->second.values;
}
