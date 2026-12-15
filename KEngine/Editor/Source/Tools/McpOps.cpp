#include "McpInternal.h"
#include "EditorContext.h"
#include "EditorSettings.h"
#include "EditorScene.h"
#include "ConsoleInternal.h"
#include "../ProjectFile.h"
#include "GameFramework/Level.h"
#include "Actors/Actor.h"
#include "Managers/LevelManager.h"
#include "Graphics/Window.h"
#include <SFML/Graphics/Image.hpp>
#include <SFML/Graphics/Texture.hpp>
#include <charconv>
#include <fstream>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

using namespace Krampus;
using namespace Krampus::Mcp;
using nlohmann::json;

// The 15 operations of the MCP bridge (the reads here, the writes and Play in McpOpsWrite.cpp). Each runs on the main thread
// (McpBridge::Pump), looks its actors up by id every time (never a pointer kept across frames), and records an Undo step before any change.

// ---- The helpers McpInternal.h shares with McpOpsWrite.cpp

OpResult Mcp::Ok(json _result)
{
	OpResult _answer;
	_answer.result = std::move(_result);
	return _answer;
}

OpResult Mcp::Fail(const std::string_view _code, std::string _message, json _details)
{
	OpResult _answer;
	_answer.error = Mcp::Error(_code, std::move(_message), false, std::move(_details));
	return _answer;
}

OpResult Mcp::BadArg(const char* _name, const char* _expected)
{
	return Fail("INVALID_ARGUMENT", std::string("\"") + _name + "\" must be " + _expected + ".");
}

const json* Mcp::Arg(const OpCall& _call, const char* _name)
{
	const auto _found = _call.args.find(_name);
	return _found == _call.args.end() || _found->is_null() ? nullptr : &*_found;
}

bool Mcp::GetString(const OpCall& _call, const char* _name, std::string& _out)
{
	const json* _value = Arg(_call, _name);
	if (!_value || !_value->is_string()) return false;
	_out = _value->get<std::string>();
	return true;
}

std::optional<FVector2> Mcp::ToVector(const json& _value)
{
	if (!_value.is_array() || _value.size() != 2 || !_value[0].is_number() || !_value[1].is_number()) return std::nullopt;
	return FVector2(_value[0].get<float>(), _value[1].get<float>());
}

json Mcp::FromVector(const FVector2& _vector) { return json::array({ _vector.x, _vector.y }); }

std::string Mcp::IdText(const std::uint64_t _id) { return std::to_string(_id); }

Level* Mcp::GetLevel(const OpCall& _call, OpResult& _fail)
{
	Level* _level = _call.context.GetLevel();
	if (!_level) _fail = Fail("INVALID_EDITOR_STATE", "No level is open.");
	return _level;
}

Level* Mcp::GetWritableLevel(const OpCall& _call, OpResult& _fail)
{
	if (_call.context.playing)
	{
		_fail = Fail("INVALID_EDITOR_STATE", "The game is playing: stop it (play_stop) before changing the scene.");
		return nullptr;
	}
	return GetLevel(_call, _fail);
}

Actor* Mcp::GetActor(const OpCall& _call, Level& _level, const char* _name, OpResult& _fail)
{
	const json* _value = Arg(_call, _name);
	std::uint64_t _id = 0;
	bool _valid = false;
	if (_value && _value->is_string())
	{
		const std::string& _text = _value->get_ref<const std::string&>();
		const auto [_end, _error] = std::from_chars(_text.data(), _text.data() + _text.size(), _id);
		_valid = _error == std::errc() && _end == _text.data() + _text.size() && !_text.empty();
	}
	else if (_value && _value->is_number_unsigned())
	{
		_id = _value->get<std::uint64_t>();
		_valid = true;
	}
	if (!_valid)
	{
		_fail = BadArg(_name, "an actor id (decimal string)");
		return nullptr;
	}
	for (const std::unique_ptr<Actor>& _actor : _level.GetActorManager().GetActors())
		if (_actor->GetId() == _id && !_actor->IsPendingDestroy()) return _actor.get();
	_fail = Fail("ACTOR_NOT_FOUND", "No actor has the id " + IdText(_id) + " in the open level (an Undo, a Stop or a scene change makes new actors).");
	return nullptr;
}

Component* Mcp::FindComponent(const Actor& _actor, const std::string& _className)
{
	for (const std::unique_ptr<Component>& _component : _actor.GetComponents())
		if (ClassNameOf(*_component) == _className) return _component.get();
	return nullptr;
}

namespace
{
	constexpr size_t		MAX_CAPTURE_TEXT	= 15 * 1024 * 1024;		// a reply stays under MAX_MESSAGE

	/// <returns>The integer argument (_default when missing), or nullopt when it is not an integer in [_min, _max].</returns>
	std::optional<long long> GetInt(const OpCall& _call, const char* _name, const long long _default, const long long _min, const long long _max)
	{
		const json* _value = Arg(_call, _name);
		if (!_value) return _default;
		if (!_value->is_number_integer()) return std::nullopt;
		if (_value->is_number_unsigned() && _value->get<unsigned long long>() > static_cast<unsigned long long>(_max)) return std::nullopt;
		const long long _number = _value->get<long long>();
		return _number >= _min && _number <= _max ? std::optional<long long>(_number) : std::nullopt;
	}

	std::string Lower(std::string _text)
	{
		for (char& _c : _text) _c = static_cast<char>(std::tolower(static_cast<unsigned char>(_c)));
		return _text;
	}

	/// <summary>Case-insensitive "contains"; an empty filter matches everything.</summary>
	bool Matches(const std::string& _text, const std::string& _filter)
	{
		return _filter.empty() || Lower(_text).find(Lower(_filter)) != std::string::npos;
	}

	std::string Trim(const std::string& _text)
	{
		const size_t _first = _text.find_first_not_of(" \t\r\n");
		return _first == std::string::npos ? std::string() : _text.substr(_first, _text.find_last_not_of(" \t\r\n") - _first + 1);
	}

	json PropertiesOf(IGameObject& _object)
	{
		json _properties = json::object();
		if (const ClassInfo* _class = ClassRegistry::Find(ClassNameOf(_object)))
			for (const PropertyInfo* _property : _class->GetProperties())
				if (_property->get) _properties[_property->name] = ValueToJson(*_property, _property->get(&_object));
		return _properties;
	}

	const char* KindOf(const ClassInfo& _class)
	{
		if (_class.factory) return "actor";
		if (_class.componentFactory) return "component";
		if (_class.widgetFactory) return "widget";
		if (_class.widgetComponentFactory) return "widgetComponent";
		return "other";
	}

	/// <summary>The picture made _width pixels wide, each pixel the average of the block of pixels it covers.</summary>
	sf::Image Shrink(const sf::Image& _image, const unsigned _width)
	{
		const sf::Vector2u _size = _image.getSize();
		const unsigned _height = std::max(1u, static_cast<unsigned>(static_cast<std::uint64_t>(_size.y) * _width / _size.x));
		const std::uint8_t* _in = _image.getPixelsPtr();
		std::vector<std::uint8_t> _out(static_cast<size_t>(_width) * _height * 4);
		for (unsigned _y = 0; _y < _height; ++_y)
		{
			const unsigned _y0 = static_cast<unsigned>(static_cast<std::uint64_t>(_y) * _size.y / _height);
			const unsigned _y1 = std::max(_y0 + 1, static_cast<unsigned>(static_cast<std::uint64_t>(_y + 1) * _size.y / _height));
			for (unsigned _x = 0; _x < _width; ++_x)
			{
				const unsigned _x0 = static_cast<unsigned>(static_cast<std::uint64_t>(_x) * _size.x / _width);
				const unsigned _x1 = std::max(_x0 + 1, static_cast<unsigned>(static_cast<std::uint64_t>(_x + 1) * _size.x / _width));
				std::uint32_t _sum[4] = { };
				for (unsigned _sy = _y0; _sy < _y1; ++_sy)
					for (unsigned _sx = _x0; _sx < _x1; ++_sx)
						for (int _c = 0; _c < 4; ++_c) _sum[_c] += _in[(static_cast<size_t>(_sy) * _size.x + _sx) * 4 + _c];
				const std::uint32_t _count = (_y1 - _y0) * (_x1 - _x0);
				for (int _c = 0; _c < 4; ++_c) _out[(static_cast<size_t>(_y) * _width + _x) * 4 + _c] = static_cast<std::uint8_t>(_sum[_c] / _count);
			}
		}
		return sf::Image({ _width, _height }, _out.data());
	}

	// ---- Read

	OpResult EditorGetState(OpCall& _call)
	{
		EditorContext& _context = _call.context;
		json _selection = json::array();
		if (Level* _level = _context.GetLevel())
			for (const Actor* _selected : _context.selection)	// compared before use: a pointer of a level that is gone is never read
				for (const std::unique_ptr<Actor>& _actor : _level->GetActorManager().GetActors())
					if (_actor.get() == _selected) _selection.push_back(IdText(_actor->GetId()));
		return Ok({
			{ "scene", { { "path", Utf8(_context.scenePath) }, { "dirty", _context.SceneDirty() } } },
			{ "playing", _context.playing },
			{ "paused", _context.playing && _context.engine->IsGamePaused() },
			{ "permissionMode", PERMISSION_MODES[std::clamp(_context.settings->mcpPermissionMode, 0, 2)] },
			{ "selection", std::move(_selection) },
			{ "undo", _context.history.UndoLabels() },
			{ "redo", _context.history.RedoLabels() },
			{ "revision", _context.sceneChanges } });
	}

	OpResult ProjectGetInfo(OpCall&)
	{
		const std::filesystem::path _root = std::filesystem::absolute(std::filesystem::current_path());
		const ProjectInfo _project = ReadProject(_root);
		std::vector<std::string> _scenes;
		std::error_code _error;
		for (std::filesystem::recursive_directory_iterator _it(SCENES_DIRECTORY, std::filesystem::directory_options::skip_permission_denied, _error), _end; !_error && _it != _end; _it.increment(_error))
			if (_it->path().extension() == ".ka7" && !IsInternalPath(_it->path()))
				_scenes.push_back(Utf8(std::filesystem::relative(_it->path(), SCENES_DIRECTORY).replace_extension()));
		std::sort(_scenes.begin(), _scenes.end());
		return Ok({ { "name", _project.name }, { "root", Utf8(_root) }, { "scenes", _scenes }, { "enabledPlugins", _project.enabledPlugins } });
	}

	OpResult ClassList(OpCall& _call)
	{
		std::string _kind, _filter;
		if (!GetString(_call, "kind", _kind) || (_kind != "actor" && _kind != "component" && _kind != "widget")) return BadArg("kind", "\"actor\", \"component\" or \"widget\"");
		if (Arg(_call, "filter") && !GetString(_call, "filter", _filter)) return BadArg("filter", "a string");
		const std::vector<ClassInfo*> _classes = _kind == "actor" ? ClassRegistry::GetActorClasses() : _kind == "component" ? ClassRegistry::GetComponentClasses() : ClassRegistry::GetWidgetClasses();
		json _list = json::array();
		for (const ClassInfo* _class : _classes)
			if (Matches(_class->name, _filter))
				_list.push_back({ { "name", _class->name }, { "parent", _class->parentName }, { "category", Reflection::CategoryOf(*_class) }, { "description", _class->description } });
		return Ok({ { "classes", std::move(_list) } });
	}

	OpResult ClassDescribe(OpCall& _call)
	{
		std::string _name;
		if (!GetString(_call, "name", _name)) return BadArg("name", "a class name (string)");
		const ClassInfo* _class = ClassRegistry::Find(_name);
		if (!_class) return Fail("CLASS_NOT_FOUND", "No class named '" + _name + "' (class_list gives the names).");
		json _properties = json::array();
		for (const PropertyInfo* _property : _class->GetProperties())
		{
			const bool _limited = _property->min < _property->max;
			const bool _named = _property->type == PropertyType::Enum || _property->type == PropertyType::Flags;
			_properties.push_back({ { "name", _property->name }, { "type", PropertyTypeName(_property->type) }, { "category", _property->category },
				{ "tooltip", _property->tooltip }, { "unit", _property->unit }, { "min", _limited ? json(_property->min) : json() }, { "max", _limited ? json(_property->max) : json() },
				{ "readOnly", _property->readOnly || !_property->set }, { "enumNames", _named ? json(_property->flagNames) : json::array() } });
		}
		return Ok({ { "name", _class->name }, { "parent", _class->parentName }, { "kind", KindOf(*_class) }, { "properties", std::move(_properties) } });
	}

	OpResult ActorList(OpCall& _call)
	{
		OpResult _fail;
		Level* _level = GetLevel(_call, _fail);
		if (!_level) return _fail;
		std::string _filter;
		if (Arg(_call, "filter") && !GetString(_call, "filter", _filter)) return BadArg("filter", "a string");
		const std::optional<long long> _offset = GetInt(_call, "offset", 0, 0, std::numeric_limits<int>::max());
		const std::optional<long long> _limit = GetInt(_call, "limit", 100, 0, std::numeric_limits<int>::max());
		if (!_offset) return BadArg("offset", "an integer >= 0");
		if (!_limit) return BadArg("limit", "an integer >= 0");
		const long long _count = std::min(*_limit, 500ll);
		json _actors = json::array();
		long long _total = 0;
		for (const std::unique_ptr<Actor>& _actor : _level->GetActorManager().GetActors())
		{
			if (_actor->IsPendingDestroy()) continue;
			const std::string _class = ClassNameOf(*_actor);
			if (!Matches(_actor->GetName(), _filter) && !Matches(_class, _filter)) continue;
			if (_total >= *_offset && _total < *_offset + _count) _actors.push_back({ { "id", IdText(_actor->GetId()) }, { "name", _actor->GetName() }, { "class", _class } });
			++_total;
		}
		return Ok({ { "total", _total }, { "actors", std::move(_actors) } });
	}

	OpResult ActorGet(OpCall& _call)
	{
		OpResult _fail;
		Level* _level = GetLevel(_call, _fail);
		if (!_level) return _fail;
		Actor* _actor = GetActor(_call, *_level, "id", _fail);
		if (!_actor) return _fail;
		const json* _withProperties = Arg(_call, "properties");
		if (_withProperties && !_withProperties->is_boolean()) return BadArg("properties", "a boolean");
		const bool _properties = _withProperties && _withProperties->get<bool>();
		json _components = json::array();
		for (const std::unique_ptr<Component>& _component : _actor->GetComponents())
		{
			json _entry = { { "class", ClassNameOf(*_component) } };
			if (_properties) _entry["properties"] = PropertiesOf(*_component);
			_components.push_back(std::move(_entry));
		}
		json _result = { { "id", IdText(_actor->GetId()) }, { "name", _actor->GetName() }, { "class", ClassNameOf(*_actor) }, { "position", FromVector(_actor->GetPosition()) },
			{ "rotation", static_cast<float>(_actor->GetRotation().ToDegrees()) }, { "scale", FromVector(_actor->GetScale()) }, { "components", std::move(_components) } };
		if (_properties) _result["properties"] = PropertiesOf(*_actor);	// the actor's own class (property_set without "component")
		return Ok(std::move(_result));
	}

	OpResult ViewportCapture(OpCall& _call)
	{
		const std::optional<long long> _maxWidth = GetInt(_call, "maxWidth", 1024, 16, 8192);
		if (!_maxWidth) return BadArg("maxWidth", "an integer from 16 to 8192");
		const sf::Texture* _viewport = &_call.viewport;				// EditorLayer::viewportTexture and viewportFrame: live as long as the bridge
		const std::uint64_t* _viewportFrame = &_call.viewportFrame;
		const std::uint64_t _asked = Logger::currentFrame.load();
		Window* _window = &_call.context.engine->GetWindowRef();
		const unsigned _width = static_cast<unsigned>(*_maxWidth);
		OpResult _answer;
		// Two frames: the frame after the request has rendered it, the next one finds its picture in viewportTexture.
		_answer.wait = Wait{ 2, [_viewport, _viewportFrame, _asked, _window, _width]() -> std::optional<OpResult>
		{
			// Minimized, the window has no visible pixels (SFML keeps its old size, the copy is undefined or old): never given as the current picture.
			sf::RenderWindow& _renderWindow = _window->GetRenderWindow();
			const sf::Vector2u _windowSize = _renderWindow.getSize();
			if (IsIconic(_renderWindow.getNativeHandle()) || _windowSize.x == 0 || _windowSize.y == 0 || *_viewportFrame <= _asked || _viewport->getSize().x == 0 || _viewport->getSize().y == 0)
			{
				OpResult _stale;
				_stale.error = Mcp::Error("INVALID_EDITOR_STATE", "The editor window is minimized: no fresh picture. Restore the window, then capture again.", true);
				return _stale;
			}
			sf::Image _image = _viewport->copyToImage();
			if (_image.getSize().x > _width) _image = Shrink(_image, _width);
			const std::optional<std::vector<std::uint8_t>> _png = _image.saveToMemory("png");
			if (!_png) return Fail("INTERNAL_ERROR", "The picture could not be encoded as PNG.");
			std::string _text = Base64(*_png);
			if (_text.size() > MAX_CAPTURE_TEXT) return Fail("INVALID_ARGUMENT", "The picture is too big for one reply: ask for a smaller maxWidth.");
			return Ok({ { "pngBase64", std::move(_text) }, { "width", _image.getSize().x }, { "height", _image.getSize().y }, { "frame", *_viewportFrame } });
		} };
		return _answer;
	}

	OpResult LogGet(OpCall& _call)
	{
		const LogStore& _store = Console::panel.store;
		const json* _since = Arg(_call, "since");
		if (_since && !_since->is_number_unsigned() && !(_since->is_number_integer() && _since->get<long long>() >= 0)) return BadArg("since", "a position >= 0 (the \"next\" of the previous call)");
		const std::optional<long long> _limitArg = GetInt(_call, "limit", 100, 1, std::numeric_limits<int>::max());
		if (!_limitArg) return BadArg("limit", "an integer >= 1");
		const size_t _limit = static_cast<size_t>(std::min(*_limitArg, 500ll));
		int _minLevel = 0;
		if (const json* _level = Arg(_call, "minLevel"))
		{
			_minLevel = -1;
			for (int _type = 0; _type < VERBOSITY_COUNT && _level->is_string(); ++_type)
				if (_level->get<std::string>() == VerbosityName(static_cast<VerbosityType>(_type))) _minLevel = _type;
			if (_minLevel < 0) return BadArg("minLevel", "VeryVerbose, Verbose, Log, Display, Warning, Error or Fatal");
		}
		std::string _category;
		if (Arg(_call, "category") && !GetString(_call, "category", _category)) return BadArg("category", "a category name (\"Physics\")");

		auto _passes = [&](const LogEntry& _entry)
		{
			const std::string& _name = Console::CategoryName(_entry.category);
			return static_cast<int>(_entry.type) >= _minLevel && (_category.empty() || _name == _category || "Log" + _name == _category);
		};
		auto _toJson = [&](const uint64_t _position, const LogEntry& _entry)
		{
			return json{ { "pos", _position }, { "level", VerbosityName(_entry.type) }, { "category", Console::CategoryName(_entry.category) }, { "message", _entry.message },
				{ "frame", _entry.frame }, { "file", _entry.file ? _entry.file : "" }, { "line", _entry.line }, { "objectId", _entry.objectId ? json(IdText(_entry.objectId)) : json() } };
		};

		json _entries = json::array();
		uint64_t _next = _store.EndPosition();
		bool _dropped = false;
		if (_since)
		{
			const uint64_t _from = _since->get<uint64_t>();
			_dropped = _from < _store.FirstPosition();
			uint64_t _position = std::max(_from, _store.FirstPosition());
			for (; _position < _store.EndPosition() && _entries.size() < _limit; ++_position)
				if (_passes(_store.At(_position))) _entries.push_back(_toJson(_position, _store.At(_position)));
			_next = _position;
		}
		else	// no cursor: the newest entries that pass
		{
			std::vector<uint64_t> _found;
			for (uint64_t _position = _store.EndPosition(); _position > _store.FirstPosition() && _found.size() < _limit; --_position)
				if (_passes(_store.At(_position - 1))) _found.push_back(_position - 1);
			for (auto _it = _found.rbegin(); _it != _found.rend(); ++_it) _entries.push_back(_toJson(*_it, _store.At(*_it)));
		}
		return Ok({ { "entries", std::move(_entries) }, { "next", _next }, { "dropped", _dropped } });
	}
}


const std::vector<Op>& Mcp::Operations()
{
	static const std::vector<Op> OPERATIONS =
	{
		{ "editor_get_state",		Permission::Read,			&EditorGetState },
		{ "project_get_info",		Permission::Read,			&ProjectGetInfo },
		{ "class_list",				Permission::Read,			&ClassList },
		{ "class_describe",			Permission::Read,			&ClassDescribe },
		{ "actor_list",				Permission::Read,			&ActorList },
		{ "actor_get",				Permission::Read,			&ActorGet },
		{ "actor_create",			Permission::SceneWrite,		&ActorCreate },
		{ "component_add",			Permission::SceneWrite,		&ComponentAdd },
		{ "property_set",			Permission::SceneWrite,		&PropertySet },
		{ "actor_set_transform",	Permission::SceneWrite,		&ActorSetTransform },
		{ "viewport_capture",		Permission::Read,			&ViewportCapture },
		{ "play_start",				Permission::RuntimeControl,	&PlayStart },
		{ "play_stop",				Permission::RuntimeControl,	&PlayStop },
		{ "log_get",				Permission::Read,			&LogGet },
		{ "history_undo",			Permission::SceneWrite,		&HistoryUndo },
	};
	return OPERATIONS;
}

Mcp::ProjectInfo Mcp::ReadProject(const std::filesystem::path& _root)
{
	ProjectInfo _info;
	_info.name = Utf8(_root.filename());
	std::error_code _error;
	for (std::filesystem::directory_iterator _it(_root, _error), _end; !_error && _it != _end; _it.increment(_error))
	{
		if (_it->path().extension() != ProjectFile::EXTENSION) continue;
		_info.name = Utf8(_it->path().stem());
		std::ifstream _file(_it->path());
		for (std::string _line; std::getline(_file, _line);)
		{
			const size_t _equal = _line.find('=');
			if (_line.starts_with('#') || _equal == std::string::npos) continue;
			const std::string _key = Trim(_line.substr(0, _equal)), _value = Trim(_line.substr(_equal + 1));
			if (_key == "name" && !_value.empty()) _info.name = _value;
			else if (_key == "enabledPlugins")
				for (size_t _start = 0; _start <= _value.size();)
				{
					const size_t _stop = std::min(_value.find(';', _start), _value.size());
					if (const std::string _plugin = Trim(_value.substr(_start, _stop - _start)); !_plugin.empty()) _info.enabledPlugins.push_back(_plugin);
					_start = _stop + 1;
				}
		}
		break;
	}
	return _info;
}
