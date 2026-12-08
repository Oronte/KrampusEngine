#pragma once
#include "Input/InputAssets.h"
#include "Input/InputPlayer.h"
#include "Managers/InputState.h"

// Shared by the input tests. Actions and contexts are put in memory only (InputAssets::Set...): the tests never write in
// the project's Content.
namespace InputTestHelpers
{
	using namespace Krampus;

	inline void SetAction(const std::string& _name, const InputValueType _type, const InputAggregation _aggregation = InputAggregation::SumClamped, const Bool _consume = true)
	{
		InputAction _action;
		_action.name = _name;
		_action.valueType = _type;
		_action.aggregation = _aggregation;
		_action.consumeInput = _consume;
		InputAssets::SetAction(_action);
	}

	inline InputBinding Bind(const std::string& _action, const std::string& _source, const FVector2 _scale = FVector2(1.f, 1.f))
	{
		InputBinding _binding;
		_binding.action = _action;
		_binding.source = InputSource::Parse(_source);
		_binding.scale = _scale;
		return _binding;
	}

	inline void SetContext(const std::string& _name, std::vector<InputBinding> _bindings, const int _priority = 0, const Bool _exclusive = false)
	{
		InputContext _context;
		_context.name = _name;
		_context.priority = _priority;
		_context.exclusive = _exclusive;
		_context.bindings = std::move(_bindings);
		InputAssets::SetContext(_context);
	}

	/// <summary>An action with triggers and modifiers written as in a file: { "Hold | holdTime=0.25" }.</summary>
	inline void SetActionWith(const std::string& _name, const InputValueType _type, const std::vector<std::string>& _triggers,
		const std::vector<std::string>& _modifiers = {}, const Float _bufferTime = 0.f)
	{
		InputAction _action;
		_action.name = _name;
		_action.valueType = _type;
		_action.bufferTime = _bufferTime;
		for (const std::string& _text : _triggers) _action.triggers.push_back(ParseTrigger(_text));
		for (const std::string& _text : _modifiers) _action.modifiers.push_back(ParseModifier(_text));
		InputAssets::SetAction(_action);
	}

	struct Frame
	{
		InputState&		state;
		InputPlayer&	player;
		Frame(InputState& _state, InputPlayer& _player) : state(_state), player(_player) { state.BeginFrame(0.1f); }
		~Frame() { player.Evaluate(state, 0.1f); player.DispatchEvents(); }
	};
}

