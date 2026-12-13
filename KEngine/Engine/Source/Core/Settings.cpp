#include "Settings.h"
#include "Managers/InputManager.h"
#include "Core/AssetPack.h"
#include "Core/Engine.h"
#include "Network/NetworkManager.h"
#include "Reflection/Reflection.h"
#include "Utilities/System/AtomicFile.h"
#include <sstream>
#include "Managers/LevelManager.h"
#include "Managers/WorldPhysics.h"
#include "Managers/TimerManager.h"
#include "Components/PhysicsComponent.h"

using namespace Krampus;

namespace
{
	Level* CurrentLevel(Engine* _engine)
	{
		return _engine ? _engine->GetLevelManager()->Peek() : nullptr;
	}

	std::string Trim(const std::string& _text)
	{
		const size_t _begin = _text.find_first_not_of(" \t\r\n");
		if (_begin == std::string::npos) return "";
		const size_t _end = _text.find_last_not_of(" \t\r\n");
		return _text.substr(_begin, _end - _begin + 1);
	}

	std::string FloatText(const float& _value)
	{
		char _buffer[48];
		std::snprintf(_buffer, sizeof(_buffer), "%.6g", _value);
		return _buffer;
	}

	std::string ValueToText(const PropertyValue& _value)
	{
		return std::visit([](const auto& _v) -> std::string
		{
			using V = std::decay_t<decltype(_v)>;
			if constexpr (std::is_same_v<V, bool>)				return _v ? "true" : "false";
			else if constexpr (std::is_same_v<V, int>)			return std::to_string(_v);
			else if constexpr (std::is_same_v<V, float>)		return FloatText(_v);
			else if constexpr (std::is_same_v<V, std::string>)	return _v;
			else if constexpr (std::is_same_v<V, FVector2>)		return FloatText(_v.x) + ", " + FloatText(_v.y);
			else												return std::to_string(_v.r) + ", " + std::to_string(_v.g) + ", " + std::to_string(_v.b) + ", " + std::to_string(_v.a);
		}, _value);
	}

	std::vector<float> Numbers(const std::string& _text)
	{
		std::vector<float> _result;
		std::stringstream _stream(_text);
		std::string _part;
		while (std::getline(_stream, _part, ','))
			_result.push_back(static_cast<float>(std::atof(_part.c_str())));
		return _result;
	}

	std::optional<PropertyValue> TextToValue(const PropertyType& _type, const std::string& _text)
	{
		switch (_type)
		{
		case PropertyType::Bool:	return PropertyValue(_text == "true" || _text == "1");
		case PropertyType::Int:
		case PropertyType::Flags:
		case PropertyType::Enum:	return PropertyValue(std::atoi(_text.c_str()));
		case PropertyType::Float:	return PropertyValue(static_cast<float>(std::atof(_text.c_str())));
		case PropertyType::String:
		case PropertyType::Texture:
		case PropertyType::Font:
		case PropertyType::Scene:
		case PropertyType::Events:
		case PropertyType::InputBindings:
		case PropertyType::MessageBindings:
		case PropertyType::GameplayTag:
		case PropertyType::GameplayTagContainer:
		case PropertyType::GameplayTagQuery:
		case PropertyType::Shape:
		case PropertyType::Curve:
		case PropertyType::CurveVector:
		case PropertyType::CurveColor:
		case PropertyType::InputContexts:
		case PropertyType::ActorRef:
		case PropertyType::ComponentRef:
		case PropertyType::Array:
		case PropertyType::Asset:
		case PropertyType::Sound:	return PropertyValue(_text);
		case PropertyType::Vector2:
		{
			const std::vector<float> _n = Numbers(_text);
			if (_n.size() == 2) return PropertyValue(FVector2(_n[0], _n[1]));
			break;
		}
		case PropertyType::Color:
		{
			const std::vector<float> _n = Numbers(_text);
			if (_n.size() == 4) return PropertyValue(Color(static_cast<std::uint8_t>(_n[0]), static_cast<std::uint8_t>(_n[1]), static_cast<std::uint8_t>(_n[2]), static_cast<std::uint8_t>(_n[3])));
			break;
		}
		}
		return std::nullopt;
	}
}

// ---- Defaults of every section

void SettingsSection::CaptureDefaults()
{
	defaults.clear();
	const ClassInfo* _class = ClassRegistry::Find(ClassNameOf(*this));
	if (!_class) return;
	for (const PropertyInfo* _property : _class->GetProperties())
		if (_property->get && _property->set && !_property->readOnly)
			defaults.emplace_back(_property->name, ValueToText(_property->get(this)));
}

const std::string* SettingsSection::GetDefault(const std::string& _property) const
{
	for (const std::pair<std::string, std::string>& _default : defaults)
		if (_default.first == _property) return &_default.second;
	return nullptr;
}

bool SettingsSection::IsDefault(const std::string& _property)
{
	const std::string* _default = GetDefault(_property);
	const ClassInfo* _class = ClassRegistry::Find(ClassNameOf(*this));
	if (!_default || !_class) return true;
	for (const PropertyInfo* _info : _class->GetProperties())
		if (_info->name == _property) return ValueToText(_info->get(this)) == *_default;
	return true;
}

bool SettingsSection::ResetProperty(const std::string& _property)
{
	const std::string* _default = GetDefault(_property);
	const ClassInfo* _class = ClassRegistry::Find(ClassNameOf(*this));
	if (!_default || !_class) return false;
	for (const PropertyInfo* _info : _class->GetProperties())
	{
		if (_info->name != _property) continue;
		const std::optional<PropertyValue> _value = TextToValue(_info->type, *_default);
		if (!_value) return false;
		_info->set(this, *_value);
		return true;
	}
	return false;
}

const PropertyInfo* SettingsSection::FindProperty(const std::string& _property) const
{
	const ClassInfo* _class = ClassRegistry::Find(ClassNameOf(*this));
	if (!_class) return nullptr;
	for (const PropertyInfo* _info : _class->GetProperties())
		if (_info->name == _property) return _info;
	return nullptr;
}

std::optional<std::string> SettingsSection::GetText(const std::string& _property) const
{
	const PropertyInfo* _info = FindProperty(_property);
	if (!_info || !_info->get) return std::nullopt;
	return ValueToText(_info->get(const_cast<SettingsSection*>(this)));
}

bool SettingsSection::SetSessionText(const std::string& _property, const std::string& _text)
{
	const PropertyInfo* _info = FindProperty(_property);
	if (!_info || !_info->get || !_info->set || _info->readOnly) return false;
	const std::optional<PropertyValue> _value = TextToValue(_info->type, _text);
	if (!_value) return false;

	const std::string _before = ValueToText(_info->get(this));
	auto _found = sessionValues.find(_property);
	// Changed in the Settings window since the last session value: that one is the value to keep now.
	if (_found != sessionValues.end() && _found->second.session != _before) { sessionValues.erase(_found); _found = sessionValues.end(); }
	const std::string _saved = _found != sessionValues.end() ? _found->second.saved : _before;

	_info->set(this, *_value);	// a live setting applies itself (AddLive)
	const std::string _after = ValueToText(_info->get(this));
	if (_after == _saved) sessionValues.erase(_property);
	else sessionValues[_property] = { _saved, _after };
	return true;
}

bool SettingsSection::ClearSessionText(const std::string& _property)
{
	const auto _found = sessionValues.find(_property);
	if (_found == sessionValues.end()) return false;
	const SessionValue _value = _found->second;
	sessionValues.erase(_found);
	const PropertyInfo* _info = FindProperty(_property);
	if (!_info || !_info->set || ValueToText(_info->get(this)) != _value.session) return true;	// changed since: that change stays
	if (const std::optional<PropertyValue> _saved = TextToValue(_info->type, _value.saved)) _info->set(this, *_saved);
	return true;
}

bool SettingsSection::HasSessionText(const std::string& _property) const
{
	const auto _found = sessionValues.find(_property);
	return _found != sessionValues.end() && GetText(_property) == _found->second.session;
}

std::string SettingsSection::TextToSave(const std::string& _property, const std::string& _current) const
{
	const auto _found = sessionValues.find(_property);
	if (_found == sessionValues.end()) return _current;
	if (_found->second.session == _current) return _found->second.saved;
	sessionValues.erase(_found);	// edited since in the Settings window: that value is meant to be kept
	return _current;
}

void SettingsSection::ResetToDefaults()
{
	if (!HasDefaults())
	{
		LOG_WARNING(std::string("Settings: ") + Title() + " has no defaults yet (read before any settings file is loaded)");
		return;
	}
	for (const std::pair<std::string, std::string>& _default : defaults)
		ResetProperty(_default.first);
}

// ---- Logger

// ---- Physics

PhysicsSettings::PhysicsSettings()
{
	// The defaults are the ones of box2d (and of WorldPhysics: y goes down).
	const b2WorldDef _default = b2DefaultWorldDef();
	gravity = FVector2(-_default.gravity.x, -_default.gravity.y) * PX_TO_M;
	sleeping = _default.enableSleep;
	continuous = _default.enableContinuous;
	maxLinearSpeed = _default.maximumLinearSpeed;
	restitutionThreshold = _default.restitutionThreshold;
	hitEventThreshold = _default.hitEventThreshold;
	contactHertz = _default.contactHertz;
	contactDampingRatio = _default.contactDampingRatio;
	maxContactPushSpeed = _default.maxContactPushSpeed;
}

void PhysicsSettings::ApplyTo(WorldPhysics& _physics) const
{
	_physics.SetGravity(gravity);
	_physics.SetSubStepsCount(std::max(1, subSteps));
	_physics.EnableSleeping(sleeping);
	_physics.EnableContinuousPhysics(continuous);
	_physics.EnableWarmStarting(warmStarting);
	_physics.SetMaximumLinearSpeed(maxLinearSpeed);
	_physics.SetRestitutionThreshold(restitutionThreshold);
	_physics.SetHitEventThreshold(hitEventThreshold);
	_physics.SetContactTuning(contactHertz, contactDampingRatio, maxContactPushSpeed);
}

void PhysicsSettings::Apply()
{
	Level* _level = CurrentLevel(engine);
	if (!_level) return;

	ApplyTo(_level->GetWorldPhysics());

	// A body at rest is asleep and ignores a new gravity or a new threshold until something touches it: wake them all, so that the
	// change shows in the level at once.
	for (const std::unique_ptr<Actor>& _actor : _level->GetActorManager().GetActors())
		if (PhysicsComponent* _body = _actor->GetComponent<PhysicsComponent>())
			_body->SetAwake(true);
}

void PhysicsSettings::ApplyToLevel(Level& _level)
{
	ApplyTo(_level.GetWorldPhysics());
}

// ---- Time

void TimeSettings::Apply()
{
	if (Level* _level = CurrentLevel(engine))
		ApplyToLevel(*_level);
}

void TimeSettings::ApplyToLevel(Level& _level)
{
	_level.GetTimerManager().SetTimerScale(timeScale);
	// The window limit is only touched when the cap really changes (the editor window keeps its vertical sync otherwise).
	if (_level.GetTimerManager().GetMaxFrameRate() != static_cast<unsigned int>(std::max(0, maxFrameRate)))
		_level.GetTimerManager().SetMaxFrameRate(static_cast<unsigned int>(std::max(0, maxFrameRate)));
}

// ---- Window

void WindowSettings::Apply()
{
	if (engine) engine->GetWindowRef().SetVerticalSyncEnabled(verticalSync);
}

// ---- Audio

void AudioSettings::Apply()
{
	sf::Listener::setGlobalVolume(globalVolume);
}

// ---- All of them

EngineSettings::EngineSettings()
	: sections { &logger, &physics, &time, &window, &audio, &input, &network, &ship }
{
}

std::filesystem::path EngineSettings::GetPath()
{
	return std::filesystem::path(std::string(SETTINGS_PATH)) / "EngineSettings.cfg";
}

void EngineSettings::Attach(Engine* _engine)
{
	for (SettingsSection* _section : sections)
		_section->Attach(_engine);
}

void EngineSettings::LoadFile()
{
#ifndef SHIP
	// Older projects kept their settings in Content/Settings: move them to Settings/ once (unless a file is already there).
	{
		std::error_code _error;
		const std::filesystem::path _old = std::filesystem::path(std::string(CONTENT_PATH)) / "Settings";
		if (std::filesystem::is_directory(_old, _error))
		{
			const std::filesystem::path _new = std::string(SETTINGS_PATH);
			std::filesystem::create_directories(_new, _error);
			std::vector<std::filesystem::path> _files;
			for (const std::filesystem::directory_entry& _entry : std::filesystem::directory_iterator(_old, _error))
				_files.push_back(_entry.path());
			for (const std::filesystem::path& _file : _files)
				if (!std::filesystem::exists(_new / _file.filename(), _error))
					std::filesystem::rename(_file, _new / _file.filename(), _error);
			if (std::filesystem::is_empty(_old, _error))
				std::filesystem::remove(_old, _error);
			LOG_MSG("Settings: moved from Content/Settings to Settings/");
		}
	}
#endif
	if (LoadSections(GetPath(), sections))
		LOG(VerbosityType::Log, "Settings: loaded " + GetPath().generic_string());
	else
		LOG(VerbosityType::Log, "Settings: no file yet (" + GetPath().generic_string() + "), defaults used");
}

void EngineSettings::Load()
{
	LoadFile();
	Apply();
}

bool EngineSettings::Save() const
{
	return SaveSections(GetPath(), sections);
}

void EngineSettings::ResetAllToDefaults()
{
	for (SettingsSection* _section : sections)
		_section->ResetToDefaults();
	Apply();
	LOG_MSG("Settings: every section back to its defaults");
}

void EngineSettings::Apply()
{
	for (SettingsSection* _section : sections)
		_section->Apply();
}

void EngineSettings::ApplyToLevel(Level& _level)
{
	for (SettingsSection* _section : sections)
		_section->ApplyToLevel(_level);
}

bool EngineSettings::SaveSections(const std::filesystem::path& _path, const std::vector<SettingsSection*>& _sections)
{
	std::ostringstream _file;
	_file << "# Settings of KrampusEngine. Edited in the editor (Settings menu); safe to edit by hand.\n";
	for (SettingsSection* _section : _sections)
	{
		const ClassInfo* _class = ClassRegistry::Find(ClassNameOf(*_section));
		if (!_class) continue;

		_file << "\n[" << _class->name << "]\n";
		for (const PropertyInfo* _property : _class->GetProperties())
			_file << _property->name << " = " << _section->TextToSave(_property->name, ValueToText(_property->get(_section))) << "\n";
	}

	// Written beside, then renamed over the old file: a crash while saving never leaves a half file.
	if (!WriteFileAtomic(_path, _file.str()))
	{
		LOG_ERROR("Settings: cannot write " + _path.generic_string() + " (the previous file is kept)");
		return false;
	}
	LOG(VerbosityType::Verbose, "Settings: saved " + _path.generic_string());
	return true;
}

bool EngineSettings::LoadSections(const std::filesystem::path& _path, const std::vector<SettingsSection*>& _sections)
{
	// The values before the first file read are the defaults (Reset buttons of the Settings window).
	for (SettingsSection* _section : _sections)
		if (!_section->HasDefaults()) _section->CaptureDefaults();

	std::unique_ptr<std::istream> _stream = AssetPack::OpenStream(_path);	// in the exe of a packed game, else on the disk
	if (!_stream) return false;
	std::istream& _file = *_stream;

	SettingsSection* _current = nullptr;
	const ClassInfo* _class = nullptr;

	std::string _line;
	while (std::getline(_file, _line))
	{
		_line = Trim(_line);
		if (_line.empty() || _line[0] == '#') continue;

		if (_line.front() == '[' && _line.back() == ']')
		{
			const std::string _name = _line.substr(1, _line.size() - 2);
			_current = nullptr;
			_class = ClassRegistry::Find(_name);
			for (SettingsSection* _section : _sections)
				if (ClassNameOf(*_section) == _name) _current = _section;
			continue;
		}

		const size_t _equal = _line.find('=');
		if (!_current || !_class || _equal == std::string::npos) continue;

		const std::string _key = Trim(_line.substr(0, _equal));
		const std::string _text = Trim(_line.substr(_equal + 1));
		for (const PropertyInfo* _property : _class->GetProperties())
		{
			if (_property->name != _key) continue;
			if (std::optional<PropertyValue> _value = TextToValue(_property->type, _text))
				_property->set(_current, *_value);
		}
	}
	return true;
}

// ---- Input

void InputSettings::Apply()
{
	if (!engine) return;
	InputManager* _input = engine->GetInputManager();
	_input->SetDefaultContexts(defaultContexts);
	_input->SetPlayerCount(localPlayers);
	_input->SetUseXInput(useXInput);
	_input->SetVibrationSettings(vibration, vibrationStrength);
}

// ---- Network

void NetworkSettings::Apply()
{
	if (!engine) return;
	NetworkManager* _net = engine->GetNetwork();
	if (_net->playerName != playerName) _net->SetPlayerName(playerName);	// during a game, the others see the new name
	_net->maxClients = maxClients;
	_net->timeout = timeout;
	_net->discoveryPort = static_cast<unsigned short>(std::clamp(discoveryPort, 1, 65535));
	_net->lanVisible = lanVisible;
	_net->gameName = engine->GetSettings().ship.gameName;	// what the LAN search shows
	_net->steamAppId = steamAppId;
	_net->steamFriendsOnly = steamFriendsOnly;
	if (steamEnabled && !_net->IsSteamReady()) _net->InitSteam();
}

