#include "McpInternal.h"
#include "EditorContext.h"
#include "EditorScene.h"
#include "GameFramework/Level.h"
#include "Actors/Actor.h"
#include "Managers/LevelManager.h"

using namespace Krampus;
using namespace Krampus::Mcp;
using nlohmann::json;

// The scene writes (an Undo step first, refused during Play) and Play/Stop of the MCP bridge (listed by Mcp::Operations, McpOps.cpp).
namespace
{
	/// <summary>Answers once the level was swapped (its serial went past _serial): Undo and Stop swap it at the start of the next frame.</summary>
	OpResult WaitForSwap(EditorContext& _context, const int _serial, json _result)
	{
		OpResult _answer;
		_answer.wait = Wait{ 1, [_engine = _context.engine, _serial, _result = std::move(_result)]() -> std::optional<OpResult>
		{
			if (_engine->GetLevelManager()->GetLevelSerial() <= _serial) return std::nullopt;
			return Ok(_result);
		} };
		return _answer;
	}
}

// ---- Scene writes

OpResult Mcp::ActorCreate(OpCall& _call)
{
	OpResult _fail;
	Level* _level = GetWritableLevel(_call, _fail);
	if (!_level) return _fail;
	std::string _className, _name;
	if (!GetString(_call, "class", _className)) return BadArg("class", "an actor class name (string)");
	const ClassInfo* _class = ClassRegistry::Find(_className);
	if (!_class || !_class->factory) return Fail("CLASS_NOT_FOUND", "No actor class named '" + _className + "' (class_list kind=actor gives the names).");
	if (Arg(_call, "name") && (!GetString(_call, "name", _name) || _name.empty())) return BadArg("name", "a non-empty string");
	std::optional<FVector2> _position = _call.context.cameraCenter;	// where the Viewport looks, like the Outliner
	if (const json* _value = Arg(_call, "position"); _value && !(_position = ToVector(*_value))) return BadArg("position", "[x, y] numbers");

	EditorContext& _context = _call.context;
	_context.history.Record(_context, std::string(UNDO_LABEL) + "Add " + _class->name);
	Actor* _actor = _class->factory(_level);
	if (!_actor) return Fail("INTERNAL_ERROR", "The class '" + _class->name + "' made no actor.");
	_actor->SetPosition(*_position);
	if (!_name.empty()) _actor->SetName(_name);
	_context.Select(_actor);
	KLOG(LogMcp, Log, "added actor " + _class->name + " '" + _actor->GetName() + "'");
	return Ok({ { "id", IdText(_actor->GetId()) }, { "name", _actor->GetName() } });
}

OpResult Mcp::ComponentAdd(OpCall& _call)
{
	OpResult _fail;
	Level* _level = GetWritableLevel(_call, _fail);
	if (!_level) return _fail;
	Actor* _actor = GetActor(_call, *_level, "actorId", _fail);
	if (!_actor) return _fail;
	std::string _className;
	if (!GetString(_call, "class", _className)) return BadArg("class", "a component class name (string)");
	const ClassInfo* _class = ClassRegistry::Find(_className);
	if (!_class || !_class->componentFactory) return Fail("CLASS_NOT_FOUND", "No component class named '" + _className + "' (class_list kind=component gives the names).");
	if (FindComponent(*_actor, _class->name)) return Fail("INVALID_EDITOR_STATE", "The actor already has a " + _class->name + " (one component per class).");

	_call.context.history.Record(_call.context, std::string(UNDO_LABEL) + "Add " + _class->name);
	if (!_class->componentFactory(_actor)) return Fail("INTERNAL_ERROR", "The component " + _class->name + " could not be added.");
	KLOG(LogMcp, Log, "added " + _class->name + " to '" + _actor->GetName() + "'");
	return Ok({ { "class", _class->name } });
}

OpResult Mcp::PropertySet(OpCall& _call)
{
	OpResult _fail;
	Level* _level = GetWritableLevel(_call, _fail);
	if (!_level) return _fail;
	Actor* _actor = GetActor(_call, *_level, "actorId", _fail);
	if (!_actor) return _fail;
	IGameObject* _target = _actor;
	std::string _componentName, _propertyName;
	if (Arg(_call, "component"))
	{
		if (!GetString(_call, "component", _componentName)) return BadArg("component", "a component class name (string)");
		_target = FindComponent(*_actor, _componentName);
		if (!_target) return Fail("COMPONENT_NOT_FOUND", "The actor has no " + _componentName + " (actor_get lists its components).");
	}
	if (!GetString(_call, "property", _propertyName)) return BadArg("property", "a property name (string)");
	const ClassInfo* _class = ClassRegistry::Find(ClassNameOf(*_target));
	const PropertyInfo* _property = nullptr;
	if (_class)
		for (const PropertyInfo* _candidate : _class->GetProperties())
			if (_candidate->name == _propertyName) _property = _candidate;
	if (!_property) return Fail("PROPERTY_NOT_FOUND", "No property '" + _propertyName + "' on " + ClassNameOf(*_target) + " (class_describe lists them).");
	if (_property->readOnly || !_property->set || !_property->get) return Fail("READ_ONLY_PROPERTY", "'" + _propertyName + "' is read-only.");
	if (_property->editable && !_property->editable(_target)) return Fail("READ_ONLY_PROPERTY", "'" + _propertyName + "' is not editable now (it depends on another value).");
	const auto _valueField = _call.args.find("value");
	if (_valueField == _call.args.end()) return BadArg("value", "given");
	std::string _error;
	const std::optional<PropertyValue> _value = ValueFromJson(*_property, *_valueField, _error);
	if (!_value) return Fail("TYPE_MISMATCH", _error);

	// The limits the Inspector keeps to (min == max: none), and the names of an Enum.
	const float _min = _property->min, _max = _property->max;
	auto _outside = [&](const float _number) { return _min < _max && (_number < _min || _number > _max); };
	bool _bad = false;
	if (const int* _int = std::get_if<int>(&_value.value()))
		_bad = (_property->type != PropertyType::Flags && _outside(static_cast<float>(*_int)))
			|| (_property->type == PropertyType::Enum && !_property->flagNames.empty() && (*_int < 0 || *_int >= static_cast<int>(_property->flagNames.size())));
	else if (const float* _float = std::get_if<float>(&_value.value())) _bad = _outside(*_float);
	else if (const FVector2* _vector = std::get_if<FVector2>(&_value.value())) _bad = _outside(_vector->x) || _outside(_vector->y);
	if (_bad) return Fail("INVALID_ARGUMENT", "'" + _propertyName + "' is out of its limits.", { { "min", _min }, { "max", _max }, { "enumNames", _property->flagNames } });

	_call.context.history.Record(_call.context, std::string(UNDO_LABEL) + "Set " + _propertyName);
	_property->set(_target, *_value);
	KLOG(LogMcp, Log, "set " + _actor->GetName() + (_componentName.empty() ? "" : "." + _componentName) + "." + _propertyName);
	OpResult _answer = Ok({ { "value", ValueToJson(*_property, _property->get(_target)) } });
	if (_property->validate)	// the response's own "warnings" (not repeated in the result)
		if (const PropertyCheck _check = _property->validate(_target); !_check.text.empty())
			_answer.warnings.push_back(std::string(_check.warning ? "Warning: " : "Error: ") + _check.text);
	return _answer;
}

OpResult Mcp::ActorSetTransform(OpCall& _call)
{
	OpResult _fail;
	Level* _level = GetWritableLevel(_call, _fail);
	if (!_level) return _fail;
	Actor* _actor = GetActor(_call, *_level, "id", _fail);
	if (!_actor) return _fail;
	std::optional<FVector2> _position, _scale;
	const json* _rotation = Arg(_call, "rotation");
	if (const json* _value = Arg(_call, "position"); _value && !(_position = ToVector(*_value))) return BadArg("position", "[x, y] numbers");
	if (const json* _value = Arg(_call, "scale"); _value && !(_scale = ToVector(*_value))) return BadArg("scale", "[x, y] numbers");
	if (_rotation && !_rotation->is_number()) return BadArg("rotation", "a number of degrees");
	if (!_position && !_scale && !_rotation) return Fail("INVALID_ARGUMENT", "Give at least one of \"position\", \"rotation\", \"scale\".");

	_call.context.history.Record(_call.context, std::string(UNDO_LABEL) + "Set Transform");
	if (_position) _actor->SetPosition(*_position);
	if (_rotation) _actor->SetRotation(Angle::FromDegrees(_rotation->get<float>()));
	if (_scale) _actor->SetScale(*_scale);
	KLOG(LogMcp, Log, "set the transform of '" + _actor->GetName() + "'");
	return Ok({ { "position", FromVector(_actor->GetPosition()) }, { "rotation", static_cast<float>(_actor->GetRotation().ToDegrees()) }, { "scale", FromVector(_actor->GetScale()) } });
}

OpResult Mcp::HistoryUndo(OpCall& _call)
{
	EditorContext& _context = _call.context;
	if (_context.playing) return Fail("INVALID_EDITOR_STATE", "The game is playing: stop it (play_stop) before undoing.");
	if (!_context.history.CanUndo()) return Fail("INVALID_EDITOR_STATE", "Nothing to undo.");
	const std::string _label = _context.history.UndoLabel();
	const int _serial = _context.engine->GetLevelManager()->GetLevelSerial();
	if (!_context.history.Undo(_context)) return Fail("INTERNAL_ERROR", "The Undo could not be made.");
	KLOG(LogMcp, Log, "undid '" + _label + "'");
	_call.endFrame = true;
	return WaitForSwap(_context, _serial, { { "undone", _label } });
}

// ---- Runtime

OpResult Mcp::PlayStart(OpCall& _call)
{
	EditorContext& _context = _call.context;
	if (_context.playing) return Fail("INVALID_EDITOR_STATE", "The game is already playing.");
	if (!_context.GetLevel()) return Fail("INVALID_EDITOR_STATE", "No level is open.");
	Play(_context);
	OpResult _answer;
	_answer.wait = Wait{ 1, [_context = &_context]() -> std::optional<OpResult>	// BeginPlay ran at the start of that frame
	{
		if (!_context->playing) return Fail("INVALID_EDITOR_STATE", "Play did not start, or stopped at once (log_get tells why).");
		return Ok({ { "playing", true } });
	} };
	return _answer;
}

OpResult Mcp::PlayStop(OpCall& _call)
{
	EditorContext& _context = _call.context;
	if (!_context.playing) return Fail("INVALID_EDITOR_STATE", "The game is not playing.");
	const int _serial = _context.engine->GetLevelManager()->GetLevelSerial();
	Stop(_context);
	_call.endFrame = true;
	return WaitForSwap(_context, _serial, { { "playing", false } });
}
