#include "Reflection.h"
#include <charconv>
#include <typeindex>

using namespace Krampus;

namespace
{
	std::unordered_map<std::string, std::unique_ptr<ClassInfo>>& Classes()
	{
		static std::unordered_map<std::string, std::unique_ptr<ClassInfo>> _classes;
		return _classes;
	}

	// "class Krampus::Exemple::Enemy" -> "Enemy"
	std::string StripNamespace(const std::string& _name)
	{
		const size_t _position = _name.rfind("::");
		std::string _result = _position == std::string::npos ? _name : _name.substr(_position + 2);

		for (const char* _prefix : { "class ", "struct " })
			if (_result.starts_with(_prefix))
				_result = _result.substr(std::strlen(_prefix));
		return _result;
	}

	std::vector<ClassInfo*> Collect(const std::function<bool(const ClassInfo&)>& _filter);

	// Mistakes found while the classes register themselves (before main: the Logger does not run yet), logged later.
	std::vector<std::string>& Problems()
	{
		static std::vector<std::string> _problems;
		return _problems;
	}

	// The classes of the engine are described once, the first time the registry is read.
	void EnsureEngineClasses()
	{
		static bool _done = false;
		if (_done) return;
		_done = true;
		RegisterEngineClasses();
		for (const std::string& _problem : Problems())
			LOG_ERROR("Reflection: " + _problem);
		LOG(VerbosityType::Log, "Reflection: " + std::to_string(Classes().size()) + " classes registered (" + std::to_string(Collect([](const ClassInfo& _i) { return static_cast<bool>(_i.factory); }).size()) + " actors, "
			+ std::to_string(Collect([](const ClassInfo& _i) { return static_cast<bool>(_i.componentFactory); }).size()) + " components, "
			+ std::to_string(Collect([](const ClassInfo& _i) { return static_cast<bool>(_i.widgetFactory); }).size()) + " widgets)");
	}

	std::vector<ClassInfo*> Collect(const std::function<bool(const ClassInfo&)>& _filter)
	{
		EnsureEngineClasses();

		std::vector<ClassInfo*> _result;
		for (const auto& [_name, _info] : Classes())
			if (_filter(*_info))
				_result.push_back(_info.get());

		std::sort(_result.begin(), _result.end(), [](const ClassInfo* _a, const ClassInfo* _b) { return _a->name < _b->name; });
		return _result;
	}
}

void ClassInfo::Build() const
{
	if (built) return;
	built = true;
	for (void(*_declare)(ClassInfo&) : declarers)
		_declare(const_cast<ClassInfo&>(*this));
}

// The chain from the oldest parent to this class. A loop in the parents (A's parent is B, B's parent is A) is cut instead of
// recursing forever.
static std::vector<const ClassInfo*> Lineage(const ClassInfo& _class)
{
	std::vector<const ClassInfo*> _chain;
	for (const ClassInfo* _current = &_class; _current && _chain.size() < 64; )
	{
		if (std::find(_chain.begin(), _chain.end(), _current) != _chain.end())
		{
			LOG_ERROR("Reflection: the parents of " + _class.name + " make a loop (" + _current->name + "): check its KCLASS / KACTOR / KCOMPONENT");
			break;
		}
		_chain.push_back(_current);
		_current = _current->parentName.empty() ? nullptr : ClassRegistry::Find(_current->parentName);
	}
	std::reverse(_chain.begin(), _chain.end());
	return _chain;
}

std::vector<const FunctionInfo*> ClassInfo::GetFunctions() const
{
	std::vector<const FunctionInfo*> _result;
	for (const ClassInfo* _class : Lineage(*this))
	{
		_class->Build();
		for (const FunctionInfo& _function : _class->functions)
			_result.push_back(&_function);
	}
	return _result;
}

std::vector<const PropertyInfo*> ClassInfo::GetProperties() const
{
	std::vector<const PropertyInfo*> _result;
	for (const ClassInfo* _class : Lineage(*this))
	{
		_class->Build();
		for (const PropertyInfo& _property : _class->properties)
			_result.push_back(&_property);
	}
	return _result;
}

ClassInfo& ClassRegistry::FindOrAdd(const std::string& _name)
{
	const std::string _key = StripNamespace(_name);
	std::unique_ptr<ClassInfo>& _slot = Classes()[_key];
	if (!_slot)
	{
		_slot = std::make_unique<ClassInfo>();
		_slot->name = _key;
	}
	return *_slot;
}

ClassInfo* ClassRegistry::Find(const std::string& _name)
{
	EnsureEngineClasses();

	const auto _it = Classes().find(StripNamespace(_name));
	return _it == Classes().end() ? nullptr : _it->second.get();
}

std::vector<ClassInfo*> ClassRegistry::GetActorClasses()
{
	return Collect([](const ClassInfo& _info) { return static_cast<bool>(_info.factory); });
}

std::vector<ClassInfo*> ClassRegistry::GetComponentClasses()
{
	return Collect([](const ClassInfo& _info) { return static_cast<bool>(_info.componentFactory); });
}

std::vector<ClassInfo*> ClassRegistry::GetWidgetClasses()
{
	return Collect([](const ClassInfo& _info) { return static_cast<bool>(_info.widgetFactory); });
}

std::vector<ClassInfo*> ClassRegistry::GetWidgetComponentClasses()
{
	return Collect([](const ClassInfo& _info) { return static_cast<bool>(_info.widgetComponentFactory); });
}

std::vector<ClassInfo*> ClassRegistry::GetAllClasses()
{
	return Collect([](const ClassInfo&) { return true; });
}

std::string Krampus::ClassNameOf(const IGameObject& _object)
{
	return StripNamespace(_object.ClassName());
}

ClassRegistrar::ClassRegistrar(const char* _name, const char* _parentName, const char* _file)
{
	const std::string _parent = StripNamespace(_parentName);
	if (_parent == StripNamespace(_name))
	{
		Problems().push_back("class " + std::string(_name) + " is declared as its own parent");
		return;
	}
	ClassInfo& _info = ClassRegistry::FindOrAdd(_name);
	_info.parentName = _parent;
	if (_file)
	{
		_info.sourceFile = _file;
		std::replace(_info.sourceFile.begin(), _info.sourceFile.end(), '\\', '/');
	}
}

ClassMetaRegistrar::ClassMetaRegistrar(const char* _className, const char* _category, const char* _description, const char* _icon, const char* _keywords)
{
	ClassInfo& _info = ClassRegistry::FindOrAdd(_className);
	_info.category = _category;
	_info.description = _description;
	_info.icon = _icon;
	_info.keywords = _keywords;
}

std::string Reflection::CategoryOf(const ClassInfo& _class)
{
	if (!_class.category.empty()) return _class.category;
	if (_class.sourceFile.find("/Plugins/") != std::string::npos) return "Plugins";
	if (_class.sourceFile.find("/Content/Scripts/") != std::string::npos) return "Gameplay";
	return "Other";
}

PropertyRegistrar::PropertyRegistrar(const char* _className, void(*_declare)(ClassInfo&))
{
	ClassRegistry::FindOrAdd(_className).AddDeclarer(_declare);
}

// Two classes of the same name (two scripts, or a script named like a class of the engine): the second replaces the first, which
// can no longer be created by name. Said in the Console when the registry is first used (the Logger is not running yet here).
static void NoteTwice(const bool _alreadySet, const char* _className)
{
	if (_alreadySet)
		Problems().push_back("two classes are named " + std::string(_className) + ": rename one of them (only one can be created by name)");
}

ActorRegistrar::ActorRegistrar(const char* _className, Actor*(*_spawn)(Level*))
{
	ClassInfo& _info = ClassRegistry::FindOrAdd(_className);
	NoteTwice(static_cast<bool>(_info.factory), _className);
	_info.factory = _spawn;
}

ComponentRegistrar::ComponentRegistrar(const char* _className, Component*(*_add)(Actor*))
{
	ClassInfo& _info = ClassRegistry::FindOrAdd(_className);
	NoteTwice(static_cast<bool>(_info.componentFactory), _className);
	_info.componentFactory = _add;
}

WidgetRegistrar::WidgetRegistrar(const char* _className, Widget*(*_spawn)(Level*))
{
	ClassInfo& _info = ClassRegistry::FindOrAdd(_className);
	NoteTwice(static_cast<bool>(_info.widgetFactory), _className);
	_info.widgetFactory = _spawn;
}

WidgetComponentRegistrar::WidgetComponentRegistrar(const char* _className, WidgetComponent*(*_add)(Widget*))
{
	ClassInfo& _info = ClassRegistry::FindOrAdd(_className);
	NoteTwice(static_cast<bool>(_info.widgetComponentFactory), _className);
	_info.widgetComponentFactory = _add;
}

// ---- References to actors and components (KPROPERTY(Actor*, ...))

std::string Reflection::TypeName(const std::type_info& _type)
{
	return StripNamespace(_type.name());
}

std::string Reflection::ReadableName(const std::string& _name)
{
	const auto _isUpper = [](const char _c) { return _c >= 'A' && _c <= 'Z'; };
	const auto _isLower = [](const char _c) { return _c >= 'a' && _c <= 'z'; };
	const auto _isDigit = [](const char _c) { return _c >= '0' && _c <= '9'; };

	std::string _result;
	for (size_t _i = 0; _i < _name.size(); ++_i)
	{
		const char _c = _name[_i];
		if (_c == '_') { if (!_result.empty() && _result.back() != ' ') _result += ' '; continue; }
		if (!_result.empty() && _result.back() != ' ')
		{
			const char _previous = _name[_i - 1];
			const bool _next = _i + 1 < _name.size();
			// A new word: "gravity|Scale", "CCD|Enabled" (an upper case run ends before its last letter), "is|2D".
			if ((_isUpper(_c) && (_isLower(_previous) || (_isUpper(_previous) && _next && _isLower(_name[_i + 1]))))
				|| (_isDigit(_c) && !_isDigit(_previous)))
				_result += ' ';
		}
		_result += (_result.empty() || _result.back() == ' ') && _isLower(_c) ? static_cast<char>(_c - 'a' + 'A') : _c;
	}
	if (!_result.empty() && _result.back() == ' ') _result.pop_back();	// "name_"
	return _result;
}

std::string Reflection::EncodeReference(IGameObject* _target)
{
	if (const Actor* _actor = dynamic_cast<const Actor*>(_target))
		return std::format("{:016x}", _actor->GetId());
	if (const Component* _component = dynamic_cast<const Component*>(_target); _component && _component->GetOwner())
		return std::format("{:016x}/{}", _component->GetOwner()->GetId(), ClassNameOf(*_component));
	return "";
}

namespace
{
	Level* LevelOf(IGameObject* _object)
	{
		if (Actor* _actor = dynamic_cast<Actor*>(_object))							return _actor->GetLevel();
		if (Component* _component = dynamic_cast<Component*>(_object))				return _component->GetLevel();
		if (Widget* _widget = dynamic_cast<Widget*>(_object))						return _widget->GetLevel();
		if (WidgetComponent* _component = dynamic_cast<WidgetComponent*>(_object))	return _component->GetOwner() ? _component->GetOwner()->GetLevel() : nullptr;
		return nullptr;
	}

	// The reference properties of the class of _object (cached by C++ type: this runs each time an actor is destroyed).
	const std::vector<const PropertyInfo*>& ReferencesOf(const IGameObject& _object)
	{
		static std::unordered_map<std::type_index, std::vector<const PropertyInfo*>> _cache;
		const auto _found = _cache.find(std::type_index(typeid(_object)));
		if (_found != _cache.end()) return _found->second;

		std::vector<const PropertyInfo*> _references;
		if (const ClassInfo* _class = ClassRegistry::Find(_object.ClassName()))
			for (const PropertyInfo* _property : _class->GetProperties())
				if ((_property->IsReference() && _property->getObject && _property->setObject)
					|| (_property->IsReferenceArray() && _property->getObjects && _property->setObjects))
					_references.push_back(_property);
		return _cache.emplace(std::type_index(typeid(_object)), std::move(_references)).first->second;
	}

	void Forget(IGameObject& _holder, IGameObject* _object, const Actor* _actor)
	{
		const auto _forgotten = [&](IGameObject* _target)
		{
			const Component* _component = _actor && _target ? dynamic_cast<const Component*>(_target) : nullptr;
			return _target && (_target == _object || (_component && _component->GetOwner() == _actor));
		};
		for (const PropertyInfo* _property : ReferencesOf(_holder))
		{
			if (_property->IsReferenceArray())
			{
				// An array keeps its size: the destroyed target leaves nullptr in its place (a list of waypoints keeps its order).
				std::vector<IGameObject*> _targets = _property->getObjects(&_holder);
				bool _changed = false;
				for (IGameObject*& _target : _targets)
					if (_forgotten(_target)) { _target = nullptr; _changed = true; }
				if (_changed) _property->setObjects(&_holder, _targets);
				continue;
			}
			IGameObject* _target = _property->getObject(&_holder);
			if (!_target) continue;
			const Component* _component = _actor ? dynamic_cast<const Component*>(_target) : nullptr;
			if (_target == _object || (_component && _component->GetOwner() == _actor))
				_property->setObject(&_holder, nullptr);
		}
	}
}

IGameObject* Reflection::ResolveReference(IGameObject* _context, const std::string& _text)
{
	if (_text.empty()) return nullptr;
	Level* _level = LevelOf(_context);
	if (!_level) return nullptr;

	const size_t _slash = _text.find('/');
	std::uint64_t _id = 0;
	const std::string _idText = _text.substr(0, _slash);
	if (std::from_chars(_idText.data(), _idText.data() + _idText.size(), _id, 16).ec != std::errc()) return nullptr;

	for (const std::unique_ptr<Actor>& _actor : _level->GetActorManager().GetActors())
	{
		if (_actor->GetId() != _id) continue;
		if (_slash == std::string::npos) return _actor.get();
		const std::string _className = _text.substr(_slash + 1);
		for (const std::unique_ptr<Component>& _component : _actor->GetComponents())
			if (ClassNameOf(*_component) == _className) return _component.get();
		return nullptr;
	}
	return nullptr;
}

void Krampus::ForgetReferencesTo(Level* _level, IGameObject* _object)
{
	if (!_level || !_object) return;
	const Actor* _actor = dynamic_cast<const Actor*>(_object);	// its components go with it
	for (const std::unique_ptr<Actor>& _holder : _level->GetActorManager().GetActors())
	{
		Forget(*_holder, _object, _actor);
		for (const std::unique_ptr<Component>& _component : _holder->GetComponents())
			Forget(*_component, _object, _actor);
	}
	for (const std::unique_ptr<Widget>& _widget : _level->GetHUD().GetWidgets())
	{
		Forget(*_widget, _object, _actor);
		for (const std::unique_ptr<WidgetComponent>& _component : _widget->GetComponents())
			Forget(*_component, _object, _actor);
	}
}

// ---- Arrays: the text of a list and of its elements

std::string Reflection::EncodeList(const std::vector<std::string>& _elements)
{
	std::string _text;
	for (const std::string& _element : _elements)
	{
		for (const char _c : _element)
		{
			if (_c == '\\' || _c == ';') _text += '\\';
			_text += _c;
		}
		_text += ';';
	}
	return _text;
}

std::vector<std::string> Reflection::DecodeList(const std::string& _text)
{
	std::vector<std::string> _elements;
	std::string _current;
	for (size_t _i = 0; _i < _text.size(); ++_i)
	{
		if (_text[_i] == '\\' && _i + 1 < _text.size()) _current += _text[++_i];
		else if (_text[_i] == ';') { _elements.push_back(std::move(_current)); _current.clear(); }
		else _current += _text[_i];
	}
	if (!_current.empty()) _elements.push_back(std::move(_current));	// a list written by hand without its last ';'
	return _elements;
}

namespace
{
	std::string ExactFloat(const float& _value)
	{
		char _buffer[32];
		std::snprintf(_buffer, sizeof(_buffer), "%.9g", _value);	// 9 digits: the same float back
		return _buffer;
	}

	std::vector<float> FloatsOf(const std::string& _text)
	{
		std::vector<float> _numbers;
		size_t _start = 0;
		while (_start <= _text.size())
		{
			const size_t _end = std::min(_text.find(',', _start), _text.size());
			_numbers.push_back(static_cast<float>(std::atof(_text.substr(_start, _end - _start).c_str())));
			_start = _end + 1;
		}
		return _numbers;
	}
}

std::string Reflection::ElementText(const PropertyValue& _value)
{
	return std::visit([](const auto& _v) -> std::string
	{
		using V = std::decay_t<decltype(_v)>;
		if constexpr (std::is_same_v<V, bool>)				return _v ? "1" : "0";
		else if constexpr (std::is_same_v<V, int>)			return std::to_string(_v);
		else if constexpr (std::is_same_v<V, float>)		return ExactFloat(_v);
		else if constexpr (std::is_same_v<V, std::string>)	return _v;
		else if constexpr (std::is_same_v<V, FVector2>)		return ExactFloat(_v.x) + "," + ExactFloat(_v.y);
		else												return std::to_string(_v.r) + "," + std::to_string(_v.g) + "," + std::to_string(_v.b) + "," + std::to_string(_v.a);
	}, _value);
}

PropertyValue Reflection::ElementValue(const PropertyType& _type, const std::string& _text)
{
	switch (_type)
	{
	case PropertyType::Bool:	return PropertyValue(_text == "1" || _text == "true");
	case PropertyType::Int:
	case PropertyType::Flags:
	case PropertyType::Enum:	return PropertyValue(std::atoi(_text.c_str()));
	case PropertyType::Float:	return PropertyValue(static_cast<float>(std::atof(_text.c_str())));
	case PropertyType::Vector2:
	{
		const std::vector<float> _n = FloatsOf(_text);
		return PropertyValue(_n.size() == 2 ? FVector2(_n[0], _n[1]) : FVector2());
	}
	case PropertyType::Color:
	{
		const std::vector<float> _n = FloatsOf(_text);
		if (_n.size() != 4) return PropertyValue(Color::White());
		const auto _byte = [](const float& _f) { return static_cast<std::uint8_t>(std::clamp(static_cast<int>(_f), 0, 255)); };
		return PropertyValue(Color(_byte(_n[0]), _byte(_n[1]), _byte(_n[2]), _byte(_n[3])));
	}
	default:					return PropertyValue(_text);	// strings, files, references
	}
}
