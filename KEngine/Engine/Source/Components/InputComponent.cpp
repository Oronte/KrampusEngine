#include "InputComponent.h"
#include "Managers/InputManager.h"

Krampus::InputComponent::InputComponent(Actor* _owner)
	: Component(_owner) { }

Krampus::InputComponent::~InputComponent()
{
	ReleaseContexts();	// BeginDestroy did it, unless the component was destroyed without it
}

Krampus::InputPlayer& Krampus::InputComponent::GetPlayer() const
{
	InputManager* _input = GetWorld()->GetInputManager();
	return _input->GetPlayer(std::clamp(playerIndex, 0, InputManager::MaxPlayers - 1));	// an inactive player exists, it reads nothing
}

void Krampus::InputComponent::BeginPlay()
{
	Component::BeginPlay();
	ReleaseContexts();
	contextPlayer = &GetPlayer();
	std::stringstream _stream(contexts);
	std::string _name;
	while (std::getline(_stream, _name, ','))
	{
		const size_t _first = _name.find_first_not_of(' '), _last = _name.find_last_not_of(' ');
		if (_first == std::string::npos) continue;
		_name = _name.substr(_first, _last - _first + 1);
		if (contextPlayer->AcquireContext(_name)) acquiredContexts.push_back(_name);
	}
}

void Krampus::InputComponent::BeginDestroy()
{
	ReleaseContexts();
	Component::BeginDestroy();
}

void Krampus::InputComponent::ReleaseContexts()
{
	if (contextPlayer)
		for (const std::string& _name : acquiredContexts) contextPlayer->ReleaseContext(_name);
	acquiredContexts.clear();
	contextPlayer = nullptr;
}

void Krampus::InputComponent::BindActionData(const std::string& _action, const InputTriggerEvent _event, std::function<void(const InputActionEventData&)> _callback)
{
	InputActionInstance* _instance = GetPlayer().FindAction(_action);
	actionHandles.push_back(_instance->onEvent.AddListener([this, _event, _callback = std::move(_callback)](const InputActionEventData& _data)
		{
			if (_data.event == _event && IsActive()) _callback(_data);
		}));
}

std::string Krampus::InputComponent::ActionSource(const std::string& _action, const InputTriggerEvent _event)
{
	return "Action:" + _action + ":" + Krampus::ToString(_event);
}

bool Krampus::InputComponent::ParseActionSource(const std::string& _source, std::string& _action, InputTriggerEvent& _event)
{
	if (!_source.starts_with("Action:")) return false;
	const size_t _colon = _source.rfind(':');
	if (_colon <= 7) return false;
	_action = _source.substr(7, _colon - 7);
	return Krampus::Parse(_source.substr(_colon + 1), _event);
}

std::string Krampus::InputComponent::ToString() const
{
	const Int& _totalCount = handlesVoid.size() + handlesFloat.size() + handlesFVector2.size() + handlesIVector2.size();
	return name + std::format(" -> Bound callback count = {}", _totalCount);
}

void Krampus::InputComponent::Bind(Event<>* _event, std::function<void()> _callback, const Bool& _once)
{
	if (!_event)
	{
		LOG_ERROR("The event that you trying to bind is null");
		return;
	}

	handlesVoid.push_back(_event->AddListener([this, _callback]() { if (IsActive()) _callback(); }, ListenerOptions{.once = _once}));
}

void Krampus::InputComponent::Bind(Event<Float>* _event, std::function<void(Float)> _callback, const Bool& _once)
{
	if (!_event)
	{
		LOG_ERROR("The event that you trying to bind is null");
		return;
	}

	handlesFloat.push_back(_event->AddListener([this, _callback](Float _value) { if (IsActive()) _callback(_value); }, ListenerOptions{.once = _once}));
}

void Krampus::InputComponent::Bind(Event<FVector2>* _event, std::function<void(FVector2)> _callback, const Bool& _once)
{
	if (!_event)
	{
		LOG_ERROR("The event that you trying to bind is null");
		return;
	}

	handlesFVector2.push_back(_event->AddListener([this, _callback](FVector2 _value) { if (IsActive()) _callback(_value); }, ListenerOptions{.once = _once}));
}

void Krampus::InputComponent::Bind(Event<IVector2>* _event, std::function<void(IVector2)> _callback, const Bool& _once)
{
	if (!_event)
	{
		LOG_ERROR("The event that you trying to bind is null");
		return;
	}

	handlesIVector2.push_back(_event->AddListener([this, _callback](IVector2 _value) { if (IsActive()) _callback(_value); }, ListenerOptions{.once = _once}));
}

void Krampus::InputComponent::ApplyBindings()
{
	bindingHandles.clear();
	actionBindingHandles.clear();

	InputManager* _input = GetWorld()->GetInputManager();
	for (const Binding& _binding : bindings)
	{
		std::string _actionName;
		InputTriggerEvent _actionEvent;
		if (ParseActionSource(_binding.source, _actionName, _actionEvent))
		{
			InputActionInstance* _instance = GetPlayer().FindAction(_actionName);
			actionBindingHandles.push_back(_instance->onEvent.AddListener([this, _actionEvent, _calls = _binding.calls](const InputActionEventData& _data)
				{
					if (_data.event != _actionEvent || !IsActive()) return;
					PropertyValue _value;
					switch (_data.value.type)
					{
					case InputValueType::Bool:		_value = static_cast<bool>(_data.value.Get<Bool>()); break;
					case InputValueType::Axis1D:	_value = _data.value.Get<Float>(); break;
					default:						_value = _data.value.Get<FVector2>(); break;
					}
					_calls.Invoke(this, &_value);
				}));
			continue;
		}
		if (_binding.source.starts_with("Action:"))
		{
			LOG_WARNING("InputComponent: unreadable action binding \"" + _binding.source + "\"");
			continue;
		}

		// Copy of the list: the lambda must not depend on the vector, which can change.
		const auto _call = [this, _calls = _binding.calls]() { if (IsActive()) _calls.Invoke(this); };

		if (Event<>* _event = _input->FindEvent(_binding.source))
			bindingHandles.push_back(_event->AddListener(_call));
		else if (Event<Float>* _floatEvent = _input->FindFloatEvent(_binding.source))
			bindingHandles.push_back(_floatEvent->AddListener([_call](Float) { _call(); }));
		else if (Event<FVector2>* _vectorEvent = _input->FindVectorEvent(_binding.source))
			bindingHandles.push_back(_vectorEvent->AddListener([_call](FVector2) { _call(); }));
		else if (Event<IVector2>* _pointEvent = _input->FindPointEvent(_binding.source))
			bindingHandles.push_back(_pointEvent->AddListener([_call](IVector2) { _call(); }));
		else
			LOG_WARNING("InputComponent: there is no input event named \"" + _binding.source + "\"");
	}
}

// One binding per line: source '=' EventList (the list never contains a line break).
std::string Krampus::InputComponent::EncodeBindings(const std::vector<Binding>& _bindings)
{
	std::string _text;
	for (const Binding& _binding : _bindings)
	{
		if (!_text.empty()) _text += '\n';
		_text += _binding.source + "=" + _binding.calls.Encode();
	}
	return _text;
}

std::vector<Krampus::InputComponent::Binding> Krampus::InputComponent::DecodeBindings(const std::string& _text)
{
	std::vector<Binding> _bindings;
	size_t _start = 0;
	while (_start < _text.size())
	{
		size_t _end = _text.find('\n', _start);
		if (_end == std::string::npos) _end = _text.size();

		const std::string _line = _text.substr(_start, _end - _start);
		if (const size_t _equal = _line.find('='); _equal != std::string::npos)
			_bindings.push_back(Binding{ _line.substr(0, _equal), EventList::Decode(_line.substr(_equal + 1)) });
		_start = _end + 1;
	}
	return _bindings;
}
